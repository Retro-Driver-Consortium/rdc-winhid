<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Record 0017 slice W0 host checks

The commands ran from the repository root against the pinned platform.
In WSL, PLATFORMDIR named the platform checkout, and OUTDIR and TMPDIR
named the scratch output directory. The Win16 fixture used both builds
of ts4host. Its qualified host build models PS/2 admission with a per-VM
route. The Windows builds used the local Watcom and NASM kits.

| Command | Before the driver edits | After the driver edits |
| --- | --- | --- |
| `wsl sh src/vxd/test/build.sh` | 1 | 0 |
| `python3 -B src/vxd/test/winmouseps2.py "$OUTDIR/ts4host" "$OUTDIR/ts4host-qualify"` (WSL) | 1 | 0 |
| `python3 -B src/dos/test/rdch_loader.py "$OUTDIR"` (WSL) | 1 | 0 |
| `cmd.exe /d /c src\vxd\build-386.cmd` | | 0 |
| `cmd.exe /d /c src\dos\build-hid.cmd` | | 0 |
| `cmd.exe /d /c src\vxd\build.cmd` | | 0 |

The VxD fixtures checked register restoration, system-VM-only execution,
balanced nesting, and the absence of a service call after a failed probe.
The absent PLAT case passed on both readings. Two later cases passed when added, against the finished code: function
20h answering FFFFh with ECX preserved (no version call made), and
PLAT_Get_Version returning 0120h with a preserved ECX that looks
client-free; both decline input. A failed function 20h, a
wrong signature, 0122h/80000013h, 0121h/80000002h, and a word with VALID
clear failed initially because the probe was missing. All declined
input after the change. The three admission cases (0122h with 80000002h,
80000022h, or 80000042h) failed initially because PS/2 was blocked. All
three claimed the modeled PS/2 route after the change.

The DOS fixture retained the original scan and header checks. 0123h
with either 8000000Eh or 8000002Eh, and the word with bit 6 set failed
initially and were admitted after the change. The 0122h/8000001Fh case
with /NOKBC refuses in this slice: the /NOKBC admission of a platform with
INPUT set stays closed behind HID_PLAT_NOKBC_ADMIT (0) in rdchdrv.asm until
the event-ring reader lands. INPUT without /NOKBC, 0121h with /NOKBC,
the unmarked 0120h pair with /NOKBC, VALID clear, size 16, INPUT with
size 20 and /NOKBC, and null ES:DI refused on both readings.

The existing ts4host cases passed, including the controller and
callback regressions and the qualified ALPS service case. The DOS linked
header and map check passed using the staged resident, core and map from
the DOS build. The static DDB check passed against the public Windows
3.0 and 3.1 DDK headers and verified the linked PLAT service ordinal.
The 9x build and its key-log checks passed after the inventory seals for
the three changed driver sources were refreshed. These are host and
binary-inspection readings. No guests ran.

## Added gate cases

The DOS fixture refused the client-free 0121h control block with size 24,
capabilities 8000000Eh and options zero. It ran the same case table again
with HID_PLAT_NOKBC_ADMIT set to 1 in the fixture assembly. Only INPUT with
/NOKBC changed its result, from refusal (exit 1) to admission (exit 0).
The build and fixture took OPT_NOKBC from the pinned winapi.h and passed
it to the assembler. The VxD fixture refused the reply with AX zero and
ECX 50434453h and checked that the version service was never called.

These are single host readings for each temporary mutation. The DOS
mutations used source copies. The VxD mutation was reverted after the
reading.

| Temporary mutation | Observed result | Check exit |
| --- | --- | --- |
| DOS version floor lowered to 0121h | Old client-free case admitted in both runs | 1 |
| DOS options size floor lowered from 24 to 20 | Short options case admitted in the forced run | 1 |
| DOS OPT_NOKBC test removed | INPUT without /NOKBC admitted in the forced run | 1 |
| VxD signature equality replaced by ECX nonzero | Wrong signature reached the version service and tripped its assertion | 1 in both VxD fixture commands |

The WSL host build, Win16 fixture and DOS fixture each exited 0 with the
unmodified gates. The Windows DOS, 386 and 9x builds, and the names,
settings and log-key checks also each exited 0. No guests ran for the
added cases.

## DOS assembly fixture follow-up

All four DOS fixtures used the pinned winapi.h through nokbc-option.py.
The Windows move check initially exited 1 because its build marker was
absent. The legacy Windows build generated the move-check output and
the standalone check then passed. The existing log-key seals matched.

| Command | Host | Exit |
| --- | --- | --- |
| `python3 -B src/dos/test/rdch_loader.py "$OUTDIR"` | WSL | 0 |
| `python3 -B src/dos/test/rdch_entry.py "$OUTDIR"` | WSL | 0 |
| `python3 -B src/dos/test/rdch_rollback.py "$OUTDIR"` | WSL | 0 |
| `python3 -B src/dos/test/rdch_routes.py "$OUTDIR"` | WSL | 0 |
| `cmd.exe /d /c src\dos\build-hid.cmd` | Windows | 0 |
| `cmd.exe /d /c src\dos\build-win.cmd` | Windows | 0 |
| `cmd.exe /d /c src\dos\check-movecheck.cmd` | Windows | 0 |
| `python -B scripts/check_log_keys.py` | Windows | 0 |
