# Release 0.1.1.0: the cut record

Every guest reading is on an emulator.

## The kit: kit-6ed914b0

Signed kit kit-6ed914b0, built from work commit 6ed914b0, platform 67ac7338. SHA-256 of its SHA256.TXT: 719d9f8d8e4495d62209653acab976f8099ccbda196d20727db9850095504021. 24 catalogs (22 signed files, the USB touch ones in both Setup folders), all verified against the files they name; 143 checksums verified.

Download: rdc-winhid-0.1.1.0.zip, 5484404 bytes, SHA-256 1d9239072ecc08c16fbaa3d079efca1d6ae85c88c0f8d0002ab2e3e713da37ed. 143 files: the signed kit in release form (SETTINGS.TXT without its draft line, SHA256.TXT generated again, nt-x64/RDCHID.CPL left out). The 142 rows of its SHA256.TXT verified; the 15 catalogs of nt-x86 inspected, 30 member files, none bad. The catalog acceptance records of retail Windows 2000 to 7 systems were not taken, as for 0.1.0.0.

The commits after it change the release files and this record only, so the kit stands for the release head.

Three earlier signed kits were not released: kit-9405dbaa, kit-a41bb7e1 and kit-a547f91a. With build id, time stamps, checksums and signatures set aside:

- kit-a41bb7e1 differs from kit-9405dbaa in SETUP.EXE, RDCHCMD.EXE, RDCH64.EXE, RDCHDI.EXE and RDCPS2.SYS only.
- kit-a547f91a differs from kit-a41bb7e1 in the correction of the undo of a first installation on NT 3.1 to 4.0: SETUP.EXE and RDCHCMD.EXE of nt3-4, nt-x86 and nt-x64, RDCH64.EXE, RDCHMON.EXE, RDCHCFN.EXE and RDCHCF32.EXE. The ones for 2000 to 7, the status program and the settings program link the changed source, but do not call the changed code.
- This kit differs from kit-a547f91a in the programs that link portshell.c: SETUP.EXE and RDCHCMD.EXE of nt3-4, nt-x86 and nt-x64, and RDCH64.EXE. What changed is compiled out of the ones for 2000 to 7.

Every driver, VxD and INF and every file for 95, 98 and Me is the same in kit-a41bb7e1 and in this kit. So the rows of the two kits before this one stand, and Setup for NT 3.1 to 4.0 was run again. A row that did not run on kit-a41bb7e1 names its kit.

## Host suites

| Part | Where | Result |
|---|---|---|
| Kit build, all parts of Setup for NT 3.1 to 7, Setup for 95 to Me, setupwiz, NT driver tests, calibhost, launch, helper, pad, usb-drivers, vxd-modules, checks | build machine, 6ed914b0 for Setup of NT to 7, NT driver tests and the kit build (s5 and setupwiz: a547f91a), a41bb7e1 for the others | passed |
| win32, vxd, guest-judges | build machine, a41bb7e1 | passed; left out: one test that needs a Japanese Windows, three that need a session at the PC itself, the comparison with an old header, four that need a guest rig or a built SPROBE.EXE |
| The 42 parts that need WSL or this account, engine-9x | the maintainer's PC, a41bb7e1; some began on 90c10071, from which only Setup for NT and its tests differ | passed; 4 package tests with symbolic links are not run, the account may not make links |

## Guest rows

All ended with every step good; tries that failed for a fault of the test are below.

