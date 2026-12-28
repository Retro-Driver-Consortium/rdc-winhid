<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT wheel and settings host checks

Ran the focused NT host fixtures with the pinned platform, MSVC 6.0
and the NT 4.0 DDK. The fixtures used the same stage, compiler options
and mutation checks as the NT host suite.

Against the previous sources, the PS/2 filter fixture observed the
original wheel direction in native pad output and i8042prt packets.
The legacy and WDM input fixtures observed reversed pinch detents with
MouseInvertWheel enabled. The old settings check missed the qualified
coverage cases and accepted invalid image qualifiers. The old keyboard
log check accepted the local virtual-key copies sent to Win32 debug
output and file writes.

After the changes, the PS/2 fixture observed both axes reversed before
routing, an unchanged absolute packet and a partially consumed batch
whose retried packets retained their edited deltas. The two input
fixtures observed unchanged pinch direction and a pending helper wait.
The WDM input fixture also passed the eight named Windows profiles.
The focused mutation run caught the PS/2 routing and inversion changes
and the reintroduced pinch inversion in each build.

The updated settings check rejected the original INFs for three
unused PS/2 values and three missing values in each affected SMBus
or HID over I2C package. The corrected packages and their defaults
passed. Planted rows exercised qualified coverage, an unknown image
and an image outside nt_images. The log check rejected the planted
OutputDebugString, OutputDebugStringA, OutputDebugStringW, WriteFile
and WriteFileEx calls carrying a local copy of a virtual key.

These are host observations. Full suite, guest and hardware runs
remain outside this reading.
