# Windows 95, 98 and Me Setup guest readings

The readings of record 0033 section 11, made by
`tests/guests/setup9x-readings`. Each guest is a QEMU machine with an
emulated Synaptics PS/2 touchpad and one disk that is written through:
FAT32 on Windows Me, FAT16 on the others. A power cut ends the emulator
from inside the guest, at an event of Setup's; the disk is read before
anything starts from it again. No reading was made on real hardware.

## Kits

A kit is named by the build stamp in its `SETUP.EXE`. In every reading the
second kit is the first one with a mark at the end of its three driver
files.

| Kit | What it differs in |
|---|---|
| d254d525 | |
| 2a1e3153 | An empty helper marker that is back after a power cut is one whose helper ended (`s9xwin.c`) |
| 9019b644 | The product files of 2a1e3153 |
| bb40e0ec | The product files of 2a1e3153 |
| f5be9ead | The drivers are chosen by device kind, and Setup installs the status program with its Startup item |

## Full readings

Install, upgrade, a cut while the package is copied, with the files
staged, and as they are placed, a cut in the middle of the removal, the
removal again, install, repair, and a cut as the removal ends.

| Guest | Kit | Result |
|---|---|---|
| Windows 98 SE | d254d525 | Every check passed |
| Windows 95 (4.00.950) | d254d525 | Every check passed. The staged cut came after Setup had placed the files, so Windows had nothing to rename |
| Windows 95 OSR2 | d254d525 | One check failed. In the start after the cut in the middle of the removal Windows restarted by itself on its older registry, which names the deleted driver: the known limit of record 0033. The pointer worked and the removal run again ended. Every other check passed |
| Windows Me | 9019b644 | Every check passed |

These results are those of the judge as it is now. It first failed four
things that are right: an emptied driver file after a cut during a
removal, empty staged names left behind, which hold nothing, Setup's empty
lock file back after the cut as the removal ended, and on Windows 95 OSR2
a mouse driver file over a free cluster with the files staged, which the
start that followed replaced by the queued rename.

## Full readings with the status program

The same reading as above, with kit f5be9ead and no switch for the
device kinds. Each restart after an install also had the Startup item
`RDCHMON.LNK`, and after a removal it was gone. The removals found
`RDCHMON.EXE` in use, so Windows deleted it at the restart.

| Guest | Result |
|---|---|
| Windows 98 SE | Every check passed |
| Windows 95 (4.00.950) | Every check passed |
| Windows 95 OSR2 | One check failed, the known limit of record 0033 as above: the start after the cut in the middle of the removal had the older registry. Every other check passed |
| Windows Me | Every check passed, on the second reading |

The first reading on Windows Me failed. At the repair Windows refused the
static install (`ERR_GEN_ADDREG 407`), and Setup could not take back its
change of `Services\VxD\RDCHID` either; the removal that followed also
ended with an error. That key could not be read as that start began,
though the driver was loaded and the pointer worked. The second reading,
of the same kit, passed; the cause is not known.

## Repeated cuts

| Guest | Cut | Kit | Cuts | Result |
|---|---|---|---|---|
| Windows 98 SE | In the middle of the removal | d254d525 | 6 | Windows started, keyboard and pointer worked and the removal run again ended, each time. After four of the cuts Windows first restarted by itself, with its older registry |
| Windows Me | In the middle of the removal | d254d525 | 6 | Windows started, and keyboard and pointer worked, each time. The removal run again asked for a restart instead; corrected in 2a1e3153 |
| Windows Me | In the middle of the removal | bb40e0ec | 6 | The pointer worked and the removal run again ended without asking for a restart, each time. Five times the start after that found everything as before the first install. The sixth time that start was not read: Windows showed its own box, that the display adapter is not configured properly, and the reading timed out at it |

Repeated cuts as the files are placed were read with earlier kits, before
the last changes to the removal: 8 of 8 on Windows Me left every file
whole. On Windows 95 (4.00.950) 2 of 8 with the files staged left a
deleted `WININIT.INI` that was back; it held blanks only.

## Windows Me page fault at a start

One Windows Me start in these readings, an ordinary one before Setup ran in
it, stopped at a blue screen, `0E:016F:BFF62170`. RDCHID.VXD was
installed. The same address is known from before any RDC driver was
installed (`docs/from-platform/issues/03-me-first-start-page-fault.md`);
the cause is not known. The reading was made again.

## Not read

- A cut while Setup replaces a file that Windows holds open.
- USB rows and the I2C bus driver in a guest.
- Real hardware.
