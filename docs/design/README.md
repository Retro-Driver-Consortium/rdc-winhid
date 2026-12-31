# Design records

One numbered record per design, written and agreed before its code
(`AGENTS.md`, "How work is done"). A record is named `NNNN-short-name.md`,
numbered in the order the records are opened; a number is never reused. Its
status line says whether it is proposed, agreed, or replaced (and by which
record); a record changes nothing until it is agreed.

| Record | What it decides | Status |
|---|---|---|
| [0001](0001-scope-layout-and-move.md) | Scope, repository layout, the per-system driver structure, the dependencies on rdc-platform-drivers, the Precision Touchpad question, the configuration clients, the move of the code with its history, and the staged plan with guest proof | Proposed |
| [0002](0002-touch.md) | Touch screens, pens and precision touch pads from TOUCHWIN 1.0: what is taken and its notices, the mapping onto this repository, one owner per device, USB touch as a WDM 1.0 HID minidriver (native on 98 and later, hosted on 95 and NT 3.1 to 4.0) with the contracts owed by other repositories, the matrix, settings, helpers, tests, the calibration program, the target machines, and the layout and driver model | Accepted |
| [0002 supplement](0002-supplement-touch-pad-parity.md) | The touch pad parity table of record 0002, section 5.1: TOUCHWIN's pad mode against both touch pad engines, row by row | Supporting table |
| [0003](0003-nt-horizontal-wheel.md) | Native horizontal wheel input on Vista and Windows 7 | Accepted |
| [0004](0004-i2c-owner-start-diagnostics.md) | PCI I2C owner start diagnostics and the AML parent lookup pin | Accepted |
| [0005](0005-i2c-touch-pointer-install.md) | I2C touch pointer installation on Windows 98 and Me | Accepted |
| [0006](0006-troubleshooting-info-and-logging.md) | Troubleshooting information: the driver logs with their levels and budgets, the refusal records kept across a restart, the detection evidence, the report from the settings program and its command lines, and what a report never holds | Accepted |
| [0007](0007-rdchid-vxd.md) | RDCHID.VXD for Windows 95, 98 and Me (identity, contents, loading, the pointer path, coexistence, the I2C client over the platform's bus table, troubleshooting), the PS/2 port without IRQ 12, and the first form of RDCHCF32.EXE | Proposed |
| [0008](0008-nt-images.md) | The NT images: names and INF branding, the SMBus pad ids on 2000 to 7 without the ACPI table reader, the settings table and the reader of winhid's own names, the control device per image, the log, refusal records and evidence on NT, the engine gaps and the TrackPoint | Proposed |
| [0009](0009-rdchmon.md) | `RDCHMON.EXE`: the wheel, horizontal scroll, back and forward, autoscroll and 1 ms timer helper on NT, and the driver's wheel channel and button capture | Proposed |
| [0010](0010-dos-and-3x-non-usb-slices.md) | Non-USB DOS and Windows 1.x to 3.x slices, PS/2-first work order, coexistence, guest proof and release layout | Proposed |
| [0011](0011-install-and-use.md) | Per-system installation, use, upgrade and removal, package selection, ownership and handback, diagnostics, calibration, guides and Q80 to Q100 | Proposed |
| [0012](0012-common-core.md) | One common core per driver engine and protocol, thin platform layers, and the staged plan and tests for consolidating the existing copies | Proposed |
| [0012 supplement A](0012a-ps2.md) | PS/2 pads, sticks, mice and the 8042 boundary | Supporting table |
| [0012 supplement B](0012b-engine.md) | Touchpad gesture engine | Supporting table |
| [0012 supplement C](0012c-smbus.md) | SMBus common core | Supporting table |
| [0012 supplement D](0012d-i2chid-hid.md) | HID over I2C and HID report parsing | Supporting table |
| [0012 supplement E](0012e-platform-build.md) | Platform dependencies and common build contract | Supporting table |
| [0012 supplement F](0012f-hooks.md) | Complete platform hook catalogue and execution contexts | Supporting table |
| [0013](0013-status-and-calibration-programs.md) | First-release status, calibration and Setup calibration hand-off across DOS and Windows | Accepted |
| [0014](0014-status-and-calibration-later.md) | Status and calibration items after the first release (stub list) | Draft |
| [0015](0015-cf-f3-usb-touch.md) | Panasonic CF-F3 USB touch binding and absolute mouse calibration | Accepted |
| [0016](0016-device-report.md) | The device report: raw HID and USB descriptors with their parse and findings, the last refused start, USB devices winhid does not serve read through the hub, the platform inventory, the binding with file hashes and build ids, calibration and platform pairing in Save Report and the quick save; new Get snapshot blocks and capability bit 13; the saves from the status programs | Proposed |
| [0017](0017-step-b-platform-input-move.md) | Step B: the platform's remaining input on DOS, Windows 1.x to 3.x, the 9x interim I2C client and NT moves here, and I2C keyboards on DOS and Windows 1.x to 3.x are added; per-system targets, the DOS module interface 1.1, the platform-generation classifier and Step B floors, coexistence, Setup handover and the pairing matrix, slices with their readings, and the per-system retirement | Proposed |
| [0018](0018-platform-input-relocation.md) | The platform's input code moves here as a plain file move: the input halves of the DOS core and PLAT.386 become winhid drivers (RDCHDRV.SYS with RDCHI2C.MOD, RDCHID.386 with the I2C client), PLAT.VXD drops its interim client, the NT input images are deleted; interface contracts, memory budgets, identical-behaviour verification, slices and release 1 scope | Proposed |
| [0019](0019-setup-installers-and-platform-part.md) | Setup installers: detect and preselect on every system, the NSIS front end for Windows 95 to 7 and the native installers for DOS, Windows 3.x and NT 3.1 and 3.5, how Setup installs, updates and removes the platform I2C part from its own package, and no refusal of newer Windows | Proposed |
| [0020](0020-usb-game-pads.md) | USB game pads: rdcupad.sys moves here from rdc-usb-function-drivers (task 8.3), its build, tests, release layout and the Setup part | Proposed |
| [0021](0021-wdm-smbus-discovery-log.md) | WDM SMBus discovery and removal diagnostics | Accepted |
| [0022](0022-smbxp-hardware-settle.md) | XP hardware settle for the q35 SMBus guest reading | Accepted |
| [0024](0024-i2c-read-trace.md) | Opt-in Windows 9x I2C read trace and Step A evidence | Diagnostic |
| [0025](0025-poll-outside-critical-section.md) | Windows 9x input read and pointer delivery outside the critical section on Windows 98 and Me | Accepted |
| [0027](0027-release1-device-families.md) | More PS/2 and serial device families in release 1 (tasks 8.8 to 8.10, 8.12, 8.13 and 8.18), and the design of release 2 task 8.11: placement in the merged core, the per-build family mask, the probe order, host identity for FocalTech and Lifebook, the VMware absolute pointer and its absolute sink, TrackPoint variants and the SMBus F03 transport, the older ELO and PenMount serial formats, models, proof and slice order | Proposed |
| [0030](0030-usb-touch-binding.md) | USB touch and pen binding framework (task 8.16): bindings and the id list grammar, the profile table, composite function selection, roles and pass-through, pen and touch groups, vendor packet panels and Wacom modes, and what release 1 holds now | Accepted |
| [0031](0031-i2c-touch-quirks.md) | I2C touch quirks (task 8.14): the I2C HID quirk table and what each flag changes, power and reset sequencing with the Device Tree timing data, ACPI matches and the route choice of one node, the ELAN and Goodix protocol decoders, hid-multitouch rows on I2C, Wacom I2C pens, vendor features and other collections, and the contracts owed by rdc-platform-drivers | Accepted |
| [0032](0032-apple-usb-trackpads.md) | Apple USB trackpads (task 8.17): the bcm5974 families and the Magic Trackpad 2 over USB, their ids and interfaces, the mode switches and the way back, the decoders and their frames to the touch pad engine, and the family of the driver of record 0034 | Proposed |
| [0033](0033-9x-setup-engine.md) | The Windows 95, 98 and Me Setup: the engine `SETUP.EXE` and the device install helper `RDCHDI.EXE`, facts and components, the order of files, registry and devices, interruptions, removal, and `/verify` | Accepted |
| [0034](0034-usb-touch-pads.md) | USB touch pads (tasks 8.5 and 8.17): one WDM HID minidriver for every USB pad, how a pad is claimed and handed over, and what stays with rdc-usb-function-drivers | Proposed |
| [0037](0037-game-pads-on-95-and-nt.md) | USB game pads on Windows 95 (a VJOYD mini-driver) and Windows NT 3.1 to 4.0 (the WinMM joystick driver), over the hosted pad driver | Proposed |
| [0039](0039-vmouse-stale-cancel.md) | Windows 98 and Me: VMOUSE.VXD must not cancel an event that is no longer its own (issue 0010) | Proposed |
| [0040](0040-windows-95-usb-touch-pointer.md) | Windows 95: winhid moves the pointer for USB touch screens | Proposed |
| [0046](0046-winhid-without-dos.md) | DOS and Windows 1.x to 3.x are out of rdc-winhid | Accepted |
| [0047](0047-live-input-data.md) | Live input data for the settings window: one read-only call beside Status with the contacts, buttons, motion and counters of each device, collected only while a program asks | Proposed |
| [0048](0048-settings-without-restart.md) | Settings that take effect without a restart: the request to read them again, the answer that names what still waits, and what each setting needs | Proposed |
| [0049](0049-settings-window.md) | The RDC WinHID Settings window: a list of devices and pages, live input, settings with pictures, one Apply, drawn by the program on every Windows | Proposed |
| [0050](0050-install-folder.md) | The folder RDC WinHID is installed in: which can be chosen, how Setup finds it again, and what follows it | Proposed |
| [0051](0051-repair.md) | Repair: the update of an installation to the version it has, and missing menu items | Proposed |
| [0052](0052-setup-window.md) | The window of the three Setups: the look of the settings window, its pages, and how each Setup fills it | Proposed |
| [0053](0053-pad-settings-9x.md) | Drag lock, pinch and pointer acceleration on Windows 95, 98 and Me: the settings of the NT drivers, with the same limits and defaults, and how a pinch presses Ctrl | Proposed |
