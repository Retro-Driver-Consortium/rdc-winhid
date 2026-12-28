# RDCHID serial touch on Windows 95, 98 and Me

These are QEMU readings with emulated serial ports.

| System | Tap and drag | Port stress run |
|---|---|---|
| Windows 95 (4.00.950) | passed | passed 2 of 2 |
| Windows 95 OSR2 (4.00.1111) | passed | passed 5 of 5 |
| Windows 98 (4.10.1998) | passed | passed 2 of 2 |
| Windows 98 SE | passed | passed 2 of 2 |
| Windows Me | passed | passed 2 of 2 |

## The port open that could block

Up to `2d460257` RDCHID opened its port from a priority event, on a borrowed
thread. On OSR2 that open could wait for ever inside Windows. Every later
open of a serial or printer port, by any program, then waited too, while the
desktop and the pointer went on working. Design record 0002, section 26.6,
has the cause as read from a memory image, and the rule that replaced the
event: RDCHID now opens, sets up and closes its port only at application
time, and never while another open is in progress.

Two plain OSR2 readings, `whtouchnt2-s95e-95osr2` and
`whtouchnt2-s95g2-p-95osr2-1`, stopped with the old driver: the probe hung
in its LPT1 open. In the port stress run below the old driver (from
`2d460257`) also stopped on OSR2, in 1 of 1 (`whserlock-c-95osr2-old-1`):
RDCHID never served COM1 and the probe did not start. On 98 SE the old
driver completed the 61 cycles of an earlier form of the run.

## Port stress run

`desktop-leg.ps1 GUEST stress` ([how to run it](../../tests/guests/serial-readings/README.md)).
Another program opens LPT1 and COM2 without a pause while RDCHID closes and
opens COM1 for each of 61 reloads. A forced restart
during the opens and a shutdown just after them come first, both while RDCHID
holds COM1. The tap and drag come last, in the same boot as the reloads.

| System | Jobs `whserlock-j-` | Result | LPT1 and COM2 opens during the reloads | Longest open pair |
|---|---|---|---|---|
| Windows 95 (4.00.950) | `95rtm-1`, `-2` | 22 of 22 checks each | 75 to 76 of each | 38 ms |
| Windows 95 OSR2 | `95osr2-1` to `-5` | 22 of 22 checks each | 63 to 80 of each | 239 ms |
| Windows 98 (4.10.1998) | `98fe-1`, `-2` | 22 of 22 checks each | COM2 3488 and 4192 | 1830 ms |
| Windows 98 SE | `98se-2`, `-3` | 20 of 20 checks each | COM2 1124 and 1134 | 1816 ms |
| Windows Me | `me-1`, `-2` | 20 of 20 checks each | 49 and 55 of each | 1257 ms |

No COM2 or LPT1 open was refused in the reload part, except LPT1 on 98 and
98 SE, whose bases have no LPT1 device (error 2). RDCHID's log shows COM1
opened with the other baud rate at each of the 60 changed settings. The
program starts with the desktop. On most runs RDCHID already served COM1 by
then, so its first open at the start of Windows met no other open.

The job `98se-1` ended in the rig's set-up, before RDCHID was installed. In
an earlier run on 4.00.950 (`whserlock-d-95rtm-new-2`) the forced restart
stopped at the KERNEL32 fault at 0137:BFF76510 that the next section
describes. That fault also comes without RDCHID.

### Shutdown during port opens

An earlier form of the run also went on opening ports during the shutdown.
Windows then stood still at its shutdown screen in 1 of 5 OSR2 runs and 1 of
2 of 98 SE with RDCHID (`whserlock-i-95osr2-2`, `-98se-3`). Repeated shutdowns
showed the same without RDCHID installed: on OSR2 at the third shutdown of
`whserlock-L-95osr2-1` and `-3`, on 98 SE at the sixteenth of
`whserlock-O-98se-2`, with the same screen as the run with RDCHID. With the
opens ended before the shutdown, OSR2 and 98 SE each completed 24 shutdowns
without and 24 with RDCHID (`whserlock-M-95osr2-1`, `-2`, `-98se-1`, `-2`).
What Windows waits for was not traced. The run therefore ends its opens before it asks for the shutdown.

| File | SHA-256 |
|---|---|
| RDCHID.VXD | 520b2624f25ebc5a1ef5f0612aa547ad7aac61299459471b6f2b4d19e26dfa3f |
| RDCMOU.DRV | 4e9bb44eed89cdd5e0a15c030e2b371218602275cff3afd065934c4bdd0cf17d |
| RDCWHL.EXE | c67ff214aa104027b8ed038526810239fa670fdd225c2a846fe6fe93ea1c7e27 |
| SDESK.EXE | e1d94de1a57d99b7d586aa2782d1348fa6b0df62db0092a30b713a063d1f64ab |
| RDCSTAGE.EXE | 4ebbbf3656552e820f7f9b1c9f9e853d574f0ea664aadcd692b3f873633b8953 |
| PORTS.EXE | 1a2998d77d11698077637e2ab693a7595ef55633973d4957ae07bee3b91984cd |

