# Release 0.0.1.0: the cut record

Every guest reading is on an emulator, except where a real computer is named. The released kit comes first. The older sections are the kits it grew from: they were never released, and name what the first section does not list.

## The released kit: kit-cc11056d

Signed kit kit-cc11056d, built from work commit cc11056d38004d3fecab8d1d71258091d7ee7fc0, platform c45a0bf7. The source of this release is work commit ef54f4384457241d64724425dcb7c49504fd09fa: it differs in src/win32/test/check-strings.py only, a list used by a test; SHA-256 of its SHA256.TXT: cece099ebd4dd7e48d7c11dd4afab76065a8352aca709bc05ff20b2e7fd84a04. 24 catalogs; 143 hashes checked.

Download: rdc-winhid-0.0.1.0.zip, 4890375 bytes, SHA-256 7815bf0ca0e964fa89da3c196ed9aef5623601f6051bf86abf23112fc933a7ed. 143 files: the signed kit in release form, with SHA256.TXT.

New against kit-afa1a847 (below):

- One SETUP.EXE in the top folder, which starts the Setup for the running Windows.
- Setup: nothing is ticked the first time; a fuller log; on 95 to Me a system that changed leads back to the Summary; the restart is asked also when a part could not be set up; removal takes out what it used to leave on NT 3.1 and 3.5. On NT 3.5 the empty program group stays.
- Touch pads: right click by a two-finger tap and by the bottom right corner of a clickpad, with settings; speed sliders.
- SMBus touch pads with a pointing stick, as in the ThinkPad P14s Gen 1.
- Status icon: green while a pad or screen is in use, a tooltip that names the devices, a message after Quick save.
- Settings: reports no longer count what Windows or the computer does not have as missing.

### Host suites on this source

All exit 0: kit build, gate steps, NT build, touch driver suite, NT driver host suite, WDM import checks, package tests, client and status program suites, VxD suite, the 12 parts of the NT Setup suite, and the 95, 98 and Me Setup suites. Two machines: the tests that follow folder junctions ran on the second one. Four package tests that need the right to make file links were skipped there; they passed on an earlier commit with the same packaging scripts.

The NT Setup parts ran on 814af928 and most other suites on 2bad5d1f. From there to the source of this release only the 9x Setup and the status program (after 814af928), the readme and the test list named above changed; the suites of those parts ran after their last change.

### Guest rows on this kit

Each row: Setup from the top folder with nothing ticked, install, restart, input, installed files equal to the kit, second run, removal, restart, nothing of the kit left. Most windows were opened twice. Read from pictures, and checked against them a second time.

| System | Devices | Result |
|---|---|---|
| 95 OSR2 | PS/2 pad; I2C ticked without a supported controller | PASS |
| 98 SE, Me | PS/2 pad, I2C touch screen | PASS |
| NT 3.1, NT 3.5, NT 3.51 | PS/2 pad | PASS |
| NT 4.0 | PS/2 pad | PASS |
| 2000 | PS/2 pad | PASS |
| XP | PS/2 pad, I2C touch screen; the refused driver question | PASS |
| XP x64 | PS/2 pad | PASS |
| 7 x86 | PS/2 pad, I2C touch screen; a standard user | PASS |
| 7 x64 | PS/2 pad; test signing, a standard user | PASS |
| 10 x86 | Setup refuses, nothing changes | PASS |

Not tried on this kit: the corner press on an emulated clickpad (none in the rig), SMBus pads, USB devices and serial screens in guests, 95 RTM, 98 first edition, Server 2003 and Vista. For those the older sections and the host suites stand. A warm restart cannot be shown for 98 SE, Me and 2000 in this rig, also not without the drivers; those rows use cold starts.

On a real computer: the touch pad and pointing stick of a ThinkPad P14s Gen 1 on Windows 98 SE, with a test build of the pad driver.

## An earlier kit: kit-afa1a847

