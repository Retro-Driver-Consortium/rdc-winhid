# 0011 - A touch pad report can be dropped when Windows' clock steps
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Open for one case in RDCHID.386 and RDCHID.VXD, described below. No
report from a real machine.

The decoder drops a report of a touch pad when its next byte comes too late. It
reads the time from Windows (Get_System_Time). That clock can stand still for
some 52 ms and then go on by some 54 ms at once, probably when a timer tick is
served late. Read on Windows 3.11 in the emulator, against the processor's time
stamp counter: 22 such steps in 600 clicks, none backwards. A step between two
bytes of a report looks like a pause. That could account for the lost releases
below; where a step fell in one of them was not read.

RDCHID.VXD takes its time from the time stamp counter, and from Windows only on
a CPU without one or when the counter could not be measured at the start. Its
bytes can still be read late. Emulator readings, runs of 600 clicks of a
TrackPoint with the former 40 ms: none lost in 7200 on Windows 95 OSR2, 98 SE
and Me, and one release lost in 1200 on 98 SE without the counter. The bytes of
that report were 112 ms apart by the counter, and the button stayed down until
the next click ended. Whether a real computer pauses that long inside a report
is not known. With the present rule none was lost in 3000: 600 clicks each on 98
SE, Me and 95 OSR2 with the counter, and on 98 SE and 95 OSR2 without it.

A pad repeats its reports while a finger is on it. A TrackPoint behind the pad
states the release of its button once. When that report is dropped, the button
stays down until the stick reports again.

**Changed in RDCHID.386 and RDCHID.VXD.** A Synaptics report is kept when its
next byte comes within less than 500 ms, with the exception below, and dropped
from 500 ms on. Emulator readings, Windows 3.11, 600 clicks of a TrackPoint in
each run: with the former 40 ms a release was lost in 3 of 4 runs, with the
present rule in none of 7. The older Synaptics format, which RDCHID.VXD also
reads, has no stick behind it and keeps the 40 ms.

**Open.** After more than 40 ms and less than 500 ms the report is still dropped
when the next byte looks like the first of a report, that is, a byte from 80h to
87h, 90h to 97h, A0h to A7h or B0h to B7h. Without that exception a report that
lost its end would swallow the one after it. In a report of a stick only the two
motion bytes can have such a value. Host readings with the real decoder, a pause
of 60, 100, 300 or 490 ms at each of the five places, random motion, 2000
releases for each pause:

| Release that pauses | Lost with 40 ms | Lost with the present rule |
|---|---|---|
| of a TrackPoint behind the pad | 2000 | 113 |
| of the pad's own button | 2000 | 149 |

A report that lost its end, with the next one 60, 100, 300, 490 or 600 ms later:
none of 2000 lost and none joined from two, with either rule. When the next one
follows after 1 or 30 ms, both rules lose the same: 800 releases of the stick and
924 of the pad in 2000.

**Possible cure.** Take the time of a byte from the time stamp counter, or see
the step itself, so that a pause is measured and not supposed. The rate of the
counter can change with the speed of the processor on some computers.
