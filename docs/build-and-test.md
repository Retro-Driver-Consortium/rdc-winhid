# Build and test

Toolchains, how to build, the checks a change must pass, and how tests are run.

## The rule

Each system's folder builds with that system's own toolchain and uses only what that system provides (`AGENTS.md`). No toolchain is tracked: kits go in `tools/`, reference source in `external/`; both are git-ignored except their `README.md`, which records each file's name, version, SHA-256 and where it is fetched.

## Toolchain of each folder

| Folder | Toolchain |
|---|---|
| `src/wdm` (`RDCTOUCH.SYS`) | WinDDK 7.1 compiler for x86 (`src/wdm/x86-imports.allow`), amd64 (`src/wdm/amd64-imports.allow`) and x86-legacy (`src/wdm/wdm10-imports.allow`, WDM 1.0) |
| `src/wdm/pad` (`RDCUPAD.SYS`, the USB game pad driver) | x86 with MSVC 6.0 and the Windows 2000 DDK, one image for Windows 98 SE to XP (`src/wdm/pad/rdcupad-x86.imports`); amd64 with the WinDDK 7.1 compiler (`src/wdm/pad/rdcupad-amd64.imports`) |
| `src/wdm/pad` (`legacy`: the hosted `RDCUPAD.SYS` and `RDCUPJOY.DLL`) | WDM 1.0 x86 image for Windows 95 and NT 3.1 to 4.0 under rdc-winwdm (`rdcupad-legacy.imports`), and the joystick driver of NT 3.1 to 4.0 for subsystem 3.10 (`rdcupjoy.imports`); both with MSVC 6.0 |
| `src/vxd/pad95` (`RDCUPAD.VXD`, the joystick part on Windows 95) | Open Watcom 2 and NASM, `src/vxd/pad95/build.cmd` with `PLATFORMDIR` set |
| `src/wdm/usbpad` (`RDCUTPAD.SYS`, the USB touch pad driver) | x86 with MSVC 6.0 and the Windows 2000 DDK, one image for Windows 95 to 7 and NT 3.1 to 4.0 (`src/wdm/usbpad/rdcutpad-x86.imports`); amd64 with the WinDDK 7.1 compiler (`src/wdm/usbpad/rdcutpad-amd64.imports`) |
| `src/nt` | MSVC 6.0 with the NT 4.0 DDK, and later DDK kits where a function needs them |
| `src/vxd` (with the sources it takes from `src/dos`) | Open Watcom 2 and NASM; the Windows 98 SE DDK linker for VxDs |
| `src/win32` (`RDCHCF32.EXE`) | Open Watcom 2 Win32 GUI target, with Python and the packages imported by the import and stack checks |
| Host tests | gcc under WSL for `src/core/touch/test/host`; the NT host suite runs on the Windows build host with MSVC 6.0 and WDK 7.1 |

For Windows 95, 98 and Me, run `src/vxd/build.cmd` to build `RDCHID.VXD` and
`src/vxd/build-win.cmd` to build `RDCMOU.DRV` and `RDCWHL.EXE` in `out/9x/`.
Both scripts use the pinned `PLATFORMDIR` checkout and Open Watcom 2 and NASM
(`WATCOM` and `NASM` override the kit locations). The VxD build checks the
linked DDB and rejects platform controller symbols.

Build the Win32 troubleshooting client with `src/win32/build.cmd`.
The build writes `out/win32/RDCHCF32.EXE` and `RDCHCFN.EXE`. It also writes
`out/9x/RDCHMON.EXE` and checks its imports against the Windows 95 RTM floor.
Run `python src/win32/rdchmon/build.py` for the NT tray or add
`--win95` for a standalone Windows 9x tray build.
Run `src/win32/test/test.cmd` for the host core and archive checks.

The `SETUP.EXE` of the package's top folder is built by `python src/win32/launch/build.py` (MSVC 6.0, `pefile`) into `out/host/win32/launch/`; it starts the Setup of the running Windows. Its host test, `python src/win32/launch/build.py --host-test`, starts stand-in programs only, with no window and no elevation.

Under WSL, run `sh src/vxd/test/build.sh` from the repository root
for the RDCHID coexistence suite. It defaults to the sibling `plat-dev`
checkout. Set `PLATFORMDIR` to override the location of the checkout
pinned by `src/platform.commit`. The script accepts a WSL path or a
Windows drive path.

## The checks a change must pass

`python scripts/gate.py` runs the release build and every check of this section, several at once (`--jobs N`), and needs the kit variables named in its header, `PLATFORMDIR` and, for the WSL suites, `WATCOM_LINUX`. `--list` prints the steps; a step's name runs that step alone.

- Each step runs in a tree of its own with only the files the step declares, so it cannot depend on a file it does not name or on another step's output.
- A step that passed before is reported as `unchanged`, not as passed, and is not run again when the hashes of all its inputs are the same: its files, the platform commit, every kit file, the tools of WSL, Python and its packages, its commands and the script. `--force` runs it all the same.
- `--release` runs every step whatever ran before, and takes only a committed tree. A release needs a `--release` run.
- `NOT RUN HERE` is never a pass: this machine refuses what the step needs (a junction, WSL), or the suite left a check out. A suite says that with a line that begins with `SKIP`. Two kinds of test may be left out, in a release run too; each is accepted by its name in `STEPS`, named at the end of every run and listed in the release's test record: the double-byte name reading of the `win32` step (it needs a Windows with ANSI code page 932) and four symbolic link tests of `package` (they need an account that may make such links). Two others leave their step owed in every run and are run once by hand on the head of a release, and the test record names that run: four tests of `guest-judges` (a guest rig: its serial probe, its staged Windows 95 folder and its profiles; start `test_serial_judge.py` with `RDCTSER_SPROBE` and `test_stepa.py` with `STEPA_RIG95` and the rig on `PYTHONPATH`) and the comparison of `usb.h` in `vxd` (with the snapshot's header, which this repository does not hold: `src\vxd\test\test.cmd FILE`). Any other test left out makes the step owed. The exit status is then 3 at best, and the step is still owed: run it by name with `--force` on a machine that can.
- `--inputs` writes the files each step read beside its log. A step that starts to read a new folder needs that folder in its line of `STEPS`; without it the step fails.