Signed kit kit-afa1a847, built from afa1a8470fbe4bf40c7a2a96b93534cadfa5da7b (platform c45a0bf7); SHA-256 of its SHA256.TXT: ae979b684f1f8c20c4dad04f586947f31a1faed2d92de2643bbb398ff9e6b7e7. 24 catalogs; 142 hashes checked.

Download: rdc-winhid-0.0.1.0.zip, 4777048 bytes, SHA-256 51bce0243b07df9c514a2f36ac47faae725ef0f3197531af4f099f2cdd86f376. Made from the signed kit in release form; 142 files, 141 rows of its SHA256.TXT verified; catalogs of nt-x86 inspected and their member files checked, none bad.

Against kit-af7270b9 (below), with build id, PE time and PE checksum set aside: every .sys, .vxd, .drv and .inf is equal or differs in build stamps only (48 equal, 30 stamps). These differ as intended:

- RDCHID.CPL: a manifest that names Windows Vista and 7 and the level asInvoker. Without it the Program Compatibility Assistant asks "Did this control panel item work correctly?" when the item is closed a few seconds after it was opened. Shown on 7 x86 with both files on one disk, and on Vista x86.
- SETUP.EXE, RDCHCMD.EXE and nt-x64 RDCH64.EXE: Setup's windows have the program icon in the title bar and on the taskbar, and no modal frame, with which Windows 2000 draws no icon.
- readme.txt: the sentence about Windows NT 3.51 and a program that does not respond is gone (see the known points).

So the driver rows below stand for this kit as far as they stand for kit-af7270b9.

Review of the head: DISAGREE with one finding, on the removed readme sentence (keep the warning), and no code finding. The text is the maintainer's decision.

Host gates on afa1a847, all exit 0: release kit build, gate steps, touch driver suite, NT driver host suite, WDM import checks, package tests, and the 12 parts of the NT Setup suite. The NT driver host suite of kit-af7270b9 also ran on a second machine and stopped there in the WDM import checks: that Windows refuses the junction the test makes (WinError 448). The same head passed twice on the first machine.

Rows on this download:

| System | Row | Result |
|---|---|---|
| 95 RTM, 95 OSR2, 98, 98 SE, Me | Setup by its window, menu entries, settings windows, Control Panel item, removal; read from pictures | PASS |
| NT 3.1 | Scripted install, I2C pad, PS/2 mouse and keyboard, removal | PASS, 90 checks, 0 failed |
| NT 3.5 | Scripted install, I2C pad, PS/2 mouse and keyboard, removal | PASS, 88 checks, 0 failed |
| NT 3.51 | Scripted install, I2C pad, PS/2 mouse and keyboard, removal | PASS, 91 checks, 0 failed |
| NT 4.0 | Scripted install, I2C pad, PS/2 mouse and keyboard, removal | PASS, 91 checks, 0 failed |
| NT 4.0 | By hand from the readme: install, Start menu entries, removal | PASS |
| NT 3.1 | By hand from the readme: install, Program Manager items, removal | PASS |
| 2000 | Install, menu entries and windows, removal | PASS, 63 checks, 0 failed |
| 2003 | Install, menu entries and windows, removal | PASS, 72 checks, 0 failed |
| XP | Install, menu entries and windows, removal | PASS, 74 checks, 0 failed |
| Vista | Install, menu entries and windows, removal | PASS, 81 checks, 0 failed |
| Vista x64 | Install, menu entries and windows, removal | PASS, 73 checks, 0 failed |
| 7 x86 | Install, menu entries and windows, removal | PASS, 74 checks, 0 failed |
| 7 x64 | Install, menu entries and windows, removal | PASS, 73 checks, 0 failed |
| XP with a pointing stick | The same, and the stick page from the status icon | PASS, 64 checks, 0 failed |

## The kit before it: kit-af7270b9

Signed kit kit-af7270b9, built from af7270b934e3de0d97610b751262a7aef8ce779e (platform c45a0bf7); SHA-256 of its SHA256.TXT: 25e916bd06d70e7bf0ebf3a46f9df07268be7176297b36243930b47e74466a8e. 24 catalogs; 142 hashes checked.

