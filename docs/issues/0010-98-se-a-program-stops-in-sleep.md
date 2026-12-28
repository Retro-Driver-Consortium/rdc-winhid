# 0010 - Windows 98 SE and Me: programs that wait in Sleep never go on
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Open until the fix ships. The fix is built
([record 0039](../design/0039-vmouse-stale-cancel.md)): RDCHID.VXD keeps
VMOUSE.VXD's cancel from reaching an event that is no longer VMOUSE's, and in
the emulator the loops then run to their end. The cause was caught on Me:
Windows' own VMOUSE.VXD cancels the event of its last absolute report when that
event is long done, and takes one of the virtual machine manager with it. Two
readings caught it in the act, with and without RDC WinHID. 98 SE has the same
code; there the moment itself has not been read. It needs an absolute pointer,
such as a touch screen or a tablet.

Emulator readings only: QEMU, one processor, a USB pointing device that is
dragged again and again while a test program starts and waits. No report from a
real machine, and none was tried.

At some point the test program does not go on. The pointer, the desktop and the
clock still work, but everything that waits for a time stands still: a program
in `Sleep()`, and a restart. Windows has to be switched off.

| Emulator | RDC WinHID | Runs that stopped, of all | Drags before a stop |
|---|---|---|---|
| QEMU 40 drags | installed | 2 of 4 | 5, 3 |
| QEMU 40 drags | not installed | 0 of 1 | |
| QEMU 150 drags | not installed | 2 of 2 | 3, 44 |
| QEMU with the FNSAVE correction, 150 drags | installed | 2 of 2 | 1, 25 |
| QEMU with the FNSAVE correction, 150 drags | not installed | 1 of 2 | 136 |

The other run on the corrected emulator ended after 28 drags for another
reason: the test program did not begin, and the list below was running.
Four more runs of 150 drags were ended by hand after 14 to 36 drags without a
stop, two with RDC WinHID and two without.

On Windows Me each loop has up to 100 drags, on the corrected emulator. All
runs in this table stopped with the list standing still:

| Windows Me | Runs | Drags before the stop |
|---|---|---|
| tablet, RDC WinHID not installed | 5 | 7, 29, 49, 49, 58 |
| tablet, RDC WinHID installed | 4 | 0, 22, 40, 47 |
| touch screen on RDCTOUCH.SYS | 3 | 4, 10, 13 |

So Windows has the fault without the drivers here, and a touch screen on
RDCTOUCH.SYS may meet it sooner. Runs that ended for another reason are not in
the table. The numbers are too small for more.

**Cause.** VMOUSE.VXD queues an event in the virtual machine manager for each
report of a pointer and keeps its handle. The event of a relative report clears
the handle, that of an absolute one does not (code of a running Me and of a
running 98 SE). When the focus goes to another virtual machine, VMOUSE cancels
the event of the handle it kept. That event is long done, and its place may
belong to another one by then. When it is the event with which the manager works
off its list of global time-outs, no time-out runs again. On Me a breakpoint
showed this in two runs, one with RDC WinHID and one without it: the cancel came
from VMOUSE, for that event. In the first it came 96.6 s before the memory was
copied, and the list had stood for 96.7 s. The other stopped guests
were read after the fact; they show the same stopped list.

**What the driver can do.** The fault is not in the drivers here, but
RDCTOUCH.SYS can send two relative reports at rest after a touch, whose events
clear the handle. That change is written; no guest reading has shown yet that it
helps. It cannot help a tablet that Windows' own drivers serve.

**What was read before.** The memory of seven stopped guests of 98 SE
was read, three of them without RDC WinHID. In each the list of global
time-outs of Windows' virtual machine manager had not been worked off for as
long as the guest stood, some 158 s in the short runs. In the runs without RDC
WinHID none of its drivers is in memory. A known fault of QEMU, an FNSAVE
across a page boundary that writes to the wrong page, is not the cause: the
corrected emulator stops too.

How to tell it: the head of the list keeps the uptime in milliseconds at +10h
and the time since the list was last worked off at +0Ch. Only the second one
shows a stop; it is 0 in a guest that runs. A first reading of these runs took
the first one and counted stops that were none.

**Windows Me.** The same state was read in one run without RDC WinHID, at the
49th drag on the corrected emulator, with none of its drivers in memory, and in
stopped runs with it. One of those was asked for a restart when it stopped.

**Windows 98 first edition, cause open.** The state was read in one stopped run
with RDC WinHID. One run without it stopped at drag 37 with the list running,
which is another fault.

**Test runs.** On Windows 98 SE and Me a reading whose list stands still in memory
has no result. It is repeated, at most three times, and the record names each repeat.
