#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Run from the repository root (Linux or WSL, gcc with x86 multilib).
set -eu
mkdir -p out/kbcopt
gcc -m32 -std=gnu99 -D__cdecl= -DRDCH_DOS_RESIDENT -ffunction-sections -fdata-sections -Wl,--gc-sections \
  -include string.h -Isrc/core/ps2/dos9x -Isrc/dos/core -Isrc/core/host -Isrc/include \
  -o out/kbcopt/kbcopt src/core/ps2/dos9x/test/kbcopt.c
out/kbcopt/kbcopt
