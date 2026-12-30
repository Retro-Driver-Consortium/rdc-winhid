# Release 0.1.0.0: the cut record

Every guest reading is on an emulator.

## The released kit: kit-001f9a5e

Signed kit kit-001f9a5e, built from work commit 001f9a5ecb8fb3f747ba94001c05cb7347f99efd, platform 67ac7338. The HID over I2C part for a DOS module came in afterwards; a kit built with it differs only in build times, checksums and the build id. SHA-256 of its SHA256.TXT: 288c50afbe61f2e13d78fe44ad452f0528a0bef7ec7c900c146be6e8f30e98ad. 24 catalogs (22 signed files, the USB touch ones in both Setup folders); 144 files.

Download: rdc-winhid-0.1.0.0.zip, 5002418 bytes, SHA-256 69635a519fd077539fdd202479d495c6545afa91156086c5cd2ccd7cbdc5b21f. 143 files: the signed kit in release form (SETTINGS.TXT and SHA256.TXT generated again, nt-x64/RDCHID.CPL left out). The rows of its SHA256.TXT verified; the 15 catalogs of nt-x86 inspected, 30 member files, none bad. The catalog acceptance records of retail Windows 2000 to 7 systems were not taken, as for 0.0.1.0.

An earlier signed kit, kit-55073482 (work commit 55073482ed6a70e0fe9df743d22361cffd12b500), was not released. With build id, time stamps, checksums and signatures set aside, every driver, VxD, INF and settings or status program of the released kit equals it. They differ in Setup (SETUP.EXE, RDCHCMD.EXE, nt-x64 RDCH64.EXE) and readme.txt. The driver rows below that ran on kit-55073482 stand for the released kit; Setup rows ran again.

Against kit-55073482 the released Setup:

- Windows 98, 98 SE and Me: a mouse=*vmd line in SYSTEM.INI goes back to Windows' own when a USB touch screen or touch pad is installed alone.
- Windows 2000 and later: a maker's mouse driver that was never replaced gets its filters back without a new installation.
- Windows 2000 and later: a power cut while rdc-usb-windows' pad driver goes back leaves a pad driver.

## Host suites on this source

All exit 0, on the release head with the HID over I2C part for a DOS module (work commit eaabbbc1 and, for the VxD suite and its module test, 2f568582, which changes one pinned hash in the test data): kit build, gate steps and builds, game pad suite, NT driver host suite, WDM, Win32 client and status program suites, VxD suite, the parts of the NT Setup suite (the Windows 2000 to 7 engine: 136 of 136 tests, planted faults rejected), the 95, 98 and Me Setup suites with their build and install helper tests, the WSL suites, and the DOS module's askfirst.sh and modkbd.sh. The test of the DOS module's stepa readings needs a guest rig's folder and ran separately: 79 tests, 1 skipped. setup_refusals was rewritten for the new rollback; it now cuts at every call from the refusal to the end of the run.

## Guest rows

New is a new installation, update is over the released 0.0.1.0. "55073482" marks a row on the earlier kit that stands for the drivers.

| System | Devices | New | Update | Removal | Result |
|---|---|---|---|---|---|
| NT 3.1, 3.5, 3.51 | PS/2 pad | 55073482 | 3.1, 3.51 | yes | PASS |
| NT 4.0 | PS/2 pad, I2C ticked; SMBus pad with Smbus=2 (55073482) | 55073482 | yes | yes | PASS; see below |
| 2000, XP, Vista x86, 7 x86, 7 x64 | PS/2, I2C, SMBus, USB as their rows had them | 55073482 | 55073482; XP, 7 x86, 7 x64 again | yes | PASS; see below for XP |
| 7 x64 | SMBus pad | yes | - | yes | PASS with two test settings, see below |
| XP x64 | PS/2 pad | 55073482 | yes | 55073482 | PASS |
| 2003 x86, Vista x64 | PS/2 pad | 55073482 | - | 55073482 | PASS; their update rests on the XP x64 and 7 rows, one Setup engine |
| 95 RTM, 95 OSR2 | PS/2 stick and pad, I2C, SMBus | yes | yes (OSR2) | yes | PASS |
| 98 SE | PS/2, I2C, SMBus, USB touch pad | yes | yes | yes | PASS |
| Me | PS/2, I2C, SMBus | yes | yes | yes | PASS |
| 98 first edition | PS/2 pad | 55073482 | yes | yes | PASS on a slowed processor |

Also:

- Power cut during Setup, on 95 OSR2 and 98 SE, PS/2 and I2C: two cuts in an installation and one in an update over 0.0.1.0. Each time Windows started again, the next run of Setup finished and the pad worked after it. No cut came at the very end of Setup.
- NT 4.0 on FAT, the state a power cut in an update can leave: with RDCPS2.SYS missing and the recorded move in place, keyboard and pointer are dead for one start and back at the next. With an empty RDCPS2.SYS every start stops with a blue screen (STOP c000026c, rdcps2.sys); a DOS disk copy of the file from nt3-4 repairs it.
- A mouse=*vmd line with a USB touch pad alone on 98 SE: put back, no blue screen, line still right after removal.
- XP and 7 x86, giving rdc-usb-windows' pad driver back by removal and after a failed installation: rdcupad.sys is the older package's file after the restart, the .was file is gone, the pad works.
- XP, both driver binds made to fail: the maker's filters are written back without a new installation.
- 7 x64 SMBus: the emulated PS/2 mouse reports no pad id, so Setup does not offer SMBus. A listed id (LEN0018) was added to the mouse's hardware ids and Smbus=2 set; with them the pad was served over SMBus. The path through a listed id in the driver was not exercised.
- 98 first edition on a fast emulated processor stops at "While initializing device NDIS" with and without WinHID; with the processor slowed, both start and restart.

Seen and not explained or not changed:

- NT 4.0: once in ten removals the pointer did not move until one more restart. Not seen again in six further removals; three removals by 0.0.1.0 did not show it either.
- XP: with a test filter driver without a signature standing in for a maker's mouse driver, Windows XP puts its own mouse driver in place at the start after a removal. 0.0.1.0 does the same.
- The status icon shows "Unavailable" when a USB touch pad is installed alone, although the pad works.
- NT 3.5 keeps an empty program group after removal.
