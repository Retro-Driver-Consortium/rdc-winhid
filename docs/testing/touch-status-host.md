<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCTOUCH slot status host tests

The native x86 lifecycle fixture built with WinDDK 7.1 before the driver
change and failed at the assertion that Get Version advertises Status.

The focused WinDDK 7.1 run then passed 289 lifecycle, control and
diagnostic cases across the native x86 and legacy fixtures. The status
cases read an empty slot table, one screen, a screen and pen sharing an
ID and generation, two devices in slot order, and eight rows with nine
devices added. The tests observed new generations on slot reuse and on
stop followed by start. They also checked retired handles, the 15-byte
failure, the 16-byte header-only reply and complete replies, and spin
lock release after failed reads.

Synthetic input changed the active revision and left the withheld
revision stable. The native fixture exercised the Windows 2000
session-zero rule, the XP console ID rule, and requestor-session lookup
failure. The fixtures covered native mode, a halted reader, a failed
halt status, and a device switched off by its setting.

WinDDK 7.1 built the native x86, amd64 and legacy x86 images.
The native import allow lists, Windows 98 export checks,
`check_imports.py` and `test/timports.py --native` passed. The
log argument checks passed. The full log check reported the pending
inventory entries for this slice and changes in the shared worktree.
No guest or physical device was used.
