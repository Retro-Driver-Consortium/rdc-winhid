# Windows NT input images

The winhid build produces `rdcps2.sys`, `rdcsmb.sys` and `rdchidi.sys`.
The combined `platnt.sys`, I2C controller `plati2c.sys` and PCI relocation
`platrel.sys` belong to the platform build. The host notes below describe the
platform architecture from which the winhid images and test fixtures came.
Use [Building](#building) for the winhid commands.

The input images use the pinned platform host for common kernel services,
startup, polling and shutdown. The WinHID entry loads settings before calling
the platform entry. Legacy NT uses `ntmain.c`, and Windows 2000 through 7
uses `wdm/wdmmain.c`. Each function image supplies its own entry table and
input operations. A missing input operation leaves the port's local settings
and default mouse attributes available.

## Function images for NT 3.1 to 4.0

| Image | Entry table | Modules and ports |
|---|---|---|
| rdcps2.sys | img_ps2.c | ntps2 and the PS/2 pad core, i8042 keyboard and pointer ports |
| rdcsmb.sys | img_smb.c | SMBus hosts and pointer port (`src/core/smbus/nt`) |
| rdchidi.sys | img_hidi.c | HID over I2C client, HID report translation, keyboard and pointer ports |

The three legacy images share the pinned platform's ntmain, ntos and
platutil. They also link ntinput, the HID parser and input translation,
and the touch pad engine.
The SMBus image claims controller I/O ranges before enabling hardware and
claims the AMD FCH access range before reading its indexed PM registers.
Each image has its own version resource and service Parameters.

The WDM packages use per-driver INFs. The PS/2 INF adds an upper filter to
the i8042prt mouse. The SMBus packages bind the PCI function and its
mouse and optional keyboard children.

The I2C split follows record 0004 section 9.2. The Base group loads
`plati2c.sys` before the Pointer Port group loads `rdchidi.sys`. The
HID image opens `\Device\PlatI2c` with `IoGetDeviceObjectPointer` and
validates the version and size returned by a kernel-only internal IOCTL.
Each client holds a table reference and each open target holds a provider
reference. The controller checks transfer readiness before and after acquiring
its synchronization event. The platform also uses a synchronization event to
serialize access to the AML interpreter. The HID worker keeps a device pending
when the bus returns not-ready on wake. `platnt.sys` links both parts directly
and uses the same table without a device lookup or IOCTL.

The split pad interface of record 0004 section 5.3 uses the named devices
`\Device\RdcPs2Pad` and `\Device\RdcSmbPad`. Each offers a versioned, sized table
through a kernel-only internal IOCTL. The PS/2 image notifies a running
SMBus image. The SMBus worker opens the PS/2 table when its own pointer
port can deliver input, whether the PS/2 driver started before it or
not. It holds both the interface reference and the file reference until
the callback is retired. It serializes hand-off with polling and recovery.
The PS/2 driver drains queued pointer reports, holds the aux port for
commands and continues delivering keyboard reports.

The named controller and pad devices have no `\DosDevices` links.

| Pad state | Event | Next state |
|---|---|---|
| PS2 | PS/2 holds the aux port for the SMBus take-over | HANDING |
| HANDING | SMBus starts reporting | SMBUS |
| HANDING | Take-over fails and PS/2 restores reporting | PS2 |
| SMBUS | SMBus stops reporting and requests hand-back | RETURNING |
| RETURNING | PS/2 restores reporting | PS2 |

A rejected hand-back stays in RETURNING for retry. Shutdown releases the
SMBus input and makes a final return attempt. The host tests exercise
the state table, both startup orders and module recovery.

## Files

These are the host and input files from the platform move. The SHA-256
identifies the WINUSB 1.4 snapshot bytes under `src/nt/src/` for files
that arrived from it. See `src/include/platform-files.txt` for the files
that the current build references from the pinned platform checkout.

| File | SHA-256 of the snapshot file | Changed here |
|---|---|---|
| `ntdrv.h` | `103aa0a4109b63563b73cc8ce4ad13fd39ed6eb6e32fcb5b43de149460ade1a5` | reduced: the controller interrupt, audio/client and winusbioc.h parts cut; `CONNECT_DATA` and the internal port IOCTLs declared (this DDK has no `kbdmou.h`, see below) |
| `usbos.h` | `66f7d512a236c22dfce59f6604b2c302ad575eae2bdab7a9135bbe1de6fe6574` | reduced: the store, entropy, firmware file and `OS_EVENT` services cut; under `_MSC_VER` the harness `ULONGLONG` is `unsigned __int64`, as MSVC 6.0 has no `long long` |
| `platpm.h` | written new | the I2C resume and PCI inventory entries shared with the host |
| `winusbnt.h` | `c1f9ce9e21b52e617d78ed74483037273c1b229e58af2534a0f1212d61cf2baa` | reduced: the USB controller, device, pipe, transfer, hub and class driver types, the USB protocol constants and the core API cut; the utilities, error values and I2C HID / PCI relocation entries stay |
| `winusbver.h` | `4eeee10265b12e74bd26c5281044d53a21233763dab949660e930ca074845fc6` | no |
| `usbinput.h` | `ee0feca195912b158f069053b23e42e0d343217e564c508f660863161c2b105e` | `HidTick` and `HidService` declared here (they moved from `winusbnt.h` to `hidin.c`); `OsMousePan` gone (the control device it fed is cut) |
| `ntos.c` | `5bed6b48a27471e66747d63e4d627c9c89c57570092052164dee6e5aedd30d49` | reduced: store, entropy, firmware files, `OS_EVENT` and the USB/audio/video/Thunderbolt/NVMe config names cut; the config table lists every name a module or the host asks `OsGetConfig` for; `NtAtomicAdd`/`NtAtomicSwap` call `InterlockedExchangeAdd`/`InterlockedExchange` under `_M_AMD64` |
| [`hidparse.c`](../core/hid/nt/hidparse.c) | `4c35d70b34985b0318fb804bfdd8094ae68c394a0e461dd4b2a08fb17fef8adb` | descriptor traversal and keyboard layout moved into `src/core/hid/hidwalk.c` and `src/core/hid/hidkeyboard.c` |
| `ntmain.c` | `9cbaa8d720c9346b8621488174c1cba26a6e8f8bce84bb442f6f2e6e13dc5f94` | reduced: the USB controller start, the interrupt connection and the USB core calls cut; `DriverEntry`, the worker, the 8 ms poll timer and shutdown dispatch through the per-image table; the unload routine is gone (platnt is not unloadable, below) |
| `ntinput.c` | `e6d9ffdf324110ebee6f7e8b45ea1a5fcf9ba44a7428210310276604ed73d50b` | Keyboard and pointer ports, their IOCTLs, `OsKbdInput`, `OsMouseInput` and the class connection and lending logic. `NtInputCreate` reports port creation failures. `rdchctl.c` supplies the WinHID control device. |
| `build/fixpe.py` | `f86d8c3d2e6790b9482937d57adf2b92009b25cd7df65350df06d0303311008f` | no, run as it arrived |
| `build/*/hal.exp`, `build/*/ntoskrnl.exp` | - | no (the export lists fixpe.py checks against) |
| `wdm/wdm.h` | `257fd4c6a6e87c5233776e85f77d553ba1cd75cb5e6ccdb4a040d55260411915` | yes, reduced for WDM |
| `wdm/wdmbus.c` | `9bead0ecb5d8e18563d2d93cb6882cd1e82d27cb053831bc918a8ed327e14a20` | yes, reduced for WDM |
| `wdm/wdmmain.c` | `acb2a5660e1452e3844e5eca78ce68dfb7c2f444bd939991c9be3bbad2200f3d` | yes, reduced for WDM |
| `wdm/wdmps2.c` | `af7d43507739b389f2b0ff1e0e666fa5a7cdc45a513b36d6add8f0820dbbd2a5` | yes, reduced for WDM |

The arrived storage headers and virtual SCSI port source were removed with
the SD card readers; see rdc-mmcwin.

The shared AML interpreter compiles as C with MSVC 6.0. Under Plug and Play the I2C module checks the bus named by each HID
device's I2cSerialBus resource against claimed controller paths.
PCI controller paths can pass through bridges. Unfiltered AML PCI configuration
fields use the same bridge routing as discovery. With ownership filtering,
the PCI scan inventories register pages even for controllers it cannot
claim. The AML guard admits SystemMemory outside other controller ranges,
the routed controller's own memory and PCI configuration, and bounded
delays. It checks the bytes of each SystemMemory field. Only routed power
and initialization methods can write, and PCI configuration header writes
are blocked. Discovery drops candidates with blocked methods or unresolved
routes. For routed pads, AML power and GPIO reset release precede the
presence read. Discovery and wake poll for an ACK for up to 300 ms from
reset release before powering down a silent pad and reasserting its prepared
reset line.

The shared module README (`src/common/winusbnt/README.md` in the pinned platform checkout) records the
compiler compatibility changes to `aml.c`.

The original platform split derived these files from the arrived sources.

| File | What it is |
|---|---|
| `platutil.c` | the shared helpers: `UsbMemCpy`, `UsbMemSet`, `UsbMemCmp`, the `PUT` helpers, `UsbVFormat`, `UsbFormat`, `UsbLog` from `usbutil.c`; the `RL_` macros with the `pcireloc.c` include, `UsbPciRelocateAll` and `UsbPciRelocateBar` from `usbcore.c`.  `RL_LOG` was a variadic macro, which MSVC 6.0 lacks; it is the static function `RlLog` now.  The relocation reads `PciReloc` (0/1/2) instead of WINUSB's `RelocateBars` |
| [`hidin.c`](../core/hid/nt/hidin.c) | HID report translation from `usbhid.c`, including `KbdReport`, `ScaleAbs`, `HidButtons`, `HidButtonCount`, `PtrButtons`, `DigiReport`, `DigiTick`, `MouseReport`, `HidTick`, `HidSetLeds`, `HidService` (the worker LED delivery, `usbhid.c` HidService's non-USB branch), `HidSetTypematic`, the counts and `HidExt*`. Keyboard translation and typematic delegate to `src/core/hid/hidkeyboard.c` |
| `platscan.c` | PCI discovery, the `PciReloc` policy and read-only AML BAR inventory. Each probed I2C function's memory and I/O BARs are claimed with `IoReportResourceUsage` before probe |
| `platimg.h` | the image identity and entry table, the input operations table and the registration declaration |

### WinHID fixtures, build files and packages

| File | What it is |
|---|---|
| `imgcomb.c` | the former combined image entry, retained by `tpadif.c` for the pad interface comparison |
| `tbootimg.c` | the relocation boot entry table with fake kernel and PCI calls |
| `layout.txt` | the mapping file: repository path, WINUSB path, SHA-256, one file per line |
| `stage.py` | reads `layout.txt`, checks hashes and stages inputs under the runner's build directory using WINUSB's paths |
| `contract.c` | the header-contract check of record 0002, section 8 |
| `tpadif.c` | split pad images and I2C query with a fake I/O manager |
| `thidiimg.c` | HID image entry table with a fake I2C provider |
| `hosttest.py` | the runner: stages, builds and runs the host tests, compiles both contract modes and compiles each image source in kernel mode |
| [`thidin.c`](../core/hid/nt/test/thidin.c) | the host test of `hidparse.c`, `hidin.c`, `src/core/hid/hidwalk.c` and `src/core/hid/hidkeyboard.c` (below) |
| `tentry.c` | the real entry, worker, timer, power dispatch and shutdown with fake image entries |
| `tinputops.c` | the input IOCTLs with both backends, one backend and no registered operations |
| `rdchid.rc` | a fork of the pinned platform's `platnt.rc`, with an SPDX line and a comment added with `ProductName` changed to `RDC WinHID` and the product version taken from `src/include/rdchver.h` |
| `build.cmd`, `build.py` | the build (below) |
| `inf/RDCPS2.REG`, `inf/RDCSMB.REG`, `inf/RDCHIDI.REG` | manual service registration on NT 4.0 |
| `inf/RDCPS2.INI`, `inf/RDCSMB.INI`, `inf/RDCHIDI.INI` | manual REGINI service registration on NT 3.1 through 3.51 |

## WDM files

These files provide the Windows 2000 through 7 host and function roles.
The line ranges refer to the original WINUSB 1.4 files identified by the
arrival hashes above. WinHID uses `wdm.h`, `wdmmain.c`, `wdmbus.c` and
`wdmids.c` from the pinned platform checkout.

| File | WINUSB lines and retained behavior |
|---|---|
| `wdm/wdm.h` | 13-22, 29-40, 52, 66-87 and 109-113. The common extension keeps a lower device, PDO, state and child links. The per-image role table replaces WINUSB's controller, bus and filter selection. |
| `wdm/wdmmain.c` | 49-86 synchronous forwarding and completion, 262-365 PnP start and removal, 382-586 asynchronous power continuations, 594-655 and 694-851 dispatch, 852-921 attach, and 946-1009 and 1089-1148 worker, unload and entry. The shared PLAT_IMAGE entries replace USB startup, USB worker service and controller handling. |
| `wdm/wdmbus.c` | 133-147 string allocation, 172-234 PDO lifetime, 358-471 bus relations, 1087-1185 IDs and 1232-1408 child PnP and power. Private IDs and children are per parent. The port FDO uses ntinput.c for keyboard and mouse class requests, with one connection per device. |
| `wdm/wdmps2.c` | 96-204 native pad detection, 207-353 packet delivery and detection service, and 356-534 mouse class connect, i8042 hook and attributes. PnP and power go through the shared host, and the image poll drains the ISR ring. |
| `wdm/wdmsmb.c` | SMBus function, mouse and keyboard port roles, PCI ownership and translated resources, mouse ID discovery and image lifecycle. |
| `wdm/wdmi2c.c`, `wdm/wdmi2c.h` (platform) | DesignWare resource binding, firmware child PDOs and the versioned PnP I2C interface. |
| `wdm/wdmhidi.c` | New. HID client and per-device keyboard and mouse port roles. |
| `wdm/wdmids.c` | New. Matches the image's IDs against PDO hardware and compatible IDs and inventories matches under Enum. |

The WDM host keeps raw and translated START_DEVICE resource lists for
each device. The image starts once all attached candidates and matches
in its Enum inventory have started, or 30 seconds after the first start.
For filters, the inventory counts matching instances that name the image
service in UpperFilters. An unreadable inventory or a matching entry for
absent hardware can hold the barrier until the deadline. A devnode arriving
after the barrier stays out of that boot's module set. Query-stop and
query-remove are refused once the devnode and its image are running.
Surprise removal stops the image's worker service and modules and logs
that Windows needs a restart. Each device resumes on its own D0
transition. The worker resumes once all sleeping devices return to D0.

RDCPS2 attaches above the i8042prt mouse and passes system power on to
i8042prt. It uses the existing mouclass connection. The filter keeps XP's
interrupt object across sleep and reuses it for synchronized pad detection
after D0. Stop or removal discards it. On Windows 2000, detection starts
from the mouse's ACK in the i8042 ISR hook. Native input uses an 8 ms worker
interval. Without a native pad, the interval is 100 ms. The NT 3.1-4.0 pad
interface applies only to legacy NT. On Windows 2000 through 7, RDCSMB
probes the SMBus side independently. Use `RDCPS2.INF` on the existing
i8042prt mouse entry.

### SMBus function driver

RDCSMB owns the PCI SMBus function. Each initialized controller can
enumerate `RDCSMB\Mouse` when mouse input is enabled and
`RDCSMB\Keyboard` when mouse input and `TouchpadPinch` are enabled.
`RDCSMOU.INF` and `RDCSKBD.INF` bind the children to RDCSMB in the
stock Mouse and Keyboard classes. Each controller delivers through its
own child ports. `RDCSMB.INF` matches `PCI\CC_0C05` and the vendor/device
IDs below.

| Vendor | Devices | Source |
|---|---|---|
| 8086 (Intel) | 2413 2423 2443 2483 24C3 24D3 25A4 266A 27DA<br>269B 283E 2930 5032 3A30 3A60 3B30 1C22 1D22<br>2330 1E22 8C22 9C22 1F3C 8D22 23B0 31D4 8CA2<br>9CA2 0F12 2292 A123 9D23 18DF 19DF 1BC9 5AD4<br>A1A3 A223 A2A3 A323 9DA3 34A3 38A3 02A3 06A3<br>A3A3 4B23 A0A3 43A3 4DA3 7AA3 51A3 54A3 7A23<br>7E22 AE22 7F23 5796 5827 7722 E322 E422 4D22<br>6E23 | smbus.c I801Ids from Linux i2c-i801.c, with the server IDF functions omitted. smbpci.h shares the list with the WDM role table. |
| 1022 (AMD) | 780B, 790B | smbus.c FCH probe, AMD_HUDSON2 and AMD_KERNCZ. |
| 1D94 (Hygon) | 790B | smbus.c FCH probe, AMD_KERNCZ. |
| 1002 (ATI) | 4385 | smbus.c FCH probe, SBx00 revision 40h or later. PCI ID matching precedes the revision check. |

The generic class match binds the devnode. Controller setup and pad probing
require a supported chip. The image fills the in-memory SmbOwned list from
the PCI bus, device and function numbers of its started devnodes at the
barrier (up to eight entries, with up to four active SMBus hosts, as in the
module). Devnodes owned by another driver and devnodes starting after the
barrier stay out of the list. The barrier counts PCI instances whose
Service value names RDCSMB. Retained entries for this service can hold
the barrier until the 30-second deadline.

Intel i801 uses its BAR 4 window from raw and translated START_DEVICE
descriptors. FCH has no BARs. RDCSMB claims the PM window with
IoReportResourceUsage, then replaces that claim with the PM window, the
decoded 32-port SMBus window and the IMC mailbox ports when needed. It
translates those resources with HalTranslateBusAddress and maps memory
with MmMapIoSpace. A firmware reservation through a motherboard resource
node such as PNP0C02 may be reported as a conflict. FCH tries the
indexed PM ports if PM MMIO is refused or unavailable. If neither PM
range is usable or the complete claim is refused, the probe skips the
controller and logs the refusal. The devnode still starts. x86 skips
translated MMIO above 4 GB.

FCH reads the live port selection through PM MMIO. The indexed fallback
masks local interrupts around each index/data pair and caches the selection
until decode is revalidated, including on resume. A claim and the SMBus hardware
semaphore cannot exclude acpi.sys or SMM from PM accesses. AML on
another CPU or SMM can still interleave indexed PM accesses. Firmware
can also change a cached selection or race a PM byte read-modify-write
through MMIO. A decode change can leave the pad unavailable until
firmware restores the original decode or the controller is probed again.

The worker pauses before the first function leaves D0. Each started
controller drains its own transfers and releases its pad input before
power-down, and restores only its own hosts and pads after the lower stack
returns it to D0. The worker resumes once all sleeping functions are
awake. FCH keeps its claims and mappings across sleep and releases them
on stop or removal. Surprise removal stops this image and releases its
pad, mapping and claim state without accessing controller registers.
Other images keep serving. The input port passes system power IRPs
through to the lower stack and handles device power IRPs.

Keep i8042prt enabled for the keyboard and any PS/2 pointer. On Windows
2000 through 7, successful START requests an ID discovery work item.
Each SMBus service pass still waiting for IDs can request another pass,
at most once a second with one outstanding work item across the image.
Discovery uses no PnP notifications. At PASSIVE_LEVEL the work item
enumerates active mouse interfaces and queries their PDOs for hardware
and compatible IDs. It keeps the IDs of nodes with a `PNP0Fxx` ID and
merges them while the source generation is live. STOP and removal
invalidate that generation. Discovery works with or without RDCPS2.

A nonzero `SmbusTouchpad` bypasses the ID wait. Otherwise the service
uses the decision table in [record 0008, section 3](../../docs/design/0008-nt-images.md#3-smbus-pad-ids-on-2000-to-7-task-22a).

| IDs so far | `Smbus` 1 | `Smbus` 2 |
|---|---|---|
| None, or `PNP0Fxx` IDs only | Wait | Wait |
| An InterTouch or ForcePad ID | Decide now | Decide now |
| Another vendor ID | Wait | Decide now |
| Ten seconds since SMBus initialization | Decide with the collected IDs | Decide with the collected IDs |

At the deadline without IDs, `Smbus` 1 leaves a Synaptics pad on PS/2.
`Smbus` 2 still probes both protocols. A listed Synaptics pad probed
with `Smbus` 1 may also be serviced by i8042prt. Set `Smbus` to 0 and
restart to stop the SMBus probe of a pad still in PS/2 mode. The worker
uses its fast polling interval only while a pad is attached. The legacy
image gets its IDs from the pinned platform's ACPI table reader.

### I2C controllers and HID clients

The [HID protocol client](../core/i2chid/nt/README.md) and
[HID report handling](../core/hid/nt/README.md) are in the core.

plati2c binds the listed DesignWare ACPI IDs and Intel LPSS I2C PCI
device IDs. The controller consumes paired START_DEVICE memory
descriptors and maps the translated address. PCI uses the BAR 0 match,
and the driver checks the DesignWare component signature before using the
register file. Firmware enumeration keeps the existing guarded ACPI/AML
path and reports each unique routed HID client address as PLATI2C\\HID
with a local HID& instance ID.

RDCHIDI queries the specific child's PnP interface and holds a reference
while it has an open target. The child interface is the WDM bus entry
point. The HID client retries a
missing interface or a controller returning not-ready. It creates
the `RDCHIDI\Keyboard` and `RDCHIDI\Mouse` children for enabled input
capabilities. With pinch and both input types enabled, a touch pad can
also get a keyboard child for Ctrl. `RDCHIDK.INF` and `RDCHIDM.INF` bind
the children to their separate class ports.

PnP orders HID suspend before the controller's D3 and controller wake
before the HID's D0. RDCHIDI sends SET_POWER(SLEEP) before the HID's
private _PS3, and the HID PDO has no DeviceWake state. plati2c leaves
controller power methods to acpi.sys when \Driver\ACPI is present. On a
non-ACPI HAL, it runs the PCI companion power methods when available.
The WDM drivers issue no private _INI calls. The firmware HID devnode stays unstarted by acpi.sys; the
PLAT stack can run the HID's _PS0, _PS3 and _DSM privately. Its AML lock
is a synchronization event and provides no exclusion against acpi.sys,
so concurrent accesses to shared operation regions can lose updates.

plati2c claims GPIO windows described in ACPI with IoReportResourceUsage.
That model applies where no other driver owns the GPIO block. There is
no GPIO devnode binding or D0 gate. P2SB remains hidden. A PNP0C02
reservation may be reported as a conflict. Claim refusal leaves GPIO
unavailable and I2C input uses polling without failing a devnode start.
Shutdown releases the claims.

Controller mappings and HID interface references
survive sleep. A surprise-removed controller revokes transfers and
releases its mappings. Its reported children are withdrawn through bus
relations. Orderly parent removal deletes all remaining child PDOs.

Install the controller from the pinned platform build first. Use
`RDCHIDI.INF` for the resulting `PLATI2C\HID` child. See
[RDCHIDI settings](../../docs/using/rdchidi-touch.md) for the NT settings.

## kbdmou.h

The NT 4.0 DDK has no `kbdmou.h`, which WINUSB's `ntdrv.h` included.  Rather
than copy the WDK 7.1 header at build time, the reduced `ntdrv.h` declares the
two items the input ports use from it - `CONNECT_DATA` and the internal
connect / enable / disable IOCTLs - written from the documented interface, so
the build needs no extra kit header.

## Unload

The legacy images use the pinned host without a `DriverUnload` routine.
Remove the service and reboot to remove a legacy image. WDM images use
the shared host's unload routine, with WinHID control-device cleanup.

## Settings

See [NT input settings](../../docs/using/nt-settings.md) for the
per-image Parameters keys, defaults and ranges. The installation files
write DebugLevel 1 and DebugPort 0. Winhid fills its settings cache
before the shared host's entry. Legacy image Init applies the log level,
and the WDM entry wrapper applies it after the shared entry returns.

## Ownership settings

The ownership lists of record 0002, section 5 are populated by the WDM
image for its modules. RDCSMB fills SmbOwnedCount and the packed PCI
keys corresponding to SmbOwned0 through SmbOwned7 in memory at its
start barrier. On NT 3.1 to 4.0 the legacy discovery path uses its
bus 0 scan and its resource claim.

## Host tests

Run `python src/nt/test/hosttest.py` from the repository root with
`PLATFORMDIR` pointing to the pinned platform checkout. The kit paths
come from `MSVC6DIR`, `NTDDKDIR` and `WINDDK71DIR`. Set these variables
for kits outside the repository's `tools` directory.

The runner stages the fixture inputs, builds and runs the console tests,
and compiles `contract.c` with `/WX` against both the NT 4.0 DDK and
the harness headers. It also compiles `ntps2.c` and `smbtp.c` with the DDK,
then builds the three input images for legacy NT, WDM x86 and WDM amd64
and checks their link maps and imports. Each test executable has a
120-second timeout.

The runner also runs `src/wdm/test/timports.py --native`. The folder link
checks of that file are not part of it: run them with `--junctions`, as
[build and test](../../docs/build-and-test.md) says.

The stand-alone AML, I2C bus and controller ownership tests (`taml`,
`ti2cbus` and `ti2cown`) run in the platform suite. The winhid WDM lifecycle
and relocation boot tests use pinned platform sources as fixtures. See the
[NT move build record](../../docs/testing/nt-move-build.md) for the host run.

| Step | Covers |
|---|---|
| `tptp` | the touch pad engine `ptp.c`: taps, drags, clickpads, scrolling |
| `tps2pad` | the pad sources under `src/core/ps2` and the engine |
| `tps2give` | PS/2 hand-back, bounded IBF and ACK waits, RESEND, lost and late replies, synchronized F5, unlocked reply waits, keyboard delivery during AUX re-arm, and packet recovery after deferred AUX overflow |
| `tsmbtp` | the SMBus pad decoders `smbtpdec.c`: RMI4, Elan, PS/2 identification |
| `tpadids` | mouse PDO multi-string conversion and PS/2 compatible ID detection |
| `thidin` | [`hidparse.c`](../core/hid/nt/hidparse.c) and `hidin.c` with `src/core/hid/hidwalk.c` and `src/core/hid/hidkeyboard.c` against a keyboard, mouse, touch pad, touch screen and pen |
| `ti2cpm` | I2C HID setup and wake order, late ACKs and bounded presence cleanup, PCI command and BAR rollback, bounded worker recovery of retained input after failed wake, and suspend and stop sleep ordering |
| `tsmbpm` | SMBus drain and restore, late IMC hand-off after a failed wake, firmware ownership during wake, Synaptics resume, optional PS/2 give-back, and worker recovery of retained Intel and FCH pads |
| `tsmbown` | the selected PCI bus, device and function, secondary-bus ownership and exclusion of unlisted functions |
| `tpadif` | split hand-off with an answering override pad in both startup orders, refusal and absent aux device, i8042prt Start handling, and I2C table query |
| `thidiimg` | HID image retries a missing provider, releases failed starts, and stops the client before closing the table |
| `tentry`, `tentry_null` | image callback order through entry, worker, poll, suspend, resume and shutdown, including a missing poll callback |
| `tentry_mixed` | kernel control access and keyboard and mouse connect dispatch with both handlers installed |
| `tinputops`, `tinputops_wdm` | input operations, NULL registrations, mouse attributes, and WDM port enables and pinned class callbacks |
| `twdm` | WDM dispatch, resource claims, PnP, sleep, shutdown and child removal for PS/2, SMBus, I2C and HID, plus mouse ID discovery, retries and stale work after removal |
| `ti2cstart` | WDM I2C startup, ACPI power ownership, GPIO polling fallback, HID sleep and late wake, and transfer revocation |
| `thidin_wdm` | HID input and typematic ownership across report delivery and removal |
| `tsmbstart` | WDM ownership, translated i801 I/O, FCH claim fallback, live MMIO selection, indexed caching, wake and the PnP ID deferral |
| `tboot_rel` | global move gated on an explicit 2 with no worker or devices |
| `trefdriver` | driver-object lookup and status classification |
| Input image builds | PS/2, SMBus and HID over I2C images, with link-map and import checks for legacy NT, WDM x86 and WDM amd64 |
| Platform pin and output cleanup | clean checkout, staged additions to input directories, and removal of retired outputs while preserving the current images |

## Building

Point `PLATFORMDIR` to the platform checkout at the commit in
`src/platform.commit`. The build also accepts `-PlatformDir <checkout>`.
Set `MSVC6DIR` and `NTDDKDIR` to the Visual C++ 6.0 and NT 4.0 DDK kit
directories if they are outside the repository's `tools` directory.

Run from the repository root.

    src\nt\build.cmd all

Use `rdcps2`, `rdcsmb` or `rdchidi` as the target to build one image.
`build.cmd` passes the target to `build.py`. The image list specifies each
output, source list, entry-table source, service name and version resource
values.

The build compiles the selected sources as kernel C. It compiles
`rdchid.rc` with `rc.exe` and converts the result to COFF with `cvtres`.
Objects go under
`out/host/nt/nt4/obj/<image>/`. The DDK linker writes the SYS and map to
`out/host/nt/nt4/`, using the native 3.10 subsystem and `DriverEntry@8`,
against `int64.lib`, `ntoskrnl.lib` and `hal.lib`.

For each image, `build/fixpe.py` checks imports against NT 3.1 RTM, 3.1,
3.5, 3.51 and 4.0, checks that the DLL flag is clear and relocations are
present, and sets the checksum.
The link-map check rejects USB host symbols and objects outside the image's
declared sources and module assignments.

The `all` target also runs `src/win32/rdchmon/build.py` with MSVC 6.0.
The script checks RDCHMON's direct imports against the NT 3.1 export
lists before writing `RDCHMON.EXE` under `out/host/win32/rdchmon`.
A helper build or import-check failure fails the `all` target. To build
the helper on its own, run:

    python src/win32/rdchmon/build.py

## WDM build

Set `WINDDK71DIR` if WinDDK 7.1 is outside `tools/winddk71`. Run from the
repository root with the same pinned `PLATFORMDIR`.

    python src/nt/build_wdm.py all both

The command accepts `rdcps2`, `rdcsmb`, `rdchidi` or `all`, followed by
`x86`, `amd64` or `both`. The compiler uses `/W3 /WX`. Objects, version
resources, SYS files, link maps and generated INFs go under
`out/host/nt/wdm/<arch>/<image>/`. The build fills `DriverVer` from the
build date and SYS version.

The x86 build uses the WDK's `wxp` libraries and links with the native
5.01 subsystem. `fixpe5.py` checks imports against Windows 2000 exports,
sets the PE 5.00 version fields and writes the checksum. The amd64 build
uses `wnet` and native 5.02, checks imports against XP x64 exports and
allows only the compiler's GS unwind helper from the static CRT library.
Both maps are checked against `build.py`'s module ownership table.

`usbinput.h` is a recorded fork kept byte-identical to the platform copy
after line-ending normalisation. The pin check enforces that match.
