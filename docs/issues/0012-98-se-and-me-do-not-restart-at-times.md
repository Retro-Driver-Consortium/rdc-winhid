# 0012 - Windows 98 SE and Me: a restart does not come at times
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Fixed in RDCHID.VXD for the stop its poll caused on Me (record 0025,
3.1.1; [reading](../testing/rdchid-restart-9x.md)). Why Windows loses the
wake-up is inferred, and Windows can lose it without RDC WinHID.

Emulator readings only (QEMU, one processor). No report from a real machine.

A program asks for a restart, the desktop stays, and nothing more happens. It
was seen once on 98 SE, with a USB touch screen on `RDCTOUCH.SYS`, and once on
Me, in the start in which RDC WinHID was removed. Both runs used a build before
the driver of a touch screen took over at the restart. The memory of both was
read: the time-out list of [issue 0010](0010-98-se-a-program-stops-in-sleep.md)
was running, so this is another fault. On 98 SE the shutdown had begun: the
status program was gone, and the program that asked for the restart was still
there.

**Series of restarts.** Each start had a touch and ended with a restart: five
after the installation and five after the removal, or ten without the
software. One emulator run each.

| System | With RDC WinHID | Without it |
|---|---|---|
| 98 SE | 10 of 10 came | 10 of 10 came |
| Me | the second did not come, and the run ended there | 10 of 10 came |

The one on Me that did not come has the stopped time-out list of
[issue 0010](0010-98-se-a-program-stops-in-sleep.md), whose cause is proven on Me
(Windows' own VMOUSE.VXD, with and without RDC WinHID), so it is that fault and
not this one.

**Without RDC WinHID.** The test rig's first start of a guest installs nothing
and ends with switching Windows off. Over all logs kept, Windows had not
switched off 300 s later in 46 of 2857 such starts on 98 SE and in 17 of 1690
on Me. That is a shutdown and not a restart, and nobody showed that it is the
same fault.

**Appy time on Me.** In stopped restarts with RDC WinHID the list of global
time-outs ran, the flag of SHELL.VXD for waiting Appy events was set, and
RDCHID.VXD's poll stood first in its queue, with two of Windows' own entries
behind it. MSGSRV32, which runs these events, had not been woken.

**Without RDC WinHID, one sample.** A start of the test rig stalled before
Setup had run: the rig's DOS box stayed black for 900 s. In its memory no
VxD of RDC WinHID was loaded, the time-out list ran, the flag was set and the
same two entries of Windows waited in the queue. So Windows can lose this
wake-up by itself, and part of the stops counted with RDC WinHID may be
Windows' own. It was a start and not a restart, it was seen once, and it gives
no rate.

**How a stop is told apart.** The memory of a stopped guest is read for the
time-out list, the flag and the queue. A stop with RDCHID's poll first in the
queue is counted as ours. A stop with no entry of RDCHID in the queue is
Windows' own. Anything else is told as it is read. A stop with RDCHID.VXD
loaded counts against a release reading in every case; the reading of its
memory only says why.