Download: rdc-winhid-0.0.1.0.zip, 4773897 bytes, SHA-256 5a5ece076b3da4b894c883b84aec3a91a748fe06ea20c7e43a660521774fc568. Made from the signed kit in release form; 142 files, 141 rows of its SHA256.TXT verified; catalogs of nt-x86 inspected and their member files checked, none bad.

Against candidate 3 (kit-1ddf824b, below), with build id, PE time and PE checksum set aside:

- Every .sys, .vxd and .drv is equal or differs in build stamps only.
- Every .inf differs in the date of its DriverVer line only (12/26/2026 to 12/27/2026).
- 95 and 98-me RDCHDI.EXE: besides the build id, 2 bytes of the time in its version resource (FileDate).
- nt3-4 RDCUPJOY.DLL: besides PE time and checksum, 2 bytes of the time stamp in its export table.
- Setup, the settings program, the status program, the Control Panel applet and the NT 3.x service tool differ as intended: program icons; labels on the window's grey; a Finish page button reached by its letter is also selected; RDCHCF32 /trackpoint opens the settings page; the Setup manifests name Windows Vista and 7; NT Setup no longer sends a timed message to every window before it connects to Program Manager. readme.txt has the matching texts.

So the driver rows below stand for this kit as far as they stand for kit-1ddf824b. Rows about Setup windows, the settings windows and Start menu entries are those read on this download.

Host gates on af7270b9: all exit 0 (kit build, gate steps, touch driver suite, NT driver host suite, WDM import checks, package tests, the 12 parts of the NT Setup suite), except the run on the second machine named above.

Setup by its window, the Start menu or Program Manager entries, the settings windows and removal on this download: PASS on 95 RTM, 95 OSR2, 98, 98 SE and Me; NT 3.1, 3.5, 3.51 and 4.0; 2000, XP, XP x64, 2003, 2003 x64, Vista, Vista x64, 7 x86 and 7 x64. Two rows ended with a failed exit because of the test scripts: XP with a pointing stick (one log block sent twice after an extra restart) and the scripted NT 3.1 row (no second removal run, and the disk read before Setup had finished; the same removal by hand ended clean).

### Known points of this release

- Windows NT 3.51 with another program that does not respond: Setup hung only when the test tools started it during logon (3 of 3). Started by hand from the desktop beside the same program it finished within about three minutes, by its window and by command line (emulator). Setup's connection to Program Manager waits for every top window to answer (src/nt/setup/portshell.c): a first try on a thread of its own is given two minutes, and the connection Setup then makes has no time limit. The readme and the release page say nothing about it, by the maintainer's decision. The review of the head that removed the sentence ended DISAGREE with one finding, on that readme text (keep the warning), and no code finding.
- Windows NT 3.1, removal started from the package: when the installed SETUP.EXE is the same file as the package's, a kept copy of it can be deleted. Running SETUP.EXE /uninstall from the package again finishes. Next version.
- One earlier run of the NT host tests (a candidate head, not this one) failed in two ALPS altered-source cases; the same cases passed on the same machine on other heads. Unexplained.

## Candidate 3: kit-1ddf824b

Signed kit kit-1ddf824b, built from 1ddf824b948b1c36ec2f141aac558585ff1510b5 (platform c45a0bf7); SHA-256 of its SHA256.TXT: 4ac7e42f2beb612caad775ea5f42895fc32dc8e3ea12124360e8a5c181137a65. 24 catalogs; 142 files.
The sections below that name kit-3645a365 describe the kit the guest rows ran on. Against it, the unsigned build of 1ddf824b has 62 files equal, 50 differing in build stamps only and 7 different:

