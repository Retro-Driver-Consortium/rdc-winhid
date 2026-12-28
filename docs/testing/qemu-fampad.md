<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# PS/2 touch pad family model on QEMU 11.1.2

Record 0027, section 3.7. Compile, link and host readings of `fampad`
(`qemu-models/hw/input/fampad.c`, `fampad_core.c`, `fampad_core.h`) and
of its host side (`src/core/ps2/test/famdev.c`). No guest ran.

## QEMU compile and link

The two model sources were compiled with the exact compile command of
`hw/input/tpstick.c` in the existing QEMU 11.1.2 build of the usb4-emu
QEMU tree at `7af851d1` (patches 0001 to 0006 applied), with `-Wextra`
added, using that build's generated headers read-only and writing the
objects to a scratch folder. Both compiled with no warning, again after the
ALPS v4 9-byte change and with the fault switch (`fail=`). The link and the
two device listings below are of the build with the fault switch. The objects
were linked into a separate `qemu-system-x86_64.exe` with that build's
link inputs and arguments plus the two objects; the link gave no message.

| Item | Value |
|---|---|
| Emulator version string | `QEMU emulator version 11.1.2 (v11.1.2-201-gf86bf75e-dirty)` |
| Linked executable SHA-256 | `f7fcea6db26271837f4db77665ba72802e80f96095a5403edbd81e312d1dc176` |
| `-device help` | lists `fampad` with `synpad` and `tpstick` |
| `-device fampad,help` | the properties `family`, `ss5`, `buttonpad`, `dualpoint`, `imps`, `lifebook6`, `trace`, `fw`, `fail`, `failsilent`, `touch`, `move`, `stick`, `gesture`, `reg-addr`, `reg`, `native`, `mode`, `commands`, `resets`, `modesets`, `packets`, `failures` |

`git apply --check` accepted `qemu-models/patches/0007-ps2-fampad.patch`
against `hw/input/Kconfig` and `hw/input/meson.build` of that tree; the
three files the patch creates equal the model files after normalizing
line endings. The full meson configure of a tree with the patch applied
was not run.

## Host readings

| Reading | Result |
|---|---|
| `src/core/ps2/test/tfamdev.c` with `famdev.c`, GCC, `-std=c89 -pedantic -Wall -Wextra -Werror`, 64-bit and `-m32` | 1150 of 1150 checks passed on each |
| The same with MSVC 6.0, `-W4 -Za` | no warning; 494 of 494 checks passed, before the fault switch was added |
| `famdev.c` and `tfamdev.c` with Open Watcom `wcc386 -za -w4 -bt=dos -mf` | compile only, no message, before the fault switch was added |
| `qemu-models/tests/fampad_qmp.py --engine` on `fampad_core.c` built as a GCC shared library | 354 checks passed over the 16 families, the `alps-v7,buttonpad`, `alps-v8,ss5` and `alps-v3,dualpoint` runs, and 14 families with `fail=3`, refusing and silent |
| `src/core/ps2/test/run-famdev.py` (planted faults of `famdev-mutations.txt`) | 46 of 46 rows built and printed their expected failure |

`tfamdev.c` repeats the Linux v6.12 command sequences and decodes the
packets with the Linux formulas. Per family it covers the probes of every
other family (each pad is found only by its own; Linux's `byd_detect`
also accepts every pad but the Synaptics and Elantech ones, as it accepts
a plain mouse), the fault switch (off by default; the identification
untouched, the stop at its byte, both answers, the reset, a second round),
the IntelliMouse knock, relative packets before the mode
switch, the family's identification replies and set-up, and one packet of
each kind it sends. The QMP script with
`--qemu` passed 382 checks over the same runs on that executable, paused
and without a guest; `family=lifebook,fail=1` stops the start with its
message.
