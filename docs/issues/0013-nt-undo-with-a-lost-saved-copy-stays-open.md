# 0013 - Windows NT 3.1 to 4.0: an undo with a lost saved copy stays open
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Open. The upgrade case is handled on the branch of the next version; a guest has not read it. Read from the code and from host runs; not seen in a guest or on a real machine.

## What blocks

Setup is undoing a change that it could not complete, and a saved copy that the undo needs is gone, damaged or cannot be read. Both are needed: the failed or interrupted change, and the bad copy. A copy exists only where Setup replaced or removed a file, so a first installation on a system with no file of these names has none.

The undo then ends with the existing failure. On NT 3.1 to 4.0 it has first given back the ports that the change took out of use, and it asks for the one restart that loads them. The record stays open:

- installing again repeats the undo, which fails again;
- removal and upgrade are refused because of the record.

This lasts as long as the copy stays bad. A run after the copy is readable again finishes the undo.

**Input.** After a failed first installation, Windows' own `i8042prt` is on again. After a failed upgrade, from the code only: `i8042prt` stays off, `RDCPS2` stays on with the file now on the disk, and if that file does not load there is no PS/2 keyboard or pointer.

## Not this: a plain interruption

A power cut with every saved copy whole does not lead here. `interruptions` and `later_cuts` in `src/nt/setup/test/tapply.c` cut a first installation, an upgrade, a removal, an undo and the deferred file paths at every step, restart, run Setup again and require a closed record that matches either the old or the new state. Their port model refuses a saved copy that did not reach the disk. `undo_restarts_end` cuts the undo that ports are given back in.

## Smallest change proposed

Where a step's saved copy is not good, leave that step as it is, report it as kept, undo the other steps and close the record with the existing failure. A later run then plans from what is on the disk. Before an upgrade path ships, that change also has to end with a working driver for the port: either the earlier file, or `i8042prt` given back and `RDCPS2` off.

## What the next version does

Record 0011, section 7.6.2, "Undo with a lost saved copy". For an upgrade whose replaced file was Setup's own: the newer file stays, the record closes, and Setup removes that driver so that Windows' driver serves. Host fixtures only; a guest reading with two kits that differ in one driver is owed. A lost original of a file that was there before Setup, a file that is not whole and an absent file still hold the record open.

## A manual way out (draft for the user's documents; not shipped, not verified)

No tested way exists. The least that can be tried, because it changes no driver and can be taken back:

1. Make sure that the keyboard works, or connect one that does.
2. In `%SystemRoot%\RDCHID`, rename the folder `Record` to `Record.old`. Do not delete it: it holds the only description of what Setup changed.
3. Restart Windows.
4. Run Setup from the extracted release again.

Not verified: that Setup accepts the files and service entries that the unfinished change left, and that the installation identity under `HKEY_LOCAL_MACHINE\Software\RDC\WinHid` does not refuse the new record. Do not use this where `i8042prt` is off and the keyboard is dead: nothing in these steps turns it on.
