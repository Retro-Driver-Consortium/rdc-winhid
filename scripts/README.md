# scripts

Build, check and packaging scripts. They run under Windows PowerShell 5.1 and need git on the path; their Python checks need Python 3 with the standard library alone.

`gate.py` is the one command for a change: the release build and every host test, side by side, each in a tree of its own. `docs/build-and-test.md` says how to use it. `side-by-side.sh` is what the WSL suites source to run a list of independent jobs at once and print their output in order.

`check-platform-pin.ps1` checks that the platform checkout named by `src/platform.commit` holds the files `src/include/platform-files.txt` lists (it runs `src/nt/platform_paths.py`; `-PlatformDir` or `PLATFORMDIR` names the checkout). `check_settings.py` checks NT source setting names, generated header freshness, package values and documentation. `--report-missing` prints settings still absent from the packages while keeping unknown names and invalid image assignments as errors.

`check_names.py` checks NT package branding, device descriptions and service display names, and rejects retired names in NT packages and guest files. The judge of the RDCHCF32 readings may name the platform's own services `platps2`, `platsmb` and `plathidi`, which RDCHCF32 reports.

`check_log_keys.py` checks diagnostic C calls for keyboard input. It allows only reviewed arguments in keyboard paths and rejects report buffers and key data in other paths. Use `--platform-dir` to include the referenced platform C files and `--root` to check a fixture tree. The NT host suite runs the check with the pinned platform checkout.

`check_core.py` checks that the units of `src/core` (and the game pad units of `src/wdm/pad`) a host outside Windows is to compile stay fit for it: each compiles by itself with Open Watcom wcc386 and the NT compiler (the units of the `watcom` set, written in Watcom's inline assembly, with wcc386 alone), includes no operating system header, uses no floating point and calls only its set's host interface; it then plants a fault for each rule and runs the example host. It takes `WATCOM` and `MSVC6DIR`; `cut-build.py` runs it first. `src/core/README.md` describes the units.

`check_setup.py` checks NT Setup run-time names and the source manifest when present. Pass one or more built Setup images as arguments to check their NT 3.1 imports and embedded manifests as well. `src/nt/setup/build.py` builds and checks all three NT Setup entries. `--partial` compiles available sources when inputs are missing.

Phase 1 of `docs/roadmap.md` plans `build-all.cmd` (`gate.py` does its work now), `build.ps1`, `check-text.ps1`, `check-lists.ps1`, `check-imports.ps1`, `check-irql.py`, `check-provenance.py`, `check-version.ps1`, `check-keys.ps1`, `check-resource-strings.ps1`, `check-paths.ps1` and `run-host-tests.ps1`, modelled on rdc-usb-windows's set. None of those exists yet.

Line endings follow `.gitattributes`: `*.sh` and `*.py` are LF, other text files are CRLF in the working tree; `check-text.ps1` checks that and ASCII, and the no-dates rule exempts the arrived files that have a row in `docs/provenance/source-files.tsv`.

`package.py --build-dir D --out O` stages release-layout.txt, generates SETTINGS.TXT and writes SHA256.TXT after the payload. Use `--allow-missing-draft` to stage with warnings for absent `draft` and `draft-only` files. `package.py --check O` verifies the staging tree and allows absent `draft`, `draft-only` and `signed` files. Both modes check manifest paths, ASCII/CRLF text and the sorted SHA-256 inventory.

Use `--release` with staging or `--check O --release --build-dir D` to require all draft and signed rows. Release verification compares every staged build file with the build, checks repository payload against the checkout, and uses Git to reject tracked changes to the repository payload sources. It compares readme.txt with the maintainers' `scripts/readme-release-template.txt` and regenerates SETTINGS.TXT from the staged file list. Release mode requires approved wording in `scripts/settings-template.txt`. Use `--repo-root DIR` to select the checkout. It defaults to this script's repository. Draft staging uses the same readme and marks SETTINGS.TXT as DRAFT.

Release staging includes both stamped keyboard-child INFs only with `--include-optional RDCSKBD.INF`. Repeat the flag for each optional filename to include. Draft staging includes available optional files by default. Pass `--exclude-optional RDCSKBD.INF` to omit both keyboard-child INFs in draft staging.

Each modern NT INF declares its signed catalog exactly once in
[Version]. For x64, supply rdcps2.cat, rdcsmb.cat and rdchidi.cat beside
the stamped INFs. The x64 rdcsmb.cat covers RDCSKBD.INF even when
staging omits that INF. For USB touch, supply rdctouch.cat beside the
stamped INF under host/wdm/package/nt. Both release folders receive
that catalog. Release verification also checks stamped DriverVer and
both USB touch SYS files against the combined build package.

For x86 catalog generation, stage the seven stamped INFs and three
matching SYS files from host/nt/wdm/x86 in a flat directory. Take the
INFs directly from the build because draft packaging removes declarations
for absent catalogs. Use this command.

    python -I scripts/generate_catalogs.py STAGE --kit WINDDK71 --work-dir WORK

The WinDDK 7.1 Inf2Cat driver directory contains those exact INF and
SYS bytes. Its OS targets are XP_X86, Server2003_X86, Vista_X86 and
7_X86. It generates one unsigned SHA-1 catalog per INF. After maintainer
signing, supply each catalog beside its stamped INF in the build tree.
Keep the separate Windows 2000 SP4 retail acceptance reading.

Run the x86 catalog release gate on the signed seven-catalog staging
folder with RDCSKBD.INF present. The packager calls the same gate on
staged bytes during both release staging and release verification.
Pass --catalog-evidence RETAIL.json to both package.py release commands.
When the release omits RDCSKBD.INF, the gate reads its stamped build
source and verifies it against the catalog and payload staged for release.

    python -I scripts/check_catalogs.py STAGE --inspect
    python -I scripts/check_catalogs.py STAGE --evidence RETAIL.json

Inspection prints the package SHA-256 and locally verified SHA-1
signature IDs. Each ID identifies a CMS message and signer index.
RETAIL.json is an array of maintainer acceptance records. Each record
has baseline, catalog (lowercase name), package_sha256 and accepted_sha1
(an array of IDs accepted by the named retail system). Supply a
separate record per released catalog for 2000-SP4, XP-SP3,
Server2003-SP2, Vista-SP2 and 7-SP1. The x86 game pad catalogs follow
their INF targets in design record 0020. Supply 2000-SP4 evidence for
rdcupad2.cat and evidence on the four later baselines for rdcupadx.cat.
Record acceptance of the exact
package and SHA-1 signer on each baseline. The checker verifies local
membership and signature integrity offline and matches that evidence.
WHQL and publisher admission are separate Setup checks.

Run `python -I scripts/test_package.py` for the host fixtures.

Release and draft staging take the NT `SETUP.EXE` and `RDCHCMD.EXE` images. On Windows 2000 to 7, Setup refuses at run time each role that has no passed guest reading. `scripts/cut-build.py` builds what a release holds, the platform files included.

## Original catalog staging instructions

For nt-x64, supply rdcps2.cat, rdcsmb.cat and rdchidi.cat beside the stamped INFs. Supply rdctouch.cat beside the stamped INF under host/wdm/package/nt. Both release folders receive a copy of that combined USB touch catalog. Each modern NT INF must declare its package's signed catalog exactly once in [Version]. For nt-x64, include RDCSKBD.INF in the rdcsmb.cat coverage even when staging omits the optional INF. The maintainers verify signature validity and coverage during signing. Draft staging removes declarations for absent catalogs. Release verification also checks each modern NT INF's stamped DriverVer and both USB touch SYS files against the combined build package.
