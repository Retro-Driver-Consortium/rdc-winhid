# 0002: touch screens, pens and precision touch pads from TOUCHWIN 1.0

Status: accepted. It changes no code. The maintainers approved it as recommended: the questions of section 13 are decided by their recommended options, and the strings of section 12 are approved as drafted. The amendments (sections 15 to 17) are approved too: the calibration design and every string of 15.4 as drafted, and the target machines and the id steps.

Citations of the form `touchwin:path` are to the read-only TOUCHWIN 1.0 reference tree (`temp/TOUCHWIN-1.0`, untracked). `winwdm:` is rdc-winwdm at its v1.4 line; `fd:` is rdc-usb-function-drivers; `usbw:` is rdc-usb-windows. "Record 0001" is `0001-scope-layout-and-move.md`.

## 1. What this record decides

1. What is taken from TOUCHWIN 1.0 and under what notices (section 3).
2. How TOUCHWIN's core, VxD, NT and WDM parts map onto this repository (section 4).
3. How touch fits the existing precision touch pad and HID over I2C code, so that one device has one owner (section 5).
4. How USB touch devices arrive on every system: one HID minidriver written to WDM 1.0, native on 98 and later, hosted by rdc-winwdm on 95 and NT 3.1 to 4.0 (section 6), and what that asks of other repositories (section 7).
5. The per-system matrix (section 8), the settings (section 9), the helper programs and clients (section 10), the tests (section 11).
6. The user-visible strings, as drafts (section 12), and the questions for the maintainers (section 13).
7. Amendment: the calibration program (section 15) and the target machines for real-hardware confirmation (section 16), with their questions (section 17).

## 2. What this rests on

Read for this record:

- TOUCHWIN: `README.md`, `MANUAL.md`, `STATUS.md`, `CHANGELOG.md`; `src/core/twcore.h`, `twproto.h` in full; the structure, build scripts and import lists of `src/wdm/twwdm.c`, `src/vxd`, `src/nt`, `src/win32`, `src/win16`; `src/usbwin-hook/README`-level description (the hook is not carried, section 4); the header of `src/tests/qemu/dev-mtouch.c`. The bodies of `twgest.c`, `twhid.c`, `twser.c`, `twvxd.asm`, `twnt.c` are read slice by slice, when the slice takes them; nothing in this record depends on a line of them that has not been read.
- This repository: `AGENTS.md`, `README.md`, `NOTICE.md`, record 0001 (sections 2, 7, 8, 9, 10, 11, 12, 15, 16, 17), `src/core/engine/nt/ptp.h`, the file lists of `src/nt`, `src/dos/core`, `src/nt/i2chid` and `src/core/i2chid/dos9x`.
- rdc-winwdm: `README.md` (support matrix), `docs/using/scope.md`, `docs/design/0009` (section 1.1), `0020`, `0022` (the WDM 1.0 surface), `0024`, `0031` (section 3.4), `0172` (section 10), `docs/using/vmm-gateway.md`, `docs/testing/wdm-10-surface/surface.csv`.
- rdc-usb-function-drivers: record 0023 (the HID class stand-in), sections 1 to 4.
- rdc-usb-windows: `docs/architecture.md` ("Class frameworks"), `docs/gap-analysis/framework-exports-systems.csv` (the `usbd.sys` rows).

Not read: any Windows file of 95 or NT 3.x for a HID class (none is expected; rdc-usb-function-drivers' record 0023 says the same); Windows' own `hidclass.sys` behaviour beyond what the DDK headers and that record state; how TOUCHWIN's translate-mode output behaves on XP, XP x64, Server 2003 and 64-bit Vista (TOUCHWIN's STATUS says it was not run there). TOUCHWIN's readings are its author's emulator readings; they are not this repository's, and every row of the matrix needs its own reading here (`AGENTS.md`, "Test records say what was read").

## 3. What is taken, and the licence statement

TOUCHWIN 1.0 is by ages2001; its files and its `LICENSE` say GNU GPL version 2 only. The maintainers report the author's statement: "Author agrees to use under gpl 2 or later". It is recorded the way the USBWIN 1.3 row of `NOTICE.md` is: used with the author's approval, per the maintainers. No terms are invented and no legal conclusion is written.

- Each taken file keeps its own notices unchanged (including its author line and licence line). A change to a taken file is a commit of its own that says why (`AGENTS.md`, "Arrived code stays as it arrived").
- At arrival `NOTICE.md`, `docs/legal-provenance.md` and `docs/provenance/source-files.tsv` list each taken file with its path in the TOUCHWIN tree, its SHA-256 and the commit here that adds it. A planned row is in `NOTICE.md` now.
- `touchwin:src/tests/qemu/dev-mtouch.c` is QEMU device code: it stays GPL-2.0-only with its own notice and has its own row, beside the existing QEMU patch rows.
- The hid-multitouch behaviour in the HID parser (Windows 8 multitouch report layout, hybrid mode, Contact Count Maximum, Device Mode switching) follows Linux's `drivers/hid/hid-multitouch.c`, as TOUCHWIN's README says; it gets a Linux row in the way of the existing ones (GPL-2.0, "for what follows it").
- New files here (the descriptor builder, the adapters, the minidriver's shell, clients, tests we write) start with `SPDX-License-Identifier: GPL-2.0-or-later`.
- Not taken: the binaries under `touchwin:bin`, the test logs, the catalog and test certificate, `touchwin:src/usbwin-hook`, the build scripts that need USBWIN, and the scripts that drive USBWIN's guest rigs (rewritten for this repository's rigs, section 11). Never tracked: any third-party binary (`AGENTS.md`).
- Taken files (planned; the list at arrival is authoritative):

| TOUCHWIN path | Goes to (draft) | Notes |
|---|---|---|
| `src/core/twcore.h`, `twproto.h`, `twhid.c`, `twgest.c`, `twcfg.c`, `twser.c` | `src/core/touch/core/` | The portable core. C89, no C library, no 64-bit arithmetic: it builds with MSVC 6 and Open Watcom as it is |
| `src/wdm/twwdm.c`, `touchwin.inf` | `src/wdm/` | The HID minidriver, reshaped by section 6 |
| `src/vxd/touchwin.c`, `twserv.c`, `twvxd.asm` (the touch parts), `twvxd.h`, `twserv.h`, `vxdlib.c`, `vxdsvc.inc` | `src/vxd/`, then folded into the winhid VxD as modules | Only the engine host and the 16550 serial driver; the USBWIN client part is not carried |
| `src/nt/twnt.c` (engine host), `twntser.c`, `ntcrt.c`, `ntlegacy.h` | `src/nt/` | The USBWIN client interface (`usbwincli.h`) is not carried |
| `src/win32/twctl.c`, `twhelp.c`, `twtouch.c`, `twshm.h`, `twtouch.def` | `src/win32/` | Split and renamed by section 10 |
| `src/win16/twctl16.c`, `twhelp16.c`, `twtouch16.c`, `tw16a.asm` | `src/dos/` | Same |
| `src/tests/host/twtest.c`, `build.sh` | `src/core/touch/test/host/` | The 187 checks of TOUCHWIN's host tests (placed so that its `../../core` includes stay as they arrived) |
| `src/tests/qemu/dev-mtouch.c` and the drivers of `gestures.py`, `sergest.py` | `src/core/touch/test/qemu/` | `dev-mtouch.c` keeps GPL-2.0-only |

## 4. How TOUCHWIN maps onto this repository

TOUCHWIN has one portable core and four hosts for it. Three of the hosts depend on USBWIN's USB stack (the VxD and NT drivers are clients of a "TOUCHWIN hook" in USBWIN; `usbwin-hook` holds that hook as patches). This repository has no USBWIN: its USB side is rdc-usb-windows and rdc-usb-function-drivers, and the maintainers' requirement for this record is that USB touch devices are WDM 1.0 drivers, with no USBWIN-style hook and no separate USB path per system. So:

| TOUCHWIN part | What it is | Here |
|---|---|---|
| `src/core` | HID digitizer parser, frame assembly, contact tracker, gesture engine, calibration, settings, serial protocols | `src/core/touch/core`, one copy, used by every host below. Its sibling module is `src/core/engine` (the touch pad engines, section 5) |
| `src/wdm` (`TOUCHWIN.SYS`) | A HID minidriver under Windows' `hidclass.sys`, replacing `hidusb.sys` for the devices its INF names. Translate mode: the engine's output is presented to Windows as an absolute mouse with wheel and horizontal wheel, a relative mouse and a keyboard. Native mode (Windows 7): the device's own descriptor goes up | The USB touch minidriver `RDCTOUCH.SYS` (section 6). It is the only USB path |
| `src/vxd` (`TOUCHWIN.386`, `TOUCHWIN.VXD`) | A VxD client of USBWIN's hook: takes USB and I2C touch devices, sets Device Mode, runs the engine, sends the pointer and Ctrl back through USBWIN's mouse and keyboard path; also drives a 16550 for serial touch screens | The USB half is not carried (a USB touch device on 95 is served by the hosted minidriver, section 6). The engine host and the serial driver become modules of the winhid VxD (record 0001, 7.4): I2C touch screens and pens on 95 and 3.x enhanced mode, and serial touch screens on 95, 98, Me and 3.x |
| `src/nt` (`TOUCHWIN.SYS`, NT 3.1 to 4.0) | A client of USBWIN's NT client interface (version 6); NT serial port reading | The USB half is not carried (hosted minidriver). The engine host and `twntser.c` become modules of the NT images: I2C touch screens and pens in `RDCHIDI.SYS` through the existing `hidin.c` seam, serial touch in its own image `RDCTSER.SYS` |
| `src/usbwin-hook` | Patches to USBWIN | Not carried. Row P21 of record 0001 ("the TOUCHWIN hook") is closed by this record: the engine is in this repository, so no hook is needed |
| `src/win32`, `src/win16` | `TWCTL` (install, info, set, calibrate, settings window, test window), `TWHELP` (feedback, WM_TOUCH), `TWTOUCH.DLL` | The settings, calibration and test window become pages of the configuration client (record 0001, section 11); the feedback and message helper joins the agent; the touch API library is shipped on its own (section 10) |
| `src/tests/qemu` | `usb-mtouch` QEMU device, scripted gestures, serial packet player, per-system harnesses | Section 11 |

## 5. How it fits the existing touch pad and HID over I2C code

### 5.1 Two engines, two jobs

`src/core/engine` (`ptp.c`, one copy for NT and one for the DOS and 9x line) is a touch pad engine: a finger on a pad moves a relative pointer, taps click, two fingers scroll, and the pad's settings are the `Touchpad*` names. TOUCHWIN's gesture engine is a direct-touch engine: the finger is the pointer (absolute position), a tap clicks under the finger, press and hold is a right click, and so on. They answer different questions and both stay.

- Pads, on every bus, are served by `ptp.c`: PS/2, SMBus, I2C and now USB. A USB Precision Touchpad that RDCTOUCH.SYS serves is fed to `ptp.c`'s HID Precision Touchpad path (`PtpInit`, `PtpModeReport`, `PtpReport`), the same path the I2C pad uses. One pad engine, one set of pad settings, no second pad behaviour to explain.
- TOUCHWIN's own touch pad mode (the `TWS_PAD` branch of `twgest.c` and the `TapTime` and `PadSpeed` settings) therefore is not wired to any device. Before its first use is removed, a parity table (record 0001 style) compares it with `ptp.c`'s behaviour, and any behaviour TOUCHWIN has that `ptp.c` lacks becomes a gap row for `ptp.c`. The removal of the unused branch from the taken `twgest.c` is a commit of its own that says why. This is question Q3 of section 13.
- The parser (`twhid.c`) is taken whole, including the Touch Pad collection and the Input Mode, Surface and Button Switch features, because it is the descriptor reader for every touch device; `ptp.c` keeps reading its own pad layout (`HID_PTP_LAYOUT`). The two parsers read the same descriptors in tests, and any disagreement on a fixture is a defect to fix on one side.
- Touch screens and pens, on every bus, are served by the new engine. The simple digitizer walk that exists for I2C devices (`hidin.c` on NT, `hidmouse.c` on the 9x line: one finger is the pointer, tip is the left button, barrel the right, `TouchHoldTime` for the hold) is replaced by the engine for the devices the engine takes. The setting `TouchHoldTime` stays and means what TOUCHWIN's `HoldTime` means (same default, 900 ms); the old name is the only name (section 9).

### 5.2 One owner for a device

A device is served by exactly one driver. The rule, per bus:

