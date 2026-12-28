# smbtpnt

SMBus host controllers and the touch pads on them, for Windows NT 3.1 to 4.0,
2000 and XP (x86 and x64).

- Hosts, polled: Intel ICH and PCH "i801" (ICH2 to current, the PCI ids of
  Linux's `i2c-i801.c`), and AMD SB800, Hudson-2 and FCH "KERNCZ" (Linux's
  `i2c-piix4.c`). The legacy image also supports Intel PIIX4 (8086:7113). Only the touch pad addresses are ever addressed.
- Pads: Synaptics RMI4 "InterTouch" (2Ch) and ELAN (15h), as Linux drives them
  (`rmi_smbus.c`, `elan_i2c_smbus.c`).

In WINUSB 1.4 this was part of `winusbnt.sys`. `ntps2.c`
(`../ps2`) hands a PS/2 pad with an SMBus side over to it.

## Files

The NT SMBus sources and host fixtures are in [`src/core/smbus/nt`](../../core/smbus/nt). The QEMU model is beside this guide.

| File | What it is | From WINUSB 1.4 |
|---|---|---|
| `smbus.c` | The SMBus hosts | `src/nt/src/smbus.c` |
| `smbtp.c` | The pads | `src/nt/src/smbtp.c` |
| `smbtpdec.c` | The parts that only look at bytes: PS/2 identification, RMI4 register maps, report decoding | `src/nt/src/smbtpdec.c` |
| `smbtp.h` | Their interface | `src/nt/src/smbtp.h` |
| `test/tsmbtp.c` | Host test of the pad decoders and report handling | `src/nt/test/host/tsmbtp.c` |
| `src/nt/smbus/test/qemu/smbus-touchpad.patch` | QEMU models: an RMI4 pad, an ELAN pad and the AMD FCH SMBus | `src/nt/test/qemu/smbus-touchpad.patch` |

It also uses `acpi.c` and `acpi.h` from the pinned platform checkout (`src/common/winusbnt`)
and `ptp.c` from `../../core/engine/nt`.

The RMI probe diagnostic omits the version byte because the responder
has yet to be identified as a touch pad. The `tsmbpm` host fixture
compares the full log for an unknown RMI responder at the configured
address and checks that a successful byte read emits no diagnostic.

## Building

The NT and WDM build scripts include `src/core/smbus/nt` for the SMBus sources,
`src/nt` for `usbinput.h` and the pinned platform checkout for `winusbnt.h`
and `acpi.h`. The legacy image links the platform claim owner and SMBus
adapter. The legacy owner claims bus-0 resources before the engine uses them.
The WDM image uses the same adapter with its translated-resource owner.

## Legacy block transfers

Intel i801 ICH, ICH0, ICH2 and ICH3 (8086:2413/2423/2443/2483) use
paced Block Data because they lack the hardware block buffer. The claim
owner services each byte while the controller holds the SMBus clock low.
From START through the last byte, service runs at HIGH_LEVEL with
interrupts disabled. Firmware can still delay service.

Paced service needs PASSIVE_LEVEL with interrupts enabled and an advancing
performance counter of at least 100 kHz. If these conditions fail, the
legacy driver now refuses the block transfer before START instead of
using the old polling service. Each wait has a 1 ms deadline (5 ms for the
first byte) and a cap on 10 us stalls. A missed deadline ends the transfer
with KILL and returns a timeout without data.

The legacy driver also refuses i801 Block Data before START if it cannot
verify the E32B buffer setting. Verified buffered i801, PIIX4 and supported
FCH controllers use hardware block buffers. Byte and byte-data transfers
remain available under the normal claim checks.

## WDM block transfers

On ICH, ICH0, ICH2 and ICH3, the WDM owner requires an advancing
performance counter of at least 100 kHz for paced Block Data. It services
the complete transfer with local interrupts disabled. A 32-byte transfer
typically takes about 3.5 ms and can take up to about 40 ms. The first
byte may wait up to 5 ms and each later byte about 1 ms. Firmware can
interrupt the service. A missed deadline fails the transfer without data.
ICH4 and later i801, PIIX4 and supported FCH controllers use hardware
block buffers. Block Data is refused if the driver cannot enable the buffer.

## Power and ownership

