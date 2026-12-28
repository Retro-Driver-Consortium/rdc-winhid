<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 95 and 98-me Setup readings

One reading per guest runs the kit's `SETUP.EXE` as record 0033 section 11
asks: 98 SE, Me, 95 OSR2 and 95 retail, with QEMU's Synaptics touchpad on
the PS/2 port and no controller of USB. Every boot moves a finger across
the pad and reads the driver files, `SYSTEM.INI`, `WININIT.INI`, the mouse
class keys and the install record over COM1.

| Boot | What it does |
|---|---|
| `before` | The guest as installed; its INI files are kept to compare. |
| `install`, `installed` | The first kit; after the restart its files, binding, record (`Phase=done`), report and pointer. Each restart after an install has the status program's Startup item, and after a removal it is gone. |
| `upgrade`, `upgraded` | The second kit, whose driver files differ, over the first. |
| `cut-package`, `after-package` | The power goes while Setup copies its package. The next start has the old set; Setup again finishes. |
| `cut-staged`, `after-staged` | The power goes with the driver files staged and queued. The next start has the whole new set, by Windows' own `WININIT.INI` rename. |
| `cut-placed`, `after-placed` | The power goes as the staged copies are taken away. The next start has the new set. |
| `recovered` | The first kit whole again after the three cuts. |
| `cut-removing`, `after-removing`, `removed-once` | The power goes at the moment `RDCHID.VXD` is deleted. The next start has Windows' own binding, no key naming the deleted driver; removal again finishes and everything is as it was. |
| `again`, `repair`, `cut-removed`, `removed` | Installed again; the saved originals are deleted and Setup run once more, which repairs that; then the power goes as the removal has just ended. Setup's files and keys are gone, its folder is empty or gone (in `removed` the lock file may be back, deleted as the power went), both INI files and the mouse binding as they were, and the mouse has its name and class in Device Manager. |

`leg.ps1 GUEST serial` is the serial touch screen reading
(`run_serial9x.py`): a second serial port in the guest, `SETUP.EXE
/serial=COM2`, the check at the next start and the removal. It reads
`SerialTouch`, the install record and the Start menu item "Calibrate touch
screen"; nothing is connected to the port, so no touch is read.

The power goes from inside the guest: `RDCSTAGE.EXE cut` watches for a file
of Setup's and writes the port of QEMU's `isa-debug-exit`, which ends the
emulator at that instruction. What Windows still held in memory is lost.
The disk image is written through, and is read right after each cut, before
Windows starts from it again (`disk9x.py`): each file's clusters must match
its size, and each driver file must be whole or still queued with a whole
staged copy; one caught over a free cluster passes only when the next start
ran its own rename line and had one whole kit. One pass of a cut shows little, as Windows writes its cache out
on its own from time to time: `leg.ps1 GUEST repeat:BOOT` runs one cut six
times, each from the same disk, with the start that follows it, judged as in a
full reading; after a cut removal a second start reads what the removal run
again left.

Windows 95 takes its poller from an MS-DOS start (the serial readings'
floppy, `tests/guests/serial-readings/run_desktop_serial.py`); 98 SE and Me
take it from Start, Run. `stage.py` puts two kits of `scripts/package.py`,
the rig and the emulator in one folder; `leg.ps1 GUEST [BOOT]` (BOOT: the last one to run) is the queue's
command. `python -B test_setup9x.py` checks the batches and the judge.
`run_setup9x.py check DIR` judges a saved reading again.