| Bus | Who claims | Rule |
|---|---|---|
| PS/2, SMBus | The PS/2 and SMBus drivers | Unchanged. Pads only; no touch screens |
| I2C HID | The HID over I2C function (`RDCHIDI.SYS` on NT 3.x and 4.0, the winhid VxD on 95, 98, Me and 3.x enhanced, the NT function driver on 2000 to 7; record 0001, 20.2) | The function reads the report descriptor once and gives each top-level collection to one consumer: Touch Pad to `ptp.c`; Touch Screen, Pen and Digitizer to the touch engine; Mouse and Keyboard as record 0001, 8.2, has them. A device whose descriptor holds a touch collection and a mouse collection (the mouse collection is the device's mouse mode) is switched to multi-input mode, and the mouse collection is not also served; when the switch fails the mouse collection is passed through and the touch collection is not served |
| USB HID | The binding of the device's driver: RDCTOUCH.SYS where its INF (98 and later) or its hosted-driver key (95, NT 3.1 to 4.0) names the device's hardware ids; the system's own class driver or rdc-usb-function-drivers' HID minidriver otherwise | Section 7.2: the installers never give one id to both. RDCTOUCH.SYS never opens a device it was not bound to |
| Serial | The serial touch driver or module, on the port the user names | Setting `SerialTouch` (section 9). The port is taken away from the system's serial driver on 3.x and 9x as TOUCHWIN does (`COMnIrq=-1`); on NT it reads the system's serial driver instead of taking the port |

The `ptp.c` contact interface (`PtpInitPad`, `PtpFrame`, `PtpTick`) is documented in its header; the touch engine's contact interface is defined the same way in `src/include` (one header, `touch.h`: `TouchInit`, `TouchFrame`, `TouchTick`, the output callback). The same header is what 0001 section 16, Stage 7, meant by "the engine offered to the USB repositories": USB touch is now served here, so that stage offers nothing further for touch.

### 5.3 The output contract (closes item 3 of record 0001, 8.3)

Record 0001, 8.3, left the touch screen and pen output of an I2C minidriver as an open item; that minidriver is withdrawn (section 18). TOUCHWIN's translate mode, which was run in a guest on Windows 2000 and Server 2008 R2 by its author, is kept as the output contract of RDCTOUCH.SYS. The engine's output is presented as one HID descriptor that this repository builds (`src/core/touch/core`'s `descbuild`, new, with host tests), whatever the bus:

- report 1: an absolute mouse (X and Y, 0 to 32767: on Windows XP a 0 to 65535 range put the pointer at twice the commanded position; the encoder halves the engine's 0 to 65535), buttons, wheel and horizontal wheel (Consumer AC Pan);
- report 2: a keyboard (the modifier byte and a key array): the Ctrl of the pinch zoom and the key combinations of the three and four finger actions;
- report 3: a relative mouse (the pad-style path; used where the output is relative): buttons, X, Y, wheel and AC Pan (a six-byte report with its id), so that horizontal scrolling of a USB pad is not lost.

Each pointer report carries at most 127 counts or detents in either direction
per relative field. The encoder consumes that portion from a caller-owned
copy of the event. The host queues the first report even for a button-only
event and drains the remaining motion and scroll before encoding the next
event.

The descriptor is used by RDCTOUCH.SYS, the only HID minidriver here (record 0001, 20.2). The I2C and serial routes give the engine's `tw_out` events to each system's pointer and keyboard path directly (the VxD's services, the NT private ports, `mouclass` and `kbdclass` children on 2000 to 7), as record 0001, 8.2, describes the direct routes.

### 5.4 The absolute pointer and USB touch on 98 and Me

The in-box Windows 98 HID mouse path honours absolute report 1 when X and
Y declare Physical Minimum 0 and Physical Maximum 32767. Windows 98
first edition's MOUHID.VXD divides by the X value caps' Physical Maximum
minus Physical Minimum at MOUHID(02)+84C. With both values unset the
divisor was zero. The diagnostic reading 98fe-dgphys-1 gave a full pass
in the 98 first-edition guest. The descriptor sets the Physical range
for the X and Y Input and clears Physical Maximum immediately after it.

In the 98 SE dgphys-1 reading, the touch unplug completed and the later
pen unplug reset the guest. The dgphys-2, dganchor-1 and dganchor-2
readings still had the Physical range, and each reset at the touch unplug.
The CPU log in dgphys-2 shows a page fault at CPL 0 in FF04xxxx code, with
CR2 just below ESP at a page boundary, followed by a double fault and a
triple fault. The code is the Windows 98 SE HID class driver's read
completion, not RDCTOUCH. The cause is an unbounded recursion between that
completion and the read dispatch of RDCTOUCH, which overflows the stack
(`docs/testing/rdctouch-98se-unplug.md`, section 2). Windows Me stopped at the pen installation
after the touch device's installation.

The worker signals WorkerEnded before calling PsTerminateSystemThread.
The diagnostic variant used a 2 s delay after the WorkerEnded signal,
and the reset persisted with that delay.

In the separate dgpark-1 reading, the parked worker never called
PsTerminateSystemThread, and the guest reset with the same fault.
The reset also persisted with an unnamed anchor device object on the
legacy image and with the worker's stack frame reduced from 1196 to
64 bytes. These variants did not change the reset because the worker
thread is not involved.

Rule R1 ends the recursion: while the device is not stopping, a read that
arrives with the reader halted or gone stays queued and cancellable, and the
read dispatch never completes a class read with
`STATUS_DEVICE_NOT_CONNECTED`. The worker thread stays. Windows 98 SE and Me
cancel every outstanding class read and wait for the cancellations before
they forward removal and power-down requests, so held reads end at removal.
The invariants and host tests are in the note named above. The Windows Me
unplug uses the same class behaviour and is covered by the same rule. The Me
hang at the pen's installation happens before any unplug and stays open.

USB touch on Windows 98 SE is in release 1, as decided by the maintainers.
The fix of the unplug reset (rule R1) is built and passes its host tests; it
ships once the guest readings of roadmap task 5t.5a pass on 98 SE.
USB touch on Windows 98 first edition and Windows Me is in release 1 too, by a
later decision of the maintainers; their readings go through Setup
(`tests/guests/setup9x-readings/run_usbtouch9x.py`).

Windows 98 first edition reads an absolute pointer report in its own way. Its
MOUHID.VXD hands HID button 2 to VMOUSE.VXD as bit 4 and button 3 as bit 3,
and the absolute service of VMOUSE.VXD takes bit 3 as the right button and
bit 4 as the middle one, where its relative service takes them the other way
round. A press and hold therefore arrived as the middle button. MOUHID also
leaves the wheel of an absolute report out. `TouchEncodePointer98` puts the
two buttons in the places this path reads and sends the wheel in the relative
report 3, without motion. The driver uses it when `*ntkern` loaded it and
`VersionNumber` of `HKLM\Software\Microsoft\Windows\CurrentVersion` starts with
4.10.1998. `IoIsWdmVersionAvailable(1, 5)` does not tell the two apart: a guest
reading showed 98 SE without WDM 1.05 as well. VMOUSE of 98 first edition also
keeps the last wheel step and repeats it with every later absolute report, in
place of the button, until a relative report comes. The driver therefore ends a
wheel step with two relative reports at rest, a tick apart, as VMOUSE drops a
report that comes before it has passed on the one before. It has no horizontal
wheel, so two fingers scroll only up and down there. On 95 and NT the host is
rdc-winwdm and the usual
form stays. This was read in the two files' code and in guest readings.
98 SE differs in one thing: its VMOUSE.VXD takes the right and the middle
button of an absolute report as MOUHID hands them over, so they keep their
places there. Its MOUHID leaves the wheel out as well, and its VMOUSE repeats
the last step in the same way (both read in the code of a running guest), so
the wheel goes the same way as on first edition. Two guest runs before that
change saw no wheel step on 98 SE. Me keeps the usual form.

After an absolute report VMOUSE.VXD of 98, 98 SE and Me keeps the handle of an
event that is done, and cancels it at the next change of focus (issue 0010).
The event of a relative report clears the handle. So the driver sends two
relative reports at rest, a tick apart, once the last absolute report has gone
out, the gesture is over and no button is held. The first must not
pass a button's release. One collection for both kinds would keep their order,
but MOUHID.VXD takes absolute or relative once for a collection, from its first
value for X, so they are two, and it reads each for itself. A relative report
that gets to VMOUSE first makes it forget the button of the last absolute
report, and the release is then no change. Sent on the next tick, 16 of 400
drags in a 98 SE guest had no release, and one had no press; none of 400 did
on Me. So the driver waits for a sign that VMOUSE has the last absolute
report. MOUHID reads again only after it has given VMOUSE what it had, and the
HID class leaves a read pending only when it holds nothing for that handle.
The class puts the collections' device objects under this driver's driver
object, so these reads come through its dispatch table. A read of the absolute
collection that stays pending says that this handle has taken all reports that
were given to the class before the read began. MOUHID opens the collection
shared, and nothing tells which handle is its, so every handle that reads it
must have taken all; a handle that stops reading holds the reports at rest
back until it closes, and a ninth one ends them until the device is plugged
in again. A collection is matched to its device by the address of
the device's extension among the first entries of its own. Without a match, or
when MOUHID never reads again, no report at rest goes out: the stop of issue
0010 is then possible as before, and no release is lost. Read in the code of a
running 98 SE guest (HIDCLASS, MOUHID, VMOUSE), in HIDCLASS.SYS of 98, 98 SE
and Me, and for the order in MOUHID and the place of the address in the memory
of 98 SE and Me; MOUHID of first edition was not read. A report the class
throws away because its queue for the handle is full is lost with or without
this. A wheel step on 98 and 98 SE is a relative report itself and does not
wait. Two fingers scroll without a button held; a device that also reports a
mouse with a wheel can send one while the button is held, and what VMOUSE does
with the release then was not read in a guest. The driver counts them as the HID class
takes them, so a reset or a report that is dropped leaves them owed. A change
of focus while the finger is still down is not covered, and neither is a
tablet that Windows' own drivers serve.
The build retains `--test-9x-package` for guest testing until that reading.
The readings are in `docs/testing/touch-t3-guests.md`.

## 6. USB touch devices as WDM 1.0 drivers

Requirement (maintainers): write USB touch devices as WDM 1.0 drivers, the standard HID and WDM 1.0 model, built to run natively on 98 and later, and over rdc-winwdm on systems older than 98. No USBWIN-style hook, no separate per-system USB path. PS/2, SMBus, I2C and serial paths stay as this repository has them.

### 5.5 ELAN and other Windows 8 multitouch panels (T2 item)

The P14s panel is a Windows 8 style multitouch device, and `twhid.c` parses it (section 3, Linux hid-multitouch behaviour). Its report descriptor was read from the machine (section 16.4): ten finger collections, Tip Switch, Contact Identifier, Width, Height, X, Y, Scan Time, Contact Count, the Contact Count Maximum feature, no Device Configuration collection, no Device Mode or Input Mode feature and no pen. So the driver writes no mode to it: the panel reports multitouch natively. The host tests carry the real descriptor. How it behaves at power-on is read on the machine, not assumed. Other panels of this kind, whose descriptors are not known, keep the host tests' descriptors written from the HID specification. No vendor code or data is used.

### 6.1 The images

`RDCTOUCH.SYS` is TOUCHWIN's `twwdm.c` reshaped into a plain WDM 1.0 HID minidriver: `DriverEntry` calls `HidRegisterMinidriver` (revision 1) with its own entry points; it takes the USB interface through URBs in `IRP_MJ_INTERNAL_DEVICE_CONTROL` (`IOCTL_INTERNAL_USB_SUBMIT_URB`) to the device below it; the class asks it for the three descriptors and attributes, reads reports with `IOCTL_HID_READ_REPORT`, and sends feature requests (`IOCTL_HID_GET_FEATURE`, `IOCTL_HID_SET_FEATURE`) that the minidriver implements as USB class requests. It answers the class with the engine's presentation (5.3), and reads the engine's settings (section 9). All three images use one source and the WinDDK 7.1 kit, including its `hidport.h` declarations.

- The native x86 image loads on Windows 2000 through Windows 7 x86 and the corresponding x86 server releases.
- The native amd64 image loads on Windows XP x64 through Windows 7 x64, including the corresponding NT server releases in scope.
- The x86-legacy compatibility image loads on Windows 98 and Me and is the image for the hosted route on 95 and NT 3.1 to 4.0. RDCTCH9X.INF installs the
  compatibility image on 98 and Me for guest tests while Windows 98 SE qualification is pending (section 25.6). RDCTOUCH.INF installs the native images on NT (section 25).
  The legacy compiler output also carries RDCTOUCH.SYS for the hosted route.
  The native images use `OBJ_KERNEL_HANDLE` for worker creation and settings keys.
  The legacy image omits that flag for the settings keys and creates the worker
  with `THREAD_ALL_ACCESS` and no object attributes. Windows 98 SE returned
  `STATUS_INVALID_PARAMETER_3` for unnamed, flag-free object attributes with
  `SYNCHRONIZE`. With no object attributes and `SYNCHRONIZE`, Windows 98 first
  edition and 98 SE both returned `STATUS_INVALID_PARAMETER_2`.

### 6.2 What changes from TOUCHWIN's `twwdm.c`

- The x86-legacy image is limited to WDM 1.0. TOUCHWIN's file imports `MmGetSystemRoutineAddress` (not in the WDM 1.0 surface; `PsGetVersion` is not either) to find `RtlGetVersion` and so tell Windows 7 client editions from other systems. That import goes: the image reads `TouchNative` (default 0, automatic) and the INF writes `TouchNativeAuto` by system version (the `NTx86.6.1.1` and `NTamd64.6.1.1` sections set it to 1 for native mode on workstations; the older and server binding sections set it to 0 for translation, and empty `.6.2` Models sections exclude Windows 8 and later), so the detection is the INF's and no run-time version query is needed. The build checks each image's imports against its allow list. The x86-legacy build generates `src/include/winwdm-imports-touch.txt` for the compatibility layer. With an explicit output root it writes the inventory there. The host suite compares that copy byte for byte with the tracked inventory.
- USB configuration selection serves a single HID interface at alternate
  setting zero in the configuration exposed by the lower stack. The driver
  refuses configurations exposing multiple interfaces or alternate settings.
  Stop and removal drain requests before freeing the configuration. Orderly
  removal deselects it while the lower stack is still present.
- Native mode appends the vendor collection only to numbered descriptors whose
  report IDs leave F0h through F2h free. Other native devices use the separate
  control interface when the later slice implements section 6.4.
  The minidriver presents its own HID descriptor with one Report Descriptor
  entry. In native mode that entry describes the device's report descriptor
  with the vendor collection appended when eligible. Optional Physical
  Descriptors are neither advertised nor retrieved. The physical descriptor
  request returns STATUS_NOT_SUPPORTED. Passing such descriptors through
  needs a contract for how HID class requests the USB descriptor sets.
- It must not need the vendor collection (Usage Page FF54h) to reach its control program: where the system has no HID class client for a collection (95, NT 3.1 to 4.0, and 98 where nothing opens it), the control program uses a control device of the minidriver (6.4). On 2000 and later both exist; the vendor collection stays because it works through the system with no extra device.
- It must run the engine's timer at the clock resolution of the system it is on (6.3, W5): the press and hold and the click release (`TW_CLICK_MS`, 30 ms) need a timer no coarser than 16 ms.
- The client and INF offer translate mode on every system below Windows 7 and native mode only on Windows 7 (Q6). The driver intentionally has no system version check and obeys a `TouchNative` value written by hand. Native reports need Windows 7. Use `TouchNative` 0 or 2 on earlier systems.

### 6.3 The services it needs

**From the system's or the stand-in's `hidclass.sys`.** `HidRegisterMinidriver` and the minidriver requests listed in 6.1. Windows 98 first edition, 98 SE, Me and 2000 export that name alone (rdc-usb-function-drivers' record 0023, table of exports), which is all RDCTOUCH.SYS imports from the class. On 98 and Me the class gives the device's keyboard and mouse collections to `kbdhid` and `mouhid` (record 0023, section 1); on 2000 and later, to `kbdhid.sys` and `mouhid.sys`.

**From the lower USB stack.** The driver builds the select configuration URB
locally for the single validated interface (25.2). It imports no name from
`usbd.sys` on any target. Its select configuration, control transfer (get and
set report, set idle, get descriptor) and interrupt transfer URBs go down the
device stack. On 95 and NT 3.1 to 4.0 rdc-usb-windows's `usbd.sys` handles those
URBs (contract C3).

**From ntoskrnl.exe and hal.dll.** The native images also use the NT security services for the control device. The x86-legacy imports are checked against the WDM 1.0 surface in `surface.csv` and, separately, the retail exports recorded for each 98 edition (25.2). These services include IRP allocation and reuse (`IoAllocateIrp`, `IoFreeIrp`, `IoCancelIrp`, `IoReleaseCancelSpinLock`), completion and calling (`IofCompleteRequest`, `IofCallDriver`, `PoCallDriver`, `PoStartNextPowerIrp`), timers and DPCs (`KeInitializeTimer`, `KeSetTimer`, `KeCancelTimer`, `KeInitializeDpc`, `KeQueryTimeIncrement`, `KeTickCount`), events and spin locks, pool, the registry reads (`IoOpenDeviceRegistryKey`, `ZwOpenKey`, `ZwQueryValueKey`, `ZwClose`) and the Unicode string helpers. The names `IoSetCancelRoutine`, `IoMarkIrpPending` and `KeAcquireSpinLock` appear in a driver's source as macros over names in the surface; the import check, not this paragraph, is the list.

IRQL statements and the rules of the NT line apply: the engine runs at DISPATCH_LEVEL or below, never concurrently for one device (as `ptp.h` states for its engine).

Device power requests and USB configuration follow section 24.1.
The Windows 98 DDK, UsbBuildGetDescriptorRequest, Urb parameter
(usbfunc_3t0y.htm), requires the descriptor URB in nonpaged pool. Each
synchronous submission copies the caller's URB by its header length to
nonpaged pool, sends the copy, and copies the completed fields back
before freeing it. Allocation failure follows the IRP allocation path.
All transfer buffers passed down are also in nonpaged storage.
A PASSIVE_LEVEL device worker drains submissions, cancels the interrupt
read and reprograms the device after D0. The stop path waits on the worker
thread object or, in the legacy image, on WorkerEnded followed by the
pause below before freeing USB state. Under the DDK IRP_MN_START_DEVICE
contract, a start during resource rebalancing can arrive without a
stop. RDCTOUCH forwards that IRP and retains its existing USB state
and worker. A start after a stop initializes both again.

The legacy image does not take a reference on the worker thread and does
not wait on it. Stop waits on WorkerEnded, which the worker sets as its
last act before calling PsTerminateSystemThread, and then pauses 10 ms.
Windows 98 SE never ended a wait on a thread object in the
rdc-usb-function-drivers readings (question 930). Windows 98 first
edition faulted in VMM called from NTKERN with the thread-object form
(reading winhidf-t3-98fe-4). The pause does not prove the thread has left
the image.

The interrupt reader resets its own pipe at PASSIVE_LEVEL after a USB
error (URB_FUNCTION_RESET_PIPE in the WDM 1.0 DDK, USB 2.0 section
9.4.1). After three consecutive failures it logs the fault and fails
pending and new HID reads with STATUS_DEVICE_NOT_CONNECTED. A successful
interrupt transfer clears the count. Start and D0 recovery re-enable
the reader under section 24.1. Native input checks the report ID and
a length of at least the descriptor's length before enqueueing the
descriptor's length. Each decoded digitizer collection assembles its own
hybrid frame, so an input report from another collection leaves an
incomplete frame intact. In translation, a digitizer frame with contacts
or buttons can take ownership of the gesture engine. An in-range pen
takes ownership even while hovering. While the pen owner is in range,
touch-screen frames cannot take ownership. The owner's out-of-range
frame ends pen priority. HID 1.11 section 7.2.4 permits silence while
the report is unchanged at idle rate zero. The timeout, 200 ms while the
pen hovers and 2000 ms while its tip or a button is down, arms only
when the complete sequence of reports in an owner pen frame repeats the
previous owner pen frame byte for byte. Hybrid frames include the first
report and every continuation in order. The timeout runs from the last
complete owner frame in the current state, including a changed frame
after arming. Evidence applies to the current tip-down or hover state
and clears on every transition between them, on leaving range, on loss
of ownership, and on reset. The longer wait is for the tip and for a mouse
button that is down; a barrel or eraser switch without the tip presses no
button and keeps the 200 ms. A removal, a power-down and the recovery from a
pipe error end the contact without this wait. A pen that has repeated its
report and vanishes with its tip down therefore keeps the pointer, and keeps
touch out, until the timeout runs out after 2000 ms, and the expiry releases
any button that is down; where the pen is another function of a group, the
group's own wait for the release to be read comes on top. When reports come
again after a longer silence with the tip still down, the user sees one
release at the old place and one press where the pen then is; with press
and hold for pens (TouchPenHold) the tip starts a new gesture instead. With
that setting a pen held still and silent can be held: a lift is the right
click when the engine's tick has recognised the hold and the timeout has not
yet run out. A lift that comes before the tick is a left click, a lift after
the timeout gives no click, also with a TouchHoldTime above 2000 ms, and a
pen that vanishes gives none.

Release 1 keeps four behaviours that the wait does not change:

- A pipe error does not release when it is seen, unless it reaches the limit of repeated read failures and the reader gives up then. Otherwise the contact ends when the pipe has recovered, or when the reader gives up later.
- A power-down ends the contact. A release still owed to HID goes out with the first read once the reader is ready again; the Windows 95 pointer service gets it at the power-down.
- A pen that is a function of a group keeps the group's own wait for its release to be read.
- A pen that never repeated a report keeps its button until a reset path runs.

A device
that repeats while tip-down and stays silent while hovering arms the
timeout only for tip-down. If a change-only pen vanishes without an
out-of-range frame while it owns the engine, touch stays blocked until
a reset path runs, such as stall recovery, Start or replug. The input
path checks expiry before the ownership gate, and the engine tick also
checks expiry. Expiry clears raw contact-down state and queues any pen
button release before an active touch-screen frame takes ownership. Successful
interrupt-pipe recovery discards stale translated input and clears raw
contact-down state and gesture ownership, including pen proximity, before
the reader reopens.
Native calibration also clears gesture ownership and resets the engine
on successful stall recovery while preserving the native report queue.
The existing translated release path sends button and key releases for
state already delivered to HID class ahead of fresh input. Host cases
check button-up and finger takeover after a stall or an armed timeout
without a pen exit report, including identical hybrid frames with repeated
continuation reports. They check 1999 and 2000 ms with the tip down after a
changed owner frame refreshes an armed deadline, and 199 and 200 ms
hovering after a repeated frame arms it. They also check retained
priority during tip-down or hover silence without a repeat and cleared
evidence on re-entry and on lifting from tip-down to hover.
They check that translated and native calibration stall recovery clear
raw contact-down state and that one pen report after recovery leaves the
timeout disarmed. Native calibration recovery retains queued input.

A mouse can take ownership with movement, a pressed button or wheel
input. The first absolute sample establishes a position for its
collection. Later samples are compared with the previous position of
that collection.
A change of owner releases the previous gesture before forwarding the
new owner's input, using the relative pointer report for a relative
mouse's held buttons. The current owner continues receiving release
frames without requiring movement. Host cases check the relative release
report and its order, and verify that an unchanged absolute sample leaves
a touch drag intact. Host cases also check repeated stationary pen hover
during a finger drag or hold. HID reads verify that a drag releases at
the finger position before hover moves the pointer, and that a tip-down
pen leaving range releases at the pen position before finger takeover.
Overflow drops the oldest unprotected frame and all its queued packets,
in FIFO order. Later packets of a dropped frame are ignored. Each
undecoded report is a frame of its own.
For each collection down at HID class or with a frame it has begun
reading, the first queued complete empty frame and the frame still
assembling at USB input are protected. The begun frame is also protected
until it completes. Suppression removes queued frames as in section 24.1.
When the queue holds only protected packets, incoming unprotected frames
are dropped. The protected frames carry the release through if they and
the packets needed to complete them fit in the 63-packet FIFO. The
decoder serves up to three collections, keeps ten contacts per frame and
can count up to 64 contact slots in one hybrid frame. A device can
therefore exceed the packet bound. If an incoming protected packet would
exceed it, the last resort still drops the oldest packet to admit it.

The Windows 98 and Windows 2000 DDKs give the cancelled and cancelling
URB statuses as 00010000h and 00020000h. The later DDK gives cancelled as
C0010000h. All three mean cancellation even if USBD_SUCCESS accepts the
status. The old headers agree on SUCCESS (00000000h) and omit DEVICE_GONE
(C0007000h in the later header). STALL_PID (C0000004h) agrees across the
kits and is used by the host fixtures.

After D0 and after a pipe reset the worker, at PASSIVE_LEVEL, stops the
reader, writes Device Mode (one retry if the first write fails), selective
reporting and SET_IDLE again, and only then re-arms the reader. While that
runs, feature, input-report, string and native output requests fail with
STATUS_DEVICE_NOT_READY instead of waiting (a known limit: the driver does not
queue them behind the re-program, and Start behaves the same).
A report descriptor may be up to 64K-1 bytes. The read length is the largest
input report, with its ID byte, rounded up to a multiple of the endpoint's
packet size, and a read longer than one page (PAGE_SIZE) is refused at Start
because the pipe's maximum transfer size is left at its default; native input
accepts reports padded to the packet size and multi-packet reports. HID string
and indexed-string requests are answered with GET_DESCRIPTOR (string) and the
request's LANGID, and a native get-input-report with GET_REPORT. Native
report requests return the class request's failure status. A successful
short transfer returns STATUS_DEVICE_DATA_ERROR.

Every final release of the rundown count, and the setting of the Idle event,
is the last access to the device extension and is made outside the device
lock. After rundown and before forwarding REMOVE_DEVICE, the native images run
the removing thread at PASSIVE_LEVEL on each processor in the active affinity
mask. They use KeQueryActiveProcessors, KeSetSystemAffinityThread and
KeRevertToUserAffinityThread. These legacy affinity services cover one
processor group. A passive thread can run there only after a DPC or a
completion running at DISPATCH_LEVEL has returned. This covers the
timer and read DPCs, the interrupt read and the usual power completions.
On one processor, rundown already gives this ordering without a sweep, as
on Windows 98 and Me. The compatibility image retains the callback return
window on multiprocessor NT 4.0 hosted by rdc-winwdm.

A plain completion or cancel routine can be preempted below DISPATCH_LEVEL
after its last release and before it returns. The processor sweep cannot
prove that such a routine has returned. Windows 2000 uses plain
completions, and ReadCancel is a plain cancel routine on every NT version.

Before registering with the HID class, each native image creates one
unnamed anchor device object. If registration fails, the driver deletes
the anchor. After successful registration, the anchor stays on the
driver's device list for the rest of the boot. The I/O manager skips
automatic Plug and Play unload while the list contains any device
(ReactOS 0.4.16, ntoskrnl/io/iomgr/device.c, IopUnloadDevice). This keeps
the image mapped through both return windows and keeps the driver object
named, so a later touch device joins the same loaded driver. Requests to
the anchor are completed with STATUS_INVALID_DEVICE_REQUEST without
calling the HID class.

The 9x image does the same on Windows 95, 98 and Me, where the driver has
nothing to wait on for the end of its per-device thread: the thread still
runs its last instructions in the image after it has said that it is done,
and so would an item the driver put in a system work queue. With no device
of its own the driver object may be deleted with the last touch device and
the image freed under them. This driver leaves the unload routine the HID
class put over its own on these systems, so a normal unload is expected to
take the class's entry away too (not observed); the hazard is the code
still running. On these systems too the driver
is meant to stay loaded until restart, and a new image takes over only
then, as Setup already has it there. The I/O manager rule above is read in
ReactOS. A 98 SE emulator reading passed with the anchor, and the image
without it passed too, so the reading does not show the hazard or the
anchor's effect (`docs/testing/rdctouch-98se-unplug.md`, section 11.4). The
same image under rdc-winwdm's host on Windows NT creates no anchor.

On Windows 2000 through 7, the driver stays loaded until restart after
the last touch device is removed. A driver update or removal takes
effect after a restart. The user guide says so in the maintainers'
approved wording: `After you update or remove the USB touch driver,
restart Windows.` The processor sweep stays. On XP and later the
native images still look up IoSetCompletionRoutineEx once and use it
with the class device object for read, power and synchronous completions.
If registration is refused, the driver still takes one permanent
driver-object reference per load before registering the plain routine.

The anchor of the 9x image (above) is meant to keep it mapped through both
return windows on Windows 98 and Me; that is not yet read on a guest. They
remain open on multiprocessor NT 4.0 hosted by rdc-winwdm (section 25.6). In ReactOS
0.4.16 the HID class allocates its own IOCTL_HID_READ_REPORT requests
(drivers/hid/hidclass/hidclass.c, HidClass_BuildIrp) and never cancels
them. The Windows 98 DDK section 2.1 describes the class and minidriver
as a linked pair and leaves the timing of cancellation unspecified.

The anchor's XP and Windows 7 x64 readings are recorded in
`docs/testing/touch-t2-guests.md`. Windows 2000 has no reading.

A successful transition out of D0 discards contact state, incomplete frames
and undelivered reports. On return to D0, releases for delivered translated
buttons and keys come first. A failed power-down keeps the engine and its
deadlines. The stubbed-kernel host harness (`src/wdm/test/trdclife.c`) states
in its header which rundown paths it drives.

The USB PDO hardware IDs identify configuration ownership. The
documented whole-device VID/PID ID permits deselection after a failed
start, on an orderly stop or on an orderly removal when powered, once
the reader is drained. A composite interface PDO has an MI-qualified ID.
On removal of a composite function or when ownership is unknown, the
parent or bus retains responsibility for deconfiguration. The supported descriptor remains one HID interface at alternate
setting zero as exposed by the lower stack.

The host gates check descriptor bounds and the automatic policy from
Models through service installation to TouchNativeAuto, build both
images and verify their imports. Descriptor counts are bounded by
the report length and field offset arithmetic. Unmapped fields
advance the report length without a per-field walk. The planned guest cases will cover
repeated start before stop or removal, restart after stop, suspend
during USB I/O, gesture release and input-mode restoration after resume, pipe-reset recovery and
exhaustion, malformed input, and stop/removal of standalone and composite
functions.

### 6.4 Control path

The settings window, calibration and the feedback helper need the engine's state and commands (the structures of `touchwin:src/core/twproto.h`: info, command, contacts). Per system:

| System | Control path |
|---|---|
| 2000, XP, Vista, 7 | `\\.\RdcTouch` (section 23), plus the vendor collection's feature reports as TOUCHWIN has them |
| 98 first edition, 98 SE, Me | `\\.\RdcTouch` (section 23); the vendor collection where the class opens it |
| 95 | A control device with a symbolic link, opened from Win32 through rdc-winwdm's gateway (`\\.\WDMKIT`, `WK_GATE_OPEN`, `winwdm:docs/using/vmm-gateway.md`) |
| NT 3.1 to 4.0 | A named control device with a symbolic link (`IoCreateDevice`, `IoCreateSymbolicLink`), which the host makes a real named NT device |

The request block follows record 0001, 12.4: one layout everywhere, only the transport differs.

### 6.5 Where USB touch is not offered

DOS and Windows 1.x to 3.x have no WDM host. rdc-winwdm's Windows 3.x host is experimental and deferred (`winwdm:docs/using/scope.md`: "return in release 3"), and USB on those systems is rdc-usb-dos's. Under the requirement of no separate per-system USB path, USB touch on DOS and Windows 1.x to 3.x is not offered in the first release. TOUCHWIN offered it there through USBWIN's hook; this is a loss against TOUCHWIN for those systems and needs the maintainers' decision (Q1). I2C and serial touch screens work on Windows 3.x in 386 enhanced mode (the winhid VxD); on DOS and the other 3.x modes, nothing in TOUCHWIN served them either.

Record 0010 slice 9 provides a serial absolute-pointer route on DOS and
Windows real and standard modes. Admission uses Q41's qualified RTC clock or its separately
qualified BIOS-tick fallback. The resident refuses serial touch if
neither clock route qualifies.

## 7. What other repositories owe

These are contracts, not assumptions. Each says what this record needs of the other repository and what check proves it on that side. None is built here; each is raised in its own repository's change.

### 7.1 Owed by rdc-winwdm (95 and NT 3.1 to 4.0)

- **W1. The class module is found.** A hosted driver's import of `hidclass.sys` is resolved by the stand-in `HIDCLASS.SYS`: on NT 3.1 to 4.0 by the host's dependency loader (a module the host does not answer itself is taken from the images loaded, else beside the importing image, else `System32\Drivers`: record 0023, section 1 table, "NT 3.1 to 4.0"); on 95 by `WINWDM.386` from its own folder, loaded once and kept while an importer is loaded, its `DllInitialize` called (this is what record 0023, section 4, asked as W1 to W3, with `winwdm:docs/design/0020` and `0024` as the matching records). Check, on rdc-winwdm's side: a test image that imports `HidRegisterMinidriver` and calls it, on 95 OSR2, NT 3.51 and NT 4.0, loads and gets its `AddDevice`.
- **W2. The WDM 1.0 names RDCTOUCH.SYS imports are all supplied.** This repository keeps the list as `src/include/winwdm-imports-touch.txt` (generated by the build from the built image). Check, on rdc-winwdm's side: for every name in the list, the host (`WINWDM.386`, `WDMHOST.SYS`) supplies it with the WDM 1.0 calling form; the existing check (`scripts` against `coverage.csv`) is run against this list; any name it cannot supply is reported back as a defect of this record's image, not worked around in rdc-winwdm. Check that the host supplies the notification event wait and the timed event wait used by the legacy worker stop path in section 6. On this repository's side, `scripts/check-imports` fails when the built image imports a name outside the surface and the two class lists.
- **W3. Timer resolution.** `KeSetTimer` with a DPC fires within the interval and no later than the interval plus 16 ms, for intervals of 30 ms and above, on 95 and on NT 3.1 to 4.0 (the engine's click release and press and hold). Check, on rdc-winwdm's side: a guest reading of 100 timers of 30 ms, reporting the longest; the reading says if the NT 3.x default clock needs a request for a finer clock (USBWIN's `usbmon` asked for 1 ms, record 0001, row B11), and if it does, the host makes that request for a driver that sets a timer under 50 ms.
- **W4. The driver's registry path is readable.** The `RegistryPath` given to `DriverEntry` and the `Parameters` key under it are readable with `ZwOpenKey` and `ZwQueryValueKey` (REG_DWORD and REG_SZ) from `DriverEntry` and from `AddDevice`, on 95 and on NT 3.1 to 4.0 as hosted. Check: a test driver reading a value `Foo=5` from `Parameters` at both entries.
- **W5. A control device reaches Win32.** On NT 3.1 to 4.0 a hosted driver's `IoCreateDevice` with `IoCreateSymbolicLink` gives a name `CreateFile` opens, and a `DeviceIoControl` with method buffered reaches the hosted driver's `IRP_MJ_DEVICE_CONTROL` (`winwdm:docs/design/0172`, section 10, item 9, already keeps named devices); on 95 the same by the gateway's `WK_GATE_OPEN` and a control request on the returned handle. Check: a test driver and program, both systems.
- **W6. Three-system coverage.** The checks above are read on 95 OSR2, NT 3.51 and NT 4.0 first, and on 95 RTM, NT 3.1 and NT 3.5 when the reading is cheap; where a system is not read the record says which.

### 7.2 Owed by rdc-usb-function-drivers (the stand-in and its upper sides)

- **F1. The upper sides take what the descriptor of 5.3 has.** The stand-in's keyboard upper side takes a keyboard collection with a modifier byte and a key array (the Windows key and Alt among the modifiers) and gives it to `kbdclass` (NT 3.1 to 4.0) and to the system's keyboard path (95); its mouse upper side takes a Generic Desktop mouse collection with absolute X and Y over 0 to 32767, three buttons, a wheel and an AC Pan field, and gives it to `mouclass` as an absolute move (`MOUSE_MOVE_ABSOLUTE`, NT 3.1 to 4.0) and to the system's pointer path on 95 as an absolute position. Record 0023 puts the NT upper side at task 6.4 (from WINUSB 1.4's `ntinput.c`) and the Windows 95 upper side at its step 5; record 0010 of that repository serves absolute pointers for its own core. Check, on that side: a test minidriver registers with the stand-in and sends a report of each of the three reports of 5.3; the pointer lands at the commanded position on NT 4.0, NT 3.51 and 95 OSR2, a key combination with Ctrl, Alt, Shift and Tab is delivered, and a wheel and a pan reach the system's input.
- **F2. A collection the stand-in does not serve is not an error.** The vendor collection (Usage Page FF54h) and the relative collection it does not take are dropped with one log line (record 0023, 2.6), so the device still works. Check: the same test minidriver with the vendor collection present.
- **F3. Binding, not claiming.** The stand-in's USB HID minidriver and the function drivers' other HID minidrivers (record 0023, 2.3) never claim an interface that RDCTOUCH.SYS's ids name. The ids RDCTOUCH.SYS takes are in `src/include/touch-ids.txt`, kept by this repository, one entry a line: a shipped id (to be excluded and bound), a line beginning `#` (a comment) or a line beginning `test-only ` (an id of the QEMU test device, used only by the guest test INFs that `mktestinf.py` writes, never by an installer or a shipped INF). Only shipped ids count. The grammar of a shipped id, with its optional `&REV_rrrr` and `&MI_nn` parts and package tags, is that of record 0030, section 3.2. What reserving an id means, function by function and revision by revision, is record 0030, section 3.4. Check, on that side: the function drivers' installer or INF generation reads that file's list and leaves those ids out; a guest reading shows the device in `HOSTCTL tree` under RDCTOUCH.SYS alone.
- **F4. HIDPARSE.SYS is not needed.** RDCTOUCH.SYS imports no `hidparse.sys` name (the engine parses the descriptor itself). If a later change of this image imports one, record 0023's step 6 becomes this record's dependency. Check: the import check of 6.2.

### 7.3 Owed by rdc-usb-windows

- **C3. `usbd.sys` on 95 and NT 3.1 to 4.0 handles the URB functions of 6.3** (select configuration, class interface control transfer, interrupt transfer) for a hosted minidriver's `IRP_MJ_INTERNAL_DEVICE_CONTROL`. Check, on that side: the guest reading of a minidriver that selects the configuration and reads interrupt reports from the QEMU `usb-mtouch` device on 95 OSR2, NT 3.51 and NT 4.0 (its `usbd.sys` record 0024 and its Windows 98 first edition record 0226 are the places it is kept).
- **C4. Taken over by WinHID Setup.** On NT 3.1 to 4.0 WinHID Setup places RDCTOUCH.SYS and writes the hosted-driver keys of rdc-winwdm's form (`winwdm:docs/using/wdmhost-keys.md`) for the ids of `touch-ids.txt` that carry the `hosted` tag (record 0030, section 3.3; record 0011, section 7.6.9). The rdc-usb-windows installer does not stage it there; an entry it made is foreign to WinHID Setup and holds the component.
- **C5. No other claim.** Its device list does not offer RDCTOUCH.SYS's ids to another driver (the same as F3, on the installer side). It reads the ids in the grammar of record 0030, section 3.2, and reserves them as record 0030, section 3.4 says, whatever their tags.

#### Hosted Windows 95 touch INF

WinHID's Windows 95 folder carries `RDCTOUCW.INF` and `RDCTOUCH.SYS`
from the x86-legacy build.

In the [hosted 95 OSR2 emulator reading](../testing/rdctouch-hosted95-guest-reading.md),
the rig's own copy step placed `RDCTOUCH.SYS` in `SYSTEM32\DRIVERS`
and the rig's `RDCTOUCW.INF` in `INF\OTHER`. The readings cover binding
and calibration on two test devices, starting from seeded records. The
rig kept the generic HID INF off the medium, so exclusive binding
against the generic match is checked on the host only, by the INF ID
checks. Setup placement under task 5.8 is owed.

The hosted loader looks for the minidriver in `SYSTEM32\DRIVERS`.
The released Windows 95 `rdcuhdu.inf` uses the same installer staging.
`RDCTOUCW.INF` has no file-copy directives, so binding on another port
uses the staged image without asking for a disk. On the devnode's
software key it writes `DevLoader=*WDMKIT`, `NTMPDriver=RDCTOUCH.SYS` and the
`Parameters` defaults as four little-endian binary bytes. The defaults
select translated pointer input. At start RDCTOUCH follows the live
PDO's Driver link to that key (W4 and record 0013, Q104).

The CF-F3 panel's configuration has one interface, so the INF matches
`USB\VID_0430&PID_056A`. A composite device requires its exact
interface-qualified ID. The hardware-ID match ranks ahead of the
generic `USB\Class_03` compatible ID. Under C5, the USB installer
must reserve that function for RDCTOUCH when it stages or reapplies
generic bindings. Its install reading must verify the exclusive owner
and read the software key back. The USB installer supplies the shared
`HIDCLASS.SYS` beside the `WINWDM.386` named by WDMKIT's StaticVxD.
The INF reuses the `Human Interface Devices` name used by Windows
and the released Windows 95 `rdcuhdu.inf`. The OSR 2.1 USB supplement
can already show a category with that name, so Device Manager may
show two categories with the same caption. There is no new string.

Removing the devnode in Device Manager or rebinding it leaves the
staged image and INF in place. WinHID's Windows 95 Setup will remove
its own copies on component uninstall, after handing back any bindings
that use them. Ordinary Setup uninstall retains settings and calibration
under record 0011, Q100(a). The USB and WinWDM installations and their
shared files remain under their respective installers' ownership.

The host checks verify the Windows 95 INF's loader and registry
entries and its lack of file-copy directives. The hosted 95 OSR2
emulator reading observed pointer delivery and a successful replug on
another port without a disk prompt.

This repository checks RDCTOUCH's NT and 9x INF bindings against
`src/include/touch-ids.txt` in `src/wdm/check_ids.py`. The guest INF
generator also reads the inventory. This repository owns no other USB
HID installer or generated exclusion list that consumes it. F3 is owed
by the stand-in and other HID minidrivers in rdc-usb-function-drivers,
and C5 is owed by the installer device list in rdc-usb-windows. The
RDCTOUCH INF checks do not verify either sibling's exclusions or the
hosted single-owner reading.

### 7.4 Consequence for `AGENTS.md`

`AGENTS.md` and `README.md` say that USB HID is not here and that no USB code is put here. This record puts one USB HID client driver (a minidriver over the system's USB bus driver, no host controller code) here for touch devices, and takes USB touch out of what rdc-usb-function-drivers' and rdc-usb-dos's pad and digitizer code serves for the ids of `touch-ids.txt`. Nothing moves out of those repositories (their code stays), but the scope bullets, the "What not to do" bullet and the README's "What it does not cover" change. These edits are made with the code that needs them, after the maintainers approve this record (question Q2).

## 8. The per-system matrix

"Native" is the system's own HID class and USB stack; "hosted" is rdc-winwdm's host. "n/a" means the system cannot do it; "no" means this record does not offer it. A cell is a plan, not a reading: `docs/roadmap.md` and `docs/testing/` say what has been read.

| System | USB touch screen, pen, pad (RDCTOUCH.SYS) | I2C touch screen and pen | Serial touch screen | Gestures and calibration | Feedback and touch messages | Client |
|---|---|---|---|---|---|---|
| DOS | no (Q1) | no (the DOS I2C module serves pads and pointers only; a touch screen there is the plain absolute pointer of record 0001, P15) | Resident absolute pointer (0010, slice 9) | Shared COM corner calibration (15.3) | n/a | RDCHCFG.EXE |
| Windows 1.x, 2.x | no | no | Resident absolute pointer (0010, slice 9) | Shared COM corner calibration (15.3) | n/a | RDCHCFG.EXE |
| Windows 3.0, 3.1, 3.11 (386 enhanced) | no (Q1) | The winhid VxD's touch module | The winhid VxD's 16550 module | The engine in the VxD | `RDCTHLPW.EXE`, `RDCTAPIW.DLL` (16-bit) | The DOS and 3.x client's Touch screen page |
| Windows 3.0 real/standard and Windows 3.1 standard | no | no | Resident absolute pointer (0010, slice 9) | Shared COM corner calibration (15.3) | n/a | RDCHCFGW.EXE |
| Windows 95 (RTM, OSR2) | RDCTOUCH.SYS hosted by `WINWDM.386`, `HIDCLASS.SYS` stand-in; needs W1 to W6, F1 to F3, C3 to C5 | The winhid VxD's touch module | The winhid VxD's 16550 module | Engine in the module | Agent (`RDCHMON.EXE`), `RDCTAPI.DLL` | The 9x client |
| Windows 98 first edition, 98 SE, Me | RDCTOUCH.SYS, x86-legacy on the in-box HID and USB stacks | The winhid VxD's touch module | The winhid VxD's 16550 module | Engine in the module | Agent, `RDCTAPI.DLL` | The 9x client |
| Windows NT 3.1, 3.5, 3.51, 4.0 | RDCTOUCH.SYS hosted by `WDMHOST.SYS`, `HIDCLASS.SYS` stand-in; same contracts as 95 | `RDCHIDI.SYS` through `hidin.c` and the touch module | `RDCTSER.SYS` over the system's serial driver | Engine in the module | Agent (NT 4.0; 3.x by `load=`), `RDCTAPI.DLL` | The NT client (NT 3.x by registry values and the test window, as record 0001, 11.2) |
| Windows 2000, XP, XP x64, Server 2003 | RDCTOUCH.SYS, native; translate mode | The NT function driver and its children | The agent's serial reader, as TOUCHWIN has it (no touch at the logon screen) | Engine in the driver | Agent, `RDCTAPI.DLL` (x86 and x64) | The NT client |
| Windows Vista (x86, x64) | RDCTOUCH.SYS, native; translate mode | The NT function driver and its children | The agent's serial reader | Same | Agent, `RDCTAPI.DLL` | The NT client |
| Windows 7 (x86, x64) | RDCTOUCH.SYS, native; translate mode, or native mode for Windows' own touch (Q6) | The NT function driver and its children | The agent's serial reader | Translate: ours; native mode: Windows' own | Translate: ours; native mode: Windows' own | The NT client |

The DOS I2C plain-pointer entry requires record 0010 slice 1's Step A
platform pin and /NOKBC ring routing. The DOS and Windows real/standard
serial entries require the clock admission in record 0010 Q41.

The 64-bit images are test-signed in a guest; release signing is the maintainers' (record 0001, Stage 2).

What no cell says, on purpose: no desktop shortcuts anywhere; Start menu items and the Program Manager group only (section 10).

## 9. Settings

One settings model (record 0001, 12.1). TOUCHWIN's names are kept in meaning and receive the prefix `Touch`, because this repository's names are by feature (`Touchpad*`, `Mouse*`, `Stick*`). `TouchHoldTime` already exists with the same meaning and default; it is kept as is. Defaults are TOUCHWIN's. Drafts for approval.

| New name | TOUCHWIN name | Default | Meaning |
|---|---|---|---|
| `TouchHoldTime` | `HoldTime` | 900 | Press and hold time, ms; 0 turns the right click by holding off |
| `TouchTwoFingerTapTime` | `TwoFingerTapTime` | 350 | Longest two-finger tap, ms |
| `TouchDoubleTapTime` | `DoubleTapTime` | 500 | Second tap of a double tap within, ms |
| `TouchTapSlop` | `TapSlop` | 1000 | Movement (1/65536 of the screen) below which a touch is a tap or a hold |
| `TouchDoubleTapSlop` | `DoubleTapSlop` | 2500 | Distance of the two taps of a double tap |
| `TouchScrollStep` | `ScrollStep` | 2600 | Finger travel per wheel notch |
| `TouchZoomStep` | `ZoomStep` | 15 | Finger distance change per zoom notch, percent |
| `TouchRotation` | `Rotation` | 0 | 0, 90, 180, 270: the screen turned clockwise |
| `TouchSwapXY`, `TouchInvertX`, `TouchInvertY` | `SwapXY`, `InvertX`, `InvertY` | 0 | Axes |
| `TouchXMin`, `TouchXMax`, `TouchYMin`, `TouchYMax` | `XMin`, `XMax`, `YMin`, `YMax` | 0, 65535 | The digitizer range that covers the screen (calibration) |
| `TouchHold`, `TouchTwoFingerTap`, `TouchTwoFingerScroll`, `TouchPinchZoom` | `RightClickHold`, `TwoFingerTap`, `TwoFingerScroll`, `PinchZoom` | 1 | Gestures on or off |
| `TouchNaturalScroll` | `NaturalScroll` | 1 | The content follows the fingers |
| `TouchHorizontalScroll` | `HorizontalScroll` | 1 | Sideways scrolling |
| `TouchDoubleTapSnap` | `DoubleTapSnap` | 1 | The second tap lands on the first |
| `TouchPenHold` | `PenHold` | 0 | Press and hold with a pen too |
| `TouchMultiFinger` | (the `TWF_MULTI` flag) | 1 | Three and four finger taps and swipes |
| `TouchThreeFingerTap`, `TouchThreeFingerLeft`, `TouchThreeFingerRight`, `TouchThreeFingerUp`, `TouchThreeFingerDown`, `TouchFourFingerTap`, `TouchFourFingerLeft`, `TouchFourFingerRight`, `TouchFourFingerUp`, `TouchFourFingerDown` | `ThreeFingerTap` ... `FourFingerDown` | TOUCHWIN's | An action code, 0 none, 1 middle click, 2 Alt + Tab, 3 Alt + Shift + Tab, 4 Ctrl + Esc, 5 Windows + D, 6 Alt + Left, 7 Alt + Right, 8 Alt + F4, 9 Windows + Tab, 10 right click |
| `TouchFeedback` | `Feedback` | 1 | Visual feedback by the agent |
| `TouchNative` | `Native` | 0 | Windows 7 only: 0 automatic, 1 native mode, 2 translate mode |
| `TouchZoomCtrlHold` | `ZoomCtrlHold` | 0, 1500 on 3.x and 9x | ms Ctrl stays down after a zoom, for wheels that reach the window late |
| `SerialTouch` | `Serial` | off | The serial port and controller (section 5.2): `COM2 [baud] [auto|elo|mtouch|penmount|egalax]` |
| `TouchEnable` | (new) | 1 | Touch screen on or off (the client's switch); `DisableMouse` stays for pointers |

`TapTime` and `PadSpeed` (touch pad mode) are not carried (5.1, Q3); `DebugPort` is not a user setting here: the debug output follows `DebugLevel`. Where each system keeps them is record 0001, 12.2: NT `Services\<image>\Parameters` (`RDCTOUCH`, `RDCTSER`, `RDCHIDI`, each reads its own key and the installer writes every value it reads); 9x `HKLM\Software\RDC\WinHid`; 3.x `RDCHID.INI`. On hosted 95, RDCTOUCH.SYS reads the installed `Parameters` under the live PDO software key resolved at each start, using the same resolution as calibration (0013, Q104). Hosted NT 3.1 to 4.0 reads the installed `Parameters` under its `RegistryPath` (W4). The settings check (`scripts/`) fails if a value is read and not written by an installation file, or not documented in `docs/using/`.

## 10. Helper programs and clients

- **Settings, calibration, test:** TOUCHWIN's `TWCTL` becomes a page of the configuration client, "Touch screen" (record 0001, 11.3): the gesture switches and the actions of the three and four finger gestures, Calibrate, Restore defaults, the serial touch screen's port, speed and controller, and the test area (the same test window TOUCHWIN has, on the Test page). `TWCTL info` and `TWCTL set` become the control interface's get and set (record 0001, 12.4). `TWCTL install` and `remove` are the installers'. The DOS and Windows 3.x client and the 9x and NT builds of the client share one page source (record 0001, 11.2); the Touch screen page is shown on the systems whose matrix row has a touch device.
- **Calibration:** three targets (top left, top right, bottom left, each 1/8 of the screen from its edges), as TOUCHWIN does; the result is `TouchRotation`, `TouchSwapXY`, `TouchInvertX`, `TouchInvertY` and the range settings.
- **Feedback and touch messages:** TOUCHWIN's `TWHELP` (a ring that fills during a hold, a square for the right click, rings for taps and for two, three and four fingers; click-through layered window on 2000 and later, inverted drawing elsewhere) and its `WM_TOUCH` and `WM_GESTURE` posting. On Win32 it is a function of the agent `RDCHMON.EXE` (record 0001, 11.2: one logon agent, not two) started at every logon; on Windows 3.x, `RDCTHLPW.EXE`, started by `load=` in `WIN.INI` (the Program Manager has no logon-started agent). Nothing is added to the desktop.
- **The touch API library:** `RDCTAPI.DLL` (x86, x64) and `RDCTAPIW.DLL` (16-bit): TOUCHWIN's `TWTOUCH.DLL`, with Windows 7's touch API function names and structures, for programs that link to it. It is shipped for 95 through Vista (Windows 7 has the API). It is installed on request in the installer's component list (draft, section 12), not by default.
- **Start menu only:** the client's Start menu item (`Keyboards and Pointing Devices (RDC)`, already approved) opens the Touch screen page when a touch device is present. The Program Manager group on 3.x has the same items. No desktop shortcuts (maintainers' standing decision; record 0001, I8).
- **Names:** every new shipped name starts with `RDC` (record 0001, decision 1): `RDCTOUCH.SYS`, `RDCTOUCH.INF`, `RDCTSER.SYS`, `RDCTAPI.DLL`, `RDCTAPIW.DLL`, `RDCTHLPW.EXE`; the Win32 helper is inside `RDCHMON.EXE`. All 8.3 (Q5 asks for approval of the set).

## 11. Tests

### 11.1 Host tests

- TOUCHWIN's `twtest.c` (187 checks: parser, hybrid frames, every gesture, edge cases, calibration, settings, the serial protocols, ZoomCtrlHold, three and four fingers, key combinations, the feedback's view) arrives as `src/core/touch/test/host` and runs under this repository's host test scripts (the WSL loop and `scripts/run-host-tests.ps1`), unchanged in what it checks; any check that changes is a commit of its own.
- New host tests: the descriptor builder (5.3: every report, with a parse by the HID parser of the stand-in's and Windows' rules), the `ptp.c` adapter for a USB Precision Touchpad fixture, a fixture for each descriptor the device list needs (a Windows 8 multitouch screen in hybrid mode, a single-touch screen with no contact ids, a flat layout, a pen), the import check on the built images, and the settings check.
- A `HidP_GetCaps` guest reading of the descriptor of 5.3, on the first system T2 reads, is owed: the host tests parse the descriptor with TOUCHWIN's parser and a small walker, which is not Windows' parser.
- Parity tests for 5.1: the same pad fixtures through `ptp.c` and, once only, through TOUCHWIN's pad mode, with the differences listed (the table in 5.1's gap list).

### 11.2 Emulator readings (QEMU)

All guest readings are called emulator readings in the records; a single reading is called single.

- **USB:** `usb-mtouch` (`src/core/touch/test/qemu/dev-mtouch.c`, GPL-2.0-only, its own notice and row): a Windows 8 style multitouch screen with two contacts a report, hybrid mode, Contact Count Maximum, Device Mode (mouse mode at power-on), and the pen variant. Scripted gestures through QMP (`gestures.py`-style drivers rewritten for this repository's rigs). The test window logs what reaches it; each reading is the gestures of the README table plus the feedback.
- **I2C:** QEMU has no I2C HID touch screen model (TOUCHWIN's STATUS says so). A model is written here beside `i2c_hid_dev.c` (a screen and a pen over the existing I2C HID device model), so that the I2C rows have a reading. Real hardware confirms but is not the gate.
- **Serial:** the host plays a controller's packets into the guest's COM port (`sergest.py`'s idea): ELO, MicroTouch, PenMount and eGalax packets.
- **Matrix of readings (each its own reading):** USB on 98 first edition, 98 SE, Me, 2000, XP, Vista, 7, and hosted on 95 OSR2, NT 3.51, NT 4.0 (then 95 RTM, NT 3.1, NT 3.5 when the contracts' checks pass there); I2C on 3.1 (enhanced), 95, 98 SE, Me, NT 4.0, 2000, XP, 7; serial on 3.1, 95, 98 SE, NT 4.0, 2000, 7. Each reading covers the seven gestures of the README table, the three and four finger actions, the feedback, and (before Windows 7) WM_TOUCH and WM_GESTURE for a program that links `RDCTAPI.DLL`. Windows XP, XP x64, Server 2003 and 64-bit Vista were not run by TOUCHWIN's author; they are read here before any statement about them.
- A system is not run for a change it cannot show (`AGENTS.md`).

### 11.3 Checks of the repository

The check scripts (`scripts/`) gain: names (the new shipped names and Device Manager names carry the suffix), settings (every `Touch*` and `SerialTouch` value is written and documented), imports (RDCTOUCH.SYS's allow list is the WDM 1.0 surface and the HID class import of 6.3), resource strings (every new user-visible string of section 12 is on the approved list), and provenance (every taken file has its row).

## 12. User-visible strings (drafts for approval)

Nothing here is built into a binary, an INF or a document until the maintainers approve it (`AGENTS.md`). Where a string already has an approved form in record 0001, 12.6, that is used.

**Gestures (README table and the Touch screen page):**

| Gesture | Result (draft wording) |
|---|---|
| Tap | Left click at the finger. A second tap close in time and place lands on the first (double click) |
| Touch and move | Drag: the left button is held from where the finger went down |
| Press and hold | Right click when the finger lifts |
| Two-finger tap | Right click |
| Two fingers moved together | Scroll (vertical; horizontal where the system has it); the content follows the fingers by default |
| Two fingers spread or pinched | Zoom (Ctrl and the wheel) |
| Three-finger tap | Middle click |
| Three fingers left or right | Previous or next program (Alt + Shift + Tab, Alt + Tab) |
| Three fingers up or down | Start menu (Task List on Windows 3.x and NT 3.x) or the desktop |
| Four fingers left or right | Back or forward (Alt + Left, Alt + Right) |
| Pen | Tip is the left button; barrel button and tip the right; hovering moves the pointer |

**The Touch screen page:**

- Page name: `Touch screen`. Groups: `Gestures`, `Three and four fingers`, `Calibration`, `Serial touch screen`, `Feedback`.
- Switches: `Press and hold for a right click`, `Two-finger tap for a right click`, `Two-finger scrolling`, `Pinch to zoom`, `Natural scrolling (the content follows the fingers)`, `Horizontal scrolling`, `Second tap lands on the first tap`, `Press and hold with a pen`, `Three and four finger gestures`, `Show touch feedback`, `Use Windows touch support` (Windows 7 only; text for the other systems: `Not available on this version of Windows.`, the approved line).
- Rows of the three and four finger group: `Three-finger tap`, `Three fingers left`, `Three fingers right`, `Three fingers up`, `Three fingers down`, `Four-finger tap`, `Four fingers left`, `Four fingers right`, `Four fingers up`, `Four fingers down`.
- Actions: `None`, `Middle click`, `Next program`, `Previous program`, `Start menu`, `Task List` (Windows 3.x and NT 3.x), `Show the desktop`, `Back`, `Forward`, `Close window`, `Switch windows` (Windows + Tab), `Right click`.
- Buttons: `Calibrate...`, `Restore defaults`.
- Calibration: `Touch and hold the target until it moves. Press Esc to cancel.`, `Calibration saved.`, `Calibration cancelled.`.
- No device: `No touch screen found.`
- Serial group: `Port`, `Speed`, `Controller`, `Off`, `Detect automatically`, `ELO serial`, `MicroTouch serial`, `PenMount serial`, `eGalax serial`; after a change on the systems that read it at start: `Restart Windows to use the new port.`
- Test area caption: `Touch here. Taps, holds and gestures are listed below.`

**Names Windows shows (the suffix rule):** `USB Touch Device (RDC)` (the RDCTOUCH.SYS device, `RDCTOUCH.INF`), `Serial Touch Screen (RDC)` (the serial driver's device), and for the I2C devices `HID over I2C Device (RDC)` as already approved. The INF's class and the provider are `Retro Driver Consortium`.

**Installer component line:** `Touch screens and pens (USB, I2C and serial)`; and, optional, `Touch API for programs (RDCTAPI.DLL)`.

**Names of shipped files** (Q5): `RDCTOUCH.SYS`, `RDCTOUCH.INF`, `RDCTSER.SYS`, `RDCTAPI.DLL`, `RDCTAPIW.DLL`, `RDCTHLPW.EXE`.

**README.md lines (draft):**

- In "What it covers": `Touch screens and pens (USB, HID over I2C and serial) with taps, drags, press and hold, two-finger scrolling and zoom, and three and four finger actions, and USB touch pads, on every system above except DOS and the Windows 1.x to 3.x real and standard modes.`
- In "What it does not cover", the USB bullet is replaced by: `USB keyboards and mice, and USB touch devices on DOS and Windows 1.x to 3.x. USB keyboards, mice and those systems' USB stay in rdc-usb-function-drivers and rdc-usb-dos.`
- In the systems table, a row note: `Touch screens and pens: Windows 3.x enhanced mode (I2C and serial), 95 to 7 (USB, I2C and serial); USB on 95 and NT 3.1 to 4.0 needs rdc-winwdm.`
- In the configuration client paragraph: `Touch screen gestures, three and four finger actions and calibration.`

## 13. Questions for the maintainers

Each has the recommended option first. Decisions are recorded here when taken.

- **Q1. USB touch on DOS and Windows 1.x to 3.x.** (a) Not offered in the first release: no WDM host there (rdc-winwdm's Windows 3.x host returns in release 3); a loss against TOUCHWIN on those systems. (b) A DOS and 3.x USB path in rdc-usb-dos, a per-system USB path against the requirement. **Recommended: (a).**
- **Q2. The scope change** (7.4): the USB client driver for touch lives here, and `AGENTS.md`, `README.md` and the "What not to do" bullet change with the first code that needs it. **Recommended: yes.**
- **Q3. Touch pad mode of TOUCHWIN's engine.** (a) Pads use `ptp.c` everywhere; TOUCHWIN's pad branch is removed from the taken `twgest.c` in a commit of its own after the parity table (5.1). (b) Keep the branch and wire it for USB pads, two pad engines. **Recommended: (a).**
- **Q4. `TouchHoldTime` and the new `Touch*` names** (section 9): the names and defaults. **Recommended: as listed.**
- **Q5. File and device names** (section 10 and 12): `RDCTOUCH.SYS`, `RDCTOUCH.INF`, `RDCTSER.SYS`, `RDCTAPI.DLL`, `RDCTAPIW.DLL`, `RDCTHLPW.EXE`; `USB Touch Device (RDC)`, `Serial Touch Screen (RDC)`. **Recommended: as listed.**
- **Q6. Native mode on Windows 7.** (a) Offered (`TouchNative`), default automatic: on Windows 7 client editions Windows' own touch support is used, with the engine's gestures off; translate mode is available. (b) Translate mode only. **Recommended: (a), as TOUCHWIN has it.**
- **Q7. Serial touch on 2000 and later.** (a) The agent's serial reader as TOUCHWIN has it (no touch at the logon screen). (b) A root-enumerated minidriver reading the port in the kernel (new design, no touch gap). **Recommended: (a) now, (b) as a later task.**
- **Q8. The Win32 helper** is a function of `RDCHMON.EXE`, not a second logon program (section 10). **Recommended: yes.**
- **Q9. The three-and-four finger action list and its defaults** (sections 9 and 12) as TOUCHWIN has them. **Recommended: as listed.**

## 14. Staged plan

Order: the core arrives and is tested on the host; the minidriver on the systems that need no host; the I2C and serial modules; the hosted systems after the owed contracts' checks pass; the client; the matrix. Each slice is a commit set on `wt/wintouch`, with a design-record-approved scope, its own host tests, and the repository's checks run before it is offered for merge.

| Slice | Work | Proof |
|---|---|---|
| T1 | The core arrives (`src/core/touch/core` since T1b) with its notices and rows; `touch.h`; the descriptor builder; the settings table and the settings check; `twtest.c` as host tests; the `ptp.c` parity table | Host tests |
| T1b | The layout move of section 18: a pure `git mv` commit, then a fix-up commit for build scripts and includes; provenance rows, path map and NOTICE paths follow; all host tests green after each commit | Host tests |
| T1c | The decoders taken out of the mixed files into `src/core`, one commit per function (PS/2, SMBus, HID over I2C), each with its host tests | Host tests |
| T2 | `RDCTOUCH.SYS` for 2000 to 7: translate and native modes, INF, control interface, the import check; `usb-mtouch` under `src/core/touch/test/qemu` (after T1b) | 2000, XP, Vista, 7 emulator readings |
| T3 | The same image on 98 first edition, 98 SE and Me | 98 FE, 98 SE, Me readings |
| T4 | The I2C touch module in `RDCHIDI.SYS` (`hidin.c` seam), the NT function driver for 2000 to 7 and the winhid VxD; the I2C touch model for QEMU; closing P15 and P16 and P21 | NT 4.0, 3.51, 95, 98 SE, 2000, XP, 7 readings |
| T5 | Serial: the NT image, the VxD module, the agent's reader; the serial player | 3.1, 95, 98 SE, NT 4.0, 2000, 7 readings |
| T6 | Clients: the Touch screen page on the three builds; calibration; feedback in the agent and `RDCTHLPW.EXE`; `RDCTAPI.DLL` and `RDCTAPIW.DLL` | Each page driven in a guest |
| T7 | The hosted systems: after W1 to W6, F1 to F3, C3 to C5 are checked on their sides | 95 OSR2, NT 3.51, NT 4.0 readings, then 95 RTM, NT 3.1, NT 3.5 |
| T8 | `AGENTS.md`, `README.md`, `docs/using/` and the roadmap follow the code (7.4); the release gate rows | The roadmap's gate |

Tasks are added to `docs/roadmap.md` once this record is approved.

## 15. Amendment: the calibration program

Requirement (maintainers): a proper touch screen calibration tool, modelled on commercial ones, designed from public user manuals and documentation only. No vendor code, binary, resource or text is read or used. What follows was read from public manual excerpts and the vendors' published guides, as listed; where an excerpt did not state a thing, the table says "not stated" and the slice that builds the tool first reads the full manual page for that cell and fills it in (no cell below is relied on as a fact until then).

### 15.1 What the public documents say

Sources (public guides): Elo Touch Solutions Multi-Touch Driver Package user manual (EloConfig, "Align") and its older XP Universal Driver and DOS and Windows driver guides; the eGalaxTouch utility guides (Windows and Linux); 3M MicroTouch TouchWare and MT 7 software guides; the PenMount Windows device driver user's guides; Windows 7's "Calibrate the screen for pen or touch input" (Tablet PC Settings).

| Feature | Elo | MicroTouch | eGalaxTouch | PenMount | Windows 7 Tablet PC |
|---|---|---|---|---|---|
| Point counts | 3 targets (multi-touch package); an older driver has a 25-point enhanced calibration | 25 targets (5 by 5) for linearization; 16 more to verify | 4 points (fast); 9 or 25 points for linearization ("Linearization Style") | Standard: 4 points plus one confirmation point; advanced: 9, 16 or 25 (older guides also 4) | Typically 4 to 16 points |
| Transform class | Not stated (3 points implies affine) | Linearization of a 5 by 5 grid | 4 points: not stated; 9 and 25 points: a linearity correction shown as a "Linearization Curve" | Standard: not stated; advanced: more points for aged screens | Not stated |
| Axis swap, invert, rotation | Not stated in the pages read | Not stated | Not stated | Not stated | Follows the display's orientation; not stated otherwise |
| Edge compensation | Not stated | "Enable Linearization" is for when the touchable area is smaller than the full screen | Yes: a stretch percentage per edge (all four), for screens whose edge cannot be reached | Yes: its own "Edge Compensation" tab (an `EdgeOffset` parameter is named in one manual) | Not stated |
| Mapping to one of several monitors | `/align` with a monitor number, `primary` or `nonprimary`; an "Elo Monitor Number" that differs from Windows' number; Identify Monitors; auto mapping (maps only); spanned mode must be ticked before calibrating | Not stated | Not stated | Not stated | "Setup" on the Display tab: tap the touch screen when asked; Esc skips a screen; the Display field then chooses the display to calibrate |
| Verify or draw screen | After the targets: "Accept" and "Retry", with a test of the result before accepting | Draw Test (draw lines; hold a finger still to see jitter); "Show 25 point Targets"; "Draw Dots"; Test, Accept or Cancel after linearizing | The linearization curve window | A confirmation point in standard calibration | Not stated |
| Per-target timeout, outlier or double-touch rejection | Not stated | Not stated | "Touch and hold until OK": data gathered while held | Not stated | Not stated |
| Reset to defaults | Re-Align / Align | Linearization can be switched off | "Clear parameters": erases the 25-point data and forces a new 4-point calibration; the 4-point data is then invalid | Not stated | "Reset" restores the factory calibration |
| Where stored | Not stated | Controller (its linearization is a controller feature on some models) | Controller and the system, not stated per field | Not stated | System, per display; not stated further |
| What the driver applies and in what order | Not stated | The controller applies it | Not stated | Not stated | Not stated |

What can be drawn from this without unread cells:

- Targets are touched one at a time, with a visible target, an escape and an accept or retry step; 4 points is the common quick form; 9, 16 and 25 are the grid forms for linearity.
- Edge compensation, a verify or draw screen, a reset, and mapping to one of several monitors are all found in at least one of them.
- Monitor mapping and calibration are separate steps in two of them (Elo's align versus auto mapping; Windows 7's Setup versus Calibrate).

### 15.2 What this repository does

One engine for all buses, in the core (new code beside the arrived `tw_cal_*`, which stay as they are). The driver applies, in this order, to a contact's position in 0 to 65535 of the digitizer:

1. the device calibration (an offset, an affine map or a grid; 15.3);
2. TOUCHWIN's orientation (`tw_cal_orient`: rotation, swap, invert);
3. TOUCHWIN's range (`tw_cal_scale`: the digitizer range that covers the screen);
4. edge compensation (a stretch per edge, in percent);
5. the monitor rectangle (the part of the virtual desktop the screen covers; the client writes it, because a driver does not know the monitors).

The geometry for a COM port shared with the DOS resident is an explicit
exception. Both modes use only the tuple and mapping in 15.3 for that
port. The general fit, orientation and monitor pipeline above applies
to other ports.

The arrived core already has steps 2 and 3. The new steps 1, 4 and 5 are in a new file and go before and after them, so the arrived file stays unchanged.

**Who needs what.**

| Device | What it gets |
|---|---|
| Serial controllers (ELO, MicroTouch, PenMount, eGalax) and resistive screens | Calibration is required: their raw coordinates are not aligned to the screen. The tool opens on first use (a prompt when `SerialTouch` is set and nothing is stored); 4 points are the default, a 9-point or 25-point grid is optional where supported, edge compensation is optional where supported. Use 15.3 for a serial port shared with the DOS resident |
| USB and I2C HID multitouch screens and pens | Factory aligned: no calibration needed. An optional 4-point offset correction, the orientation settings and the monitor mapping are offered |
| Touch pads | Not applicable |
| Windows 7 native mode | Windows' own calibration (Tablet PC Settings) applies; this tool is not shown |

**Fit.** The client fits the data and writes compact results; the driver only applies them. Integer arithmetic only in the driver (no floating point, no 64-bit): affine coefficients are Q13 signed 32-bit values (magnitude below 4), a result is checked to fit 31 bits, and a test row covers the range corners. A grid is 3 by 3, 4 by 4 or 5 by 5 target positions (9, 16, 25 points) with bilinear interpolation in the driver. The client's fit may use floating point (it is user-mode Win32 and 16-bit code; on Windows 3.x it uses fixed point).

**Targets.** A full-screen window (on the chosen monitor on systems that have several) draws one target at a time (crosshair and ring), at the positions of the arrived `tw_cal_compute` inset (1/8 of the screen) for 3 and 4 points, evenly spread for grids.

**Rejecting bad touches.** A target is accepted when the contact stays within a small movement radius for a short hold (the point is the average over the hold, as eGalaxTouch's hold-until-OK does); a touch with two contacts at once is rejected and asked again; a point whose residual after the fit is more than a set share of the screen is flagged and that target is asked again (once); a target not touched within a timeout ends the session and keeps the old settings (Esc does the same).

**Verify.** After the targets a draw and test screen: lines follow each contact, the target grid can be shown, a finger held still shows jitter; the buttons are `Accept` and `Retry` (and cancel by Esc), as Elo's and MicroTouch's tools do.

**Reset.** `Reset calibration` returns the device to identity (no offset, no grid, no edge stretch); `Restore defaults` (approved) restores every touch setting.

**Monitor mapping.** A separate step (as Elo's and Windows 7's): the user chooses, from a list of the monitors the system reports, the one the touch screen is built into; the client writes its rectangle. Single-monitor systems skip the step. Known open point, to be read in a guest before the step is built: whether the system's absolute mouse path (HID `mouhid`, the NT mouse class and the 9x pointer) maps its logical range (0 to 32767 for report 1 of 5.3; the engine and the calibration keep 0 to 65535) onto the primary monitor or the virtual desktop; the rectangle's meaning follows that reading, recorded in the testing record.

**Storage per device.** A device is identified by `USB VID and PID with the interface`, `the ACPI id and I2C address`, or `COMn` for serial, not by detection order (a replugged USB device must keep its calibration). The calibration data is written under that identity beside the other settings (record 0001, 12.2: NT `Parameters\Calibration\<id>`, 9x `HKLM\Software\RDC\WinHid\Calibration\<id>`, DOS and Windows 1.x to 3.x a `[Calibration <id>]` section in `RDCHID.INI`). Where the data is a list of numbers the value is a hexadecimal string (a new value kind of the settings model, decided in slice T6 with its check in `scripts/`). The settings check covers it.

**Per system.**

| System | Form |
|---|---|
| DOS, Windows 1.x/2.x real, Windows 3.0 real/standard and Windows 3.1 standard | Serial absolute pointer. DOS corner targets in RDCHCFG.EXE and Windows 3.x real/standard corner targets in RDCHCFGW.EXE. Windows 1.x/2.x uses the DOS client. Use the shared COM calibration in 15.3 and the capture and verification operations in record 0010, slice 9 and Q40. |
| Windows 3.x enhanced mode | A 16-bit window in `RDCHCFGW.EXE` (the approved Windows 3.x client), 3 or 4 points and the draw screen, fixed-point fit; `RDCTHLPW.EXE` starts it at the first logon when a serial touch screen is set and no calibration is stored. No grids and no monitor step (single monitor), edge compensation by the numeric page. For a port shared with the resident, the client uses the corner calibration in 15.3. The enhanced client and delivery path apply no further offset, affine map, grid, edge stretch, rotation or monitor mapping to that port. |
| 95, 98, Me | The Win32 client (9x build): full-screen window, 4 points, grids, edge compensation, the draw screen; the monitor step on 98 and Me (which have multiple monitors) |
| NT 3.1 to 4.0 | The Win32 client (NT build): same as 9x without the monitor step; NT 3.x by `RDCHCFG` command-line start of the test and calibration window as record 0001, 11.2 says for the applet |
| 2000, XP, Vista, 7 | The Win32 client: all of the above with the monitor step; on 7, not shown in native mode |

The calibration program is part of the client (`RDCHCFG` family, section 10), with a command-line start (`/calibrate`) for the logon helper and for tests; no desktop shortcut.

### 15.3 Settings and the data

Added to section 9 (names are drafts, Q10):

| Name | Default | Meaning |
|---|---|---|
| `TouchCalMode` | 0 | 0 none, 1 offset, 2 affine, 3 grid (per device, with the data under `Calibration\<id>`) |
| `TouchCalPoints` | 4 | Points of the last calibration (3, 4, 9, 16, 25), for the client's display only |
| `TouchEdgeLeft`, `TouchEdgeRight`, `TouchEdgeTop`, `TouchEdgeBottom` | 0 | Edge compensation stretch, percent (0 to 20) |
| `TouchMonitor` | 0 | The monitor the screen is on: 0 primary, 1 and up the system's list; written with the rectangle below |
| `TouchMapX0`, `TouchMapY0`, `TouchMapX1`, `TouchMapY1` | 0, 0, 65535, 65535 | The monitor's rectangle in 0 to 65535 of the virtual desktop |
| `TouchCalTimeout` | 30 | Seconds a target waits |
| `TouchCalHold` | 400 | ms a target is held to count |

In the general pipeline, `tw_cal_orient` and `tw_cal_scale` continue to
read `TouchRotation`, `TouchSwapXY`, `TouchInvertX`, `TouchInvertY` and
`TouchXMin` through `TouchYMax` (section 9) after any offset or fit. The
shared COM tuple below defines the full mapping for its port.

**Serial calibration shared with the DOS resident (record 0010, slice 9).**
Use one tuple under [Calibration COMn] in the canonical RDCHID.INI.
Protocol (elo, mtouch, penmount or egalax) must match the explicit serial
selection. The resident route refuses auto. Verified is 0 when unverified
or the baud at which the client verified the port and protocol. RawXMin,
RawXMax, RawYMin and RawYMax are the raw digitizer bounds used to
normalize to 0 to 65535. TouchSwapXY, TouchInvertX and TouchInvertY
orient the normalized coordinates. TouchXMin, TouchXMax, TouchYMin
and TouchYMax are the calibrated bounds in that oriented range.
Scale this range to the output and clamp using the same fixed-point
mapping in both modes. Writers use the Touch* spellings. Readers
accept XMin, XMax, YMin and YMax only when the corresponding Touch*
key is absent. An invalid canonical value invalidates the tuple even
if a valid alias exists. Enhanced mode reads and writes the same
tuple for the shared port and protocol and produces identical pointer
geometry for the same tuple and raw input. A protocol change invalidates the tuple
and clears verification.

### 15.4 Strings (approved by the maintainers)

- Page group: `Calibration` (approved), `Edge compensation`, `Monitor`.
- Buttons: `Calibrate...` and `Restore defaults` (approved); new: `Reset calibration`, `Accept`, `Retry`, `Identify monitors`, `Test`.
- Point choice: `4 points`, `9 points`, `16 points`, `25 points`, with the line `More points correct more of the screen's distortion. 4 points are enough for most screens.`
- Targets: `Touch and hold the target until it fills.` (approved text for the target prompt: `Touch and hold the target until it moves. Press Esc to cancel.`)
- Rejections: `Two touches at once. Touch the target with one finger.`, `That touch is too far from the others. Touch the target again.`, `Calibration timed out. The old settings are kept.`
- End: `Calibration saved.`, `Calibration cancelled.` (approved) and `Check the result: draw on the screen, then choose Accept or Retry.`
- Monitor step: `Choose the monitor this touch screen is built into.`, `Touch this screen to choose it.`, `Primary monitor`, `Monitor %d`.
- Edge: `Stretch the edge by (percent)`, `Left`, `Right`, `Top`, `Bottom`.
- First use (serial): `This touch screen needs calibrating before it can be used.`, `Calibrate now`, `Later`.
- Not applicable: `Not needed for this touch screen. It is aligned at the factory.` (HID multitouch pages, offered as optional) and, on Windows 7 native mode, `Windows calibrates this screen. Use Tablet PC Settings.`
- Test area: `Draw on the screen to test it.`, `Hold a finger still to check for jitter.`, `Show targets`.

### 15.5 Tests

Host: the fit (3, 4 points affine; 9, 16, 25 grid) against synthetic distortions, the Q13 application and its corner cases, the order of 15.2, outlier and double-touch rejection, the timeout, the per-device key, the INI and registry round trips (the writer and the reader are the same code in the host test). Guest: a serial screen model and the USB model, a distorted raw range played in (`usb-mtouch` gets a property that scales and offsets its output so a known distortion can be calibrated away), then the draw test and the saved data read back after restart, on one system per row of 15.2's table.

## 16. Amendment: the target machines

The maintainers' own machines, for real-hardware confirmation. For the P14s the cells are the maintainers' Linux dump of the machine (section 16.4). For the other two machines every cell is "expected" from public knowledge of the machine's generation, or "unknown until IDs": no id, controller or driver route is relied on until the steps of 16.3 have been done on that machine. Real hardware confirms; the emulator readings remain the gate (record 0001, section 16).

### 16.1 The machines

| Machine | Variant | What it is for |
|---|---|---|
| Lenovo ThinkPad P14s Gen 1 | The Intel model, with the touch screen (the maintainers' statement) | The USB touch screen, the SMBus touch pad (RMI4, with PS/2 as the fallback) and the TrackPoint |
| Lenovo ThinkPad E460 | Unknown until IDs | Pad and stick paths; no touch screen (the maintainers' statement) |
| HP EliteBook 8470p | Unknown until IDs | Pad and stick paths on older Windows; no touch screen (the maintainers' statement) |

### 16.2 The matrix: each device against this repository's paths and the Windows versions

Paths: PS/2 (the PS/2 module and `ptp.c`, record 0001 P4 and P5 for pads and 19 for sticks), SMBus (`smbtp`, P10), I2C HID (`i2chid`, `ptp.c` and the touch engine of this record, T4), USB (this record's `RDCTOUCH.SYS` for touch devices; USB mice and keyboards are rdc-usb-function-drivers'). "Expected" means the generation usually has it; the answer is only known from the machine's own ids.

| Machine | Touch pad | Pointing stick | Touch screen | I2C controller |
|---|---|---|---|---|
| P14s Gen 1 (Intel) | Synaptics TM3471-020 over SMBus with the RMI4 protocol: the Intel SMBus controller at PCI 00:1f.4, address 2Ch. The ACPI device LEN2068 is its PS/2 id, so PS/2 is the fallback. Not I2C HID | An ALPS TrackPoint on the pad's RMI4 function F03 pass-through (record 0001, section 19) | A USB HID touch screen, ELAN Microelectronics `04F3:2D4A`, internal on the xHCI controller at 00:14.0, full speed, served by RDCTOUCH.SYS (T2) and listed as the first shipped id in `touch-ids.txt`; contract F3 requires the function drivers' HID minidriver to leave it to RDCTOUCH.SYS. Its report descriptor was read (16.4): ten fingers, no pen, no Device Mode or Input Mode feature | None used: there is no I2C HID device on the machine. The SMBus controller (00:1f.4) carries the pad; the other addresses on that bus (36h, 37h, 51h) are not input devices and are not touched. The keyboard is PS/2 through the i8042 |
| E460 | Expected: PS/2 (Synaptics or ELAN). Unknown until IDs | Expected: a TrackPoint on the PS/2 pass-through. Unknown until IDs | None (the maintainers' statement) | Expected: LPSS I2C present for other devices; not needed for the pad. Unknown until IDs |
| 8470p | Expected: PS/2 (Synaptics or ELAN). Unknown until IDs | Expected: a pointing stick on the PS/2 pass-through. Unknown until IDs | None (the maintainers' statement) | Not expected to be used |

Which Windows can run the paths on each machine. The input drivers can serve the devices on any system of this repository's scope that boots on the machine; whether a machine boots an old Windows at all depends on its firmware (legacy or UEFI boot), its storage mode (IDE-compatible or AHCI only), its USB and its display, which are outside this repository. So every "boots" is unknown until tried; the table says what each system would test if it does.

| Machine | DOS, Windows 3.x | 95, 98, Me | NT 3.1 to 4.0 | 2000, XP | Vista, 7 |
|---|---|---|---|---|---|
| P14s Gen 1 | Boot unknown (UEFI machine; whether the firmware setup offers a legacy mode is read there); the PS/2 fallback of the pad and the PS/2 keyboard only if it boots | Unlikely to boot (unknown until tried) | Unlikely to boot (unknown until tried) | Unknown until tried | The machine's main test: Windows 7 is the newest system in scope; the USB touch screen (RDCTOUCH.SYS), the SMBus pad and the stick behind it, the PS/2 fallback, the PS/2 keyboard |
| E460 | Unknown until tried (legacy support in the setup: unknown until IDs) | Unknown until tried | Unknown until tried | Unknown until tried (storage mode matters) | Windows 7 likely tries; PS/2 pad and stick |
| 8470p | Legacy BIOS expected; boot unknown until tried | Unknown until tried (IDE mode in the setup: unknown) | Unknown until tried | Expected to try; PS/2 pad and stick | Expected to try; PS/2 pad and stick |

What each machine tests, if it boots a given system: the P14s the USB touch screen, the SMBus touch pad and the TrackPoint on the newest systems; the two older machines the PS/2 pad and stick paths (Synaptics, ELAN and ALPS in their absolute modes, the pass-through, the engine's gestures, the SMBus hand-over where a pad offers it) on the old systems, from DOS and Windows 3.x to Windows 7, which the emulator models cannot show on real silicon.

### 16.3 Steps for collecting the ids (draft for the user)

These steps work on each machine, from whatever system it runs. Nothing is installed. Leave out serial numbers, product keys, and anything that names you or your network when you send the results.

**A. The exact model (every machine, first)**

1. Restart and open the firmware setup (the key shows at the start: F1 on a ThinkPad, F10 on an HP). On the first page note the exact model name and number, the firmware version, and the settings named `Boot mode` or `Legacy`, `SATA mode` or `Storage mode` (IDE, AHCI), and, if present, `Pointing device`, `Touch pad` or `TrackPoint`. Do not copy the serial number.
2. From Windows, also run: Windows 7 and later `msinfo32` and note `System Model`, `System SKU` and `BIOS Version`; Windows 2000 and XP `winmsd` for the system and BIOS lines; or `wmic csproduct get name,version` (leave out the identifying number).

**B0. The device ids, from Windows 10 or 11 (the P14s probably runs Windows 11)**

1. Right-click Start, choose Device Manager, and open View, then Devices by connection.
2. For each of these entries, right-click, choose Properties, open the Details tab, and copy the values of `Hardware Ids`, `Compatible Ids` and `Device instance path` (choose each from the Property drop-down):
   - under Human Interface Devices: every `HID-compliant touch pad`, `HID-compliant touch screen`, `HID-compliant mouse` and `I2C HID Device` entry;
   - under Mice and other pointing devices: every entry (the touch pad and the TrackPoint often appear here, as `Synaptics ...`, `ELAN ...` or `PS/2 Compatible Mouse`);
   - under System devices: every entry with `I2C`, `Serial IO`, `GPIO` or `SMBus` in its name (`Intel(R) Serial IO I2C Host Controller` on Intel models);
   - under Keyboards: the keyboard;
   - the ACPI ids: the parent of each of the entries above in the Devices by connection view is an `ACPI` device; copy its `Hardware Ids` too (they look like `ACPI\LENxxxx`, `ACPI\SYNAxxxx`, `ACPI\ELANxxxx` or `ACPI\PNP0C50`).
3. Also note whether a finger moves the pointer on the screen, and whether the pen, if any, works.
4. Faster, in PowerShell, saving the output to a text file (remove any line with a serial number):

   ```
   Get-PnpDevice -PresentOnly | Where-Object { $_.Class -in 'HIDClass','Mouse','Keyboard','System' -or $_.InstanceId -like 'ACPI\*' } | ForEach-Object { $_.InstanceId; (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_HardwareIds).Data }
   ```

The same steps, as one plain-text sheet for the user, are kept outside the repository.

**B. The device ids, from Windows 7, Vista, XP or 2000**

1. Open Device Manager (right-click My Computer, Properties, Hardware, Device Manager) and choose View, then Devices by connection.
2. For each of these, open Properties and the Details tab (Windows 2000 and XP: Details shows `Device instance Id` and, from the drop-down, `Hardware Ids` and `Compatible Ids`; Windows 7 and Vista list them under the Property box). Copy the values:
   - under Mice and other pointing devices: every entry (the pad and the stick often both appear, as `Synaptics ...`, `ELAN ...`, `ALPS ...` or `PS/2 Compatible Mouse`);
   - under Human Interface Devices: every `HID-compliant` entry, and any `I2C HID Device`;
   - under System devices: every entry with `I2C`, `Serial IO`, `GPIO`, `SMBus` or `Intel(R) ... Management` in its name;
   - under Keyboards: the keyboard.
3. Faster, from a command prompt (not in 95, 98, Me or NT 3.x): `reg export HKLM\SYSTEM\CurrentControlSet\Enum enum.txt`, then open `enum.txt` in Notepad and keep only the `ACPI`, `PCI`, `HID`, `USB` and `ROOT` keys that belong to pointing and input devices; delete the lines with serial numbers.

**C. The device ids, from Windows 95, 98, Me, NT 3.x and 4.0 or DOS**

1. Windows 95, 98 and Me: open Device Manager (Control Panel, System). Open Mouse and Keyboard entries and note each name and its `Resource` page. Then run `regedit /e enum.txt "HKEY_LOCAL_MACHINE\Enum"` and keep the `ACPI`, `PCI` and `HID` keys of input devices, without serial numbers.
2. Windows NT 3.x and 4.0: run `regedt32`, open `HKEY_LOCAL_MACHINE\HARDWARE\DESCRIPTION\System` and note the entries under `MultifunctionAdapter` or `EisaAdapter` for `PointerController` and `KeyboardController` (their names and their Configuration Data are a text export from the Registry menu).
3. DOS: boot a DOS or FreeDOS floppy or USB stick and note the pointing device, if any, that `MEM /C` or the mouse driver reports; the Linux steps below give more.

**D. A Linux live USB (any machine that can boot one; the best single source)**

1. Boot a live system and open a terminal.
2. Run and save the output of each: `cat /proc/bus/input/devices`; `dmesg | grep -i -E 'i2c_hid|psmouse|rmi4|rmi_|synaptics|elan|alps|trackpoint|touchpad|i2c-i801|designware|i2c_designware'`; `lspci -nn | grep -i -E 'serial io|i2c|smbus|gpio'`; `ls /sys/bus/i2c/devices` and `cat /sys/bus/i2c/devices/*/name`; `sudo dmidecode -s system-product-name` and `sudo dmidecode -s system-version`; and for the touch pad `dmesg | grep -i psmouse` (the line shows whether the kernel switched it to SMBus).
3. On the P14s, add `ls /sys/bus/acpi/devices` and a note of whether a finger moves the pointer on the screen.

Send the files to the maintainers. With them every "unknown until IDs" cell of 16.2 is filled in (for the P14s, in section 16.4; for other machines in a testing record), and the machine's ids go into `src/include/touch-ids.txt` and the device list where they belong.

### 16.4 The P14s Gen 1 reading

The maintainers' Linux dump of the machine gives the facts below. The raw dump is not tracked; the descriptor bytes are the fixture of `src/core/touch/test/host/tp14s.c`.

**The touch screen.** ELAN `04F3:2D4A`, full speed, bcdDevice 57.11, one interface (HID class, no boot subclass, no protocol), interrupt IN 64 bytes at an interval of 1 ms, interrupt OUT 64 bytes at 2 ms, remote wakeup. Linux binds hid-multitouch.

- **Report 01h, Input**, application Digitizer Touch Screen: ten Finger collections. Each is Tip Switch (1 bit, with 1 pad bit), Contact Identifier (6 bits, 0 to 63), Width and Height (8 bits each), then X and Y. X is logical 0 to 3408, physical 30.9 cm; Y is logical 0 to 1872, physical 17.4 cm. X and Y are each declared once and with a report count of 2, so the descriptor holds two 16-bit values for each axis: a finger is 11 bytes, not 7. After the ten fingers come Scan Time (32 bits) and Contact Count (8 bits, 0 to 127). The report is 116 bytes with its id, longer than the 64-byte endpoint, so each report needs two packets (64 bytes, then the remaining 52 bytes when the report is not padded). `twhid.c` takes the later of the two values of an axis, which is what the Linux multitouch driver does when a usage repeats; no input report was captured, so which of the two the panel fills is not read. The host test fills both values alike and checks the offsets of the later one.
- **Report 0Ah, Feature**: Contact Count Maximum, 0 to 10. This fits the ten slots exactly.
- **Report 44h, Feature**: a 256-byte vendor blob (the Windows certification data). The driver does not read it at start; a caller in native report mode could request it.
- **No Device Configuration collection, no Device Mode and no Input Mode feature**: nothing in the descriptor asks for a mode, so this driver writes none and sends no `SET_PROTOCOL`. The panel's behaviour at power-on is not read (section 5.5).
- **No pen** collection: finger touch only.
- **Vendor collections**: report 02h (Input, 64 bytes), 03h (Output, 63 bytes) and 04h (Input, 19 bytes) sit on vendor usage pages; the dump does not say what they carry. Their sizes are payload sizes: on the wire 02h Input is 65 bytes with its id, which also needs two packets, 03h Output 64 and 04h Input 20. They are not bound as pointers.

**Readers of the two-packet report.** `RDCTOUCH.SYS` on 2000 to 7 and `RDCTCH9X.SYS` on 98 and Me are one source. They size each read to a whole number of packets (128 bytes for the 116-byte report on the 64-byte pipe), drop any transfer whose length differs from the descriptor, whole, and take exactly the 116-byte report (record 0016). The stubbed-kernel fixture `src/wdm/test/tp14sdrv.c` shows this for the native and the legacy build, with the unrounded-read and no-length-check variants failing it. No code in this repository binds a USB touch screen on DOS or Windows 3.x: `hidmouse.c` and the touch host serve HID over I2C and read whole reports, and the USB side of those systems belongs to rdc-usb-dos, which is owed a reader that joins the two packets of this report before parsing it.

**The touch pad and TrackPoint.** The pad is a Synaptics TM3471-020 on SMBus with the RMI4 protocol, behind the Intel SMBus controller at 00:1f.4, at address 2Ch. The TrackPoint is an ALPS TrackPoint on RMI4 function F03, a pass-through. The ACPI device LEN2068 is the PS/2 id of the pad, so a PS/2 route exists. There is no I2C HID touch device. The other addresses on the SMBus (36h, 37h and 51h, the memory module's serial presence detect) are not input devices.

**The keyboard** is PS/2 through the i8042.

## 17. Questions of the amendment

- **Q10 (decided).** The calibration design of section 15 (the order of the stages, the storage per device identity, the Q13 coefficients, the new settings and the draft strings), as the first slice of the calibration program, built in T6 after the arrived core and the minidriver. **Decided: yes** (maintainers), every string of 15.4 approved as drafted, with each "not stated" cell of 15.1 read from the full vendor page before the matching feature is built.
- **Q11 (decided).** The three real-hardware targets of section 16 and the id collection steps. **Decided: yes** (maintainers).

## 18. Amendment: the layout and the driver model (maintainers)

Decided by the maintainers, recorded in record 0001, section 20, and applied here.

- **Layout.** All OS-independent code is in `src/core`; each platform has one folder (`src/dos`, `src/vxd`, `src/nt`, `src/wdm`, `src/win32`), plus `src/include`, with tests beside each folder. The paths of this record's files change as follows, in slice T1b, by a pure move:

| Before T1b | After T1b |
|---|---|
| `src/touch/core/tw*.c`, `tw*.h` (the arrived core) | `src/core/touch/core/` |
| `src/touch/core/descbuild.c`, `descbuild.h` | `src/core/touch/core/` |
| `src/touch/test/host/` (the host tests, `twtest.c`, `parity-stubs`) | `src/core/touch/test/host/` |
| `src/touch/test/qemu/dev-mtouch.c` | `src/core/touch/test/qemu/` |
| `src/engine/nt/ptp.c`, `ptp.h`, `src/engine/dos9x/ptp.c` | `src/core/engine/nt/`, `src/core/engine/dos9x/` (two forks until a later commit merges them; the fork named `dos9x` is the one the DOS core and the VxD both compile) |
| `src/include/touch*.h`, `touch-settings.tsv`, `touch-ids.txt` | unchanged |
| `RDCTOUCH.SYS` and its INF | `src/wdm/` |
| the touch modules of the NT drivers and the VxD | `src/nt/`, `src/vxd/` (protocol code used by both the DOS core and the VxD, such as the serial touch decoders, is in `src/core`) |
| the touch pages and helpers | `src/win32/` (Win32), `src/dos/` (the DOS and Windows 3.x client, `RDCTHLPW.EXE`) |

  T1b made the layout move and recorded the old and new paths in `docs/provenance/path-map.txt`.

  The arrived TOUCHWIN files keep their relative layout, so that `twtest.c`'s `../../core` includes still reach the core (the core is at `src/core/touch/core` and the tests at `src/core/touch/test/host`). The provenance rows, `NOTICE.md` and `legal-provenance.md` name the new paths.
- **Driver model.** VxD and NT kernel drivers serve every bus; WDM is used only for USB touch (`RDCTOUCH.SYS`). No WDM HID minidriver for I2C or SMBus. Effect on this record: the `RDCHIDC.SYS` rows of sections 5.2, 5.3, 8 and 14 are replaced by the VxD and the NT function driver, and the descriptor of 5.3 is `RDCTOUCH.SYS`'s alone.

## 19. Scheduling note (maintainers)

Scheduling (maintainers): Windows 95, 98, Me, 2000, XP, Vista and 7, and Windows NT 3.1, 3.5, 3.51 and 4.0, come first across the whole repository. DOS and Windows 1.x to 3.x (real, standard and 386 enhanced mode) are deferred until rdc-usb-dos is ready. This changes the order of the work only; the scope of this record and of record 0001 is unchanged. For touch, the order is T2 (2000 to 7), then T3 (98 and Me, after the reading of 5.4), then T7 (the hosted 95 and NT 3.1 to 4.0 work, once the contracts of section 7 are checked), ahead of any DOS or Windows 3.x item. The serial and I2C touch parts for Windows 3.x enhanced mode (`src/vxd`) wait with them. T4 (I2C touch) runs in parallel with T2 at lower priority, because both transports ship; the P14s touch screen is internal USB (T2's path), as the read descriptor of section 16.4 shows; the order after that is T3, T7, then T5 (serial), T6 (clients) and T8 (documents). I2C touch for the NT systems comes first, then the 95, 98 and Me VxD side.

## 20. Amendment: Setup, the settings client and the P14s panel (maintainers)

1. **Setup.** rdc-winhid ships its own Setup: one top-level `SETUP.EXE` for each Windows level, which starts the installer for the level. It makes no desktop shortcuts; the Start menu only (a Program Manager group on Windows NT 3.x). Windows 1.x to 3.x keeps `winsetup.c` and waits. This is decision 26 of record 0001.
2. **The settings client** is the standalone program "RDC WinHID Settings", in the Start menu group, plus a Control Panel applet that opens it. There is no Mouse Properties tab. Calibration (section 15) is reached from the program's Touch screen page; the calibration program of section 15 is the page's tool, not a Mouse Properties dialog. T6 builds both.
3. **Order.** Windows 95, 98, Me, 2000, XP, Vista and 7 and Windows NT 3.1 to 4.0 first; DOS and Windows 1.x to 3.x wait until rdc-usb-dos is ready (section 19 stands).
4. **The P14s panel** is internal USB, ELAN `04F3:2D4A`, and is served by T2 (`RDCTOUCH.SYS`); the I2C route of T4 is not its path. Section 16 already lists it so; this item makes it a decision.

## 21. Amendment: the I2C touch route (slice T4)

Scope: I2C HID touch screens and pens on the NT drivers (2000 to 7 through the function driver, NT 3.1 to 4.0 through `RDCHIDI.SYS`), on the 9x VxD (95, 98, Me) and, later, the 3.x enhanced mode VxD. DOS stays as the matrix of section 8 has it. This section adds nothing to sections 5 and 9; it fixes how they are met.

### 21.1 One host, two seams

The engine, the descriptor parser (`twhid.c`) and the output encoders (`descbuild.c`) are used as they are. The glue between them is one new OS-independent file, `src/core/touch/host/touchhost.c`, written on the contact interface of `src/include/touch.h`, so that the NT image and the VxD do not carry two copies:

- `TouchHostInit` parses the report descriptor that the I2C function has already read, keeps the touch screen, pen and digitizer collections, and returns the Device Mode feature report (`tw_hid_mode_report`, multi-input) for the function to send. The function sends it with its own SET_REPORT; a device with a touch collection and a mouse collection is switched to multi-input mode and the mouse collection is then not served (5.2). When the send fails the host is discarded, the mouse collection is passed through as today and the touch collection is not served.
- The 9x I2C pointer decoder retains the first Generic Desktop Mouse or
  Pointer application's report ID and fields independently of the primary
  pointer layout. If Device Mode cannot be set at start or restored after
  RESET, or mouse reports continue past the mode retry grace period, the
  decoder selects the mouse layout. The report that triggers fallback after
  the grace period is delivered through that layout. Ordinary digitizer
  decoding and touch-only devices keep their primary layout. The I2C host test
  puts the Touch Screen collection first and checks both the mode retry and
  mouse delivery after fallback.
- `TouchHostReport` takes each input report (the function strips the two length bytes), runs `tw_hid_input`, and gives a complete frame to `TouchFrame`. Hybrid mode (one contact per report) is assembled by `twhid.c`.
- `TouchHostTick` calls `TouchTick` while `tw_engine_busy` is true. The function calls it from the tick it already has (NT: `HidTick`; VxD: the module's timer).
- Output is a `tw_out` record. The host turns it into two events through a sink the caller gives: a pointer event (absolute position 0 to 65535, buttons, wheel, AC Pan in detents of 120) and a keyboard event (the modifier and the key of the output record, as scan codes from `tw_key_scan` and `tw_mod_scan`, with the E0 prefix flag). The sink maps them onto the system's input path: on NT the `USB_MOUSE_EVENT` and `USB_KEY_EVENT` records the seam in `hidin.c` already hands to the mouse port, or to `mouclass` and `kbdclass` children on 2000 to 7 through the output hooks (`HidExtSetMouseOutput`, `HidExtSetKbdOutput`); on the 9x line the module's existing pointer and keyboard delivery. Relative output (the report 3 form of 5.3) is not used by the screen host; pad-style use stays with `ptp.c`.
- The host stores nothing the caller must free except its own state block, which the caller allocates (`TouchHostSize` gives its size; the NT drivers use the pool, the VxD a heap block). No C runtime.

`hidin.c` keeps `DigiReport` for devices the host does not take (a tablet that is not a touch screen or pen, or when the host could not start), so no device the arrived code served is lost; `TouchHoldTime`, which `DigiReport` read, is read by the host through the settings map below and means the same.

### 21.2 Ownership

The function driver decides once per device, after reading the report descriptor, in this order: Touch Pad collection to `ptp.c` as today; touch screen or pen collection (`tw_hid_is_touch` true and the collection is not a pad) to the host, when `TouchEnable` is not 0 and any required mode switch succeeded; the mouse and keyboard collections as record 0001, 8.2. A device is never served by both `DigiReport` and the host. When `TouchEnable` is 0 (the client's switch), the device is passed through as a plain digitizer by `DigiReport`, as before.

### 21.3 The settings map for the NT I2C driver

The driver reads every setting of section 9 that the host uses from its own `Parameters` key (`plathidi` on NT 3.1 to 4.0; the function driver's key on 2000 to 7), by the `Touch*` names of `src/include/touch-settings.tsv`, through `OsGetConfig`, once at device start, into a `tw_config` (`tw_config_set` by name; a value outside the table's range keeps the default). The installation files (`PLATHIDI.REG` and `.INI`, the function driver's INF) write each value the driver reads, as the settings check requires. Values read: `TouchEnable`, `TouchHoldTime`, the tap and double tap times and slops, scroll and zoom steps, the orientation and range values, the gesture switches, the natural and horizontal scroll switches, the double tap snap, `TouchPenHold`, `TouchMultiFinger`, the three and four finger action codes and `TouchZoomCtrlHold`. `TouchNative` is read only on Windows 7 and is documented as not honoured by the I2C route in the first slice (the route is always translate mode). `TouchFeedback` is not read by the driver (the agent reads it). `SerialTouch` is not read here.

The 9x VxD reads the same names from `HKLM\Software\RDC\WinHid`, and the 3.x enhanced VxD from `RDCHID.INI`, through the settings path record 0001, 12.2, names; the name list is shared with the NT driver (one table in `src/include`).
The 9x INF writes four little-endian bytes as REG_BINARY with AddReg flag
1. The VxD also accepts four-byte REG_DWORD values. The 9x host checks
both registry types, rejects a short value, and checks the INF entries
against the host's settings table.

### 21.4 The 9x VxD module

The module of the I2C pointer code (`src/core/i2chid/dos9x/i2c.c`, hosted in the winhid VxD) gets the same step: after the descriptor read, a touch screen or pen collection starts the host in place of `hid_mouse_new` and its output goes through the module's absolute pointer delivery. Section 5.4 records the Windows 98 in-box absolute pointer result. The VxD route uses its own pointer service. The modifier and key output goes through the VxD's keyboard service (the same one `hidkbd` is to use, Phase 4.1); where that service is not present yet, the host's keyboard output is dropped and the gestures that need it (pinch zoom's Ctrl, the three and four finger actions) are listed as not served in `docs/using/`, as record 0001 does for any gap. Order: NT first, then 95 to Me; the 3.x enhanced mode part follows the 9x part.

### 21.5 The QEMU I2C touch model

QEMU has no I2C HID touch screen. The model is a new kind `mtouch` of `i2c_hid_dev.c` (`src/nt/i2chid/test/qemu`, beside the existing kinds) and follows the HID over I2C specification (descriptor register, report descriptor, input, command and data registers, SET_POWER, RESET, GET_REPORT and SET_REPORT for the feature reports). Its GPIO output `irq` signals unread input and reset completion on boards that wire it. Hosts can poll the input register when the line is unwired. An empty poll returns FFFFh by default; the property `empty-poll=0` makes the model answer an empty poll with 0000h, as some devices do, so that the hosts' handling of a zero length read is exercised. A completed RESET returns 0000h. A host treats a zero length input read as reset completion only while a reset it started is pending (or, on a board that wires the line, while the line is asserted and a reset is pending); at any other time a zero length read is an empty poll and changes nothing. Its report descriptor is a Windows 8 multitouch screen as the public Windows Precision Touch documentation lays it out: a Touch Screen application collection, five contacts per report in hybrid mode (one finger per report, with Contact Count) or parallel mode (selected by the property), Contact Identifier, Tip Switch, Confidence, X and Y on 0 to 4095 or 0 to 32767 (the property), Scan Time, Contact Count, Contact Count Maximum as a feature report, the Device Mode feature report (Input Mode), and a mouse collection for the device's mouse mode (so the switch of 21.1 is read). A second kind `mpen` adds a Pen collection (tip, barrel, in range, X, Y, pressure). The model takes finger positions and the tip from QEMU's absolute pointer input and scripted frames over its properties and QMP, for the gesture scripts; it is GPL-2.0-or-later like `i2c_hid_dev.c`. Input Mode 1 supplies one touch contact. The scripted pen and absolute pen input use report 5 in mode 2. No vendor descriptor or firmware is used.

### 21.6 Tests and gates

- Host: `touchhost.c` has its own host suite in `src/core/touch/test/host`, run by `build.sh`: a parsed multitouch descriptor, hybrid and parallel reports, tap, drag, hold, two-finger scroll and pinch, a three finger tap, the keyboard output of Ctrl for the pinch and of the combinations, the mode switch failing, the lift and the removal while a button is down. A new decoder has altered copies of itself that the suite must catch (a changed bit offset, a swapped axis, a wrong report id, an off-by-one count), listed in the test and each reported as caught.
- NT host suite (`src/nt/test/hosttest.py`): `thidin` and the I2C start and power tests are extended so that a touch descriptor starts the host and a failing mode switch falls back to `DigiReport`.
- 9x: `src/vxd/test` (the module and link checks) and `src/core/i2chid/dos9x/test`.
- Guests: the readings of record 0002, section 11.2, I2C row: NT 4.0, 3.51, 95, 98 SE, Me, 2000, XP, 7 (and 3.1 enhanced after the 9x part), each the gesture script of the USB readings against the model, recorded in `docs/testing/` as emulator readings.

A screen or pen without a mouse collection can use the host without a
Device Mode feature. A device with both collections still requires a
mode switch. A temporary I2C failure during the NT switch defers start.
A reset completion releases the host's input and repeats the mode
switch if required. On NT, I2C_NOT_READY defers the mode write to the
next service pass. The initial attempt counts toward an eight-pass
limit. Other errors or reaching the limit without success switch to the
legacy pointer. The 9x bus returns a generic error, so a failed write
switches to the legacy pointer immediately. A different collection takes
over when its frame has a contact. Pen hover counts as a contact, and
an empty or palm-only screen frame leaves the pen's stroke intact. The
current collection still receives its own empty frames to release input.
The host tests cover pen hover taking over a touch gesture, a pen stroke
across empty and palm-only frames, and the pen's own lift, along with
both ownership paths, reset recovery and failure.

On NT the touch engine collects its pointer and key events under the
global lock and delivers them in order after releasing it. Legacy NT
uses the poll DPC to wake the worker when the engine needs a tick, so
reports, ticks and resets can deliver in engine order on the worker.
The NT host tests observe the lock state in the output callbacks and
check the order of key and pointer events.

### 21.7 User-visible strings (approved by the maintainers)

No new Device Manager name (the I2C devices keep `HID over I2C Device (RDC)`) and no new installer line (section 12's `Touch screens and pens (USB, I2C and serial)` covers this route). One log line, not shown in a window: `i2c: %s: touch screen (%u contacts), engine host`. The Info page, when it lists a route, uses `I2C touch screen` and `I2C pen` as the route names. The maintainers approved all three.

### 21.8 What stays open

The absolute pointer on 98 and Me (5.4) for the in-box path; real hardware on the P14s (16.2) confirms the descriptor handling but is not the gate; the serial and USB routes are other slices.

## 22. Amendment: collection devices left by an earlier driver

**Defect read in guests.** A touch device that Windows first bound to its in-box HID driver gets collection devices (`HID\VID_x&PID_y&COLnn\...`) made for the device's own descriptor. When RDCTOUCH.SYS then binds in translate mode it presents the descriptor of 5.3, whose collections 1 and 2 (absolute mouse, keyboard) are not what the device's own collections 1 and 2 were. The HID class names the collection devices from the bus device id, so the new collections get the same instance paths and Windows XP, Vista and 7 keep the old devices with their old function: collections 1 and 2 stay "HID-compliant device" with no driver, and reports 1 and 2 reach nothing. Windows 2000 makes new devices and is not affected. Reporting another product id from the minidriver (`IOCTL_HID_GET_DEVICE_ATTRIBUTES`) was tried on Windows XP: applications saw the other id, the collection devices kept the old names, and nothing changed. A minidriver cannot name its collection devices, so there is no driver-side fix. Windows 7 starts in native mode (`TouchNativeAuto`), so switching to translate there, or back, hits the same defect: collection 1 stays a touch device with no mouse function and collection 2 stays the input configuration device until the removal of step 1 is done for the new mode.

**Decision (recommended option taken; maintainers may change it).**

1. The installer and the settings client, whenever they bind RDCTOUCH.SYS to a device, change its mode (`TouchNative`) or remove the driver, remove the device's collection devices (present or not present, instance ids beginning `HID\VID_x&PID_y&COL`, or `HID\VID_x&PID_y&MI_nn&COL` when the bound id names a function: the prefix is derived from the bound id as record 0030, section 9, item 3 says) with `DIF_REMOVE`, then re-enumerate the USB device (`CM_Reenumerate_DevNode` on its device node), so the collections install again for the descriptor the driver presents now. For a change of `TouchNative` the order is: restart the device first (it takes the new mode when it starts), then remove the collection devices and re-enumerate. The removal is scoped to the device instance it works on: collection devices are matched to their USB device by its `ParentIdPrefix`, present or not, and every USB device with children removed is re-enumerated, so two identical devices on two ports are each handled. The installer waits for pending device installs to finish before it lists the collections (`CMP_WaitNoPendingInstallEvents`, Windows XP and later) and reports a removal that needs a restart. The x86 helper cannot install or remove devices on x64 Windows. The reference helper's exit code is 0 (all steps worked), 1 (a step failed, including a device list that ended early, a `ParentIdPrefix` that cannot be read or a device with no collection of its own, for which the manual step is reported), 2 (bad call) or 3 (all worked, a restart is needed); the installer treats 3 as success with a restart owed. The same is done for the pen id. The installer and the settings client owe these steps in their own slices. They are written in `src/wdm/test/guest/tdevinst.c`, which is the reference the installer takes them from (the guest reading uses that program).
2. A user who updates the driver by hand in Device Manager, or switches `TouchNative` outside the client, does the manual step: in Device Manager, show hidden devices, uninstall every "HID-compliant device" and "HID-compliant mouse" under the touch device, then unplug and replug the device (or Scan for hardware changes). Hidden devices show only when `DEVMGR_SHOW_NONPRESENT_DEVICES=1` is set in the environment of Device Manager; other collection names appear ("HID Keyboard Device", "Microsoft Input Configuration Device"), so identify them by their `HID\VID_x&PID_y&COLnn` id. With identical panels, match the prefix after the last backslash to the target USB device's ParentIdPrefix as in step 1.
3. The report 1 range follows 5.3 (0 to 32767): Windows XP put the pointer at twice the commanded position with 0 to 65535. This changes F1 of 7.2: rdc-usb-function-drivers reads the range from the descriptor (its `ScaleAbs` scales a field's own minimum and maximum to 0 to 65535), so its code needs no change, and what it owes is a check: a pointer report of the 5.3 descriptor (logical maximum 32767 as `26 FF 7F`) at its maximum reaches `mouclass` and the 95 pointer path as 65535.

**Decision of the maintainers: (a), no co-installer for now.** The question was whether a co-installer on the INF performs step 1 when Windows installs the driver through its own paths (Plug and Play found-new-hardware, Windows Update, Device Manager update), so that no manual step exists. Options: (a) no co-installer, installer and client only (this record's choice for now; smallest, but the manual step stays for hand updates); (b) a co-installer DLL named in the INF's `CoInstallers32` that does step 1 at `DIF_INSTALLDEVICE` completion (removes the manual step on 2000 to Vista; Windows 7 and later x64 need it signed; one more binary); (c) both. The maintainers chose (a): the installer and the settings client remove the children, and the manual step stays documented for hand updates.

## 23. Amendment: the control device of RDCTOUCH.SYS (slice T2)

This section specifies the control path in section 6.4 for 98 to 7 and replaces the per-instance interface of record 0001, 12.4, for this one driver. The request block of record 0001, 12.4, stays.

### 23.1 Why one control device and not a device interface

`HidRegisterMinidriver` gives the class the minidriver's dispatch table: the class answers `IRP_MJ_CREATE`, `IRP_MJ_CLOSE` and `IRP_MJ_DEVICE_CONTROL` for every device object of the driver. A device interface registered on the device's PDO opens the stack whose top is the class's own device object, so the request reaches the class, not the minidriver. A minidriver therefore cannot answer its own interface. The way that is left within WDM 1.0 is a device object of the minidriver's own that the class does not know:

- `RDCTOUCH.SYS` makes one named control device, `\Device\RdcTouch0`, `\Device\RdcTouch1`, and so on, with the symbolic link `\DosDevices\RdcTouch` (Win32 `\\.\RdcTouch`), on every system: 98 first edition to 7 natively, and 95 and NT 3.1 to 4.0 hosted (section 6.4's rows for those systems are met by the same device; on 95 the client reaches it through rdc-winwdm's gateway, which is T7's).
- After `HidRegisterMinidriver` returns, `DriverEntry` keeps every one of the class's entries (`IRP_MJ_CREATE` to `IRP_MJ_MAXIMUM_FUNCTION`) and puts one router in their place. The router handles the native anchor first (section 6.3). It recognizes the control device by its device type (8D42h) and passes every request on a HID class device object, unchanged, to the class's entry it kept; a missing class entry (none set) completes the request with `STATUS_INVALID_DEVICE_REQUEST`, which is what the I/O manager's default gives. On the control device it serves `IRP_MJ_CREATE`, `IRP_MJ_CLOSE`, `IRP_MJ_CLEANUP` and `IRP_MJ_DEVICE_CONTROL`, completes `IRP_MJ_PNP` with its status unchanged, starts the next power IRP and completes `IRP_MJ_POWER`, and refuses every other request with `STATUS_INVALID_DEVICE_REQUEST`; no request on the control device reaches the class, which has no extension for it.
- The control device is made when the first touch device is added and deleted when the last one is removed (`IRP_MN_REMOVE_DEVICE`). The name counter never reuses a name during one driver load, so a handle held across replug cannot prevent the link from reaching the new object. A failure to make it is logged once and does not fail the touch device: the device works, and only the control path is missing (the vendor collection stays where it is offered).
- It is not exclusive: several programs (the client, the agent) may open it at once. It is made with `FILE_DEVICE_SECURE_OPEN`, and an open of a name below it (a non-empty file name) is refused.
- **Who may change what** (record 0006's NT rule: a standard user may read, a change needs an administrator). The 98 first edition surface has no access-check routine (`SeAccessCheck`, `SeSinglePrivilegeCheck`), and the compatibility image must load on 98, so that image does not check the caller. Instead no caller changes a setting or the level from a buffer, on any path: the command function and the vendor feature report F1h refuse `TWC_SETCFG` and `TWC_LOG` with `STATUS_ACCESS_DENIED`. A setting is changed by writing it in the driver's `Parameters` key, which on NT only administrators may write (the registry's own access check), and then asking the driver to read it again (`TWC_RELOAD`, or Set level for `DebugLevel`, task 5t.11). On the compatibility image, any user may therefore read the state and the settings, ask the driver to read again what an administrator wrote, and use the calibration lease and commit calls of record 0013. Both command transports refuse the retired `TWC_CALIB_ON` and `TWC_CALIB_OFF` operations. On 98 and Me the registry has no access control, so any user can change the touch settings there, as with every 9x setting.

For the native NT images, the control device follows record 0008,
section 5.3. RDCTOUCH builds the descriptor and sets its DACL on the
device before linking it, as the USB WDM images do. If security cannot
be set, it deletes the device and uses the existing creation failure
path. Create refuses a relative name with STATUS_OBJECT_NAME_NOT_FOUND.
Set level and Command (811h) require the write-open mark from the create
check. Create maps the generic bits in AccessState->OriginalDesiredAccess
for both user and kernel opens. This is hardening, not the repair of a
fault seen on Windows: ReactOS 0.4.16 (ntoskrnl/io/iomgr/file.c) can
reduce SecurityContext->DesiredAccess to the access it has yet to grant,
and a check of that field would then refuse or fail to mark an
administrator's write open. On Windows NT 4.0 SP1 and Windows XP SP3 the
same check on DesiredAccess, read in this repository's NT control driver,
refused no administrator write. A kernel open
without an access state uses SecurityContext->DesiredAccess. The read
codes remain available on a read-only open. The separate
x86 WDM 1.0 compatibility build keeps the preceding rule.

### 23.2 The devices behind it

The driver keeps a table of up to eight touch devices (the slots), filled at `AddDevice` and emptied at removal, under one driver-wide spin lock. A request names a device by its index: the n-th present device in slot order, counted from 0. A request holds the device's rundown count (the one stop and removal already wait for) while it runs, so a device being removed is not touched after its removal has waited; a device whose removal has begun is not found. Stop closes admission and empties the slot together for surprise removal or removal, holding the slot lock before the device lock. A ninth device works but has no index; it is logged once.

### 23.3 The functions

`DeviceIoControl` codes: device type 8D42h, `METHOD_BUFFERED`, functions from 810h (800h to 80Fh are record 0006's functions, which slice 5t.11 adds to this device with the codes of `src/include/rdchctl.h`). The codes are `RDCHCTL_TOUCH_810` to `RDCHCTL_TOUCH_813` in `src/include/rdchctl.h` (record 0007, section 8.4), shared with RDCHID.VXD; the request block is in `src/include/rdctctl.h`.

| Function | Code | Access | In | Out |
|---|---|---|---|---|
| 810h Get info | `8D422040h` | any | header | header, then `struct tw_info` |
| 811h Command | `8D42A044h` | write | header, then `struct tw_cmd` | header (with `struct tw_cmd` for `TWC_GETCFG`) |
| 812h Get contacts | `8D422048h` | any | header | header, then `struct tw_touch` |
| 813h Get config | `8D42204Ch` | any | header | header, then `struct tw_cmd` with `TWC_GETCFG` and the settings in use |

The header is four little-endian dwords: the size of the header (16), the version of the layout (1), the device index, and the result (0 on success). `tw_info.ndev` on 810h gives the number of present control slots. To enumerate, try indices 0 through 7 in order, skip `STATUS_DEVICE_NOT_READY` (zero output bytes), and stop at `STATUS_NO_SUCH_DEVICE`, which marks an index past the last present device. The vendor collection belongs to one device, so F0h always reports `ndev` as 1. The remaining Get info fields, Command and Get contacts do what the vendor collection's feature reports F0h, F1h and F2h do, by the same code in the driver, with the refusals of 23.1: the feature path and the control path call one function each. Command and F1h refuse unknown opcodes with `STATUS_NOT_SUPPORTED` before changing state or logging. `TWC_MARK` remains a diagnostic marker. Command and F1h serialize each device's registry read and apply for `TWC_RELOAD` at PASSIVE_LEVEL. Both paths check reader readiness under the device lock that protects
each snapshot (Get info, Get contacts and Get config) and each admitted
command (calibration, marker and reload). Reload checks when it applies
the registry reading. If readiness was lost, the request returns
`STATUS_DEVICE_NOT_READY` with zero bytes. A missing Parameters key or value supplies defaults.
Any other read or open failure returns that status without applying the
reading. A wrong header size or version, a short buffer, or an index with no device is refused (`STATUS_INVALID_PARAMETER`, `STATUS_BUFFER_TOO_SMALL`, `STATUS_NO_SUCH_DEVICE`) with nothing changed. A listed device answers `STATUS_DEVICE_NOT_READY` before start, after stop, while powered down, while the reader is halted, or while recovery is pending. A failure reaches the caller as `DeviceIoControl`'s error code (the system does not copy a buffered answer back on an error, so the driver leaves the entire system buffer untouched and returns zero output bytes on failure).

### 23.4 What stays

The vendor collection (Usage Page FF54h, reports F0h to F2h) stays as section 6.2 has it, in translate mode and in native mode where its report ids are free. No user-visible string is added (the device name is not shown by Windows; the log lines are not user-visible text). Native suppression for TouchEnable and calibration follows section 24.1. It applies only to decoded touch screen, pen, touch pad and mouse reports. All other collections, including keyboards, continue forwarding reports.

### 23.5 Tests

Host: the stubbed-kernel harness (`src/wdm/test/trdclife.c`, or a new harness beside it) drives `DriverEntry` with a stub `HidRegisterMinidriver` that sets class entries, and checks (with the class entries set at registration, as Windows' class and the stand-in `HIDCLASS.SYS` of rdc-usb-function-drivers both do; the stand-in sets them on NT for its keyboard and pointer port devices, which must still reach them): the control device and its link are made at the first add and deleted at the last removal; a request on a class device reaches the class's entry unchanged and one on the control device does not; each function's answer for a device matches the feature report's for the same state, with the documented Get info device counts checked with two devices; the codes' access bits; every refusal of 23.3 with nothing changed; a request that holds a device delays its removal until it ends, and a device whose removal has begun is not found; a failure to make the control device leaves the touch device started. Each new check fails on the driver before this slice.

Guest (owed, in the T2 batch): on every system running this leg, the guest
probe opens `\\.\RdcTouch`, runs the control leg in translate mode
(TouchNative 2), reads info and requires a nonzero contact sample during
a held touch. It uses `ctlset` to write TouchHold to the registry and send
`TWC_RELOAD` through Command. With TouchHold disabled, polled contact
duration must reach the configured threshold during the stationary
contact that produces the left-button down and up. With TouchHold enabled,
the hold must produce a right-button down and up. The device is removed
and added again with the probe's handle open and closed. Before the
closed-handle unplug, the probe must open the control device, validate the
version reply and close the handle. A failed check ends that reading
without asking for an unplug.

## 24. Amendment: troubleshooting information in RDCTOUCH.SYS (task 5t.11)

Record 0006 applies on the control path of section 23. The image keeps a
16 KB ring and a 2 KB start head in static non-paged data. Nothing is
allocated per line. The head stops at its first line that does not fit.
DriverEntry reads the DebugLevel DWORD from Parameters on the NT and hosted
paths. On 98 and Me the device start reads DebugLevel as described in 25.2.
The default is 1.
Values above 2 are refused and leave the default. Set level (804h)
accepts a requested level of 0 to 2 and returns STATUS_INVALID_PARAMETER
for other levels. At PASSIVE_LEVEL the driver reads DebugLevel from the
service or hosted Parameters key, or from the first touch device's
Parameters key on 98 and Me (25.2). If the value is 0 to 2 and equals the
request, the driver applies it at once and returns STATUS_SUCCESS. Otherwise
it returns STATUS_ACCESS_DENIED and keeps its live level. LEVEL_READ
reports the DWORD just read, including a mismatched or out-of-range
value, or FFFFFFFFh if it was absent or unreadable. The client
writes DebugLevel as a REG_DWORD before calling Set level. On NT this
requires an administrator and uses
`HKLM\SYSTEM\CurrentControlSet\Services\RDCTOUCH\Parameters`. On 98 the
client uses the supplied full `Parameters` key path relative to HKLM, as
ctlset does. For 98 and Me this is the first touch device's driver key
with its Parameters subkey. The level readback asks Get log for its
64-byte header and accepts the header's BYTES as the full required size
(record 0006, section 8), and checks both LEVEL and LEVEL_READ.
Full diagnostic and log reads require BYTES to match the returned size.
Windows 98 and Me have no registry ACL, so any program can set
DebugLevel to 2 and enable logging of pointer and touch reports.
The log omits key data at every level.
Each accepted line is also copied to DbgPrint (0006, 3.3).
The driver uses the touch core's small tw_fmt formatter.

- Level 1: minidriver registration and failure, device added, control
  creation failure and slot exhaustion, configuration failed, USB IDs
  and descriptor/collection/mode summary, vendor collection omitted,
  Device Mode failed, invalid native report, reader halted, lower-driver
  start failure, no memory, unsupported touch collection, invalid report
  descriptor, over-page read, worker thread not created, device gone
  during input setup, device gone,
  settings changed. Also (draft):
  `refused-start capture %s failed, status %8x`.
- Level 2: Device Mode first-write retry and successful result, Contact
  Count Maximum, detection evidence, test window ready, per-report
  pointer and touch lines, and engine lines for multi-finger swipe and
  tap, zoom distance and steps, scroll and wheel
  deltas, tap and double tap, hold and hold time, right-click hold and
  two-finger tap, drag start/end, pad tap and pad two-finger tap. Omit
  action codes from multi-finger lines and modifier names from zoom.
  The engine's keyboard output is logged only as
  a count. Level 0 admits no lines.

At the decision, at PASSIVE_LEVEL, the driver writes RdcHidRefusal
(REG_BINARY) using the version 1 rdchdiag.h layout, RDCH_DRV_TOUCH and
RDCH_FN_USB_TOUCH. It opens the device's driver key with
IoOpenDeviceRegistryKey and PLUGPLAY_REGKEY_DRIVER and writes with
ZwSetValueKey. Both imports are registered by ntkern.vxd on Windows 98
first edition. A per-device synchronization event serializes the registry
and in-memory refusal updates at PASSIVE_LEVEL. A device seeds its attempt
count from the saved refusal once. Further refusals advance the live count
even if the registry write fails. A clear resets the live count and
ends seeding even if the saved record could not be read. The reader signals its
worker to write a refusal when a retryable read or recovery error
reaches the three-failure limit. At the halt, the driver detaches pending
HID reads under the reader lock and completes them as disconnected after
unlocking. It discards buffered input and incomplete frames, and queues
releases for translated buttons and keys that had reached HID class.
A D0 that reopens the queue before those completions leaves new reads
for the resumed reader. HID reads stay queued through reprogramming
and pending pipe resets. Feature requests return STATUS_DEVICE_NOT_READY
while recovery is pending. Releases precede new translated input. The
reader also stops and completes pending HID reads as disconnected when
the interrupt IRP returns
STATUS_DEVICE_NOT_CONNECTED, STATUS_NO_SUCH_DEVICE or STATUS_DELETE_PENDING,
or when the URB returns USBD_STATUS_DEVICE_GONE. These statuses latch the
device as gone until the next start. A STATUS_CANCELLED or USBD_STATUS_CANCELED
completion without a driver-initiated cancel counts as a read failure
and retries after 100 ms without resetting the pipe. Three consecutive
such cancellations stop the reader and complete pending HID reads as
disconnected. At three failures, a mix of cancellations and other
failures halts with reason 99. A successful read clears the counts. Successful D0 recovery
re-arms the reader after cancellations. A definite gone status keeps it
stopped until the next start. The three-failure decision publishes
STOPPED with reason 99 under the device lock, then the diagnostics lock.
Definite removal publishes STOPPED with reason 0 in the same order and
keeps that evidence for the rest of the start. Recovery, reload and Stop
check for removal under the device lock before publishing. The worker
still writes and logs the refusal decided at the three-failure halt.
Cancellation exhaustion closes read admission while the device remains
powered and connected. Stop closes read admission and the configuration
gate and performs the worker wait in section 6. It also waits for rundown
and lower power completions before deciding whether to unconfigure.
An orderly Stop on a connected device whose last confirmed power state
is D0 sends the NULL select-configuration URB for an owned configuration.
A failed power-down leaves D0 confirmed. Definite removal is latched even
during Stop. It and surprise removal skip that URB.
Definite removal and cancellation exhaustion both log level 1
"interrupt reader stopped: device gone (%x)" (draft), with the status
that caused the stop. List devices shows STOPPED with reason 0 at the
halt. Successful D0 recovery after cancellation exhaustion restores
the current running state. Neither condition creates a refusal in the registry
or memory or emits a reader halted line. A start that reaches full service
writes the cleared record only where the value holds a refusal.
A machine where nothing was refused sees no write. A failed key open,
query or clear write leaves the registry state unconfirmed. The driver
drops the live refusal when the device serves and retries the
unconfirmed clear on the next successful start or recovery. Get diagnostics
carries up to eight current refusals for devices still attached to this
load of the driver. A new start renews the per-device, per-reason log
allowance, including in fallback, regardless of the saved refusal
(record 0006, 3.5). Clearing a live refusal during recovery leaves the
allowance used for that start. Remove drops the live slot and releases
its allowance.
The per-device registry record survives removal and unload. The T6/T8
installer removes the value on uninstall.

| Reason | Step | Decision and detail |
|---|---|---|
| 1 | Setting | TouchEnable is zero. DETAIL is 29, DETAIL2 is 0, and VALUES contains (29, 0). |
| 50 | Identify | Not a touch collection. DETAIL and DETAIL2 carry usage page and usage when known. |
| 51 | Protocol | Device Mode not set, FALLBACK. DETAIL is the report ID. |
| 60 | System | Driver below refused the start. |
| 63 | System | No memory. |
| 99 | Other | DETAIL 1 means the configuration stage failed while reading or validating descriptors or selecting the configuration. DETAIL 2 means an unreadable or invalid report descriptor. DETAIL 3 means a read length above one page. DETAIL 4 means the reader halted after three failures. DETAIL 5 means "worker thread not created". A thread creation failure with STATUS_INSUFFICIENT_RESOURCES uses reason 63. DETAIL 6 means "device disconnected during input setup" (draft), with STATUS_DEVICE_NOT_CONNECTED. DETAIL 7 means "profile not served by this driver yet" (draft): the row of the profile table for the function names a transport, decoder, start program or quirk this build does not have (record 0030, section 4). DETAIL 8 means "start program failed" (draft): a required step of the profile's start program failed (record 0030, section 4.4). |

The refusal carries NTSTATUS, uptime, driver version, the consecutive
attempt count, USB VID and PID in HID_IDS (PID in the high half), and
bcdHID in HID_VERSION when the HID descriptor was read. PNP_HID is empty. VALUES uses the existing
protocol pair with RDCH_PROTOCOL_USB_TOUCH for Device Mode and reader
failures. Device Mode records elapsed time and the combined request and
retry wait limit. TouchEnable, shared by every touch path, has code 29,
and there are no others. A transient read failure leaves the saved
refusal untouched. Attempts accumulate in memory and are added to the
saved count when it can be read.

AddDevice publishes evidence with FUNCTION USB touch, PROTOCOL
RDCH_PROTOCOL_USB_TOUCH and ROUTE USB. The entry uses STOPPED with reason
0 until Start publishes its result, because the format has no state for
a device awaiting its first start. Firmware IDs and descriptor length
are unknown until the driver reads them. The start result adds
multitouch, hybrid and
pen CAPS, CONTACTS, BUTTONS, and logical ranges. FW1 holds VID and PID
as in HID_IDS, FW2 bcdDevice and FW3 the report descriptor length. MODEL
uses the IDs, for example "USB touch screen 04F3:2D4A" (draft), with no
USB device strings. Start, a reload that changes TouchEnable, and recovery
publish DECLINED with reason SETTING when TouchEnable is zero. Enabling
the device restores its current served or fallback evidence. Start and a
reload that switches TouchEnable off write the setting refusal (reason 1).
A reader halt while disabled is logged and shown in the device evidence
while the setting refusal remains current. Start, successful input recovery
and reload retry a failed key open, query or write for the active setting
refusal. A retry uses the same attempt, with the saved count included once
it can be read. After a successful save, a subsequent stop and start
while disabled records a fresh time and attempt. Unchanged reload and
recovery keep the saved record.

Enabling clears the setting refusal if the device serves in full. If the
device returns to fallback, it records the last Device Mode failure and
its original status and wait details. As in record 0006, section 4,
the count is consecutive refusals for the device. Restoring the fallback
record uses the current count without adding another attempt because
enabling did not try Device Mode again. Final removal drops the entry,
making room for later devices in the same load.

The control device of section 23.1 uses type 8D42h and METHOD_BUFFERED.
Its functions are 800h Get version, 801h Get diagnostics, 802h Get log,
803h List devices, 804h
Set level (write access) and 805h Get snapshot. Get snapshot returns the
bounded RHSN answer of record 0016 for the index from List devices.
Index FFFFFFFFh returns driver scope, including the last refused start
when one was captured. A buffer that fits only the header receives the
size needed for the complete answer.

Get version returns 0100h in the first DWORD and
RDCHCAP_VALID, RDCHCAP_USB_TOUCH, RDCHCAP_GET_LOG,
RDCHCAP_GET_DIAGNOSTICS, RDCHCAP_LIST_DEVICES, RDCHCAP_SET_LEVEL,
RDCHCAP_TOUCH_FUNCTIONS, RDCHCAP_STATUS, RDCHCAP_GET_SNAPSHOT and
RDCHCAP_SNAPSHOT_DETAIL in the second DWORD. Buffers of 8 to 11 bytes
receive those two DWORDs. Buffers of 12 bytes or more also receive
RDCH_DRV_TOUCH in the third DWORD. Smaller buffers return
STATUS_BUFFER_TOO_SMALL. Diagnostic copies hold the slot lock across
control-object validation and the copy, with the diagnostics lock inside
it. Set level uses the same named-device security as Command in section 23
and validates the issuing object again under the slot lock when applying
the registry value. The 810h to 813h functions stay as
in that section. The INF writes DebugLevel 1. The USB
touch guide documents it and lists RdcHidRefusal among the values the
driver writes itself.

Host cases cover all levels, wrap and head retention, keyboard privacy,
short and full answers, refusal and clear decisions, and device evidence.
The reader cases cover definite unplug statuses, cancellation retry and
exhaustion, an orderly Stop after exhaustion before D0, and D0 recovery.
They check the read and feature gates, stale native and translated
reports, translated releases, and device evidence at the halt and after
recovery. The refusal cases retry a failed clear write, and the replug
case verifies that evidence still lists a replacement after more
attachments than the table can hold. Stop cases complete a power-down
successfully or unsuccessfully at rundown and
report definite removal during cancellation. They also cover D0 arriving
after the three-failure halt and before the old reads complete. The
refusal replug case uses a new extension while another device keeps the
driver loaded. In the guest replug leg, COM1 records both the old
handle's disconnected errors and a fresh probe while the old handle is
still open. The probe requires a 12-byte Get version reply with version
0100h, the capability word above and RDCH_DRV_TOUCH on the old handle
before asking for the unplug. It waits for Get version on that handle
to return a disconnected error before asking for the plug. With both
handles open after the plug, Get version must succeed on the fresh handle
and still report disconnection on the old one. After closing both handles,
the second unplug must
make the control device unavailable to new opens. The leg then requests
the plug and requires a working control poll on a newly opened handle.
The refusal cases also cover worker creation
failure, the registry gate and reuse of the query buffer for the write.
Altered copies exercise the filter, keyboard privacy, unplug,
three-DWORD version and gesture timer checks. In the guest diagnostics
leg, the probe marks the touch device after the gesture window opens at
level 2. The mark command checks that a marker for the device was
appended to the log. The reply must report live level 2 and List devices
must show the touch device served or in fallback. Its log must contain
a tap after that device's last window marker.

At load, a missing or unreadable DebugLevel gives LEVEL_READ FFFFFFFFh
and live level 1 (record 0006, 8.2). The held-contact leg requests the
gesture at the probe's `ready` line, waits for its result and requires a
newly down ID in consecutive samples spanning at least 500 ms.

| Place | Draft wording |
|---|---|
| Held control poll readiness | `ready` |
| Held control poll exit | `E0 EXIT ctlheld n` |
| Diagnostic level restore exit | `E0 EXIT level1 n` |

The guest level command checks both LEVEL and LEVEL_READ in the log
header after Set level succeeds.

### 24.1 Power, stop and removal order

Device power requests, the reader's recovery and the USB configuration have
one owner at a time. The rules replace the separate conditions earlier in
this section wherever they differ.

Terms. A power request is a device IRP_MN_SET_POWER. The power queue holds
the requests this driver has accepted and not yet sent down, in arrival
order. A request is below from just before PoCallDriver until its
completion routine runs. The last confirmed state is D0 after the driver
below completes START_DEVICE or a D0 request successfully. It is not D0
after a lower state succeeds. A failed request leaves it unchanged.
Recovery is the worker's reprogramming of the input mode. The
configuration gate is closed while Start or Stop owns the configuration.

Rules.

1. While the reader runs, power requests go down one at a time, in arrival
   order. A D0 request that finds the queue empty, nothing below and the
   last confirmed state outside D0 goes down in the caller's context.
   Admission is already closed and the interrupt read is idle. Every
   other request is marked pending and queued, including a repeat D0.
   The worker sends it at PASSIVE_LEVEL once nothing is below and the
   interrupt read is idle.
2. Queueing a request closes admission. A repeat D0 uses the same
   quiescing as a request to leave D0 (Windows 98 DDK, "Handling Device
   Power-Down IRPs," last paragraph). Admission reopens only in the
   completion of a power request, when the last confirmed state is D0, the
   queue is empty, nothing is below, the device is not stopping and it has
   not been found gone. Read completions still count failures and foreign
   cancellations, or clear their counts on success, while admission is
   closed. An interrupt submission that fails for lack of memory still
   counts and owes the same 100 ms retry delay while admission is closed,
   provided the reader still accepts input. The deadline is 100 ms after
   the failure, counted from the last clock tick as KeSetTimer does, so
   it can come up to one tick early. A reader DPC that runs early arms the timer for the
   remainder. Only a reader DPC at or after the deadline or a successful
   D0 clears the owed delay. A failed power-down leaves the reset to the
   reader DPC while a retry delay is owed. A successful read clears the
   counts even if the worker has claimed it for cancellation. Other
   results of a claimed read leave
   the counts alone. A stopped, halted or gone reader, or a reader waiting
   for recovery, also leaves the counts alone.
   Reports from the running reader still enter the decoder, engine and
   queue while power admission is closed. HID class delivery and engine
   timer rearming wait until admission reopens.
3. Recovery is owed after a successful D0 and after a pipe error. A read
   completion is classified once as gone, cancelled, successful, a pipe
   error, or another failure. A foreign cancellation takes the plain
   retry path even if the URB reports a stall. A pipe error on a worker-
   claimed read still latches recovery while admission is closed, unless
   the device is stopping. The worker owns recovery.
   Only a worker pass that has ended clears it, and only if no new recovery
   became owed during that pass. Before admitting each URB and before the
   Device Mode retry wait, the worker checks under the device lock that
   the device is neither stopping nor gone. If either condition is set,
   it ends the pass with recovery still owed and publishes no refusal or
   evidence for that pass. The pass has ended once its last USB request
   has completed and the stop check after it has passed. It may then write
   or clear the refusal it decided if Stop begins, because that decision
   is still valid. Stop performs the worker wait in section 6 before
   setting the evidence to STOPPED. Start does not use those worker checks.
   Start clears recovery because
   Start programs the device itself. A failed pipe reset counts as a
   reader failure even when power admission has closed. A definite removal
   status from the reset or any reprogramming request ends the pass with
   the reader halted and evidence STOPPED with reason 0. It logs the
   disconnect once, without a failure count or refusal. Start keeps its
   refusal rules: a lower START_DEVICE failure is reason 60, a required
   USB configuration or report descriptor request failure is reason 99,
   and a failed Device Mode write follows the retry and fallback rule
   (reason 51). Definite removal from any Start USB request fails Start
   with STATUS_DEVICE_NOT_CONNECTED, including either Device Mode write,
   selective reporting, SET_IDLE and Contact Count Maximum. Other failures
   of optional requests are tolerated. A pass that ends in
   Device Mode fallback does not count, because the device is served. A
   power-down request, successful or
   not, never clears it. While it is owed, the reader, queued reports and
   vendor feature requests wait. A counted recovery failure below the
   halt limit owes a 100 ms delay even while admission is closed. If a
   failed power-down reopens admission with a reset and delay owed, the
   completion arms the timer for what is left of the delay, or queues
   the reader DPC at once if the deadline has passed, and that DPC
   requests the reset. Without a
   delay owed, the completion wakes the worker for recovery. A successful
   D0 discards any leftover owed delay and requests immediate restoration.
   A failure in that restoration can owe a new delay.
4. The configuration gate closes before START_DEVICE goes down for a device
   with no worker, and at the beginning of Stop. While it is closed, every
   power request is queued without waking the worker. The owner of the gate
   waits until nothing is below before it uses or releases the configuration.
   No power request can therefore enter the driver below between the decision
   to unconfigure and the completion of the NULL select-configuration URB.
   The same holds while Start selects and programs the device and while a
   failed Start releases the configuration.
5. Stop sends the NULL select-configuration URB only if this driver owns the
   configuration, the device is connected and not found gone, and the last
   confirmed state is D0. It decides after the worker has ended, the
   rundown count is zero and nothing is below. From successful Start
   through rundown, any synchronous USB request that reports definite
   removal latches it before releasing its submission. It uses the read
   path's halt, disconnect log and pending read completion. Start's own
   USB requests and the unconfigure request return the status to their
   caller. A failed Start uses the same unconfigure decision.
6. A successful Start leaves queued requests with the worker under rules
   1 and 2. After Stop, failed Start or Remove, the owner sends requests
   one by one in queue order without waiting for completion. New arrivals
   join that queue. The owner opens the gate and records removal, if
   applicable, in the lock hold that finds the queue empty. It then
   finishes handling the PnP request.
7. A power request to a stopped device goes down at once in the caller's
   context. It is still counted as below until it completes, so that a later
   Start, Stop or Remove waits for it. After Remove has run down, requests
   pass through without a completion routine or any use of the device
   extension after the call down.
8. A refused completion registration uses the image reference and
   plain routine of section 6.3. All requests still go to the lower
   driver. The Windows 98 DDK, Handling a Device Set-Power IRP (2.3),
   requires device set-power requests to reach the bus. The regular
   power completion starts the next IRP and accounts for the lower
   driver's result. The first refusal emits a level 1 line (draft)

   `rdctouch: completion registration refused; driver image retained`.

The count of requests below is separate from the rundown count, because a
request can arrive while the device is stopped and the rundown count is
zero. It changes only under the device lock, and its event is set under that
lock. The waiter takes the lock once after the wait, so the completion has
left the extension before Remove continues. The gate owner waits for the
worker's current pass and its own synchronous USB requests. The time limit
starts cancellation (two seconds, or three for selecting the configuration).
The wait ends when the driver below completes the request, as the DDK
requires. These waits do not depend on a queued power request, because no
USB request is sent unless the last confirmed state is D0.

The reader allocates its interrupt IRP and records any allocation
failure under the device lock. An immediate DPC or an older timer can
meet a new deadline after failed D0 recovery. The host cases exercise the
competing allocation, failed power-down with a retry armed, a later
deadline after repeated D0, and completion fallback across PnP, USB and
power requests.

The probe reads TouchHoldTime when checking a request to enable
TouchHold. A stored value of zero gives an effective hold setting of
zero and prints this draft line before reporting the observed setting.

`TouchHoldTime is zero and switches off press-and-hold.`

| Event | Reader running | Recovery owed or running | Start or Stop owns the gate | Stopped | Removed |
|---|---|---|---|---|---|
| Query device or system power, system set power | Pass through. No state changes. | Same | Same | Same | Same |
| Set D0, last confirmed state D0 | Close admission, queue, worker makes the read idle and sends. | Same. The current pass ends first. | Queue | Send, counted | Pass |
| Set D0, last confirmed state outside D0 | Send in the caller's context if nothing is queued or below. Otherwise queue behind it. Success makes recovery owed and wakes the worker. | Same. Success makes another pass owed. | Queue | Send, counted | Pass |
| Set D1 to D3 | Close admission, queue, worker makes the read idle and sends | Same. The current pass ends first and recovery stays owed if it had not started. | Queue | Send, counted | Pass |
| D1 to D3 succeeds | Admission stays closed until a D0 succeeds | Same. Recovery stays owed. | Confirmed state is not D0: the owner sends no unconfigure request | Confirmed state recorded | None |
| D1 to D3 fails | Admission reopens, the reader resumes | Admission reopens, the worker runs the recovery, then resumes the reader | Confirmed state stays D0: the owner unconfigures | Confirmed state unchanged | None |
| D0 fails | Admission reopens only if the last confirmed state is D0 | Same. Recovery stays as it was. | Confirmed state unchanged | Same | None |
| Definite removal status on the read | Latch gone, halt. Later power requests still follow rule 1 but never reopen admission. | Same. The worker ends the recovery without USB requests. | Latch gone, no unconfigure request | Not possible: no read | None |
| START_DEVICE again without a stop | Pass down, keep all state | Same | Not possible: PnP requests are serialized | Close the gate and start | None |
| STOP_DEVICE | Close admission and the gate, end the worker, run down, decide, open the gate, pass down | Same. The current pass ends first. | Not possible | Repeats without effect | None |
| SURPRISE_REMOVAL | As STOP_DEVICE, never unconfigures | Same | Not possible | Same | None |
| REMOVE_DEVICE | As STOP_DEVICE, then later power requests pass | Same | Not possible | Same | None |

A reader halt drops queued reports. In translate mode, the keyboard and
each pointer collection whose last delivered report had a key or button
down get a release ahead of the FIFO. Later reports cannot evict these
releases. Another halt owes only releases for state still down at HID
class. For translated reports, Drain counts delivery when it copies a
report into the HID read, even if the IRP completes after power-down.
Releases for those delivered buttons and keys are owed on resume.

In native mode, disabling touch or entering calibration suppresses
reports of decoded touch screen, pen, touch pad and mouse collections.
Each collection with contacts or buttons still down at HID class
continues forwarding through its own complete release frame. For a pen,
the tip, barrel and eraser switches count as down. Proximity and invert
describe the tool. A pen that remains in range after its last switch clears
has no further release to deliver. The frame that clears the last switch
counts as a complete release for FIFO overflow even if proximity remains
asserted. A host case delivers a pen press and fills the FIFO behind the
queued switch release, then checks that the release is delivered. With the
device locked, a disabling reload and calibration entry drop all queued
frames for collections now suppressed. While suppression is active,
each delivery reapplies the same rule so a queued down behind a delivered
lift is discarded. Retained reports keep their order, including
keyboards and undecoded reports.

Query-stop, query-remove and their cancel requests pass through and change no
state: the reader runs until the stop or removal itself.

Host cases drive each rule, including a repeat D0 with a running read.
The worker cancels and idles the read, sends the request, submits no URB
while completion is deferred, and recovers and resumes the reader once.
D0 after a successful D3 still goes down in the caller's context.
Other cases include a D3 between a D0 completion and the worker's
wake, with the D3 failing and succeeding; the same after a cancellation halt,
with device evidence; a D3 during a recovery pass; D3 and D0 arriving before
the worker runs, checking their order; a D3 behind a D0 that is still below;
D3 and D0 arriving during Stop before the unconfigure request, during that
request and after Stop; a power request below when Stop, Start and Remove
begin; D3 during Start, for a successful and a failed Start; surprise removal
with a queued D3; and a request after Remove.

## 25. Amendment: RDCTOUCH.SYS on 98 first edition, 98 SE and Me (slice T3)

This section fixes how section 8's row for 98 and Me is met with the x86-legacy image of section 6. Section 25.4 applies the descriptor decision in 5.4.

### 25.1 An INF for each family

`RDCTOUCH.INF` serves Windows 2000 through 7 with `Signature` set to
`$Windows NT$`, class `HIDClass` and its original NT install and catalog
directives. Windows 2000 takes the undecorated `[RDC]` Models section
and then `RDC_Install.NT`. The later NT systems use the decorated
Models sections.

`RDCTCH9X.INF` serves Windows 98 and Me with `Signature` set to
`$CHICAGO$` and class `HID`. Both INFs use class GUID
`{745a17a0-74d3-11d0-b6fe-00a0c90f57da}` and the shipped IDs in
`src/include/touch-ids.txt`. The 98 SE emulator device tree records
class `HID` and driver key `Services\Class\HID\nnnn`. The Windows 98
DDK Version section uses the class name to select the registry class.
The 98 and Me INF has no catalog directive. It takes undecorated
`[RDC]` Models and an undecorated install section that:

- copies the x86-legacy source file `RDCTCH9X.SYS` to `SYSTEM32\DRIVERS\RDCTOUCH.SYS` (`DestinationDirs` 10,System32\Drivers);
- copies `HIDCLASS.SYS` and `HIDPARSE.SYS` to the same folder, so the touch
  screen can start as the first HID device. The 98 and Me copy list gets
  both files from Windows setup media through `LayoutFile` in `[Version]`
  (`LAYOUT.INF`, `LAYOUT1.INF`, `LAYOUT2.INF`). `RDCTOUCH.SYS` supplies the
  minidriver, so the list omits `HIDUSB.SYS`. The copy flag `0x22` makes
  each file required and keeps a newer installed copy without a version
  prompt (Windows 98 DDK, Device Installation, "Version Section" and
  "CopyFiles Sections", and `SETUPAPI.H`, `COPYFLG_NOSKIP` and
  `COPYFLG_NO_VERSION_DIALOG`);
- writes `HKR,,DevLoader,,*ntkern` and `HKR,,NTMPDriver,,RDCTOUCH.SYS` (the WDM loader of 98 and Me);
- writes four-byte binary settings under `HKR,Parameters` in each device's
  driver key (25.2), with `TouchNativeAuto` 0 for translate mode;
- names the device `USB Touch Device (RDC)` (approved), provider `Retro Driver Consortium`.

The build stamps DriverVer in both INFs. The NT package contains
`RDCTOUCH.INF`, x86 `RDCTOUCH.SYS` and `AMD64\RDCTOUCH.SYS`. It is
published by the combined build after both native targets pass the build
checks. The 98 and Me package contains `RDCTCH9X.INF` and the current
x86-legacy image as `RDCTCH9X.SYS`. Only a build with
`--test-9x-package` publishes it (25.6). A build removes its target package before running the checks
and publishes it after the checks pass. A native single-target rebuild
leaves the NT package absent. Guest staging requires the checked package
and an empty destination. Each INF's source file and disk name sections
must name the same set of disk IDs. Each guest INF adds the test
IDs and the null install for the control collection. The NT guest INF
also names the associated null service in `[RDC_Control.NT.Services]`.

### 25.2 What the driver does differently

The native x86 image uses the NT control-device security imports of section
23, which 98 does not export. The build links the x86-legacy image with
`/ALIGN:0x20` and checks that SectionAlignment equals FileAlignment. NTKERN
on 98 maps the file as laid out on disk. The native x86 and amd64 images keep
their existing alignments.

The x86-legacy image omits `OBJ_KERNEL_HANDLE` from the settings object
attributes because Windows 98 and NT 4.0 do not support it. The legacy
image calls `PsCreateSystemThread` with `THREAD_ALL_ACCESS` and no object
attributes. Windows 98 SE returned `STATUS_INVALID_PARAMETER_3` for
unnamed, flag-free object attributes with `SYNCHRONIZE`. With no object
attributes and `SYNCHRONIZE`, Windows 98 first edition and 98 SE both
returned `STATUS_INVALID_PARAMETER_2`.

The legacy image does not take a reference on the worker thread and does
not wait on it. Stop waits on WorkerEnded, which the worker sets as its
last act before calling PsTerminateSystemThread, and then pauses 10 ms.
Windows 98 SE never ended a wait on a thread object in the
rdc-usb-function-drivers readings (question 930). Windows 98 first
edition faulted in VMM called from NTKERN with the thread-object form
(reading winhidf-t3-98fe-4). The pause does not prove the thread has left
the image.

The original image reported Device Manager problem 2 on a 98 SE emulator.
Both 98 first edition and 98 SE export
`_USBD_CreateConfigurationRequestEx@8`, while the original image imported
the undecorated name. The original section and file alignments were
0x1000 and 0x200. The probe with equal alignments alone still reported
problem 2. The probe with equal alignments and a locally built select
configuration URB loaded and moved the pointer. The driver builds that URB
using the public DDK macros after descriptor validation. Its interface
and URB lengths fit in USHORT even for the 30 nonzero endpoint addresses.
All pipes request a maximum transfer size of PAGE_SIZE. The 98 and 2000
DDK USBDI.H defaults to PAGE_SIZE, and USB.H for XP and later defaults
to FFFFFFFFh. The reads in section 6 fit in one page.

The build checks the x86-legacy imports against the WDM 1.0 allow list and
the NTKERN (ntoskrnl.exe and hal.dll), HIDCLASS.SYS and USBD.SYS names of both
98 first edition and 98 SE.

On 98 and Me the settings reader opens each PDO's software key through
`IoOpenDeviceRegistryKey` with `PLUGPLAY_REGKEY_DRIVER` and opens its
`Parameters` subkey. This applies to start and reload. The native NT
images use the service key. Hosted NT uses the absolute `RegistryPath`
of W4. On hosted 95, start resolves the live PDO software key and start
and reload read its `Parameters` subkey. An unresolved key uses defaults.
WinWDM on 95 supplies the 9x form and installs the `*WDMKIT` DevLoader.
If the 9x `DevLoader` value is unreadable, has a type other than `REG_SZ`,
or has an odd or overlong byte length, the host is unknown. RDCTOUCH
has no calibration store and skips the start load. Identity, Begin,
Save and Reset return result 10. Status carries no capture, Save or
Reset capability.

The settings reader accepts four-byte `REG_BINARY` as well as
`REG_DWORD`. The 98 and Me INF processor writes four little-endian
bytes with AddReg flag 1, or 3 to preserve an existing value (21.3).
The install supplies `TouchNative` 0 and `TouchNativeAuto` 0 for translate
mode. Native mode is offered on 7 only (Q6).

On hosted 95 and on 98 and Me, each Start reads DebugLevel from that device's Parameters
key and sets the driver-wide logging level. Set level reads DebugLevel
from the first touch device's Parameters key (control index 0), even
when its reader is halted. If no device is attached, Set level returns
STATUS_ACCESS_DENIED with LEVEL_READ FFFFFFFFh. The log and its header
are shared. The control device of section 23 is
reached from Win32 as `\\.\RdcTouch` on 98 and Me. The guest tests
include a reading of this path.

### 25.3 Stale collection devices on 98 and Me

98 and Me name a HID collection's node after its number and keep the binding of that name. The driver shows a mouse, a keyboard and a mouse as the collections 0000 to 0002. Where Windows' own driver had a touch or vendor collection under such a number, the old binding has no input driver, and the collection says nothing. So Setup, before it binds a screen, gives these names the binding of the device's own mouse or keyboard collection if it has one, else none, and keeps the old values in the subkey `RdcBefore` until the device is handed back (`s9x_hid_parts`, shared with the touch pads, record 0034). A screen that never had a mouse collection therefore gets its mouse driver from Windows at the next start, which may show the wizard for new hardware. No guest read this yet.

### 25.4 The absolute pointer (5.4)

Report 1 declares Physical Minimum 0 and Physical Maximum 32767 for X
and Y, as verified by the Windows 98 diagnostic readings in 5.4. The
descriptor clears Physical Maximum before the wheel fields.

### 25.5 Tests

Host checks cover both INF families and the NT guest null service, the
built and test packages, missing and unused source disks, staging after
a single native rebuild or a failed legacy import check, used destinations,
both 98 export lists independently of the allow list, equal
legacy alignment, and the lack of USBD imports. Driver cases cover an
interrupt OUT pipe followed by interrupt IN, separate allocation failures
for the select URB and its submission copy, and two PDOs with different
settings. Set level cases cover differing values at two slots, a halted
reader and an empty device list. The hosted registry paths have their
own cases. Guest (the T3 batch): 98 first edition, 98 SE and Me with `usb-mtouch`: install from the INF, the 12 gestures, the pen, `rdcprobe ctl` through `\\.\RdcTouch`, the collection devnodes listed after a bind over the in-box driver, and the Parameters values read (a changed `TouchHoldTime` takes effect after a restart).

For the first HID device reading, start with a clean install and PS/2 input.
Before attaching `usb-mtouch`, verify the device tree has no HID devices
and `SYSTEM32\DRIVERS` has neither `HIDCLASS.SYS` nor `HIDPARSE.SYS`.
Install the guest INF with Windows setup media as the source of the HID
files. Verify that the touch device starts with problem 0 and that both
files are present in `SYSTEM32\DRIVERS`.

### 25.6 Status

USB touch on Windows 98 SE is in release 1, as decided by the maintainers.
Section 25.7 gives the fix of the unplug reset. It ships once the guest
readings of roadmap task 5t.5a pass on 98 SE.
The Physical range fixed the divide-by-zero on Windows 98 first edition,
and its dgphys-1 reading passed. Windows 98 first edition and Windows Me
are in release 1 as well, by a later decision of the maintainers; section
5.4 gives what first edition needs. The hang at the pen's installation on
Me was read only before rule R1 (section 25.7).
The build retains `--test-9x-package` for guest testing until the 98 SE
readings pass.
Section 5.4 records the unplug resets and the Windows Me pen
installation stops.

The compatibility image hosted on multiprocessor NT 4.0 keeps the
completion and cancel return windows described in section 6.3. Those
windows still need a fix.

### 25.7 The read path while the reader is halted or gone (rule R1)

The reset at a 98 SE unplug is a recursion between the system's HID class
driver and the read dispatch of RDCTOUCH.SYS, not a fault of the worker thread
(`docs/testing/rdctouch-98se-unplug.md`). The class driver of 98 SE and Me
answers `STATUS_DEVICE_NOT_CONNECTED` by completing its clients' reads and
sending a new read from inside the completion routine. A dispatch that completes
that read at once with the same status starts the cycle again, until the stack
is gone.

Rule R1: while Stopping is clear, a read that arrives with the reader halted or
gone is queued like any other read, with its cancel routine and a rundown
reference. The read dispatch completes a class read synchronously only with
`STATUS_DEVICE_NOT_READY`, `STATUS_INVALID_PARAMETER`, `STATUS_CANCELLED` or with
input through the non-nesting Drain. A held read ends through Drain after the
reader is ready again, through Stop (`STATUS_DEVICE_NOT_CONNECTED`, outside the
dispatch) or through cancellation. 98 SE and Me cancel every outstanding class
read and wait for the cancellations, with no timeout, before they forward removal
and power-down requests, so every read in the queue must keep its cancel routine
whenever the lock is not held, or have had it called and be waiting for the
lock (invariant I7 of the note). The rule applies to all images, native and
legacy. The 98 first-edition class is not read to the same depth: its removal
and stop path is established by a required 98 first-edition reading before any
9x package ships.

The host tests are a model of the three class policies (98 first edition, 98 SE
and Me) driving the dispatch through a real completion hook with a depth cap,
and a source check. The note records that they fail on the dispatch before the
rule and pass after it.

### 25.8 Screens and pens that no INF names

`src/include/touch-ids.txt` stays the list of the models that need care of their own or were read by name. Every other USB touch screen or pen that follows the HID class is known by what it reports, as the touch pads are (record 0034, section 4). No INF names `USB\Class_03`.

- **What counts.** A top-level collection Touch Screen (0Dh/04h) or Pen (0Dh/02h). Beside it on the same interface may stand a mouse or pointer, the device configuration (0Dh/0Eh) and vendor-defined collections. A usage page from 0100h up counts as the maker's, not only from FF00h: the CF-F3 screen uses 01FFh. F1D0h, a security key's, does not. Any other collection keeps the device with the driver it has: a keyboard would be lost, and a touch pad belongs to `RDCUTPAD.SYS`. A Digitizer (0Dh/01h), which is a tablet beside the screen, is left alone.
- **98, 98 SE, Me and 2000 to 7.** Windows' own HID driver serves the device until then, and the hardware ids of its collections (`HID_DEVICE_UP:000D_U:0004`, `_U:0002`) tell it. Setup binds the USB node of that collection and no other, to the model line `USB\RDCTOUCH_PICK` that each INF has and no device reports. On 9x the line has its own name, `USB Touch Screen (RDC)`: the list of all models that the helper builds there has each name once, and a guest reading on 98 SE did not find the line under the name of the others.
- **95 and NT 3.1 to 4.0.** rdc-usb-windows 0.2.2.0 and later write `RdcUsbHidTouchScreen` = 1 (REG_DWORD) into the device's own key under the same rule, and 0 when a keyboard is there too. On NT the found ids follow the shipped ones in `HardwareIds`, each with its `AddReg` key. Without a mark Setup says to plug the screen in or to update rdc-usb-windows.
- **Where Windows itself serves touch.** Windows 7 does, and so do XP Tablet PC Edition and Vista with its Tablet PC features (`GetSystemMetrics(SM_TABLETPC)` not 0): one finger and the pen there, more fingers on 7. Such a screen keeps its driver. Setup lists it, with a check box that starts clear; `SETUP /USB` does the same without a window. A run without either never takes it. The two listed models are taken as before. What Vista does is known from its documentation and was not read in a guest here.
- **USB screens on Me are on** (`S9X_USB_SCREENS_ME` in `s9xsys.h` is 1). Two things make it so. RDCHID.VXD guards VMOUSE.VXD's cancel of an event that is done ([record 0039](0039-vmouse-stale-cancel.md), [issue 0010](../issues/0010-98-se-a-program-stops-in-sleep.md)). RDCTOUCH.SYS shows Me one mouse collection: the relative one has no mouse usage unless the device itself moves relatively (a touch pad collection or a relative mouse collection), because with two, installed in one start, Me at times left one unopened and the screen was silent ([issue 0014](../issues/0014-me-touch-screen-silent-after-setup.md)). The reports at rest (section 6) then reach nobody on Me, so there the guard alone keeps the stop of issue 0010 away: a VMOUSE.VXD whose code the guard does not find, other than the one read, has neither. A device with relative input keeps both collections and may meet issue 0014. Setup on 98 and Me gives the collections of a touch screen the bindings of a mouse, a keyboard and a mouse; on Me the third one gets none. Me keeps a node's first ids when the driver shows other ones, so a Setup over an earlier installation takes mouse and ids off that node once, and Windows finds a driver by what the driver shows then (a mouse again for a device that moves relatively). 98 and 98 SE are unchanged: their wheel goes in relative reports.
- **In a removal the old driver takes over at the restart too** on 98, 98 SE and Me, for every USB device (the same `FLAGS nocm`). Before that a removal on Me with two screens stopped, in one emulator run whose memory was read: the first screen had gone back at once, `CMDNINST.EXE` was running, and the helper's next job waited in `SETUPX.DLL` in `CM_Lock`. That `CMDNINST.EXE` was installing the first screen's collections, and that its lock held the helper, is inferred. Until the restart the device runs on with our driver, whose file is deleted by then. The check after a restart still gives a device that does not start back at once, since it is there to make it usable.
- **USB screens on 95** get their pointer from this repository ([record 0040](0040-windows-95-usb-touch-pointer.md)): through the HID driver of rdc-usb-windows the first touch after a start can press at the old place and leave the button down. `S9X_USB_SCREENS_95` in `s9xsys.h` is 1; with 0, 95 Setup does not offer them and leaves each screen to the HID driver it has.
- **A device never loses a driver that works.** Another maker's driver on the device, or on one of its collections, keeps it. When Windows cannot load, start or add our driver (an unreadable report descriptor, a collection the parser does not know), the device goes back to the driver it had: on 2000 to 7 at once, on 95, 98 and Me at once or, when Windows starts the driver only at the restart, by the check that runs then.
- **The driver takes over at the restart** on 98, 98 SE and Me, for touch screens and touch pads alike (`FLAGS nocm`: `DI_DONOTCALLCONFIGMG` and `DI_NEEDREBOOT`). Until then the device runs with the driver it had. Before that `MSGSRV32` ended with a page fault on 98 SE while a screen that no INF names was installed, in 5 of 5 emulator runs. In the one whose memory was read the fault was at the entry of `DM32VerifyCatalogFile` in `DEVMGR32.DLL`, in a page that was not there. With the restart it did not come in the first 5 runs of the same installation. The cause is read from the code and fits both, but was not traced: `MSGSRV32` installed the new collections while the helper was still installing their device, and only the helper had that library loaded.
- **Collections without a driver to copy lose their old hardware ids.** Windows adds the ids of our collection behind those of the one that had the number before, and takes the first that has a driver: on 98 first edition `HID_DEVICE`, which does nothing, so the pointer did not move. The ids are kept below the node with the rest of its binding.
- **Later devices.** A screen plugged in after Setup ran keeps the driver Windows gives it. Setup says to run it again.
- **Limits.** On 95, 98 and Me the check after the restart gives a device back whose driver did not start, and tries again at the next start when that fails. On 2000 to 7 Setup does this in the same run; a driver that Windows starts only at the restart, and that fails then, is given back by the next run of Setup, as no check runs by itself there. A removal on 95, 98 and Me leaves the driver files where a device still names them, and names that device. A device that is back on another driver, by the user's hand or a removal, is judged as a new one by a later Setup. A mark of 0 does not take back an ID of `touch-ids.txt`: those models are listed after their own descriptors, which have no keyboard on the touch interface.
- **Known limit of a removal on 95, 98 and Me.** Removal deletes the INF before the driver file. When another program holds the INF open, Windows deletes it only at the restart, but the driver file goes at once. A device plugged in for the first time in that moment can then be bound to a driver that is gone. It has to be removed in Device Manager, so that Windows finds its driver again.
- **The Setup log** names a device by its instance path, as it does for every other device. That path can hold the device's serial number. The log stays on the user's PC.

- **The wheel under rdc-winwdm.** On 95 and NT 3.1 to 4.0 the image offers two-finger scrolling and the pinch on `\\.\RdcTouch` with `RDCHCTL_WHEEL_WAIT`, through the queue of record 0034, section 7, and `RDCHMON.EXE` scrolls. Without a reader the wheel stays in the reports. On NT 4.0 with Service Pack 3 the vertical wheel stays there always, as the mouse class passes it on. `RDCHMON.EXE` for Windows 95 asks for the two wheels only, so a pinch does not zoom there. No guest read this yet.

The parser reads one finger, several fingers in one report or spread over several (hybrid), pens with barrel button and eraser, and a mouse mode of the same device. Its host tests carry the descriptors of the two listed models and of the emulator's devices; no other model was read. Screens with a protocol of their maker are not HID digitizers and are not served by this route; they are the families of record 0030, section 8.2.

## 26. Amendment: serial touch screens (slice T5)

Scope: the serial touch screen rows of section 8 for 95, 98, Me, NT 3.1 to 4.0 and 2000 to 7. The decoders are the arrived `twser.c` (ELO SmartSet, MicroTouch, PenMount 9000, eGalax; `src/core/touch/core`), unchanged. Windows 3.x enhanced mode waits with DOS and 3.x.

### 26.1 95, 98 and Me: a module of RDCHID.VXD

Record 0007, section 3, links `src/vxd/sertouch.c` and `twser.c` into `RDCHID.VXD`.

- **The port stays Windows'.** In place of TOUCHWIN's direct 16550 and `COMnIrq=-1` (section 5.2 said "taken away as TOUCHWIN does"; this section replaces that for 95, 98 and Me), the module opens the port named by `SerialTouch` through VCOMM (`VCOMM_OpenComm`, `_VCOMM_SetCommState` with the speed, 8 data bits, no parity, one stop bit, DTR and RTS on, `_VCOMM_EnableCommNotification` for received data, `_VCOMM_ReadComm`). Nothing in `SYSTEM.INI` or the COM devnode changes, and port teardown runs at `Sys_Dynamic_Device_Exit` and shutdown under the pointer lock. Teardown resets the engine once at its start, releasing held input even if VCOMM fails. The handle, port number and queue buffers stay live until VCOMM confirms close. An event never opens over a live or closing port. The new touch host stays local until VCOMM returns a handle. A deferred close preserves refusal evidence and publishes stopped evidence for an ordinary stop with no replacement. A later exit request retries any unfinished teardown step. The system shutdown messages follow the exit order below. A VCOMM open or setup failure records reason 55 at step 7, with the COM number in `DETAIL` and VCOMM's error in `STATUS`. The first attempt waits for application time (section 26.6), the input core and the coexistence and debug-port checks. A dynamic load before VxD initialization completes rechecks the state at poll event time until it can make the same readiness transition as a late dynamic load. Exit closes that path. After the first VCOMM failure, the VxD timer makes another attempt due every 2 s. At 60 s from that failure, the next event ends the retry window, keeps the last error, records the elapsed wait and the 60 s limit, and clears `RETRYING` without reopening, even if closing the old handle is still pending. A successful open clears the refusal. When readable options end a wait with a zero ownership decision and the VCOMM window is still expired, the VxD records the VCOMM refusal again with its last error, elapsed wait, limit and COM number. An ownership check, including a wait for unreadable PLAT options, does not renew the VCOMM window. A changed port setting or a new PLAT arrival with a changed decision starts a fresh window. Get version advertises serial touch and its control functions only while the port is open and available for I/O. The host fixtures exercise retry and port loss, both VCOMM teardown failures, and a modifier release that must drain before unload.
- **Port loss.** The timer also schedules a drain if an open port has had no drain for 2 s, since a removed USB-to-serial adapter may no longer send notifications. VCOMM reporting `IE_NOPEN` or `IE_HARDWARE`, or three consecutive failed drain operations, resets the engine, begins closing the handle and starts a fresh 60 s retry window. After an empty or failed read, the module calls `_VCOMM_ClearCommError` (95 and 98 DDK VCOMM.H, VCOMM.INC and VXDWRAPS.H). A cleared line error discards the partial packet, logs at level 2 and continues the bounded drain. The drain fails if clearing fails, the error recurs without bytes in between, or the read failed without a line error. An empty read without error or a drain that uses its full budget resets the failure count. The Windows 95 DDK Communications Design Guide (COMM.DOC) and Windows 98 DDK VCOMM reference topics for _VCOMM_CloseComm, _VCOMM_EnableCommNotification and PortClose describe closing the handle and disabling notification with a null callback. They give no general callback lifetime guarantee at close. Both SERIAL samples retire the notification timer and free the port record holding the callback (SERFUNC.ASM, PortClose and PortEnableNotification, and SERINIT.ASM, DeAllocData). During loss recovery the resident driver tries close even if notification removal fails. If close succeeds without confirmed notification removal, a flag holds the VxD resident for the rest of the session. The flag refuses dynamic unload and permits port replacement and normal shutdown. If both calls fail, ownership is retained. Dynamic exit still requires notification removal before closing a held port.
- **Suspension and timing.** Suspension, closing admission and System_Exit advance the port work counter. Suspension also marks the backlog stale. The pointer lock owner samples the counter with interrupts disabled when it admits serial work. An event uses the same sample for reload and drain. The sample remains in force across registry reads, allocation, logging and VCOMM calls. A drain also checks before each byte. Setup and close preserve completed steps. An interrupted reload commits its settings and leaves teardown to the owed stop or to the first event after resume. If suspension interrupts a failing acknowledgement or read, a port that stays lost reports the error on the first drain after resume and the retry window starts then. Otherwise the window starts when the failing call returns. After a loss, reopening waits 2 s from close completion within the original 60 s window. A reload tries teardown once and opens its replacement as soon as the old port closes.
- **Key queue.** The 512-byte ring admits synthesized makes, repeats and unowed breaks only above the 256-byte replay allowance and the space for owed breaks. Plain and E0 keys have separate identities. An owed break uses its reservation even beside a refused make. Replay filters acknowledges and admits each handback whole as raw bytes without changing the reservations. The queue records the length only at the start of a synthetic make. Shutdown skips unstarted makes, retains a continuation once VKD has accepted any of its bytes, and passes physical handbacks through in queue order without parsing them as synthetic keys. An in-flight 8042 transaction can still hand back bytes during the release window. Queue reset clears the reservations. Engine reset clears the raw contact and contact count returned by 810h and 812h.
- **Where VCOMM may be called.** Section 26.6 narrows this rule for opening, setup and closing. Opening, setting up, reading, clearing errors, notification changes and closing run only where the thread may page: the Windows 95 DDK's SERIAL sample keeps its open, close and notification routines in pageable code, and the DDK forbids paging from an unrestricted event ("Event Callbacks") and from `System_Exit` on. The serial work has a priority event of its own in the system VM (`PEF_SYSTEM_WORK` waits until the critical section is free), separate from the key event. The coexistence serial step and its options-only retry run from the arrival event on 95 and its Appy callback on 98 and Me. The notification callback, the timers and the key event never call VCOMM. Win32 DIOC reload and the two device messages that may stop the port (`Sys_Dynamic_Device_Exit` and the first shutdown message) run in a thread that may page.
- **Exit order.** Three facts are kept apart: notification admission (`serial_ready`), the stop still owed (`serial_shutdown_pending`) and the port itself. Admission is closed first and never reopens on an exit path. The owed stop is set in the same interrupt-disabled step that closes admission. Only a stop that VCOMM confirms clears it, whoever runs it. A failed or blocked attempt leaves it set. At `Sys_VM_Terminate` RDCHID closes producer admission and retires all pointer button sources, including PS/2. The mouse dispatcher checks admission again immediately before staging the callback. During the release window it sends falling button edges with zero motion, wheel fields and absolute flag. Keyboard delivery keeps breaks, started sequences and physical handbacks, including releases from a deferred serial stop. The key timer retries refused release work at 50 ms intervals for up to 40 attempts. System_Exit retires release delivery. From `System_Exit` on nothing here calls VCOMM. A serial settings or coexistence options read interrupted by that message abandons the operation, leaving any open registry key or file to Windows. The DevLoader scan stops after the Configuration Manager call that sees System_Exit and discards the incomplete coexistence result. A reload interrupted by suspension or the first shutdown message still commits its settings and leaves VCOMM work to resume or the owed stop.

| Step | Admission | Stop of the port | Who retries | Keys |
|---|---|---|---|---|
| `Kernel32_Shutdown` or `Sys_VM_Terminate`, whichever comes first (a normal exit; paging and events still work, and VCOMM is still up) | Closed, stop owed | Tried once if the pointer lock is free | The serial event is queued. If VMM refuses it, the 50 ms key timer queues it later. If VMM refuses that timer too, the poll tick queues the serial event once 50 ms have passed since the last stop attempt, including a blocked attempt. A refused queue is tried again on the next tick. None of these tests `serial_ready`. At `Sys_VM_Terminate` the input close cancels the key timer, then the timer is requested again if the stop or release delivery is owed. A live poll timeout stays available while either is owed. In this mode it shares the key timer retry path, rearms for 50 ms as needed and schedules no normal poll work. | Falling mouse edges, synthetic breaks, started key sequences and physical handbacks can be delivered until final exit. |
| The serial event while a stop is owed | Stays closed | Tried again under the pointer lock | If it fails, the key timer is armed, so attempts are at least 50 ms apart | Drained after the stop |
| `System_Exit` | Closed, if a crash skipped the first step | None. The owed stop is dropped, and a port that is still open is left to VCOMM with its handle, host and queue buffers kept in place. | Nobody. Queued serial and arrival work is cancelled, the I2C client is stopped and diagnostics are closed. A serial event that still arrives does nothing. | Input closes |
| `Sys_Critical_Exit` | Closed | None | Nobody. With interrupts disabled, I2C and diagnostic admission close and retained references stay in place. | None delivered. Queued keys are dropped. |
| `Sys_Dynamic_Device_Exit` | Serial, PLAT, poll and key callback admission closes together under the pointer lock | Tried once | The next exit request. Unload waits for the port, callbacks, timers and running checks. A refusal reopens PLAT admission and schedules a pending check, including an arrival during close. A successful stop with no new work commits the input close and the I2C and diagnostics shutdown. It retires a dormant serial refresh. An unload refusal preserves that refresh. | Queued releases drain after a refusal. On success the input close finishes the key queue. |

  An interrupted operation retains any VCOMM ownership it acquired and checks its entry sample before calling VCOMM again. The owed stop uses its own sample. The first shutdown message reserves the inline attempt when it closes admission. A serial event arriving during that attempt leaves the stop to the inline caller. The key timer and poll fallback both check that 50 ms have elapsed since the last stop attempt. An early key timeout rearms the timer. During shutdown the notification callback finds `serial_ready` clear and returns without queuing work. The log names a failed stop once per teardown, not at each retry. In an ordinary close, IE_NOPEN or IE_HARDWARE on notification removal is treated as port loss and the driver attempts the VCOMM close. Shutdown and unload still require successful notification removal.
- **A coexistence check that is still pending.** When PLAT announces itself, the cached decision is out of date until the check has run. Every open, including a registry reload, checks serial admission and the pending PLAT decision under the pointer lock immediately before VCOMM. A pending check leaves the port due. A reload naming COM1 closes the old port and waits for the outstanding check with calibration held. The options retry samples serial work with interrupts disabled when it takes the pointer lock and keeps that sample across the options reads. Both check paths defer serial work while polling is suspended. An invalidated sample leaves the check pending as for a changed setting. The check itself can open the port only if no newer arrival is latched. An arrival after admission runs its own check and closes a conflicting port. The arrival timer retries a refused scheduling call for a latched arrival or a serial refresh, even with the poll timer stopped. The same timer serves the serial back-off and the options-only retry. A fresh absent lookup after a validated PLAT publication can settle the same generation on either check path, provided no arrival still awaits publication. An unload reservation or shutdown blocks new arrival retries. The serial stop and accepted deferred reload use the serial event and key timer. The key event and shutdown drain share one queue consumer across VKD, which runs with interrupts enabled. Final exit coordinates discard with that consumer.
- **Where bytes are parsed.** VCOMM's notification can run at interrupt time, so it only requests the serial priority event in `platvxd.c` when serial work is admitted. `vxd_timer` queues the same event for retries and health checks. The event calls VCOMM and parses bytes under `pointer_poll_busy`. Unload retires a deferred drain under the pointer lock, including when polling is suspended.
- **Poll suspension.** The pointer lock owner resets any owed input before unlocking, even if VMM refuses the serial event and the key retry timer. If VMM refuses the key event for that release, the owner arranges a 50 ms retry after unlocking. Suspension keeps the port open and only a published, usable port owes a release. Publishing suspension also advances the counter, marks the receive backlog stale and records any owed release in the same interrupt-disabled step. The mark is cleared immediately before VCOMM open so suspension during open or setup marks the new handle. The first drain after resume drops bytes until a successful empty read or one receive queue's worth, then parses from an empty packet. Capabilities and 810h through 813h show that serial touch is unavailable while suspended, and a retained port resumes service on the same handle. If the timer and poll event are both refused without a suspension, the serial event and the 50 ms key timer retry polling while admission is open.
- **The tick.** `sertouch_tick()` is called from `core_poll` (`src/dos/core/corent.c`) under `PKG_HID` and `WIN9X`, beside `smbtp_poll`, `ps2tp_tick` and `ptp_tick`, guarded by `pointer_poll_busy`. The tick and the serial drain share the silence check. It ends an overdue contact with `tw_ser_idle` before a new frame can refresh the contact time. After detection or with a named controller, silence discards a partial packet. In auto mode, the detector keeps its buffered bytes across silence, including a pause within a packet. It uses the framing and checksum rules to find its step again after a broken packet. Frame delivery, idle contact completion and the engine tick check the counter and call the host with interrupts disabled. Packet logging and diagnostics run with interrupts enabled. The host only queues pointer and key output.
- **Output.** Serial pointer reports use `plat_serial_mouse_abs`. The pointer queue ORs serial buttons with the I2C, PS/2 and PLAT button levels. A serial reset clears only the serial button level. When pointer delivery is closed or blocked, serial motion is discarded and its buttons are cleared. Keys use `plat_key` with set 1 scan codes and the E0 prefix, and reach `VKD_Force_Keys` at event time.
- **The debug copy.** With `/COM1` in RDCHID's `Options` or in any of PLAT's option sources, the debug copy writes COM1 at 3F8h regardless of `/D`. A `SerialTouch` naming that port is refused with reason 56 (`RDCH_REASON_SERIAL_DEBUG_PORT`) at step 6, the port in `DETAIL`. For loaded PLAT the check considers its DOS control block, SYSTEM.INI and the software Options of PLAT controller and PS/2 devnodes. A confirmed debug copy takes precedence over an unreadable source. If a source is unreadable and no debug copy is confirmed, COM1 stays closed. The options check retries at event time every 2 s for up to 60 s, then records reason 55 with elapsed time and limit. The options wait counts only while polling runs. Every successful poll start, including the first, restarts a waiting window and makes the check due immediately. A new arrival also restarts the window. An existing SYSTEM.INI without an Options entry counts as read. A validated PLAT arrival keeps COM1 ownership unresolved across expiry of the I2C lookup rounds. The pageable check reevaluates a live COM1 port. Reading the options settles ownership. A complete absent lookup can settle it once publication has been observed. Other COM ports are unaffected. PLAT fixes its debug port at startup. If its options change without restarting Windows, RDCHID reads the changed options and may open COM1 while PLAT still writes there. Only a report of PLAT's active debug port could resolve this, and its version service does not report that port (known limit).
- **Coexistence** (record 0007, section 6): WINUSB 1.4 or a known foreign mouse selection without an RDC mouse client means stand down with reason 2. A change of mouse route latches a fresh serial check. Losing the route releases held serial buttons and keys and closes the port. The serial capability and 810h through 813h follow availability. VCOMM arbitrates an already-owned COM port, including a port opened by another driver. The PLAT options are also read for its COM1 debug copy. PLAT's notification validates the supplied DDB and latches only the arrival. The arrival check looks PLAT up again with `Get_DDB` and reads the version and capabilities in an interrupt-disabled step. The lookup rounds of record 0007, section 6, cover a notification before VMM lists PLAT. The line `vxd: PLAT arrived, DDB %08lx` gives the address from that check. A busy pointer lock or changed setting leaves the serial check due. A newer arrival remains pending. The arrival timer retries the serial check after at least 50 ms. Poll start restarts a waiting options check, and stopping the poll timer can still leave arrival work due. Publishing dynamic serial readiness latches a fresh check so a running check with older facts schedules it before opening the port.
- **Settings.** `RDCSMBD.INF` writes an empty `SerialTouch` string and an empty `Options` string through its `[RDC.StaticInstall]` section on every install, each only where the value is absent (AddReg flag 2), so an install never clears the user's port. `PLATDEV.INF` does not write `SerialTouch`. RDCHID reads `SerialTouch` and the `Touch*` names of section 9 from `HKLM\Software\RDC\WinHid` at `Device_Init`, with the shared table. A missing key or a missing, empty, oversized or wrongly typed `SerialTouch` selects no port. Individual `Touch*` query failures use the defaults. A key or `SerialTouch` read fault preserves the live settings, port and calibration on reload. DIOC returns `ERROR_READ_FAULT` (30). At load the module configures no port. Load and a failed deferred 36h reload each log once at level 1. The draft line is `sertouch: cannot read serial touch settings`.
- **Control.** DIOC functions 810h to 813h on `\\.\RDCHID` use a header of four little-endian DWORDs. The DWORDs at offsets 0, 4, 8 and 12 contain the header size (16 bytes), version (1), device index (0), and result (filled in by the reply), respectively. The function payload follows at offset 16. Protected-mode and V86 API functions 35h to 37h expose 810h to 812h. A 36h reload queues the serial event and returns success once queued or busy if VMM refuses it. Pending requests merge. If the event finds the pointer lock busy, the 50 ms key timer retries the accepted reload even with polling suspended. DIOC reload runs synchronously. Reload reads the port number, protocol, baud, name and enable setting into locals and commits them together with interrupts disabled. A changed commit advances a counter. The coexistence check samples that counter with the configured state and checks it under the pointer lock before reading options on the retry path and before applying serial facts. A changed counter requeues the serial check as for a busy lock. A newer arrival stays pending. Get configuration (813h) returns a `tw_cmd` with `TWC_GETCFG` and the current engine configuration, the same payload `RDCTOUCH.SYS` returns on a Get Feature for its command report. The WDM feature uses a report ID prefix and `NTSTATUS`. The VxD DIOC returns Win32 errors. For a short output buffer it returns `ERROR_INSUFFICIENT_BUFFER` and the required size through the byte-count pointer. PM/V86 returns the required size in EAX with CF set if the header fits. `RDCTOUCH.SYS` returns `STATUS_BUFFER_TOO_SMALL` with no required length. A short command input is an invalid parameter on both. For the VxD, an invalid header or short command for 811h returns zero bytes before taking the pointer lock, sizing the output, or checking service availability. While calibrating, 812h returns the oriented contact coordinates before range scaling, and the module suppresses pointer output. A reload carries calibration to the replacement port through a deferred close or a wait for readable PLAT options. Calibration off, a stop, a refusal or port loss clears it. The engine releases held input before calibration starts. TouchEnable controls port eligibility. A reload that disables touch still queues held button and key releases before VCOMM close, even if the close must be retried. MARK writes at VxD level 1 and above, while `RDCTOUCH.SYS` sends it to the kernel debugger in debug builds.
- **Diagnostics.** `FUNCTION` serial touch, `PROTOCOL` serial touch with the controller in `FW1`, log lines through `HID_LOG`, packet summaries at level 2 only, naming the decoder protocol after the byte that produced the frame. No raw serial bytes are logged. The log capture disables interrupts. The diagnostics event sends the debug copy with interrupts enabled. Refusal `TEXT` uses the VCOMM clause of reason 55 and the short name of reason 56 from record 0006, section 4.4.

### 26.2 NT 3.1 to 4.0: RDCTSER.SYS

A legacy NT kernel driver built with the NT line's toolchain from TOUCHWIN's `twntser.c`, with its arrival notice retained:

- A system thread opens COMn from `SerialTouch` through `\DosDevices\COMn`. It retries a missing port at one-second intervals for up to 30 attempts during startup. `SerialDevice`, when set, is an explicit device path. COM numbers have no fixed relationship to the suffix on `\Device\Serial`. The thread sets the speed, 8N1, read time-outs of at most 50 ms and handflow with DTR and RTS asserted, no handshake and no abort-on-error. It purges the serial queues before feeding `twser.c` and an engine of its own. On a serial line read error it discards the incomplete frame, queries communications status to clear the error and resumes reading if that query succeeds. A gap of at least 250 ms between received batches also discards an incomplete frame. Short timeouts preserve packet fragments. From the second consecutive recovered line error onward it waits up to 50 ms for the stop event before resuming. A read without a line error, including a normal read timeout, clears the count. The host fixture checks the waits and verifies that a successful read resets the count. It closes the port if setup fails or a read error cannot be recovered. The stop event ends new submissions. The closer takes the published handle under the submission gate and closes it in the system process so serial cleanup can cancel a pending read. The reader drains completion before returning. Setup and reads use asynchronous requests with an explicit completion event. A create already in progress has no published handle and must return from the lower driver. A dispatch that blocks before returning from request submission also depends on the lower driver. If a lower driver stalls or ignores cleanup, shutdown logs the five-second join timeout in the NT host log and leaves live state in place. Unload logs the timeout and keeps its callback active and the image resident until both threads exit.
- Where present, `serenum` may open the port to probe for a Plug and Play serial device. `sermouse` can claim the port for a serial mouse, including during legacy detection. Leave the port with its current owner if the serial touch reader cannot open it.
- Output: the engine's events go to the system's mouse and keyboard class through the shared NT port code (`src/nt/ntinput.c`, `USB_MOUSE_EVENT` and `USB_KEY_EVENT`). The port devices use the stock `\Device\PointerPort` and `\Device\KeyboardPort` bases, taking the first free number for each and publishing those names in DEVICEMAP so the class drivers can find them.
- Settings from `Services\RDCTSER\Parameters` (the applicable section 9 names, `SerialTouch` and `SerialDevice`), written by `RDCTSER.REG` and `.INI` (the NT 3.x and 4.0 install files of `src/nt/inf`).
- Shutdown and unload signal the reader and request the serial handle close. Normal rundown joins the closer and reader threads. The reader releases engine input before it exits. Unload removes the port DEVICEMAP entries and deletes the port devices only after both joins succeed. See `docs/testing/rdctser-host.md`.
- Diagnostics (task 5t.11): the control device `\Device\RdcTser` exposes the 8 KB ring and 2 KB start head, refusal records, evidence and live level from record 0006, section 8. The shared NT control access check requires a write open for Set level and 811h. The legacy control path also answers Status. The configured port is device index 0 in 810h to 812h. Get info and Get contacts use the touch engine. Command supports get and set of the live engine configuration, reload of engine settings from Parameters, and a fixed marker. Changes to the serial connection settings take effect at driver start.
- At PASSIVE_LEVEL the reader records reason 55 in `Services\RDCTSER\Diagnostics` after a terminal open, configuration or read failure. Stream-mode panels can remain silent until touched. The reader keeps waiting for `twser.c`'s protocol selection or an accepted frame. Until recognition, Status reports PRESENT with ACTIVITY_UNAVAILABLE and SERIAL_STREAM_UNVERIFIED, and List devices reports STOPPED. Silence sets no fault or refusal. Recognition clears any matching refusal from an earlier failure. The refusal carries the configured COM number, system status and elapsed wait. The log uses fixed messages and keeps no keys or serial bytes. `DebugLevel` uses the NT Parameters setting. RDCTSER forces the host debug port to zero as specified in record 0006.
- Imports: the NT 3.1 kernel and HAL tables, checked by the build as for the other NT images.

### 26.3 2000 to 7: the agent's serial reader

Q7 (a): RDCHMON.EXE runs the reader in the active console session on Windows
2000 through 7. The existing serial watchdog owns the COM handle, calibration
lease and port claim. The Win32 module `src/win32/sertouch.c` opens the port
exclusively through CreateFileA, uses overlapped reads, sets baud and 8N1 with
DTR and RTS enabled, and sets immediate-read timeouts. Closing restores the
previous line state and timeouts after draining any outstanding read. The
watchdog uses `twser.c` and the shared gesture engine, and injects pointer and
keyboard events through SendInput resolved at run time. Calibration uses the
primary display. Where virtual-screen metrics are available, the sink maps
those coordinates into the virtual desktop and sets MOUSEEVENTF_VIRTUALDESK.
Keys use scan codes, including the extended-key flag for E0 keys.

SerialTouch remains in the agent's native-view
`HKLM\Software\RDC\WinHid\Serial\Parameters` policy key. The selection
uses an explicit protocol for stream verification and calibration binding.
The engine reads the generated Touch settings and TouchEnable from
`HKLM\Software\RDC\WinHid`, in the same registry view. SerialDevice is a
legacy kernel reader setting. RDCHMON's calibration client verifies the
stream and saves a four-point fit for the selected COM port, protocol and
baud. Ordinary input starts after a valid fit and an observed finger-up.
Capture suspends injection. TouchEnable disables delivery without disabling
capture. The fitted affine transform supplies the coordinate mapping when
a fit is active.

A failed open, setup, or lost port records reason 55 with the COM number,
Win32 error, attempt count, elapsed wait and retry limit. The status row
shows a fault while this refusal is active. Ordinary delivery retries every
2 seconds for up to 60 seconds. A reopened port keeps the retry deadline
until a read completes successfully. An overlapped read owns its buffer
until completion or cancellation and drain. Expiry clears RETRYING and retains the last
error and elapsed wait. Reopening clears the refusal. A changed serial
selection or a new console activation starts a fresh window. A lost port
releases held input and discards partial packets before reopening. The
stream verification request retains its separate deadline and port-busy
result.

Touch is unavailable at the logon screen. On Vista and 7, UIPI limits input
to targets at the agent's integrity level or below. The same x86
RDCHMON.EXE serves the x86 and x64 packages.

### 26.4 The serial player and tests

- Host: the arrived serial checks of `twtest.c` stay; new host suites for `sertouch.c` (VCOMM stubbed: failed open and setup, bounded retry and expiry, lost port and reopen, core-start gate, debug port refusal, notification and event-time parsing, tick, and pointer and key sinks), for `RDCTSER.SYS`'s reader thread on a stubbed serial device, and for the agent reader on a byte stream. The VxD lifecycle suite checks version capabilities, timer dispatch, PLAT arrival during a serial drain, shutdown, unload after poll suspension, and a pending tap release driven by the production RDCHID core poll. Altered copies cover both stop paths, the unload race, notification, the debug guard, both sinks, and both tick call sites.
- QEMU: the host plays a controller's packets into the guest's COM port through a chardev socket (`sergest.py`'s idea, rewritten for this repository's rigs): ELO, MicroTouch, PenMount and eGalax packets of the gesture scripts.
- Guest (the T5 batch): 95 OSR2, 98 SE, NT 4.0, 2000 and 7 x86, each controller once and the gestures with one of them; 3.1 waits with 3.x. Include a static `RDCHID.VXD` boot with the configured COM port initially unavailable, then make it available without a PnP or control request and verify the timer opens it. Also observe a static boot with the port unavailable through expiry and read reason 55 with `RETRYING` clear.

### 26.5 Strings

No new user-visible string. `Serial Touch Screen (RDC)` and the serial group's strings of section 12 are approved. Serial module log lines (drafts):

- `sertouch: COM%u: %s at %lu baud`
- `sertouch: COM%u: VCOMM %s failed (error %ld)` (operation is `open`, `setup`, `read`, `remove notification`, or `close`)
- `sertouch: COM%u: VCOMM line error %08lx` (level 2)
- `sertouch: COM%u: packet %s %u`
- `test window ready`

### 26.6 Amendment: opening, setting up and closing the port on 95, 98 and Me

**The fault.** With `SerialTouch` set, the open in the serial priority event could stop every later port open in Windows until a restart, printing included. Read from a memory image of a Windows 95 OSR2 guest in that state:

- VMM ran the event on a service thread of KERNEL32 that was in 16-bit code.
- `_VCOMM_OpenComm` holds one lock for all ports during an open and asks the Configuration Manager to power the port up. `CONFIGMG` runs such a request at application time. If application time exists but is not now, it broadcasts `WM_DEVICECHANGE` through `_SHELL_BroadcastSystemMessage` on the calling thread, and `USER` passes the broadcast to the application time thread (`MSGSRV32`) with a sent message.
- The answer had arrived (the reply flags of the message and of the thread's queue were set), but the borrowed thread was still blocked in the ring-3 code it had been made to run, and VCOMM's lock stayed held. Why its wake was lost is not identified. The borrowed thread owned no window that anyone waited for.
- Another program's `LPT1` open waited for that lock.

It is a race: OSR2 stopped in 2 of 2 plain readings, the first Windows 95 release in 0 of 2. The 98 and Me readings did not stop, which does not clear them: they ran the same code.

**The rule.**

- Opening and setting up run only at application time: in RDCHID's own `_SHELL_CallAtAppyTime` callback (`CAAFL_RING0`), or elsewhere when `_SHELL_QueryAppyTimeAvailable` returns `QAAFL_APPYNOW`. `CONFIGMG` then serves the power request directly and nothing runs in ring 3.
- Removing the notification and closing run at application time too, or when `_SHELL_QueryAppyTimeAvailable` returns zero. That is so while Windows starts and when it shuts down (Windows 95 DDK, KERNEL.DOC), and then `CONFIGMG` does not broadcast either. The end of a session needs this second case.
- Anywhere else the step stays owed and one callback is requested, which runs the same serial work under the pointer lock. The DDK lets a request be queued before application time exists, so the first open comes when application time starts, not earlier.
- Reading, clearing errors and acknowledging events need no application time and keep running in the priority event. The callback runs the same work, so it can read as well.

What `CONFIGMG` and VCOMM do inside is not in the DDK. In OSR2 it was read from the memory image: the power request takes the direct path in both cases of the rule; only `_VCOMM_OpenComm` takes the open lock and only it asks for power, so setup, notification removal, reading and closing take neither. For the first Windows 95 release, 98 and Me the guest readings below stand in for that. The rule treats closing as strictly as opening, so it does not depend on the last point.

RDCHID does not rely on `QAAFL_APPYNOW` inside its own callback: SHELL.H of the Windows 95 DDK defines the flag, KERNEL.DOC does not describe it.

**Contexts that were rejected.**

| Context | Why not |
|---|---|
| The priority event, with another flag or boost | It still borrows a thread. |
| A ring-0 thread of RDCHID (`VMMCreateThread`, `_VWIN32_CreateRing0Thread`) | `CONFIGMG` chooses the broadcast by the calling thread's client state and would start ring-3 code on a thread that has none. Read in OSR2's `CONFIGMG`, not run. |
| A thread of a helper program | It would work like any program's open, but serial touch would then wait for a logon and depend on a program that the user can end. |

**The opposite wait.** A program that opens a port holds VCOMM's lock while its own broadcast waits for the application time thread. If RDCHID waited for the lock on that thread, both would wait for ever. RDCHID must therefore not open while another open is in progress. Trying only when no other open runs would be the smaller change, but the state cannot be read: the lock is a private variable of VCOMM, no VCOMM service reports it or tries it without waiting, and a check before the call would not cover an open that starts while RDCHID's own call is paging, before it has the lock. So RDCHID hooks the service (`Hook_Device_Service` on `_VCOMM_OpenComm`, documented, present since Windows 3.1; Win32 opens reach VCOMM through the same service table entry):

- The hook counts the opens in progress and calls the next handler with the same arguments and result.
- At application time RDCHID opens only when the count is zero. Otherwise it leaves at once, and the end of the last open queues the serial event again.
- While RDCHID's open runs, another thread's open waits in the hook, before it has VCOMM's lock. It waits on a semaphore for as long as it would have waited for that lock. The wait ends when RDCHID's call returns, with or without a port; that open then goes on to VCOMM and gets VCOMM's own answer. RDCHID's thread and an open nested on it pass through.
- The waiting thread holds exactly what it would hold at VCOMM's lock, the next thing it would wait for. VCOMM already makes programs wait there for another open that may itself need the Win16 lock. RDCHID's open needs less: it runs nothing in ring 3. A handler hooked below RDCHID's that waits for a program is outside this argument; none is known.
- The hook is set only while Windows starts, before any program runs, and only when serial touch is configured: at `Init_Complete`, or at the end of a dynamic load, once that load can no longer fail, before Kernel32 is initialized. There is no late hook, because an open already in progress would not be counted. A user who turns serial touch on restarts Windows, as `docs/using/winhid-touch-serial.md` already says; a change from one port to another needs no restart.
- Without the hook (refused, no semaphore, or RDCHID loaded into a running Windows) RDCHID does not open the port. It records the refusal of an open that failed.
- Admission is one step with interrupts disabled: either the count is zero and RDCHID becomes the owner, or the retry is latched. An opener enrols as waiting in the same step that finds an owner, and checks again after its wait. The coexistence decision, the settings and the work counter are checked between the last paging call and the open, as before.
- A thread that VMM ended inside an open leaves the count standing, and RDCHID then neither opens nor unloads until Windows restarts. That is deliberate. The thread may have ended holding VCOMM's lock or only waiting for it, and RDCHID cannot tell which. Clearing the count in the first case would let the application time thread wait for a lock that nobody releases, which is the hang this section removes.
- Other hookers: one that hooked earlier is called by RDCHID, one that hooked later calls RDCHID. The entry carries the DDK's `HOOK_PROC` header, which VMM needs to unhook from the middle of a chain. If a later hooker lacks it and VMM refuses, or while any thread is inside the hook, `Sys_Dynamic_Device_Exit` refuses the unload and RDCHID stays loaded. The hook is removed as the last condition of an unload, so a refusal leaves it in place. VMM does not switch threads inside VxD code that neither waits nor pages, which closes the few instructions before the count and after it.

**Cases.**

| Case | What happens |
|---|---|
| Retry every 2 s | The timer queues the serial event, and the event requests application time. While a request is pending the timer queues no further port work. The 60 s limit still ends the window without application time. |
| Application time does not come (a full-screen DOS program, a Win16 program that hangs) | The touch screen stays without its port, or a lost port stays owed. Nothing waits: the request is a queue entry. A first open that was never tried has no failure and starts no 60 s window. |
| Settings change during an open | The pointer lock keeps the reload out; the accepted reload is run afterwards. A reload that comes from outside application time closes and opens at the next one, and has returned before that. |
| Port removed | The event sees the loss, releases held input and leaves the close owed to application time. The reopen follows 2 s after the close. |
| The message server fails | Application time is then gone for the session (KERNEL.DOC). A closed port stays closed until a restart; an open port keeps serving. A close already requested waits for the end of the session. |
| Suspension | As before. The work counter ends the step, and the next event requests application time again. |
| `Kernel32_Shutdown`, `Sys_VM_Terminate`, restart and forced restart | Input is released at once. The close runs at once if the rule allows it; otherwise the existing 50 ms retries reach it when application time has ended, or `System_Exit` leaves the port to VCOMM. A request still pending is cancelled at `System_Exit` or `Sys_Critical_Exit`; one whose callback has started has cleared its handle and is not. From those messages on nothing calls VCOMM. No exit step waits for application time. |
| `Sys_Dynamic_Device_Exit` | A queued request is cancelled first, since it may never run. At application time the port closes there. Otherwise the unload is refused, the close is requested, and the next unload request finds the port closed. Serial touch is not served in between, as after any refused unload. If the callback finds the pointer lock busy, the next unload request asks again. |
| A legacy driver or a program holds the port | VCOMM answers `IE_OPEN` and the retry window applies. |
| Windows 95, 98 FE, 98 SE, Me | One path. `_SHELL_QueryAppyTimeAvailable`, `_SHELL_CallAtAppyTime`, `_SHELL_CancelAppyTimeEvent`, `Hook_Device_Service`, `Unhook_Device_Service`, `Get_Cur_Thread_Handle` and the semaphore services have the same numbers in the Windows 95 and 98 DDKs, and VMM and SHELL only add services at the end. |

**Other calls from events.** `CM_Remove_SubTree` already runs at application time. `CM_Setup_DevNode` takes the same `CONFIGMG` path as the power request; its one caller, the PS/2 registration of a deferred node, runs when the mouse driver registers (a program's own call) or at application time, where the poll runs on 95 too. The other `CONFIGMG` calls (registry values, identity, status, allocation) do not take that path. `_SHELL_CallAtAppyTime` and its cancel only queue.

**Tests.** `tsertouch` and `tvxdlife` cover each row of the case table with a scripted answer of `_SHELL_QueryAppyTimeAvailable`, opens of other threads around RDCHID's, a refused request, hook, semaphore and unhook, and planted faults for the rule, the count, the wake of a waiting open, a late open without the hook and an unload with a thread inside. Guests: OSR2 5 times, the first Windows 95 release, 98 FE, 98 SE and Me twice each, with another program opening LPT1 and COM2 throughout RDCHID's open and retry; a shutdown and a forced restart while the port is held; tap and drag at the end of each.

## 27. Amendment: the NT 3.1 to 4.0 serial and hosted touch routes for Setup (slices T5 and T7)

This section gives the facts NT 3.1 to 4.0 Setup (record 0011, record 0019) installs, retires and checks for the two touch routes below NT 5. Both are in the first release. Setup's components are `CMP_SERIAL` and `CMP_HOSTED` (`src/nt/setup/setupcore.h`).

### 27.1 Serial touch: RDCTSER.SYS

- Package: `nt3-4/RDCTSER.SYS` with `RDCTSER.INI` (NT 3.1 to 3.51) and `RDCTSER.REG` (NT 4.0), which carry the same values. The image goes to `%SystemRoot%\System32\drivers\rdctser.sys`.
- Service `RDCTSER`: `Type` 1, `Start` 1, `ErrorControl` 1, `Group` `Pointer Port`, `ImagePath` `System32\drivers\rdctser.sys`. No tag is needed. The driver loads with the pointer ports, ahead of `serial.sys`, and its reader retries a missing port during startup (section 26.2). Both files set `ConnectMultiplePorts` to 1 for `Kbdclass` and `Mouclass`.
- Port and controller: `Parameters\SerialTouch` (REG_SZ) `COMn [baud] [controller]`, where the controller is one of the words section 26.2 and `docs/using/nt-settings.md` list (`auto` when omitted) and an omitted baud rate takes the controller's default. `SerialDevice` (REG_SZ) overrides the COM link with an NT device path. An empty `SerialTouch` leaves the route idle. Setup does not probe ports: it writes `SerialTouch` only from the user's choice. A port another driver holds stays with its owner and RDCTSER records reason 55 in `Services\RDCTSER\Diagnostics` (beside `Parameters`, not under it), so Setup warns when the chosen port belongs to an active `Sermouse` service.
- A restart starts the route. Retirement sets `Start` to 4, then removes `Services\RDCTSER` with its `Diagnostics` key. The image is removed after the restart that unloads it.
- Calibration: `Services\RDCTSER\Parameters`, the NT store.

### 27.2 Hosted USB touch: RDCTOUCH.SYS under WDMHOST.SYS

- Package: `nt3-4/RDCTOUCH.SYS`, the x86-legacy WDM 1.0 image, the same bytes as `95/RDCTOUCH.SYS`. The image goes to `%SystemRoot%\System32\drivers\RDCTOUCH.SYS`.
- Prerequisites: rdc-winwdm's host (`Services\WDMHOST` present with a `Start` other than 4 and the file its `ImagePath` names, as `winwdm:docs/using/wdmhost-keys.md` says), and rdc-usb-windows with the HID class stand-in `hidclass.sys` in `System32\drivers` (rdc-winwdm question 260 (a)). Setup refuses the component with `REASON_HOSTED` when either is missing.
- Binding: `Services\WDMHOST\Drivers\RDCTOUCH` with `ImagePath` REG_SZ `\SystemRoot\System32\drivers\RDCTOUCH.SYS`, `HardwareIds` REG_MULTI_SZ with the ids tagged `hosted` in `src/include/touch-ids.txt` (record 0030, section 3.3; never the `test-only` lines) and `Start` REG_DWORD 3, as `HOSTCTL install` writes them. Settings go to its `Parameters` subkey with the defaults of `RDCTOUCW.INF`'s `RDC_95Params`. There is no `Services\RDCTOUCH` key: NT's own loader must not start the image beside the host.
- Ownership: the host ranks a device's hardware IDs before its compatible IDs (rdc-winwdm `src/host/hbus.c`, `functionFor`), so the exact `USB\VID_xxxx&PID_xxxx` entry takes the device from the generic HID minidriver's `USB\Class_03`. The hosted reading keeps that minidriver installed and checks the owner.
- The binding takes effect at the host's next start, so a restart is needed. Retirement sets `Start` to 4. After the restart that unloads the image, Setup deletes the subkeys it owns, deepest first: `Parameters` with the calibration store below it (once its values are saved where the user keeps the calibration), then any `AddReg` subtree. It then deletes `Drivers\RDCTOUCH` and the image. NT's `RegDeleteKey` refuses a key that still has subkeys, so the order matters. `HOSTCTL remove RDCTOUCH` is not a substitute: it deletes only `AddReg` and then the driver key, and `Parameters` makes that last step fail, with the entry left in place (`winwdm:docs/using/wdmhost-keys.md`). A subkey Setup does not own is kept, and the entry then stays with `Start` 4.
- Calibration: `Services\WDMHOST\Drivers\RDCTOUCH\Parameters`. The driver recognises the hosted NT case by its absolute registry path and keeps its store under it. Below NT 5 Setup reads the hosted boot witness `CalibrationStatus\BootNonce` (`src/nt/setup/calrecord.c`). `RDCTOUCH.SYS` does not publish it yet, so the witness is pending: Setup cannot prove that the driver has reloaded a record and reports a calibration hand-off for this component as waiting. The driver change is owed here, under this record.
- **Open item, which blocks pointer input on a user's machine.** `Mouclass` connects only to the pointer ports that exist when it starts, and the stand-in makes its port inside the host's start. No released kit makes the host start early enough. On a machine where nobody has set the host's group by hand:
  - rdc-winwdm's Setup and `HOSTCTL host register` create `Services\WDMHOST` with `Start` 3 and no group (`winwdm:src/qa/hostctl.c`, `hostCreate`). rdc-usb-windows' Setup leaves that as it is, apart from its networking option, which sets `Start` 1 and leaves the group as it is. WinHID Setup writes only the `Drivers\RDCTOUCH` entry. After these three installs the host starts on demand, so USB touch does nothing after a restart until something starts the host, and the port then appears after `Mouclass` has started.
  - `HOSTCTL boot`, run by hand, sets `Start` 1 and leaves the group as it is, so on such an install there is still none. NT loads the services of a start type group by group and those without a group last, so the host still starts after the `Pointer Class` group.

  In both cases the driver binds the touch screen and answers for it while the cursor does not move, as read on NT 3.1 and 4.0 ([hosted NT readings](../testing/rdctouch-hosted-nt-guest.md)). With the host in the `Pointer Port` group the same route delivers touch on NT 3.1, 3.5, 3.51 and 4.0. The rig in `tests/guests/hosted-nt-readings` can write `Group` `Pointer Port` itself (host order `rig-group`) to read the rest of the route. That write is the rig's alone, and a pass with it does not show that a user's install works. The other two host orders read what the kits leave. rdc-winwdm 1.7 is to supply the start order (class record 0032, section 8, W5). It was not read here. **Hosted USB touch on NT 3.1 to 4.0 needs rdc-winwdm 1.7 or later.** With an earlier one Setup must not offer the component on these systems, and must say why. That check is owed under record 0011. Serial touch does not use the host and is not affected.