On Windows 2000, XP and XP x64 the FCH owner prefers decoded PM MMIO.
It tries indexed PM when MMIO is disabled or unavailable, including
when Windows refuses the memory claim. Indexed PM masks local interrupts
for each index/data pair. Both paths read the live selector. Firmware
can still interfere and a detected decode change revokes the grant.
Windows may report a conflict with an overlapping PNP0C02 reservation.
If neither PM range is usable or the complete claim is refused, the SMBus
devnode starts without a host. See the
[WDM SMBus guide](../../../docs/using/nt-settings.md#smbus-on-windows-2000-through-7).

For the NT host, `smbtp.c` and `smbus.c` differ from WINUSB 1.4 by the power
entries of record 0002, section 5: `SmbusSuspend` (called with the worker
paused) waits for a transfer the last `SmbusService` pass started to finish -
or times it out and resets the host, giving the AMD semaphore, the selected
port and IMC hand-off back once idle, and releasing Intel INUSE - and releases the
pads' input; `SmbusResume` sets each host up again (`SmbHostStart`), switches
each kept pad to SMBus again as at its first start, with its button and
contact history cleared, and adds its input back. A Synaptics pad taken over from PS/2 receives F5
to disable reporting, followed by the same 30 ms delay used at probe. If F5
fails on wake, the module logs the failure and immediately attempts PS/2
hand-back. It removes the SMBus pad if hand-back succeeds.
If restart fails for a
pad taken over from PS/2, the PS/2 host can enable reporting through its callback registered with
`SmbusSetPs2GiveBack`. The NT i8042 host registers the callback. The WDM
host leaves it NULL and the failed SMBus pad is removed. If the callback
reports failure, SMBus retains the stopped pad and retries the hand-back
after two seconds. A new wake can restart SMBus again. If SMBus becomes
unavailable during restart, the retry keeps the completed PS/2 preparation
and clears any partial input handles.

The host calls `SmbusResume` at PASSIVE_LEVEL with the worker paused.
`SmbHostStart` runs in that same context and can sleep for the i801's
10 ms D0 recovery delay. The module restores a cleared I/O BAR from the cached base
and verifies the BAR before using its ports. An AMD FCH host checks its
power registers for address decoding, checks host port access and refreshes
port routing and IMC detection. Either host rejects transfers if its
restore fails. If the FCH host stays busy after
the IMC acknowledges a hand-off, it returns the hand-off along with the
port selection and semaphore. A timed-out FCH transfer is killed first.
If the host stays busy, it rejects new transfers and retains its hand-off
until a service pass, wake or legacy suspend or shutdown confirms the same
host is idle. A service pass
rechecks the FCH decode so it can release the hand-off once the original
base returns after a failed wake. It uses the original port routing for
that release. An i801 wake takes INUSE on an idle bus before restoring
block mode. Failed restores are tried at most once every 250 ms by the
worker. A retained FCH transfer still busy at the original base is checked
on each pass so the firmware hand-off can be returned promptly.
Resume retains pads while either kind of host is unavailable. Once
service restores the host, it restarts those pads and restores their
input handles.

It also differs by the Plug and Play ownership of record 0002, section 5:
`SmbusInit` probes the PCI functions named by `SmbOwnedCount` and
`SmbOwned0` to `SmbOwned7`, including functions on secondary buses.
Each entry encodes `(bus << 8) | (device << 3) | function`, with an
eight-bit bus, five-bit device and three-bit function. Entries with bits
above bit 15, missing entries and duplicate entries are skipped. A count
of zero owns no functions. NT 3.1 to 4.0 leave the
count absent and use the legacy bus-0 scan.

## Licence

WINUSB 1.4's code, under GPL version 2 ([LICENSE](../../../LICENSE)). The protocols
follow Linux's drivers, as the files say. The QEMU patch adds and changes QEMU
files, GPL version 2 or later. See [NOTICE.md](../../../NOTICE.md).

## Split NT SMBus image

For record 0004, smbus.c lets RDCSMB claim the bus 0 controller's I/O
window and the AMD FCH PM and IMC ranges it uses. smbtp.c keeps the existing
SMB_PS2_IO take-over and SmbusSetPs2GiveBack paths. The split host enables
return on persistent polling errors or a failed resume and uses the same
give-back hook after stopping input on shutdown. Other callers keep their
existing retry policy and host discovery. The split image probes for pads
already answering on SMBus only if it cannot open the RdcPs2Pad table and the
RDCPS2 and i8042prt services are both absent or disabled (Start = 4).
Opening the table or receiving a PS/2 notification blocks automatic
standalone discovery for the boot, even if hand-over later fails. The
combined host also holds automatic discovery while i8042prt is active.
With SMBus enabled, SmbusTouchpad sets explicit addresses for hand-off or
direct probing. Smbus=1 applies the hand-off policy even with an address
override. Smbus=2 bypasses the InterTouch list and the newer-ELAN
requirement. If the combined host refuses a boot take-over, the pad stays
on PS/2 and the override probe is held. When RDCPS2 is configured or
running, direct probing waits until hand-off succeeds or RDCPS2 reports
that it is not driving an aux device. If RDCPS2 is configured but never
loads, both the explicit probe and automatic discovery stay held for the
boot. Use an override with i8042prt enabled only for a pad with no PS/2
side on the aux port. A dual-mode InterTouch or ELAN pad can report
twice if i8042prt is still decoding it. SMBus alone with i8042prt
disabled (Start 4) leaves an i8042 keyboard without a driver. On a laptop,
disable i8042prt and install RDCPS2 as well for the hand-off. Use automatic
discovery alone only when the keyboard is not on the i8042.
