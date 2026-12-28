# NT move build

Paths in this record are those before the layout move of record 0001, section 20; see docs/provenance/path-map.txt.

Ran `python tests/host/nt/hosttest.py` on the Windows build host with
`PLATFORMDIR` at the commit in `src/platform.commit`, Visual C++ 6.0
(`MSVC6DIR`), the NT 4.0 DDK (`NTDDKDIR`) and WinDDK 7.1 (`WINDDK71DIR`).
The Python and PowerShell pin checkers accepted that checkout and rejected a
checkout at a different commit.

- The layout hash checks, NT configuration and INF ID checks, both header
  contract compiles, and the input host and module fixtures passed.
- The ALPS model passed 1,234 checks. The pad interface passed 369 checks.
  The ALPS and PTP mutation checks caught all 58 and 3 mutations, respectively.
- The three legacy input images linked and passed the map and import checks
  against NT 3.1 RTM through NT 4.0.
- The three input images linked on x86 and amd64 with WinDDK 7.1. Their maps
  passed and their imports were present in Windows 2000 and Windows XP x64,
  respectively.

The moved lifecycle and boot fixtures also ran against a clean scratch
checkout at the same pin. The platform controller and relocation code were
fixture inputs.

The earlier host results include the following fixture counts.

| Test | Recorded result |
|---|---|
| `tptp` | PASS, 23 checks |
| `tps2pad` | PASS, 153 checks |
| `tps2give` | PASS, 54 checks |
| `tsmbtp` | PASS, 30 checks |
| `thidin` | PASS, 35 checks |
| `ti2cpm` | PASS, 72 checks |
| `tsmbpm` | PASS, 80 checks |
| `tsmbown` | PASS, 12 checks |
| `tpadif` | PASS, 369 checks |
| `thidiimg` | PASS, 11 checks |
| `tentry`, `tentry_null` | PASS, 25 checks each |
| `tentry_mixed` | PASS, 26 checks |
| `tinputops`, `tinputops_wdm` | PASS, 22 and 31 checks |
| `twdm` | PASS, 652 checks |
| `ti2cstart` | PASS, 32 checks |
| `thidin_wdm` | PASS, 39 checks |
| `tsmbstart` | PASS, 28 checks |
| `tboot_rel` | PASS, 15 checks |
| `trefdriver` | PASS, 7 checks |
| Input image builds | PASS |

Both pin entry points returned exit 1 and named `src/host/nt/ntmain.c` after
that tracked file was edited in the scratch checkout. Both also returned
exit 1 and named an untracked header and an ignored file under referenced
directories. The checks returned exit 0 with those changes removed.

The platform checkout's ignored Python cache under `src/host/nt` is
exempt. The pin check rejects every Git status entry in an input directory
except ignored `.pyc` files and ignored `__pycache__` directories containing
only `.pyc` files. The PowerShell entry point delegates to the Python checker.

The NT host suite exited 0 after the pin and output cleanup changes. Its
temporary clone passed while clean. With a local `src/host/nt/pcireloc.c`
staged, the pin check rejected the clone and named the file. The suite
removed the temporary clone. The cleanup test removed the retired
`platsd`, `plati2c`, `platrel` and `platnt` fixtures and preserved
`platsmb`, `platps2` and `plathidi` outputs. The three DOS and 9x commands
also exited 0. See the [DOS and 9x move build record](dos9x-move-build.md).

This was a host run. Driver installation and guest boot are covered by the
separate guest proof task.