| System | What ran |
|---|---|
| NT 3.1 | Built-in touch pad and stick: install by Setup, all pages, live views, removal; a changed setting after a restart (this kit) |
| NT 3.51 | Built-in touch pad and stick: install by Setup, all pages, live views, removal; a changed setting after a restart (this kit) |
| NT 3.1 | Built-in touch pad and stick: install by Setup, all pages, live views, removal (kit-a547f91a) |
| NT 4.0 | Built-in touch pad and stick: install by Setup, all pages, live views, removal (kit-a547f91a) |
| 98 SE | Built-in touch pad and stick: install by Setup, all pages, live views, removal (kit-a547f91a) |
| 2000 | Built-in touch pad and stick: install by Setup, all pages, live views, removal (kit-a547f91a) |
| XP | Built-in touch pad and stick: install by Setup, all pages, live views, removal (kit-a547f91a) |
| 7, 64-bit | Built-in touch pad and stick: install by Setup, all pages, live views, removal (kit-a547f91a) |
| 95 | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| 98 SE | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| NT 3.1 | Built-in touch pad and stick: install by Setup, all pages, live views, removal; a changed setting after a restart |
| NT 3.51 | Built-in touch pad and stick: install by Setup, all pages, live views, removal; a changed setting after a restart |
| NT 4.0 | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| NT 4.0 | Pointing stick alone: the same |
| 2000 | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| 2000 | Pointing stick alone: the same |
| XP | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| XP | SMBus touch pad with a pointing stick behind it: the same |
| XP, 64-bit | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| XP, 64-bit | Six more starts after the installation: has the stick its pages? |
| Server 2003, 32-bit | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| Server 2003, 64-bit | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| Vista, 32-bit | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| Vista, 64-bit | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| 7, 32-bit | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| 7, 64-bit | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| 7, 64-bit | SMBus touch pad with a pointing stick behind it: the same |
| 7, 64-bit | The download itself: pad and stick |
| XP | The download itself: pad and stick |
| 95, first release | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| 98, first edition | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| Me | Built-in touch pad and stick: install by Setup, all pages, live views, removal |
| 95 | Setup without its window, /yes /ADD:TOUCH, I2C touch screen |
| 98 SE | Setup without its window, /yes /ADD:TOUCH, I2C touch screen |
| 95 | I2C touch screen and pen: install by Setup, live views, removal |
| 98 SE | I2C touch screen and pen: install by Setup, live views, removal |
| Me | I2C touch screen and pen: install by Setup, live views, removal |
| NT 4.0 | I2C touch screen and pen: install by Setup, live views, removal |
| 7, 64-bit | I2C touch screen and pen: install by Setup, live views, removal |
| 2000 | USB touch screen and pen: install by Setup, live views, removal |
| XP | USB touch screen and pen: install by Setup, live views, removal |
| 7, 32-bit | USB touch pad beside the built-in one: install by Setup, its pages are there, the pointer moves with it, removal (kit 6ed914b0) |
| 95 | Update from 0.1.0.0 with changed values, all values read before and after, pages, removal |
| 98 SE | Update from 0.1.0.0 with changed values, all values read before and after, pages, removal |
| Me | Update from 0.1.0.0 with changed values, all values read before and after, pages, removal |
| XP, 64-bit | 12 starts one after the other: pages at 12 of 12 |
| XP, 64-bit | Driver that hears every answer late, 4 starts: pages at 4 of 4 |
| XP, 64-bit | The same again: 4 of 4 |
| XP | Driver that hears every answer late: pages at 4 of 4 |
| Server 2003, 64-bit | The same: 4 of 4 |
| XP | A stick speed saved before: written to the stick at 3 of 3 starts, though every answer is late |
| XP, 64-bit | A stick speed saved before: written at 2 of 2 starts |
| XP, 64-bit | Synaptics pad with a guest port, no stick, every answer late: no stick shown |
| XP, 64-bit | Synaptics pad without a guest port, every answer late: no stick shown |
| XP, 64-bit | ALPS pad, every answer late: no stick shown |
| XP, 64-bit | Elantech pad, every answer late: no stick shown |
| XP, 64-bit | Pointing stick without a pad, every answer late: only the stick shown |
| NT 3.1 | Setup: kit 6ed914b0: power cut when the start item appears, Undo, next logon |
| NT 3.51 | Setup: kit 6ed914b0: power cut when the start item appears, Undo, next logon |
| NT 3.5 | Setup: kit 6ed914b0: power cut when Setup makes its start item, the entry then taken out of the list on the disk, Undo, next logon |
| NT 4.0 | Setup: kit 6ed914b0: power cut in the last step of a first installation, Undo, next logon |
| NT 3.1 | Setup: kit 6ed914b0: installation, Repair, removal |
| NT 3.51 | Setup: kit 6ed914b0: installation, Repair, removal by the menu item |
| NT 4.0 | Setup: kit a547f91a: power cut in the last step of a first installation, status program runs, Undo in one run, next logon |
| NT 4.0 | Setup: kit a547f91a: the same, cut 3 seconds later |
| NT 3.51 | Setup: kit a547f91a: power cut in the last step of a first installation, Undo, next logon |
| NT 3.51 | Setup: kit a547f91a: power cut in the last step of a first installation, 3 seconds later, Undo, next logon |
| NT 3.1 | Setup: kit a547f91a: power cut in the last step of a first installation, 3 seconds later, Undo, next logon (the last restart of the test itself did not come) |
| 2000 | Setup: kit a547f91a-signed: 0.1.0.0 installed, update, removal |
| NT 4.0 | Setup: kit a547f91a: power cut in a first installation, Undo in one run, next logon |
| NT 4.0 | Setup: kit a547f91a: 0.1.0.0 installed, update, removal |
| NT 3.51 | Setup: kit a547f91a: 0.1.0.0 installed, update, removal |
| NT 3.51 | Setup: kit a547f91a: installation, removal by the menu item |
| 98 SE | Setup: 0.1.0.0 installed by its window, update, removal |
| 95 OSR2 | Setup: 0.1.0.0 installed by its window, update, removal |
| Me | Setup: 0.1.0.0 installed by its window, update, removal |
| 98 SE | Setup: installation in C:\TOOLS\RDC, Repair, removal |
| 95 OSR2 | Setup: installation in C:\TOOLS\RDC, Repair, removal |
| Me | Setup: installation, removal in the default folder |
| Me | Setup: power cut during a removal, finished afterwards |
| 95 OSR2 | Setup: two power cuts around a removal, installation again in the same folder |
| 98 SE | Setup: power cut at the end of a removal, installation again in the same folder |
| 98 SE | Setup: power cut in the middle of a removal, finished afterwards, second cut, installation again |
| 98 SE | Setup: 0.1.0.0 with an I2C device, removed by the new Setup |
| 95 OSR2 | Setup: 0.1.0.0 with an I2C device, removed by the new Setup |
| Me | Setup: 0.1.0.0 with an I2C device, removed by the new Setup |
| NT 3.1 | Setup: 0.1.0.0 installed, update, removal |
| NT 3.5 | Setup: 0.1.0.0 installed, update, removal |
| NT 3.51 | Setup: 0.1.0.0 installed, update, removal |
| NT 4.0 | Setup: 0.1.0.0 installed, update, removal |
| NT 3.1 | Setup: installation, menu items at the first logon, removal |
| NT 3.5 | Setup: installation, menu items at the first logon, removal |
| NT 3.51 | Setup: installation, removal by the menu item |
| NT 3.51 | Setup: power cut right after a removal |
| NT 3.5 | Setup: power cut right after a removal |
| NT 3.51 | Setup: power cut after the first logon, removal by the download |
| NT 3.5 | Setup: power cut after the first logon, removal by the menu item |
| NT 3.51 | Setup: Repair with one menu item deleted, then doubled |
| NT 3.51 | Setup: a group RDC WinHID with an icon of the user stays |
| NT 3.51 | Setup: installation in a chosen folder by the command line |
| NT 4.0 | Setup: installation in a chosen folder by the window |
| NT 4.0 | Setup: installation in C:\Program Files\RDC WinHID, Repair, removal |
| 2000 | Setup: installation in a chosen folder, Repair, removal |
| XP | Setup: installation in a chosen folder, Repair, removal |
| 7 32-bit | Setup: installation in a chosen folder, Repair, removal |
| 7 64-bit | Setup: installation in a chosen folder, Repair, removal |
| 2000 | Setup: 0.1.0.0 installed, update, removal |
| XP | Setup: 0.1.0.0 installed, update, removal |
| 7 32-bit | Setup: 0.1.0.0 installed, update, removal |
| 7 64-bit | Setup: 0.1.0.0 installed, update, removal (the old Setup of 0.1.0.0 ended by hand) |

