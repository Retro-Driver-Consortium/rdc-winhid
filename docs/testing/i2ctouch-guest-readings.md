<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# HID over I2C touch: first guest readings (emulator)

Emulator readings, single run each. Code under test: rdc-winhid wt/winhidi2c at 33c0614 (pinned to the platform at 3ee2fe2); NT images built from those two commits, `PLAT.VXD` from the winhid move-check build. QEMU 11.1 build with the `dw-i2c-pci` and `i2c-hid` (kind `mtouch`) models; the rig is `tests/guests/i2c-readings`. The controller is at 00:15.0 on the i440FX machine (class 0C80, device 9D61; once class 1180, device 31AC), the touch device at 0x2C with descriptor register 0x20, the SSDT of `tests/guests/i2ctouch` for the NT systems. The gesture script is the USB readings' (tap, double tap, drag, press and hold, two-finger tap, two-finger scroll both ways, pinch both ways, three-finger tap), played as scripted frames through the model's `frame` property, and `rdcprobe9x.exe test` logs the window messages.

The rig stages PLATMOU on Windows 98 SE and Me and logs the mouse binding before playback. The gesture judge checks ordered event bursts against aligned host playback windows, with a window-only fallback when the burst count differs. For pinch, wheel events must carry MK_CONTROL when the probe logs the key state.

## Windows XP SP2 x86 (NT image route)

- Controller (`PLAT DesignWare I2C controller`), the `PLATI2C\HID` child, and the keyboard and mouse grandchildren all started, problem code 0, with class 0C80 and with class 1180.
- The model counted 129 input reports read, Device Mode switched to multi-input (mode 2), one RESET, power on.
- The probe window received no touch message in either run: one initial WM_MOUSEMOVE at the screen centre and nothing after; the cursor stayed at the centre after the drag. Every gesture check failed.

## Windows 98 SE and Me (VxD route)

- `PLATDEV.INF` bound the controller by device id for class 0C80 (9D61) and for class 1180 (31AC); the devnode started, problem code 0. The VxD parsed the ACPI table (`TCH0 (PNP0C50) at 2c`, descriptor 0020) and logged `PLAT ready`.
- No `i2c:` line followed, even with the debug option, and the model counted 0 reports, 0 resets, power state sleep, mode 0: the device was never read. The model's input queue filled and refused frames. No message reached the probe. Every gesture check failed.

## Windows NT 4.0 (legacy image route)

- `plati2c.sys` and `plathidi.sys` were copied to `drivers` and their REG files imported; the service keys read back correctly after the restart.
- After the restart the model had counted 0 reports, 0 resets, power state sleep, mode 0: neither image touched the device. `net start` lists no kernel driver, so whether the services started was not read; no touch message reached the probe. Every gesture check failed.

## Windows 98 SE and Me follow-up (VxD route)

Single emulator run per row on QEMU 11.1 i440FX with `dw-i2c-pci` at
00:15.0 and `i2c-hid` (`mtouch`). The rig staged PLATMOU as
`PLATMOU.INF` does. Code under test was rdc-platform-drivers `3c90c02`
and rdc-winhid `bcd3f67`.

| Guest | PCI class (device ID) | Gestures passed | Reports | Resets | Input mode |
| --- | --- | --- | --- | --- | --- |
| Windows 98 SE | 0C80h (9D61) | 10/10 | 128 | 1 | 2 |
| Windows 98 SE | 1180h (31AC) | 10/10 | 129 | 1 | 2 |
| Windows Me | 0C80h (9D61) | 10/10 | 128 | 1 | 2 |

The last `WM_MOUSEMOVE` before each `WM_LBUTTONDOWN` matched its
coordinates. Pinch logged `WM_KEYDOWN VK_CONTROL`, wheel deltas and
`WM_KEYUP VK_CONTROL`. These logs use the one-field wheel format.
One earlier 98 SE run and one Me run hung at "Windows is shutting down"
during the staging boot before any driver was bound. Both passed on rerun.

## Windows 98 SE Step A held-button stimulus

In a single emulator reading with RDCHID over PLAT 0.3.x, the
held-button probe logged two WM_MOUSEMOVE messages and then
`left=up probe=0`. The guest failed the held-drag precondition before
controller disable. The Step A rig is in `tests/guests/stepa-readings`.

The touch host suite replayed both stimuli through the touch-screen
engine at the scheduled frame times. The rejected slow stimulus first
clicked on the opening tap. Its second contact crossed the hold
deadline before it crossed slop and finished in HELD without a left
down during that contact. The corrected stimulus produced one left
down at the touch-down point, held it past the hold deadline and
produced one left up at lift with no right click. The corrected
stimulus has a host reading. The controller-disable release still
requires a guest reading.

## RDCHID and RDCHIDI on the QEMU 11.1 touch screen model

Emulator readings, single run each, of the current drivers in place of the
earlier platform clients: RDCHID.VXD with the platform's PLAT.VXD bus
service on Windows 98 SE and Me (stored by hand with `rdcstage.c`, the
controller bound by PLATDEV.INF), and RDCHIDI.SYS with plati2c.sys on
Windows NT 4.0. plati2c.sys was copied and registered by hand, as the NT
3.1 to 4.0 release folder does not carry it yet. Platform commit
`94bb7d61`. The installed files compared equal to the built ones.

The first Windows 98 SE reading (RDCHID.VXD from the branch point) logged
all gestures, but a drag pressed the left button one motion step away
from where the finger went down (195,156 for a touch at 175,146): the
VxD delivered a queued button change with the newest position. With the
change keeping its own position:

| Guest | Result |
| --- | --- |
| Windows 98 SE | 10/10; the drag pressed at 175,146 |
| Windows Me | 10/10; press and hold with a single report held for 2 s gave the right click |
| Windows NT 4.0 SP1 | tap, double-tap, drag, press-and-hold, two-finger and three-finger tap passed; no wheel message for the two scroll and two pinch gestures, as Windows NT 4.0 before SP3 has none without RDCHMON, so those four are not read. The Ctrl key messages of the pinches arrived |

The rig's judge now places the probe's clock by the first tap, as the
probe starts some seconds after the guest announces it. On Windows 98 SE
and NT 4.0 the rig reports the finger for as long as it is down.

On Windows 98 SE a press reported once and lifted 1.1 s later gave a left
click in two readings, although the hold time is 900 ms and about 1.1 s
passed between the pointer message and the click. With 2 s on Me, and
with reports throughout on 98 SE and NT 4.0, it gave the right click.
The cause of the 1.1 s result is not determined. A build that also tests
the hold time at the lift gave the same left click, so a missed timer
tick is not it.

SHA-256: RDCHID.VXD `e436e856c7edb3de9409b432ac14a8a146219633576262ff30227ff64a1aa42b`,
rdchidi.sys (NT 4.0) `521c084d1fa907c856ce1ec7c9cb2eb184d31d3e4fce227851f94213694da86b`,
plati2c.sys (NT 4.0) `b9259fb05418c1477d959a516b755d6a244270b8234546d90ab7cf90d4c27f42`.

## Not read

- Windows 2000: the 2000 bases here boot with ACPI off; with ACPI tables the SP3 base stops at the logon DLL failure on every start, and the ACPI base is a q35 one.
- Windows 98 first edition: the prepared image the platform rig used is no longer on disk.
- Windows 95: the rig reaches the Add New Hardware wizard and the driver is found in the INF folder; the reading had not ended when this record was written.
- Windows NT 3.51 and Windows 7: no base here.
