<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Platform generation

This C89 library implements the platform-generation classifier in design
record 0017, section 4.1. Callers supply DOS or VxD capability and option
words, or NT inventory flags. The library also answers function ownership
queries and checks file versions against caller-supplied floors. Platgen
will carry the floor table once the W0, W2 and W3 levels are defined.

Set PLATFORMDIR to the pinned platform checkout. Under WSL, use its WSL path
and run `sh src/core/platgen/test/build.sh` for the GCC fixtures. Under
Windows, use its Windows path and run `src\core\platgen\test\build.cmd` for
the Open Watcom and MSVC 6.0 compile checks. Set WATCOM and MSVC6DIR if the
kits are outside tools/watcom and tools/msvc600 in the worktree.