Rows without a mark ran on kit-a41bb7e1.

"Every answer late" is a test build of RDCPS2.SYS whose wait for the stick's answer is nothing. It is not in the kit.

## The stick behind a Synaptics pad

On XP x64 with kit-9405dbaa the stick had no pages in RDC WinHID Settings after 7 of 16 starts; 0.1.0.0 showed the same at 8 of 12. The driver waited 50 ms for the stick's answer to Enable; at those starts Windows read it only after about 350 to 390 ms. Why is not known. With this kit a stick that told its kind during the setup counts as there without that answer. The driver of kit-a41bb7e1, which is the one of this kit, showed it at 19 of 19 starts, and a build that hears every answer late at every start on XP, XP x64 and Server 2003 x64.

## Known on this kit

- NT 3.51: when a restart is forced, Program Manager loses its changed groups, and Setup's last page comes back at the next logon. With a normal restart it is shown once.
- NT 3.5, read from the code and not seen in a guest: an item of the user with exactly the name of one of ours goes with it at a removal; a stored group that cannot be written, or a device item taken away at the logon, can come back after a power cut; "Read Me" and "Touchpad settings" stay where the user has an item of the same name.
- NT 3.1: a power cut once damaged the file with Setup's list (Windows asked for CHKDSK). The undo then said "Setup could not finish"; the drivers were back. Another time NT 3.1 itself did not start after the cut (STOP 7B, damaged disk).
- NT 3.1 to 3.51: where Program Manager does not answer during such an undo, Setup's start item stays, and the log says so. On NT 3.5 the state after the cut was made on the disk, not hit by the cut itself.
- XP asks for one more restart after a removal, as with 0.1.0.0.
- 7 x86: Windows asks whether to install a driver of an unknown publisher; the answer takes a mouse.
- 7 x64 and Vista x64: "Windows requires a digitally signed driver" holds a restart until it is closed. readme.txt says so.
- A removal with an added I2C or USB device leaves it without a driver, so Windows asks for one.