- nt3-4 SETUP.EXE (SHA-256 10d907737ad33c5863ea15173647aafe634367a68154b12017294160015f893e) and RDCHCMD.EXE (315ec5032757e5a4e2795f27af65fd38d64fe2e2a5d71db6addf85ebf95ae14d): the NT 3.x Setup changes.
- readme.txt and SETTINGS.TXT: approved texts. SHA256.TXT follows.
- tools RDCHCF32.EXE (8 bytes) and nt3-4 RDCHCFN.EXE (15 bytes): address operands only; two 4-byte data slots changed places, no instruction differs.

So the rows on kit-3645a365 stay valid for everything except Setup on NT 3.1 to 4.0: the other code is equal. Setup rows on NT 3.x and 4.0 are those that ran the nt3-4 pair above.
Host gates on 1ddf824b, exit 0: kit build, NT Setup parts 1 to 7, NT driver host suite, WDM import checks, package tests. The other parts are read on the later kits.

Download: rdc-winhid-0.0.1.0.zip, 4762345 bytes, SHA-256 5044de4470681bb7949f4c7644532371eeaf2c8279ef061576bc36550d5c920c; its SHA256.TXT d5cc8d892a2e74f3a1c879d4ff97f53231de6a765871f284ea01b7274280bcab. From the signed kit only SETTINGS.TXT and SHA256.TXT differ and nt-x64/RDCHID.CPL is left out; 141 rows of SHA256.TXT verified.
Setup by the guide: read on the later downloads, above.

## What is released

Signed kit kit-3645a365, built from 3645a365b1c20dc04cc2cc54c9ad9ced9600a3ea; SHA-256 of its SHA256.TXT: 5d4014a465dba0f0c847b9c19cacdfd404b585c8f777ef95146c96e7c89a5381. 24 catalogs; 142 hashes checked. It replaces kit-19249fb0 (SHA256.TXT 375ca627...), on which most guest rows below were read.

Against kit-19249fb0: 63 files equal, 45 differ in build stamps only, 11 differ:

- RDCTOUCH.SYS in 95, 98-me, nt3-4, nt-x86 and nt-x64: a held pen is now released after 2000 ms of silence, not 200 ms.
- nt3-4 PLATI2C.SYS, RDCHIDI.SYS, RDCPS2.SYS and RDCSMB.SYS: one byte each outside the stamps, in the compile date the driver prints.
- SETTINGS.TXT: the approved text changes made after 19249fb0; SHA256.TXT follows.

So a row read on kit-19249fb0 stands for kit-3645a365 where it does not load RDCTOUCH.SYS.

Platform source: c45a0bf7f4bfc95183f036f5961b87c7985ad7c2 (platform pin script: 100 files). Against a kit built from the earlier platform commit, 95 and 98-me PLAT.VXD are equal by SHA-256 and the three PLATI2C.SYS differ in the build stamp only.

Source head: 3645a365b1c20dc04cc2cc54c9ad9ced9600a3ea. From 19249fb0 to it: documents and test files, the SETTINGS.TXT generator and template, the held-pen change in src/wdm/rdctouch.c with its host tests and record, and the log-key check's seal of that file (its 70 log emission sites are unchanged).

## Host suites

The table is of 19249fb0 and the commits named. On 3645a365: the gate steps (15) all exit 0, the release kit build exit 0, and the source checks, string checks, platform pin and early-sink check pass. The touch driver suite and the NT driver host suite are not entered for 3645a365; both are read on the later kits.