`RDCH_JOBS` sets how many planted faults or power-cut sweeps the longest suites run at once when they are started by hand; `gate.py` sets it for its steps.

The single commands follow. Run them from the repository root. Paths are the maintainers' kit folders.

1. The NT host suite: with `MSVC6DIR`, `NTDDKDIR`, `WINDDK71DIR` and `PLATFORMDIR` (a clone of rdc-platform-drivers at the pinned commit) set, `python src/nt/test/hosttest.py`. It builds `rdcps2.sys`, `rdcsmb.sys` and `rdchidi.sys` for legacy NT and for x86 and amd64 WDM. It checks the NT package names, per-file settings coverage, hardware IDs and imports, and also builds `RDCTOUCH.SYS` and runs its stubbed-kernel harness `src/wdm/test/trdclife.c`. The suite prints a PASS or FAIL line for each check.

   Run the full suite. It must exit 0. `--ps2-only` runs only the PS/2 module
   fixtures and is for quick iteration. The full suite is required because the
   quick run skips compiling the images with the kernel flags (`/W3 /WX`) and
   misses build failures. Changes to NT-built sources also require
   `python src/nt/build.py all -PlatformDir <clone>` to exit 0.

   Detail lines such as "unreviewed log argument ..." and "is not read by ..."
   under PASS steps show expected rejections of planted defects. Judge the
   suite by its exit status and FAIL steps. Detail lines without PASS do not
   indicate a failed step.

1a. The USB game pad driver: with `MSVC6DIR`, `NTDDKDIR`, `WINDDK71DIR` and `WATCOM` set, `python src/wdm/pad/build.py both --tools` builds the two images and the guest tools into `out/host/pad/`, `python src/wdm/pad/build.py legacy` the hosted image with its joystick driver and `rdcupadw.inf`, and `python src/wdm/pad/test/padtest.py` runs its host tests (MSVC 6.0 and Open Watcom 2), the INF check against the device table, the simulator test and the altered copies. Both must exit 0.
1c. The USB touch pad driver: with the same variables, `python src/wdm/usbpad/build.py both` builds the two images into `out/host/usbpad-driver/`. Its host tests run under WSL: `sh src/core/usbpad/test/build.sh` (the pad core) and `sh src/wdm/usbpad/test/host/build.sh` (the driver's own files over a small kernel, about five minutes with the altered copies). All must exit 0.
1b. The Setup device-kind table and resolver (WSL): `sh src/core/kinds/test/build.sh`, with `WATCOM` set so that the 16-bit and 32-bit compile checks run, and its planted faults `python3 src/core/kinds/test/altered.py OUTDIR`. Both must exit 0.
1d. The touch build's folder link checks: `python src/wdm/test/timports.py --junctions`. The NT host suite runs the other cases of `timports.py`, not these. It must exit 0. Exit 3 is neither a pass nor a failure: Windows on that machine refuses to follow a junction (WinError 448), the checks were not run there, and they are still owed on a machine that follows junctions. Any other exit is a failure.
2. The touch host build: `sh src/core/touch/test/host/build.sh` (WSL). Every suite must report no failure.
3. The platform pin: `powershell -NoProfile -File scripts/check-platform-pin.ps1 -PlatformDir <clone>`.
4. Text rules: ASCII, CRLF (LF for `*.sh` and `*.py`), no dates in documents, no network names, no user paths.

The text rules have no script yet; every other check above is a step of `scripts/gate.py`.

## Release build

`python scripts/cut-build.py --platform-dir DIR` builds everything a release holds into `out/`: it checks the platform pin, runs `scripts/check_core.py` (the reusable units of `src/core`, `src/core/README.md`), builds the platform checkout's files, builds the targets of this repository, and copies the platform files into place before it builds the 9x installer. Builds that do not depend on each other run at once (`RDCH_JOBS`, default 4). A failure ends the run: no other build is begun. `scripts/package.py --release` then stages the package; its command is in the script's header. Windows 2000 to 7 x86 also needs the catalog acceptance records (`--catalog-evidence`).

## HID trace capture and replay

Run from the checkout root in WSL or Linux with Python 3.9 or later and GCC
with x86 multilib. Set `PLATFORMDIR` to the pinned platform checkout root
or an export named `platform-<pin>`, using a Linux path. Both NT groups use
the same I2C fixture types as the NT host suite. `NTDDKDIR`, `MSVC6DIR` and
`WINDDK71DIR` are kit variables for the Windows builds and host suite.

```sh
sh src/core/hid/test/trace/run-trace.sh --capture out/hid-capture
sh src/core/hid/test/trace/run-trace.sh
sh src/core/hid/test/trace/run-trace.sh --check-golden
```

The capture directory must be new. Replay checks the scenario bodies
against the frozen traces and ledger. The inventory check needs only Python.

## Tests in a guest

Guest readings go through the shared guest queue and are recorded in `docs/testing/` as emulator readings, with what was run, on what, and what was observed. The USB touch readings use QEMU's `usb-mtouch` model (`src/core/touch/test/qemu`), the guest probe `rdcprobe.exe` (`src/wdm/test/guest`) and the gesture scripts there. A change a guest cannot show needs no guest run.
