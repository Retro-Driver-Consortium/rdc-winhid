# NT SMBus owner build and host tests

## Legacy owner port

The build machine used MSVC 6.0, the NT 4.0 DDK and WinDDK 7.1 with
the platform checkout at `src/platform.commit`.

| Command | Reading |
|---|---|
| `python -B src/nt/build.py rdcsmb` | Built and linked. All 67 imports are available on NT 3.1 through 4.0. The link map passed the module and USB host symbol checks. |
| `python -B src/nt/test/hosttest.py --smbus-only` | Passed in the scratch copy. The power fixtures passed 84 and 86 checks, startup passed 45 checks and ownership passed 12 checks. The decoder fixture, all 46 mutations and all 16 legacy owner runs passed. |
| `python -B src/nt/build_wdm.py rdcsmb both` | Built both existing WDM targets. Both link maps and import checks passed. |

The in-tree host command stopped during staging because the existing
`i2chid.h` differed from its recorded stage hash. The scratch copy used
the current header hash for staging. The SMBus files and their stage
hashes came from the working tree.

The owner fixture exercises the four unbuffered i801 IDs, PIIX4, FCH,
INUSE latch release, AUX_CTL failure, claim rollback, PM decode, clock
qualification, a late byte, KILL and a retained FCH hand-off. The power
fixture checks that a successful byte-data read emits no diagnostic.
These are host fixtures. No guest jobs were submitted.

## WDM owner port

The build machine used the same kits and the checkout specified by
`src/platform.commit`. The host fixtures use fake PCI, PnP and SMBus
operations.

| Command | Reading |
|---|---|
| `python -B src/nt/build_wdm.py rdcsmb both` | Exit 0. Both images compiled and linked. The x86 image passed the Windows 2000 check with 92 imports and amd64 passed the Windows XP x64 check with 81 imports. Both link maps and binding audits passed. |
| `python -B src/nt/build_wdm.py rdcsmb x64` | Exit 0. The alias selected amd64 and repeated the same import, map and binding checks. |
| `python -B src/nt/build.py rdcsmb` | Exit 0. The legacy image linked and its 67 imports and link map passed. |
| `python -B src/nt/test/smbaudit.py` | Exit 0. The audit controls and legacy SMBus binding object and map checks passed. |

The WDM fixture covers translated I/O and memory windows, paced block
withdrawal, FCH discovery and admission, stale PCI identity and PM
selectors, report retries, retained claims, and removal. It also checks
WinHID mouse discovery and the pinch child. The pad-ID fixture keeps the
deferral, deadline and explicit-address cases with a simulated host.
The pad-ID fixture passed 17 checks and caught all 11 mutations. The
WDM fixture passed 16,755 checks, and the two per-image refusal
fixtures passed 10 checks each. The split-pad fixture passed 497
checks with a stub for settling its simulated host.
No guest jobs were submitted.

## RMI probe diagnostics and legacy NT layout

The Windows build machine used the same kits and the platform checkout
specified by `src/platform.commit`. The SMBus fixtures modeled both
the controller and the responder. The unknown RMI responder returned
a synthetic byte. The NT and DOS/9x fixtures compared the complete
probe log, and the NT fixture also checked that the successful byte
read returned the byte without emitting a diagnostic.

| Command | Reading |
|---|---|
| `python -B scripts/check_log_keys.py` | Exit 1. Comparing with the two pre-change probe sources found 13 existing findings and one new finding, the DOS/9x SMBus source seal. |
| `python -B src/nt/build.py rdcsmb` | Exit 0. The image linked with all 67 imports available on NT 3.1 through 4.0. Its PE header reported OS version 3.10 and section and file alignment of 0x200. |
| `python -B src/nt/build_wdm.py rdcsmb both` | Exit 0. The x86 and amd64 import, link map and SMBus binding checks passed. |
| `python -B src/nt/test/hosttest.py --smbus-only` | Exit 0. The `tsmbpm` and `tsmbpm_pinch` fixtures passed 86 and 88 checks. |
| DOS/9x `modtest.py` runner with its test list set to `smbtest` | Exit 0. Open Watcom compiled the fixture with zero warnings. It reported RMI pointer movement and scroll, ELAN Host Notify and `smbtest: ok`. |

The DOS/9x runner staged the fixture in scratch. The final stage used
the checked-in layout with refreshed hashes for the existing gesture
engine and PS/2 touch pad sources. The full 9x run was stopped during
the unrelated ALPS mutations after the focused SMBus fixture passed.

The register width check scanned 61 winhid compilation units across
three legacy images. A separate relink with `/osversion:4.0` produced
the expected version diagnostic and removed the linked image.