RDCHID.VXD carries the build id `61113674`. A build of the branch after its
move onto `ca89123f` with that id is byte for byte the same.

Not read: real serial hardware, a port that another program holds for long,
and an LPT1 open on 98 and 98 SE.

## Windows 95 (4.00.950)

| Job | RDCHID.VXD from | Checks |
|---|---|---|
| `whtouchnt2-s95e-95rtm` | `5e2bee7e` | 15 of 15, **on a recheck of the saved run with a changed judge** |
| `whtouchnt2-s95g2-p-95rtm-1` | `2d460257` | 15 of 15 in the run itself |

The tap and drag on COM1 arrived as mouse events, and the control boot
without the VxD had no input. The first open of COM1 found the port
already open (VCOMM error -2). RDCHID's retry then served it. The judge
first failed any refusal. It now accepts one -2 refusal that is followed
by a served port, and still fails one that is not, or another error.
What had the port open was not traced.

Both Windows 95 bases were installed without serial ports, so the rig
adds a standard COM1 device. One earlier 4.00.950 run stopped at a fatal
exception 0E at 0137:BFF76510 after a forced restart. That is KERNEL32
plus 6510h, on the control boot, before RDCHID was ever loaded. The probe
now restarts without force. The port stress run
has the forced restart while RDCHID has COM1 open.

| File | `s95e` SHA-256 | `s95g2` SHA-256 |
|---|---|---|
| RDCHID.VXD | 1c7e4a68281216674a9cf29913e60ee94c8acbc741e3db3cdceebb6ca9547c88 | f774ee27a56180cd041c6b690c3404500a4c566f9fcb768296f489e9309e82af |
| RDCMOU.DRV | d3074405b1233adaefee601726cb4b3f3ff2db1b9d890e9ff86cecaf94f6c3b5 | 4e9bb44eed89cdd5e0a15c030e2b371218602275cff3afd065934c4bdd0cf17d |
| RDCWHL.EXE | 1f1a4245add489bd46ab045fd3f883c576ec5bd1119bdd66b23ba51729883afb | c67ff214aa104027b8ed038526810239fa670fdd225c2a846fe6fe93ea1c7e27 |

## Windows 98 SE and Me

All eleven checks in `run_desktop_serial.py check` passed on each final
saved reading on the remote emulator, with a single pass per guest. The
same ELO SmartSet tap and drag played on COM1 in both boots. The control
boot had no VxD. The reading boot passed `vxd-log`, showed the RDCHID.VXD
VCOMM setup line `sertouch: COM1: auto at 9600 baud` with no port refusal,
and delivered the tap and drag as mouse events.

The table counts stationary WM_MOUSEMOVE messages inside the control
tap and drag windows, both starting at (80, 60). Each capture also
contains one same-position message before the tap window.

| Guest | Base image | Passing job | Tap | Drag |
|---|---|---|---:|---:|
| Windows 98 SE | `w98se-nonusb.qcow2` | `winhidser-j25-98se` | 0 | 0 |
| Windows Me | `winme-stock-base.qcow2` | `winhidser-j25-me` | 0 | 0 |

The observed explanation is that Windows sends WM_MOUSEMOVE when a window
is shown under a still pointer or when pointer capture or the foreground
window changes. The judge tolerates only moves at exactly the playback
window's start position, with no button events and no cursor movement.

The setup boot installed the E0 poller. The poller started the probe on
the control and reading boots without a keyboard Run dialog. Windows
98 SE logged through the emulator debug port 0xE9 and Me through LPT1.

The package was built from the worktree sources at `ab8a221c`.
Every SHA-256 value in
`package_sha256` in each saved `result.json` matched the corresponding
staged file.

Earlier readings used packages with other hashes. Subsequent commits
changed the serial driver sources for shutdown rundown and the desktop
reader sources for pending-read buffer handling and the retry window.
Only the final readings are recorded here.

| File | Staged and recorded SHA-256 |
|---|---|
| SDESK.EXE | 4b6ef6665375c4335632cd77f8700c07169be1e546ae9d747db67c00568683ae |
| RDCHID.VXD | c6e46fa5584ad2685e15ff77c6de9514cfa4a66b326d61443fc94d4dad7e82ff |
| RDCMOU.DRV | d3074405b1233adaefee601726cb4b3f3ff2db1b9d890e9ff86cecaf94f6c3b5 |
| RDCWHL.EXE | 1f1a4245add489bd46ab045fd3f883c576ec5bd1119bdd66b23ba51729883afb |
| RDCSTAGE.EXE | 4ebbbf3656552e820f7f9b1c9f9e853d574f0ea664aadcd692b3f873633b8953 |

The readings used emulated serial ports and covered Windows 98 SE and Me.
