<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# T4.4 Windows 9x HID over I2C touch

## Mouse fallback with the Touch Screen collection first

On the Windows build host with Open Watcom 2, the new grace-period case
dropped the touch host but delivered no pointer event with the earlier
decoder. With the mouse layout selected on fallback, report ID 5
delivered one relative event with X 7, Y 9 and the left button down.
The fixture also used this collection order when the first Device Mode
write failed and when the mode write after RESET failed, with and
without a wired interrupt for RESET.

Both the full `python -B modtest.py` suite and the separate `--i2c`
run passed all 66 I2C checks. The full suite caught all 54 ALPS altered
copies and the PTP altered copy. `src/vxd/test/test.cmd` passed 101 HID
and option, 495 lifecycle, 162 Have Disk and 23 core I2C checks, along
with the owner, resolver, DOS header, INF and touch settings checks.
The snapshot header comparison was skipped because no snapshot was
supplied. `src/vxd/test/run.cmd` passed all 120 Winfix checks.
`src/dos/build.cmd` built all four move-check images with Open Watcom 2
and NASM. The platform pin check passed for all 55 files.
The NT host suite (`python -B src/nt/test/hosttest.py`) also passed,
including the legacy and WDM image checks.

## Touch registry types and INF encoding

With Open Watcom 2, `src/vxd/test/test.cmd` passed 101 HID and option,
495 lifecycle, 162 Have Disk and 20 handover checks, both ownership
fixtures, the DOS header check and six INF checks. The lifecycle fixture
accepted four-byte REG_BINARY and REG_DWORD and rejected short values,
an unsupported type and a missing value. The INF settings fixture
verified all 36 entries against the documented settings and defaults.
No snapshot header was supplied.

The I2C gate (`python -B src/vxd/test/modtest.py --i2c`) passed all 48
checks. In WSL, `sh src/core/i2chid/dos9x/test/i2ctouch-mutants.sh` passed
the same 48 checks and caught all 18 altered copies. With Open Watcom 2
and NASM, `src/dos/build.cmd` built all four move-check images.
No guest or hardware run was performed.

## Zero-length input and reset recovery

With Open Watcom 2 on Windows, `python -B src/vxd/test/modtest.py --i2c`
passed 48 checks. A zero-length input read preserved a held tap, both
when polling and when the interrupt line was asserted. The wired
watchdog poll also preserved it. A host-issued RESET released the tap
and restored Device Mode once. A missing completion expired, and a
failed mode write fell back to the mouse collection. Polling after owner
removal produced no read, input or mode write. The fixture log used the
approved wording and showed three contacts for its screen descriptor.

Under GCC in WSL, `sh src/core/i2chid/dos9x/test/i2ctouch-mutants.sh`
passed the same 48 checks and detected all 18 altered copies. The VxD
suite (`src/vxd/test/test.cmd`) passed 101 HID and option, 489 lifecycle,
162 Have Disk and 20 handover checks, both ownership fixtures, the
header check and six INF checks. No snapshot header was supplied.
`src/dos/build.cmd` built all four move-check images with Open Watcom 2
and NASM. No guest or hardware run was performed.

## Reset recovery and full build checks

On Windows with the pinned platform checkout, Open Watcom 2 and NASM:

- `python -B src/vxd/test/modtest.py --i2c` passed, including reset
  release, Device Mode reapplication, fallback mouse reports after a
  failed reapplication and a mode-less touch-only descriptor. The PTP
  fixture produced 240 counts of horizontal movement, -4 wheel detents,
  one left click and one right click, with 4 empty reads in 179 reads.
- `python -B src/vxd/test/modtest.py` also passed the PS/2, SMBus, ACPI,
  I2C ownership and resolver fixtures, plus 54 ALPS and one PTP altered
  copy. `src/vxd/test/test.cmd` passed with 101 HID/option, 489 lifecycle,
  162 Have Disk and 20 handover checks, the owner and resolver fixtures,
  and the header and INF checks. No snapshot header was supplied.
- `src/vxd/test/run.cmd` passed all 120 `winfix` checks.
- `src/dos/build.cmd` built PLATCORE.BIN, PLATDRV.SYS, PLAT.386 and PLAT.VXD
  and passed its link checks. The outputs are the build's move-check
  images.

In WSL with GCC, `sh src/core/i2chid/dos9x/test/i2ctouch-mutants.sh`
passed the baseline and caught all 16 altered copies. The added copies
ignored the reset, ignored a failed mode resend, or attempted a mode write
for a mode-less descriptor. There was no guest or hardware run.

## Earlier host readings

- `python -B src/vxd/test/modtest.py --i2c` with Open Watcom 2 passed on
  the Windows build host. The synthetic screen accepted Device Mode 2
  in numbered (extended report ID) and unnumbered SET_REPORT commands.
  The host ignored the mouse collection in touch mode. A tap gave an
  absolute left down at (24000, 46000) and a left up on an idle IRQ
  tick. A two-finger movement gave vertical and horizontal detents.
  A configured three-finger tap queued the set-1 Windows+D make and
  break bytes, including the E0 prefixes. The harness also observed
  the configured rotation, a release at PCI owner removal and at
  shutdown, fallback mouse motion after a rejected mode switch, and
  mouse ownership when TouchEnable was zero.
- The existing precision touchpad fixture in the same run gave 240
  counts of horizontal movement, -4 vertical wheel detents, one left
  click and one right click, with 5 empty reads in 179 input reads.
- `wsl --exec sh src/core/i2chid/dos9x/test/i2ctouch-mutants.sh` passed
  the baseline under GCC. All 13 altered copies compiled and failed
  an assertion. The changes covered enable, settings, command type,
  mode error handling, unnumbered reports, I2C framing, idle ticks,
  absolute output, vertical and horizontal detents, key prefixes and
  break bits, and release on removal.
- Open Watcom compiled `touchhost.c`, `twhid.c`, `twgest.c` and
  `twcfg.c` with the production Windows VxD compiler switches. Linking
  only those objects as a raw binary with `option nodefaultlibs`
  succeeded without any runtime library. The isolated link issued a
  missing stack segment warning. An extra strict ANSI probe with
  `-za` rejected the existing push/pop pack pragmas in `twproto.h`.
  The production Windows switches accept those pragmas.
- Open Watcom separately compiled `i2c.c` with the VxD compiler
  switches, both with and without `WIN9X`, using local declarations
  for the platform interfaces. Both object builds passed. The
  production link against the pinned platform inputs remains pending.

## Earlier VxD script attempts

`src/vxd/test/test.cmd`, `src/vxd/test/run.cmd` and `src/dos/build.cmd`
each returned 1 at the platform pin check. Open Watcom 2 and NASM were
selected, but the pinned platform checkout was unavailable within the
permitted workspace. The VxD lifecycle suite, setup-helper suite and
production module compile and VxD link remain pending. There was no
guest or hardware run.