| Suite | Commit | Result |
|---|---|---|
| Release kit build: cut build, four source checks, package check | 19249fb0 | exit 0 |
| Core check, both compilers | 19249fb0 | 86 units, 8 planted faults caught |
| 9x Setup engine, Windows 95 | 4563f108 (same src as 19249fb0) | 71961 passed, 0 failed |
| 9x Setup engine, Windows 98 and Me | 4563f108 (same src as 19249fb0) | 67158 passed, 0 failed |
| 9x Setup window, RDCHID installer, build9x, device installer | 19249fb0 | 62 and 165 passed, 0 failed; exit 0 |
| VxD host suite without its repeat of the 9x Setup engine | 19249fb0 | exit 0; 44 of 44 altered INF copies rejected. Skipped: the header comparison |
| NT driver host suite, whole script | 19249fb0 | exit 0 |
| NT Setup: catalog, facts, ports, entry, s5, plan | 19249fb0 | exit 0 |
| NT Setup: records | af6d1646 | 0 failures. At 19249fb0 two checks still expected the NT 3.1 behaviour from before I2C keyboards; test files only changed |
| Package tests | 19249fb0, af6d1646, 9ef10c8f | 63 passed |
| WDM import checks | 19249fb0 | exit 0 |
| Win32 host suite, string checks, calibration window tests | 19249fb0 | 48693 and 48689 core checks passed, 0 failed; exit 0 |
| Gate steps: platform pin, ids, TIDs, SMBus map and judge, calibration host runs, early sinks, 9x Setup rig, pad and USB pad builds and tests (15 steps) | 19249fb0 | all exit 0 |
| WSL: calibration, store, status, touch host, VxD, kinds, altered kinds, calibration client, status program, DOS calibration, PS/2 trace, USB pad core, USB pad driver | 19249fb0 | all exit 0; 95 altered USB pad driver copies each failed |

Source checks, string checks and settings check also pass on 9734c018; package tests (63) and the NT settings replay (18176 rows) pass on a1719c88, the merge before it.

## Release form

The download is the release staging of the signed files, with no second build: every file equals the signed kit's byte for byte except SETTINGS.TXT and SHA256.TXT; nt-x64/RDCHID.CPL is left out (the layout marks it draft-only and Setup does not copy it on 64-bit Windows). No file holds the word DRAFT.

Download: see "The released kit" above.

## Catalog acceptance on Windows 2000 to 7

The release check's acceptance step is not run: it needs acceptance records of retail systems. Setup runs on the emulated systems with the box Windows shows. By hand on the release form: nt-x86, 15 catalogs inspected, 30 member files, none missing, each with a valid SHA-1 signature.

## Setup run by the guide on the download

See the rows of the later downloads, above.

## Guest rows

Rows of kit-19249fb0 that do not load RDCTOUCH.SYS are listed; they stand on the equality above. Rows of earlier kits are not entered until their files are compared with this kit's. The last column names the system whose rows stand for a system with the same driver files; its own rows are listed as they come. The per-system list is not complete: it holds the rows entered while this kit was current.

Not entered for this kit: USB touch pad on 2003, 2003 x64 and Vista x64 (Me: a run did not pass and is being read); USB touch screen on 95; USB game pad on 95 RTM is queued. Rows of earlier kits do not stand in for these.

