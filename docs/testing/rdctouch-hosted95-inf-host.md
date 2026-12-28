# Hosted Windows 95 touch INF host checks
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

On a Windows build host, `python -B src/wdm/check_ids.py` and the
`src/wdm/test/tids.py` fixtures passed. The hosted INF bound one exact
CF-F3 hardware ID and supplied 39 settings entries plus TouchNativeAuto.
Separate altered copies were rejected for the wrong DevLoader,
HIDUSB.SYS as NTMPDriver, a DestinationDirs section, HIDCLASS.SYS in
SourceDisksFiles, a SourceDisksNames section, a HIDCLASS.SYS copy
section referenced by CopyFiles, LayoutFile, an extra hardware ID
(USB\VID_04F3&PID_2D4A), Class=HID, a missing CF-F3 ID and a generic
USB class ID. The NT section baseline and 98/Me INF cases passed.

`check_names.py`, `check_log_keys.py` and `check_settings.py` exited 0
with no diagnostics. `scripts/test_package.py` ran 56 tests, with 52
passed and four symlink cases skipped. The package fixtures verified
the hosted INF and image in the 95 release folder, checked that the
INF has no copy directives or disk sections, and rejected substitution
of the native x86 image for the hosted image.

`python -B src/wdm/build.py both` passed with WinDDK 7.1 and a separate
output root. The checks reported 66 x86 imports against the Windows
2000 tables and HID class export, 62 amd64 imports against the XP x64
kernel/HAL tables and Windows 7 x64 WDK libraries, 48 x86-legacy imports
against the Windows 98 first edition and SE exports, and 48 against the
WDM 1.0 allow list. The link map checks passed. The stamped hosted INF
named RDCTOUCH.SYS as NTMPDriver. The packaged image matched the built
x86-legacy image byte for byte.

The hosted 95 rig staged the rebuilt x86-legacy image and built its
Win32 helper with Open Watcom. The leg dry run verified 31 staged
hashes, including six USB release entries, and read the generated
FAT12 floppies back. The DOS copy command targeted
SYSTEM32\DRIVERS for RDCTOUCH.SYS. The generated guest batch contained
the replug and dialog check. The judge self-test accepted one complete fixture
and rejected 118 defective fixtures. No guest was started.

For the hosted 95 guest reading, the rig's own copy step stages
`RDCTOUCH.SYS` in `SYSTEM32\DRIVERS` and `RDCTOUCW.INF` in `INF\OTHER`,
the paths Setup will use. The guest reading covers the driver, the INF
binding and the calibration behaviour, not Setup placement. The 9x
Setup adapter (task 5.8) is not built.
