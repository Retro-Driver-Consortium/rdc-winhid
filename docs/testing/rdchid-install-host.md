<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHID install and upgrade host checks

Record 0007, slice 7. The Windows host used Open Watcom 2, NASM and the
checkout named by `src/platform.commit`. The portable checks ran under WSL
with GCC. These readings cover the INF text, installer plans and build
outputs. Task 5.8 supplies the adapter that applies the plans through
SetupX and Configuration Manager and enables guest install readings.

## Windows 95 AddReg flags

The Windows 95 DDK Device Installation guide (`DOCS/PROGUIDE/DEVINST.DOC`,
Device Information (INF) File Reference, Add Registry Sections) describes
separate bits in the AddReg flag field for binary data and preserving an
existing value. `INC16/SETUPX.H` defines `FLG_ADDREG_BINVALUETYPE` as 1 and
`FLG_ADDREG_NOCLOBBER` as 2. The guide documents flag 2 for no-clobber
strings and flag 3 for no-clobber binary values. Both INFs use those
forms, with four bytes for the binary defaults. The Windows 95 evidence
for these flags comes from the DDK.

## Fail-before checks

- `python -B src/vxd/test/hdrcheck.py`, with the tightened checker and
  before the INF edits, exited 1 because the move-check `PLATDEV.INF`
  still wrote WinHid settings. The touch default rows were later put back
  in `PLATDEV.INF`, since the move-check `PLAT.VXD` reads them; the check
  now requires exactly those rows there and no other WinHid value.
- The installer tests were compiled and run before the implementation
  against a no-op `out/slice7-install-before.c`. Its install function
  zeroed the plan and returned `RDCHUP_OK`. Its uninstall function
  called that same function. The original fixture run returned 4 passes
  and 24 failures. Repeating the no-op check with the final retry
  assertion returned 5 passes and 23 failures. Failures covered each
  rule, including the backup copy, uninstall order, SMBus update,
  I2C gate, switch rollback, mouse selection and uninstall restore.

Run these commands from `out` with Watcom on PATH to reproduce the no-op run.

```cmd
wcl386 -bt=nt -q -wx -we -fe=t_rdchup-before.exe -I"..\src\vxd\installer" "..\src\vxd\installer\test\t_rdchup.c" slice7-install-before.c
t_rdchup-before.exe ..\src\vxd\installer\test
```

In a temporary INF directory, the checker also rejected 12 of 12
single edits covering incorrect PS/2 ID, PCI class ID, DevLoader, device name,
provider, no-clobber for each of Options, DebugLevel, Ps2Poll and
TouchEnable, a detached settings section, a nonzero static Start and
an incorrect enhanced-mode mouse entry.

## Slice 7 follow-up checks

| Fixture | Fail-before |
|---|---|
| Save and restore the original SMBus binding, block a rebind on backup failure, preserve the backup on reinstall, remove the static VxD key, and remove settings on request. | 6 of 36 installer assertions failed. Keeping settings by default and leaving a later driver in place already passed. A retry with an existing backup subsequently failed 1 of 41 assertions until the plan reused the existing backup without rewriting it. |
| A foreign mouse driver with a platform input build and an SMBus devnode. | A scratch build moving the mouse-only gate ahead of the platform and SMBus steps failed 6 of 37 assertions, including the VxD-only assertion. The earlier committed code already gated just the mouse steps. |
| An unset reduced-build threshold and a missing platform description backup. | 2 of 40 assertions failed. Uninstall with an already-missing winhid description backup already passed. |
| Both INFs must supply the empty `SerialTouch` default. | The checker rejected `RDCSMBD.INF` until its row was present. |

The final Windows host run passed 2,095 counted C assertions, including
41 installer assertions and 371 RDCHID lifecycle assertions. The INF
checker passed two RDCHID bindings and 80 no-clobber rows. The Winfix
suite passed 120 checks. The WSL suites passed 36 coexistence checks
and 685 diagnostics checks, plus the Watcom VxD compile-only check.
The RDCHID and DOS move-check builds passed. Guest readings are pending.