| System | Rows counted on kit-19249fb0 | Also counted by a system with the same files |
|---|---|---|
| 95 RTM | Removal |  |
| 95 OSR2 | Not entered for this kit; see the later kits |  |
| 98 first | Not entered for this kit; see the later kits |  |
| 98 SE | Not entered for this kit; see the later kits |  |
| Me | Not entered for this kit; see the later kits |  |
| NT 3.1 | I2C keyboard; Setup left a dialog open for 400 s after logon: the next logon finishes |  |
| NT 3.5 | Not entered for this kit; see the later kits |  |
| NT 3.51 | I2C keyboard (93/93 checks) |  |
| NT 4.0 | I2C keyboard (93/93 checks) |  |
| 2000 | PS/2 pointing stick (70/70 checks); PS/2 wheel / five-button mouse (47/47 checks); I2C touch pad (28/28 checks); USB touch pad (40/40 checks); USB game pad (30/30 checks); Settings program (70/70 checks); Status icon / status window (70/70 checks); Control Panel applet (70/70 checks) |  |
| XP x86 | PS/2 wheel / five-button mouse (47/47 checks); I2C touch pad (28/28 checks); I2C keyboard (8/8 checks); USB touch pad (40/40 checks); USB game pad (30/30 checks); Control Panel applet (70/70 checks); Setup window: install, second run, removal |  |
| XP x64 | Install (and plain PS/2 mouse and keyboard) (71/71 checks); Repeat (Setup run a second time) (71/71 checks); Removal (71/71 checks); USB touch pad | 7 x64 (nt-x64) |
| 2003 x86 | Install (and plain PS/2 mouse and keyboard) (62/62 checks); Repeat (Setup run a second time) (62/62 checks); Removal (62/62 checks); USB touch pad (40/40 checks) | XP x86 (nt-x86) |
| 2003 x64 | Install (and plain PS/2 mouse and keyboard) (62/62 checks); Repeat (Setup run a second time) (62/62 checks); Removal (62/62 checks); USB touch pad (40/40 checks) | 7 x64 (nt-x64) |
| Vista x86 | Install (and plain PS/2 mouse and keyboard) (71/71 checks); Repeat (Setup run a second time) (71/71 checks); Removal (71/71 checks); USB touch pad | 7 x86 (nt-x86) |
| Vista x64 | Install (and plain PS/2 mouse and keyboard) (63/63 checks); Repeat (Setup run a second time) (63/63 checks); Removal (63/63 checks); USB touch pad (42/42 checks) | 7 x64 (nt-x64) |
| 7 x86 | PS/2 pointing stick (70/70 checks); PS/2 wheel / five-button mouse (47/47 checks); Fujitsu Lifebook PS/2 touch screen; I2C touch pad (28/28 checks); USB touch pad; USB game pad (30/30 checks); Settings program (70/70 checks); Status icon / status window (70/70 checks); Control Panel applet (70/70 checks) |  |
| 7 x64 | PS/2 pointing stick (68/68 checks); PS/2 wheel / five-button mouse (47/47 checks); Fujitsu Lifebook PS/2 touch screen; I2C touch pad (28/28 checks); I2C keyboard (8/8 checks); USB touch pad (42/42 checks); USB game pad (30/30 checks) |  |

## Candidate 2 rows (kit-3645a365)

Rows ordered on this kit: USB pen and finger rows with a long hold on 95, 98 first, 98 SE, Me, NT 3.1, 3.5, 3.51, 4.0, 2000, XP, Vista, 7 x86 and 7 x64; USB touch calibration on XP, 2000 and 7 x64; USB touch screen rows of the 95 lane; one first install and removal by the guide on 95 OSR2, 98 SE, Me, NT 4.0, XP and 7 x64. USB touch screen, 95 OSR2 (whlegs9x3-f-touch-95-bx-c2): 152 passed, 0 failed; not read only in the fast-click part (520 sent, 442 seen, down equal to up), as in the row counted on kit-19249fb0.

Also PASS on kit-3645a365: Setup, second run and removal on XP and 7 x64; Setup by its window, restart and removal on NT 4.0.

Game pads on NT 4.0 (original Xbox, DualShock 3, Switch Pro) on kit-3645a365: installed by Setup /yes, working, removed; PASS read by hand; replug not read.

USB touch screen, 95 RTM (whlegs9x3-f-touch-95rtm-bx-c2): 101 passed, 0 failed (screen, install, removal, files). Not read: the 61 lines of the USB mouse and keyboard beside the screen, where the test rig's keys opened other windows over Windows' New Hardware box; the same lines are unread in the run on kit-19249fb0. The mouse beside the screen is read on 95 OSR2.

Read so far: first install and removal by the guide on 95 OSR2, 98 SE and Me PASS (Setup window, Restart now, driver and status program running, tap and scroll; SETUP.EXE /uninstall with its window, restart; nothing of RDCHID left, mouse.drv restored, pointer moves).

Server 2003, XP x64 and Vista x64 have no pen rig and get no row of their own: they use the same nt-x86 and nt-x64 files as XP, Vista and 7 x64.

## Rows of the night on kit-3645a365

Kit SHA256.TXT 5d4014a465dba0f0c847b9c19cacdfd404b585c8f777ef95146c96e7c89a5381. Jobs that ended with exit 0 and whose log names this kit and ends in PASS.
Runs read by hand or ended with a failed exit are not in this table. Rows of the fixed NT 3.x Setup are entered later.

