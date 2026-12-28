# 0008 - The wheel knocks are sent before the TrackPoint read-ID
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Open. Found by reading the code; no report, and no device is known to
be affected.

On Windows 9x (`ps2.c`) and in the NT 3.x and 4.0 driver (`ntps2.c`) the
IntelliMouse knock sequence is sent first, and the TrackPoint read-ID only when
the mouse ID is still 0. Record 0001, section 19.2 has the read-ID first. A stick
that answers the read-ID and also took the knocks would be left a wheel mouse,
without the safety step and the Stick settings. The documented TrackPoint
variants have no wheel and keep ID 0.