## The undo of a first installation on NT 3.1 to 4.0

On NT 4.0 with kit-9405dbaa and kit-a41bb7e1: after a power cut near the end of a first installation the undo brought the earlier driver back, but ended with "Part of the work is left", because RDCHMON.EXE ran from its Startup entry and held its file. A restart and one more run finished it. The code of 0.1.0.0 is the same. From kit-a547f91a on the undo stops the program first and finishes in one run. On NT 3.1 with that kit a power cut within about a second left Setup's start item in the Startup group, and Windows said at each logon that it cannot find SETUP.EXE: the power had gone after Program Manager had the item and before Setup's list named it. In this kit the undo looks for it.

## Rows that first ended as failed

- 2000: at its first start Explorer opens the second disk by itself and can hang on it, which holds the first restart. The same without our Setup, restarted by Windows' own dialog. Repeated after one start of its own.
- Several Setup rows were repeated because the test, not Setup, was wrong: it waited for a restart that Repair does not need, typed while ScanDisk ran after a power cut, or missed a last page.
- 7 x86 with a USB touch pad: on a busy machine the keys of the test went to the desktop, because Setup's window came up later; once a stuck shift key kept the removal from starting. 2000 with a USB touch screen: the test left before the last question of Windows. 95 with `/ADD:TOUCH`: the test left a finger on the glass. Each was repeated.
- Rows whose driver-only starts were all good ended as failed because the test removed its disk twice.

## Taken over from kit-9405dbaa

- 95 and 98 SE: update by the installation file alone. The drivers and INF files are the same.

## Not run on this kit

- NT 3.5: pad and stick, only Setup. RDCPS2.SYS is the one of NT 3.1, 3.51 and 4.0.
- Server 2003 and Vista: update from 0.1.0.0, Repair, another folder. Installation and removal were run.
- The Have Disk window itself; its INF section was run.
- 95: a power cut in the middle of a removal; the cut came after the removal had finished.
- The live view of a USB touch pad on 7 x86: the row opened the one of the built-in pad beside it.
- Standby and waking: the display adapters of the test PC do not allow it.
- A mouse behind a touch pad's port, and a pad unplugged and plugged in again: program tests only.
- Serial touch screens.
- Real hardware.
- SMBus touch pads on XP and 7: the pad was not moved again after the removal. Setup named Windows' driver as back.
