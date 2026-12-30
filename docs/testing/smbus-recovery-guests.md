# SMBus pad and TrackPoint after lost transfers: guests
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

Emulator readings of record 0027, section 10.1. The pad is the RMI4 SMBus model
at 2Ch with a TrackPoint behind F03, in a test build of QEMU that loses or cuts
one chosen transfer and resets the stick or the pad on demand. Real hardware
has not been read.

Four faults, one after the other in a running guest: the read that takes the
stick's reset reply is lost; it comes short; the stick resets inside a packet;
the pad resets and the status read that tells of it is lost.

| Guest | Kit | After each fault | Pad, stick, buttons and scrolling afterwards |
|---|---|---|---|
| XP | 0.0.1.0, two runs | The stick stays silent after the first three; in one run the pad came back after its reset and brought the stick with it, in the other neither did | They work in the first run; in the second the pad moves the pointer, the stick does nothing |
| XP | 548efacc, three runs | Pad configured and stick reporting every time | They work in two runs; in the first one pad stroke moved nothing, which was a stroke of 0.36 s; the other two runs used one of 1.1 s |
| 98 SE | 0.0.1.0, one run, two starts | The stick stays silent after the first three; after the pad's reset neither comes back over SMBus | Most checks of the pad and the stick fail |
| 98 SE | 7a26e553's `RDCHID.VXD` with an earlier build of Setup, one run, two starts | Pad configured and stick reporting every time | They work |

One run on 98 SE went through Setup's window with PS/2 and SMBus both selected
(548efacc). The pad moved the pointer and the keys moved the choice at the
restart question, the log said "installed-restart" for both devices, and after
the start the pad was served over SMBus and came back from the four faults.
That start was a cold one of the installed disk: the emulated PC did not come
up from the warm restart, because its APIC held the timer interrupt back before
Windows had loaded.

Not read: the driver's question and its limits on real hardware, 95, Me, and
Windows NT 3.x, 4.0, 2000, Vista and 7 with these faults.
