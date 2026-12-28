# 0014 - Windows Me: a USB touch screen is not heard after some first starts
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Fixed for a device without relative input: RDCTOUCH.SYS gives Me
one mouse collection and Setup makes none of the other
([record 0002](../design/0002-touch.md)); Setup offers the screens. A device
with relative input keeps two and may meet this. Forced with the absolute
collection declared last: silent in 3 of 4 first starts with the old driver,
heard in 4 of 4 with the fix.

Emulator readings only. In the first start of Windows Me after Setup the touch
screen at times does nothing at all: 5 of 21 such starts, 4 of 14 with the
VMOUSE hook of record 0039 and 1 of 7 without it. More touches do not help.
Unplugging the screen and plugging it in again did, in the one run that tried
it. A USB mouse added in the silent start works. In two silent starts an ordinary restart healed: the next start heard the
screen.

**Where the reports stop.** Read in memory of five silent guests:
RDCTOUCH.SYS had taken all 62 reports of the first drag and had given
HIDCLASS.SYS 62 absolute reports. The keyboard collection and the relative
mouse collection were open, the absolute mouse collection was not, and
VMOUSE.VXD had got nothing. After a replug all three were open.

**When.** Every silent start had installed the relative mouse collection first
(its driver key `Mouse\0001`, that of the absolute one `Mouse\0002`): 5 of 8
starts with that order, none of 16 with the other.

**Mechanism, inferred from the readings.** Windows Me does not always open the second of two HID
mouse collections it installs in one start. RDCTOUCH.SYS offers two
(`src/core/touch/core/descbuild.c`). Why MOUHID.VXD leaves one out was not
read.

**Taps missing in long loops.** Some loops of 200 taps on Me lost 1 to 4 tap
logs, with the old driver as with the fix. Four loops with the fix, with the
test rig keeping the screen and memory at a miss, ran 800 taps of 800. The
control without any RDC driver (Windows' own tablet) lost two, and both logs
were there 4 s later with the whole tap: the rig could read a tap's log before
it was written. No sign of a tap lost by RDCTOUCH.SYS; the earlier misses
themselves cannot be proven either way.