| job | the log's last verdict line |
|---|---|
| wh9xps2-elan-95rtm | VERDICT PASS |
| wh9xps2-elan-me | VERDICT PASS |
| wh9xps2-smb3645-95osr2-ms0r | VERDICT PASS |
| wh9xps2-smb3645-95rtm-b-ms0r | VERDICT PASS |
| wh9xps2-smb3645-98se | VERDICT PASS |
| wh9xps2-smb3645-me | VERDICT PASS |
| whcombo-u2-7x64-ds3-3645a365 | RESULT PASS |
| whcombo-u2-xp-ds3-3645a365 | RESULT PASS |
| whlegs9x3-f-calib-95-bx-c2 | VERDICT PASS |
| whlegs9x3-f-calib-95rtm-bx-c2 | VERDICT PASS |
| whlegs9x3-f-gpad-95osr2-c2 | VERDICT PASS |
| whlegs9x3-f-gpad-95rtm-c2-r4 | VERDICT PASS |
| whlegs9x3-f-guide-95osr2-c2 | VERDICT PASS (install and removal; read the SETUPLOG, LEFT lines and pictures) |
| whlegs9x3-f-guide-98se-c2 | VERDICT PASS (install and removal; read the SETUPLOG, LEFT lines and pictures) |
| whlegs9x3-f-guide-me-c2 | VERDICT PASS (install and removal; read the SETUPLOG, LEFT lines and pictures) |
| whlegsnt-k3645-setup-7x64 | RESULT plain PASS |
| whlegsnt-k3645-setup-xp | RESULT plain PASS |
| whlegsnt-k3645a365-cal-2000-usb-c2 | RESULT PASS |
| whlegsnt-k3645a365-cal-7x64-akey | RESULT PASS |
| whlegsnt-k3645a365-cal-7x64-native-r2 | RESULT PASS |
| whlegsnt-k3645a365-cal-xp-usb-c2 | RESULT PASS |
| whpen-i2k-2000-b6 | RESULT PASS |
| whpen-nti-nt31 | RESULT PASS |
| whpen-nti-nt351 | RESULT PASS |
| whpen-nti-nt40 | RESULT PASS |
| whpen-p98-i2c | VERDICT PASS |
| whps2fam-c3-nt35-cypress-r2 | RESULT nt35 cypress PASS |
| whps2fam-c3-nt35-elantech4-r2 | RESULT nt35 elantech4 PASS |
| whps2fam-c3-nt35-pmdiag | RESULT nt35 sentelic PASS |
| whps2fam-c3-nt35-sentelic-r2 | RESULT nt35 sentelic PASS |
| whps2fam-c3-nt35-smbelan | RESULT nt35 tpsyn PASS |
| whps2fam-c3-nt351-smbsynaptics | RESULT nt351 synaptics PASS |
| whps2fam-c3-nt40-smbsynaptics | RESULT nt40 synaptics PASS |
| whps2fam-elan9x-95osr2-e2 | VERDICT PASS |
| whps2fam-elan9x-98se-e2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-7x64-i2c | RESULT PASS |
| whtouchme-c2t-k3645a365-7x64-usbown-c2 | RESULT PASS |
| whtouchme-c2t-k3645a365-7x64-usbwin-c2 | RESULT PASS |
| whtouchme-c2t-k3645a365-7x86-i2c | RESULT PASS |
| whtouchme-c2t-k3645a365-7x86-usbown-c2b | RESULT PASS |
| whtouchme-c2t-k3645a365-7x86-usbown-c2c | RESULT PASS |
| whtouchme-c2t-k3645a365-95-usb-again-c2c | VERDICT PASS |
| whtouchme-c2t-k3645a365-95-usb-again-c2e | VERDICT PASS |
| whtouchme-c2t-k3645a365-95osr2-i2c-r2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-95rtm-i2c-r2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-98fe-usb-c2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-98se-i2c-r2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-98se-usb-c2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-hold-2000-c2b | RESULT PASS |
| whtouchme-c2t-k3645a365-hold-7x64-r2-t2 | RESULT PASS |
| whtouchme-c2t-k3645a365-hold-7x86-r2-t2 | RESULT PASS |
| whtouchme-c2t-k3645a365-hold-95-c2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-hold-98fe-c2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-hold-98se-c2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-hold-me-c2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-hold-nt31-c2b | RESULT PASS |
| whtouchme-c2t-k3645a365-hold-nt35-c2b | RESULT PASS |
| whtouchme-c2t-k3645a365-hold-nt351-c2b | RESULT PASS |
| whtouchme-c2t-k3645a365-hold-nt40-c2 | RESULT PASS |
| whtouchme-c2t-k3645a365-hold-usb-c2 | RESULT PASS |
| whtouchme-c2t-k3645a365-me-i2c-r2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-me-usb-c2 | VERDICT PASS |
| whtouchme-c2t-k3645a365-nt31-usb-c2 | RESULT PASS |
| whtouchme-c2t-k3645a365-nt35-usb-c2 | RESULT PASS |
| whtouchme-c2t-k3645a365-nt351-usb-c2 | RESULT PASS |
| whtouchme-c2t-k3645a365-nt40-usb-c2 | RESULT PASS |
| whtouchme-c2t-k3645a365-vista-i2c | RESULT PASS |
| whtouchme-c2t-k3645a365-vista-usb-c2b | RESULT PASS |
| whtouchme-c2t-k3645a365-xp-i2c | RESULT PASS |
| whtouchme-c2t-k3645a365-xp-usb-c2 | RESULT PASS |

