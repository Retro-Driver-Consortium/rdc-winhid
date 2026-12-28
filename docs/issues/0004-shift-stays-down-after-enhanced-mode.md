# 0004 - Shift stays down at DOS after Windows 3.x enhanced mode
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Open. RDCHDRV.SYS lets a waiting key through first; a full cure is proposed and not written.

Emulator readings only: QEMU with a Synaptics PS/2 pad, MS-DOS 6.22, Windows
3.0 and 3.1 in enhanced mode, left Shift pressed and let go some 14 times
while Windows ends. No report from a real machine.

When keys are typed while Windows ends, DOS can come back as if Shift were
held: typed text is in upper case, until Shift is pressed again. The first
counts, below, went on pressing Shift before they looked, so a stuck Shift
could be let up unseen. They do not show which driver is better:

| Driver | Windows 3.0 | Windows 3.1 |
|---|---|---|
| none | 0 of 24 | 0 of 24 |
| before the wait for a waiting key | 7 of 72 | 2 of 72 |
| with the wait | 0 of 24 | 0 of 24 |

The middle row adds three images: two without any change for this fault and one
that cleared the Shift flags at the end of Windows, which did not help.

A later count looks at Shift before each new press and stops at the first one
that is stuck. Windows 3.1, 24 ends each, the same times for the keys, judged by
what the DOS prompt then typed:

| Driver | In upper case | No keyboard |
|---|---|---|
| none | 14 | 0 |
| with the wait, and with the pad in Windows | 14 | 0 |

Windows 3.1 does this by itself. In the port traces without a driver the press
is read before Windows resets the mouse at its end and the release right after
it, and DOS still has Shift down. This count does not tell the driver from no
driver.

**Cause.** Seen in port traces of three stuck ends. RDCHCORE.BIN takes the PS/2
port back at INT 2Fh 1606h. Its first controller transaction saves a scan code
that waits in the controller. When the transaction ends, the keyboard sends its
next codes at once. RDCHDRV.SYS puts the saved code back (D2h) only when the
controller is free, so a Shift press comes after its own release. A fourth
stuck end, with a test image that decodes the pad in Windows, shows no saved
press and is not explained. The BIOS flags at 40:17h were not read.

**Tried.** RDCHDRV.SYS lets the keyboard interrupt take a waiting key before the
transaction ([record 0010](../design/0010-dos-and-3x-non-usb-slices.md), "A key
that waits when enhanced mode ends"). A key that comes between that wait and
the transaction is still saved. The trace of one end in 36 shows it (3.0, leg
w30-sl, end 7). That end counted as good, because the test pressed Shift again
before it looked.

**Proposed cure, not written.** Keep the keyboard interface shut (ADh) until every saved code
is delivered, and open it (AEh) after the last one, so that no new code can
overtake a saved one. It must end in every case: a masked IRQ 1, a BIOS that
does not read the byte, a controller that does not answer, and a second
transaction while codes are still saved. The same order is at risk wherever the
DOS core opens a transaction, not only at the end of Windows.