| Follow-up | Fail-before | Passing checks |
|---|---|---|
| Level-2 PS/2 and SMBus report lines (4669a33). | 3 of 377 RDCHID lifecycle assertions failed. | 377 |
| Report queue overflow and shutdown. | Disabling drop-oldest and shutdown clear in a temporary build failed 2 of 379 lifecycle assertions. | 379 |
| Uninstall with an owned SMBus devnode and no backup. | 1 of 42 installer assertions failed. | 42 |

The follow-up run passed 2,104 counted C assertions, including 379
RDCHID lifecycle and 42 installer assertions. The Winfix suite passed
120 checks. The WSL suites passed 36 coexistence and 685 diagnostics
checks, plus the Watcom VxD compile-only check. The RDCHID and DOS
move-check builds passed. All seven move-check binaries listed below
matched their pre-build SHA-256 hashes.

## Original slice passing readings

| Command | Host result |
|---|---|
| `src/vxd/test/test.cmd` | 2,060 counted C assertions passed. The counts were installer 28, HID mouse and options 101, DOS ring 244, DOS module loader 69, move-check life 1,041, Have Disk 162, control numbers 21, RDCHID life 349, 3.x poll recovery 16 and core I2C 29. Wheel ordering, capability, lifecycle, ring layout, LPSS IDs, I2C owners, resolver and interface checks passed. The header contract compiled. No snapshot header was supplied for the optional comparison. |
| `python -B src/vxd/test/hdrcheck.py` | Three startup entries, five package INFs, two RDCHID bindings and 79 no-clobber default rows passed, including the empty `SerialTouch` row in `RDCMOU.INF`. The follow-up above checks 80 rows. |
| `src/vxd/test/run.cmd` | 120 Winfix checks passed. |
| `wsl -e sh src/vxd/test/build.sh` | 36 coexistence checks passed. |
| `wsl -e sh src/core/diag/test/build.sh` | 685 diagnostics checks passed and the Watcom VxD compile-only check passed. |
| `src/vxd/build.cmd` | Built `RDCHID.VXD`. The map, log and DDB checks passed. The DDB reports 6D42h and three services. |
| `src/vxd/build-win.cmd` | Built `RDCMOU.DRV` and `RDCWHL.EXE`. Both helper checks found the 6D42h lookup. |
| `src/dos/build.cmd` and `src/dos/build-win.cmd` | Both passed. The Windows build also compile-checked `PLATINST.EXE` and `PLATUNIN.EXE` in temporary storage. |
| `scripts/check-platform-pin.ps1` | 73 pinned files passed. |
| `gcc -std=c89 -pedantic -Wall -Wextra -Werror -ffreestanding -c src/vxd/installer/rdchup.c` and `wcc -bt=windows -ml -wx -we` | The installer module compiled under GCC and Watcom's Win16 large model. |

All seven binaries in `out/movecheck/9x` had equal before and after
SHA-256 hashes. The binaries were `PLAT.386`, `PLAT.VXD`, `PLATCORE.BIN`, `PLATDRV.SYS`,
`PLATMO12.DRV`, `PLATMOU.DRV` and `PLATWHL.EXE`. The recursive inventory
matched for 41 of 43 files. For `winmouse.map`, restoring the earlier
creation time reproduced its earlier hash. For `winmou12.map`, restoring
the earlier creation time and link duration reproduced its earlier hash.
The move-check package assertion passed with the `DebugLevel` row removed
from `PLATDEV.INF` and its touch default rows kept.

The USBWIN 1.3 INF and installer and the TOUCHWIN 1.0 tree were checked
for reuse. The platform fork already supplies the relevant PS/2 IDs,
backup layout and mouse behavior. The new code follows those interfaces
and uses the repository touch defaults. No USBWIN or TOUCHWIN material
was imported in this slice.

## Mouse and SMBus backup checks

The updated SYSTEM.INI fixtures ran with the old planner before the fix.
Five of 47 checks failed; the old planner approved removal while
RDCHID still owned the mouse path and the restore data was missing or
invalid. With validation in place, all 47 passed. The final fixture set
also checks an invalid driver name, an RDC driver named by a path, and
an original 386Enh value of *vmd, which 98 and Me no longer put back
beside Windows' own mouse driver.

The SMBus fixtures ran against the old planner with one saved binding
for two owned instances and an installer input representing an unbound
controller. Two of 49 checks failed. The typed per-instance plan passed
all 50 checks, including a planned unbind on uninstall. The final
Watcom installer run passed all 52 checks. The 9x Setup and
Configuration Manager adapter remains pending.

