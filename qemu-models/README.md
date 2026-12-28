# QEMU models for the HID tests

The custom QEMU devices the HID tests of this repository run against, in the form they have for QEMU 11.1.2. Only the files that were added or changed are here, not a QEMU tree and no binary.

| Model | Source | What it emulates |
|---|---|---|
| `usb-mtouch` | `hw/usb/dev-mtouch.c` | A Windows 8 style USB multitouch screen (variant `mt`) or pen digitizer (variant `pen`) played by a script (TOUCHWIN's device; the QEMU 8.2 form is `src/core/touch/test/qemu/dev-mtouch.c`) |
| `usb-hid-touch` | `hw/usb/dev-hid-touch.c`, `docs/qmodels-hidtouch.md` | A USB HID precision touchpad, multi-touch screen or pen (`kind=ptp`, `touch`, `pen`), fed from the monitor with `qom-set ... touch` |
| `usb-vtouch` | `hw/usb/dev-vtouch.c` | A vendor packet USB touch panel with no HID descriptor (`family=egalax`, `mtouch`, `gunze`, `nexio`), fed from the monitor with `qom-set ... touch "x:y"` in per mille, or an empty string for the lift |
| `dw-i2c-pci` | `hw/i2c/dw_i2c_pci.c` | A Synopsys DesignWare I2C master as an Intel LPSS PCI function (bus `i2c0.0`) |
| `i2c-hid` | `hw/i2c/i2c_hid_dev.c` | A HID over I2C device on that bus: mouse, precision touch pad, touch pad, touch screen, keyboard, five-contact multitouch with or without a pen (`kind=mouse`, `ptp`, `tpad`, `touch`, `kbd`, `mtouch`, `mpen`); the QEMU 8.2 form of its earlier version is `src/nt/i2chid/test/qemu/i2c_hid_dev.c` |
| `synpad` | `hw/input/synpad.c` | A Synaptics PS/2 touch pad on the i8042 aux port, with the HP Mini 5103 default and the Acer Aspire One NAV50 profile. Feed touches with `qom-set ... touch`. |
| `tpstick` | `hw/input/tpstick.c` | A PS/2 TrackPoint on the i8042 aux port, with seven selectable IDs and read-ID failure modes. Feed motion and buttons with `qom-set ... stick`. |
| `fampad` | `hw/input/fampad.c`, `hw/input/fampad_core.c`, `hw/input/fampad_core.h` | A PS/2 touch pad of a chosen family on the i8042 aux port: ALPS v1 and v3 to v8, the older Synaptics absolute format, Elantech v1, FocalTech, Cypress, Sentelic, Lifebook and BYD. A plain IntelliMouse until its own mode command. Feed touches with `qom-set ... touch`. |
| `i8042` aux IRQ fault | `patches/0004-i8042-aux-irq-fault.patch` | `x-aux-irq` defaults to on. Set `-global i8042.x-aux-irq=off` to suppress IRQ 12 while leaving aux data readable. Use QMP `qom-list` to find the controller before toggling the property with `qom-set`. The path `/machine/unattached/device[13]` may vary. |
| `smbus-rmi4tp` | `patches/0006-smbus-touchpad-models.patch` | A Synaptics RMI4 pad on SMBus at 0x2c. Uses the absolute-pointer input path. With `f03=on` it carries a TrackPoint behind its F03 PS/2 pass-through (`hw/i2c/smbus_tpf03.c`, `tpstick`'s command table): `tp-variant` 1 to 7, or 0 for a stick that does not answer read-ID, and `tp-fw`. Feed the stick with `qom-set ... stick`. |
| `smbus-elantp` | `patches/0006-smbus-touchpad-models.patch` | An Elan pad on SMBus at 0x15. |
| `amd-fch-smbus` | `patches/0006-smbus-touchpad-models.patch` | An AMD FCH SMBus PCI controller. |

The other PS/2 and SMBus pad models for QEMU 8.2 are under `src/nt/ps2/test/qemu`, `src/nt/smbus/test/qemu` and `src/core/ps2/dos9x/test/qemu`.

## Base

QEMU 11.1.2. The files were written and built on a QEMU 11.1.2 tree that also carries the other test models of the Retro Driver Consortium repositories, which are not part of this repository. Apply the build patches in order to stock QEMU 11.1.2. The stock-tree compile reading for the I2C and USB models is in [the test record](../docs/testing/qemu-models-stock-build.md).

## Build

1. Copy `hw/usb/dev-mtouch.c`, `hw/usb/dev-hid-touch.c`, `hw/i2c/dw_i2c_pci.c`, `hw/i2c/i2c_hid_dev.c`, and `hw/input/synpad.c` into the same paths of the QEMU source tree.
2. From the root of that tree apply `patches/0001-i2c-hid-models.patch` (the Kconfig and meson entries for the two I2C files; the x86 PC machines select them), `patches/0002-usb-hid-touch-models.patch` (the meson entry for the two USB files), `patches/0003-ps2-synpad.patch` (the meson entry and i8042 aux-port hook), `patches/0004-i8042-aux-irq-fault.patch` (the i8042 aux IRQ switch), `patches/0005-ps2-tpstick.patch` (the TrackPoint source, build entries and exclusive use of the aux hook), and `patches/0007-ps2-fampad.patch` (the three touch pad family files, their Kconfig and meson entries; exclusive use of the aux hook) after step 3. Keep the patches in LF for the stock tree.
3. Apply `patches/0006-smbus-touchpad-models.patch` from the root of the same tree to add the SMBus model files and their build entries. For `usb-vtouch`, copy `hw/usb/dev-vtouch.c` and apply `patches/0008-usb-vtouch-model.patch` after `0002`.
4. Configure with `--target-list=x86_64-softmmu` and build as for any QEMU 11.1.2.

Start a model with `-device usb-mtouch,id=mt`, `-device usb-hid-touch,id=pad,kind=ptp`, `-device synpad,id=tp,profile=nav50`, `-device tpstick,id=tp,variant=ibm`, `-device fampad,id=tp,family=alps-v7`, or `-device dw-i2c-pci,id=i2c0 -device i2c-hid,bus=i2c0.0,address=0x2c,kind=ptp`. The properties are in the header comment of each file.

Start the Synaptics SMBus pad with
`-machine q35 -device smbus-rmi4tp,bus=i2c,address=0x2c`.
The SMBus model [build and smoke record](../docs/testing/nt-smbus-model-build.md)
identifies the source and binary used for the XP rig.

## TrackPoint

At PC startup, select either `tpstick` or `synpad` for the aux port. The
TrackPoint variant defaults to `ibm`. Also available are `alps`, `elan`,
`nxp`, `jyt-syn`, `syn` and `jyt-ndt`. Set `fw` to a byte to change
the firmware ID from `0x0e`. The `idfail` property defaults to `none`.
Use `reject` to return `FE` to `E1`, or `timeout` to leave `E1` unanswered.
Both failure modes act as plain three-byte mice. All seven successful IDs
share a register file. The driver decides which settings each variant uses.

In the monitor, `qom-set /machine/peripheral/tp stick "12,-5,4"` sends
one packet when streaming is enabled. Deltas are PS/2 counts from -256
to 255, with positive Y up. The button mask uses bits 0, 1 and 2 for
left, right and middle. In remote mode the deltas accumulate for `EB`
(Read Data). Status (`E9`), Enable (`F4`) and Disable (`F5`) clear
pending motion. Source tagging clears the sync bit for a stick packet.
Streaming 2:1 scaling applies in plain-mouse fallback mode.

Use `qom-get /machine/peripheral/tp reg-4a` to read sensitivity and
`qom-get /machine/peripheral/tp writes-4a` to read its write count.
Both properties use a two-digit lowercase hex suffix for the register
address. A completed write or toggle counts once, even when it preserves
the value. The PS/2 reset command (`FF`) restores mouse protocol
defaults and discards unread aux bytes before replying. TrackPoint reset
(`E2 7F`) and machine reset (`system_reset` in QMP) also restore the
register defaults. All three preserve the write counters. Set Defaults
(`F6`) restores mouse settings. The mask represents held buttons, so
only machine reset clears it. Starting a new device initializes all
counters to zero.

Host Resend (`FE`) repeats the last transmission byte for byte. This
includes any ACK sent with a reply or on its own. Set Sample Rate
(`F3`) requests a retry with `FE` for an invalid rate and returns `FC`
if the retry is invalid.

TrackPoint migration requires the same variant, firmware and ID-failure
settings at the destination. SynPad state is lost during migration and
snapshot restore.

## Touch pad families

`fampad` takes the aux port alone, as `tpstick` does. Choose the pad with
`family=`: `alps-v1`, `alps-v3` (Pinnacle), `alps-v3r` (Rushmore),
`alps-v4`, `alps-v5` (Dolphin), `alps-v6`, `alps-v7`, `alps-v8` (SS4;
add `ss5=on` for SS5), `syn-old`, `elan-v1`, `focaltech`, `cypress`,
`sentelic`, `lifebook`, `byd`, or `plain` for an IntelliMouse.
`buttonpad=on` makes ALPS v7 and v8 one-button ClickPads, `dualpoint=on`
adds the stick of ALPS v3, Rushmore, v6, v7 and SS5, `lifebook6=on` lets
`E8 08` select the Lifebook's 6-byte packets, `imps=off` ignores the
IntelliMouse knock, and `fw=` replaces the family's identity (the
Synaptics identify reply, the Elantech firmware version, the third Cypress
ID byte or the Sentelic version register). `trace=on` logs every byte.

`fail=N` makes a set-up fail, for readings of a driver's fallback. The pad
answers its identification, then refuses the Nth byte of its set-up (`FE`;
with `failsilent=on` it does not answer) and every byte after it until a
reset, which works and leaves a plain mouse. Arguments count as bytes, a
reset starts the count again, and the pad fails at the same place each time
it is set up. The count starts after the identification that follows the
reset (ALPS, the older Synaptics format, Cypress), after the firmware
version (Elantech v1), register 0 (Sentelic) or the size register
(FocalTech), and after the reset behind `byd_detect` (BYD); the comment of
`fam_fail` in `fampad_core.h` has the details. `fail=1` to `fail=9` make
FocalTech's switch to the native mode fail while its reset works, for
example `-device fampad,id=tp,family=focaltech,fail=1`. A Lifebook refuses
its mode command by itself and a plain mouse has no set-up: the device
does not start with `fail=` for these two. The default is 0, off; `failures`
counts how often it struck.

The identification replies, the mode commands and the packets are those
Linux v6.12 expects in `drivers/input/mouse`. Until its own mode command
arrives the pad is a plain IntelliMouse: Status Request reports the real
resolution and rate, unknown commands get `FE`, and an invalid rate or
resolution gets `FE` then `FC`. A pad of one family therefore answers the
other families' probes as such a mouse does. Linux's `byd_detect` accepts
any mouse that reports resolution 3 and rate 100, and every family except
the Synaptics and Elantech pads gives that reply. FocalTech and Lifebook
pads are found from the ACPI `_HID` or the SMBIOS identity, which the
machine's own options set; the model has neither.

In the monitor, `qom-set /machine/peripheral/tp touch "300 600 50 1 0"`
places one finger at x 300 and y 600 per mille of the pad (y downwards)
with pressure 50 and no buttons; the fields are x, y, pressure (0 to 255,
0 for 60), fingers (0 to 5) and buttons (bit 0 left, 1 right, 2 middle),
and further x y pairs place more contacts. `""` lifts. In native mode the
pad repeats its report at the sample rate while touched; in relative mode
the finger's motion goes out as plain packets. `move "dx dy buttons"`
sends plain motion (the Lifebook touch pad in absolute mode), `stick
"dx dy buttons"` a DualPoint stick packet and `gesture N` a BYD gesture
packet. `qom-get` reads `native`, `mode` (the Synaptics mode byte),
`commands`, `resets`, `modesets`, `packets` and `failures`; set `reg-addr` and read
`reg` for a pad register. The device blocks migration and snapshots.

The engine `fampad_core.c` is plain C with no QEMU dependency.
`src/core/ps2/test/famdev.c` puts it behind a `PS2PAD_IO` transaction for
the host fixtures, and `src/core/ps2/test/tfamdev.c` checks it against the
Linux command sequences and packet formulas. The QMP reading script,
`tests/fampad_qmp.py`, reads every family on a paused PC with `--qemu`
and `--bios`, or runs the same exchanges against the engine built as a
shared library with `--engine`. The compile, link and host readings are
in [the test record](../docs/testing/qemu-fampad.md).

## Licence

`dev-mtouch.c` is TOUCHWIN's QEMU device code and keeps its own notice, GPL-2.0-only. Four model files say "GNU GPL, version 2 or later", as QEMU does. `usb-hid-touch`, `i2c-hid` and `dw-i2c-pci` follow WINUSB 1.4's HID over I2C test devices (`dw_i2c_pci.c` is that file with the QEMU 11.1.2 interface changes only); `docs/qmodels-hidtouch.md` names the lines. `synpad.c` ports the in-tree WINUSB 1.4 Synaptics model to QEMU 11.1.2 and keeps its own notice. `tpstick.c` was written for this repository and follows Linux's `trackpoint.c` and `trackpoint.h` for the command set, GPL-2.0-only under record 0001, section 19.9. Its QMP reading script, `tests/tpstick_qmp.py`, is GPL-2.0-only for the same reason. `fampad.c`, `fampad_core.c` and `fampad_core.h` were written for this repository; their wire behaviour follows the Linux v6.12 touch pad drivers named in `fampad_core.h`, with those files' notices there, and they are GPL-2.0-only (record 0027, section 3.8), as are `patches/0007-ps2-fampad.patch` and `tests/fampad_qmp.py`. `dev-vtouch.c` was written for this repository and follows the packet formats and requests of Linux v6.12 `usbtouchscreen.c`, GPL-2.0-only under record 0030, section 11.2. The i8042 fault patch was written for this repository against QEMU's GPL-2.0-or-later i8042 code. Model rows are in `NOTICE.md`, `docs/legal-provenance.md` and `docs/provenance/source-files.tsv`.
