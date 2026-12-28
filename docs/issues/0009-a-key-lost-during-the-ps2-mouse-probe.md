# 0009 - A key typed while the PS/2 mouse is probed can be lost
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Fixed after 0.0.1.0's first cut; host cases only. Found by reading the
code; not reproduced, and no report from a real machine.

**What is lost.** On Windows 2000 to 7 the PS/2 filter (`wdmps2.c`) talks to the
mouse by polling the controller after a start or a resume. A keyboard byte that
it reads from the shared data port meanwhile is dropped (`AuxRead`), so one byte
of a key typed during the probe is lost. A lost release can leave that key held,
Shift for example.

**Who meets it.** Every install that probes the mouse. With `Ps2Touchpad` at 0
the filter now also probes for a TrackPoint alone, under `StickMiddleScroll` or
a Stick setting, so those installs meet it too.

**How it clears.** Press the key again.

**Fix.** The filter shuts the keyboard interface (ADh) while it probes and opens
it (AEh) on every way out, so a key typed meanwhile waits in the keyboard, as
far as the keyboard's own buffer holds: a probe with two mouse self tests takes
about a second, and a keyboard with a 16-byte buffer drops what is typed beyond
it. A byte of the keyboard that already waits in the controller is left there for
`i8042prt`, and the probe is put off. A controller that does not take ADh is not
probed then either. One that does not take AEh gets it again from the driver's
worker.

A probe that is put off is tried again at least 500 ms later. After 20 in a row,
as when nothing ever reads the waiting byte, the filter gives the touch pad up
until i8042prt sets the mouse up anew, and says so in the log. The interface is
open then; the unread byte still blocks the controller's output, as it did before
the probe.