## Reinstall with an owned SMBus instance

The Watcom planner ran the new missing-backup reinstall case against the
previous code. It returned success and failed one check (52 passed).
The updated planner requires the original record for each owned instance.
The final host run passed all 55 checks. A backup for a different
instance failed both install and uninstall, and a saved unbound state
allowed reinstall and produced an unbind on uninstall.


## Refusal of older platform input drivers

The installer planner passed all 159 checks on each of five runs on
each host build. The fixtures cover a quoted, mixed-case PLATMOU.DRV
path at the first reduced version, the immediately preceding version,
and a disabled PS/2 binding to PLAT.VXD at the first reduced version.
The binding also blocks a VxD-only install and a reinstall with a newly
enumerated platform PS/2 instance. Each refusal returns the removal
message and an empty plan, with no registry export.

Three altered copies each omitted one refusal condition. The PLATMOU.DRV
copy failed one check, the older version copy failed two, and the PS/2
binding copy failed three. The linked host fixture has the same 38 imports
as the preceding revision. The Win16 planner object compiled. The 9x
host suite and the builds and image checks for RDCHID.VXD, RDCMOU.DRV and
RDCWHL.EXE passed. The 9x Setup adapter remains owed in slice E.

## Installer host test warning checks

The native installer host test compiled with `-Wall -Wextra -Werror`
without warning suppressions. The Windows host test compiled with the
repository's `-bt=nt -q -wx -we` options. Each executable ran five times
against the checked-in installer fixtures. All ten runs exited zero with
159 passed and 0 failed, and their output matched after normalizing line
endings. The Win16 large-model planner object compiled with warnings fatal.

The Setup source, driver names, log keys and settings checks all passed.
The changed files passed the ASCII and CRLF checks.

## Refusal of PLAT-bound SMBus controllers

The native and Windows installer host builds treated warnings as errors.
Each ran five times and reported 152 passed and 0 failed. The output
matched after normalizing line endings. The fixtures check that a
PLAT.VXD SMBus binding at the first reduced platform version returns the
removal message and an empty plan for full and VxD-only installs, even
when an original is saved. The combined sequence also checks that the
PS/2 binding, INI files and startup entries are untouched. An altered
planner with only the PS/2 binding guard failed all four SMBus refusal
checks and passed the other 148.

The Win16 planner object built with warnings fatal. Its external symbols
matched the prior object. The Windows host executable retained its 38
imports and the native executable retained its 31 dynamic imports.
The full 9x host suite and the RDCHID.VXD, RDCMOU.DRV and RDCWHL.EXE
image builds and checks passed with the pinned platform inputs.
The two helper images matched the prior images byte for byte.
RDCHID.VXD retained zero imported modules. Its only differing bytes
were the embedded build identifier and its numeric form.

All six NT Setup images passed the import and manifest checks and each
retained the same 160 imports as its prior image. The Setup source,
driver name, log key and settings checks passed. All changed files
passed the ASCII and CRLF checks.

## Live SMBus ownership and forwarded previews

The native and Windows installer host builds treated warnings as errors.
Each ran five times with identical output: 158 passed and 0 failed on
every run. The planner refused a live platform driver reported without
a DevLoader, with and without a saved original. The fixtures also
checked conflicting ownership, missing live binding facts, and SMBus
redetection on uninstall. An altered copy with the observed-driver
guard removed returned 155 passes and three failures, all on the
observed-driver refusal checks.

The Win16 planner object built with warnings fatal and retained both
external symbols. The native and Windows host import lists retained
31 and 38 entries respectively. The 9x driver and helper image checks
passed. RDCHID.VXD retained zero imported modules. RDCMOU.DRV and
RDCWHL.EXE matched the prior images byte for byte.

Both NT Setup entry fixtures passed. Forwarded previews showed the
older platform removal message for a blocked component and a
plan-wide refusal. The release catalog fixture ignored the untracked
INF. Restoring directory-wide staging in an altered copy brought the
decoy into catalog validation and failed the fixture.

All six NT Setup images passed the import and manifest checks and
each retained its 160 imports. The Setup source, driver name, log key
and settings checks passed. All changed files passed the ASCII and
line-ending checks.