SMBus on Windows 95: wh9xps2-smb3645-95osr2-ms0r and wh9xps2-smb3645-95rtm-b-ms0r PASS 146 of 146 with middle-button scrolling off
(MiddleButton 0). With the default (MiddleButton 1) the same rows read 141 PASS and 5 FAIL, all the middle click taken by scrolling.

I2C touch calibration: whlegs9x3-f-i2cal-98se-c2 and whlegs9x3-f-i2cal-me-c2 PASS 98 of 98 (their kit copy whlegs9x/e15-i2cal-c2/pkgcal has this SHA256.TXT).
Windows 98 first edition refuses the calibration (open).

## Named differences

- Windows 95 to Me, removal after Setup's saved originals were deleted on purpose: the Microsoft mouse key lacks DriverDate and related values; a normal removal is clean.

## Known gaps, for maintainers

- NT 3.1 to 4.0, next version (MUST): Setup does not replace a loaded driver with a different one over an older installation. It ends "Part of the work is left" (result 4, reason 7; PS/2 blocked, reason 17), asks for a restart that changes nothing, and the old RDCPS2.SYS stays. Seen on NT 3.1 and 3.5 (kit 424d9033 updated to 19249fb0); NT 4.0 has the same Setup, not run. 0.0.1.0 is the first release, so no user is affected. Updates over the older kit passed on 2000, Vista and 7 x86.

## Removed from this release

- The WIN.INI [WinWheel] pointer speed of Windows 95, 98 and Me is no longer listed in SETTINGS.TXT: the driver there does not apply it.

## Stated limits

The limits users are told of are in README.md, readme.txt and docs/using. Those the test work added for this release:

- Windows NT 3.1 to 3.51: after a removal that asks for it, Setup is run once more after the restart.
- No limit: Ctrl+Alt+Del on an I2C keyboard opens Close Program on 95 RTM, 95 OSR2, 98 SE and Me, also with a DOS window in front; one press does not restart. Earlier failures came from the emulated keyboard.
- Windows 95, 98 and Me, built-in pads: no drag lock, pinch to zoom or pointer acceleration.
- Windows Vista and 7 with User Account Control: the middle click that starts or stops autoscroll also reaches the program.
- Windows 2000: HID over I2C devices need an ACPI installation.
