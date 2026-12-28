# DOS and 9x move build

Record 0018 section 3.4 retired the local mixed-image builds in R5. This record describes the original builds.

Paths in this record are those before the layout move of record 0001, section 20; see docs/provenance/path-map.txt.

Ran on the Windows build host with Open Watcom 2, NASM and the platform
checkout at 32c99db7 for the initial readings and SHA-256 comparison.

Both builds write to `out/movecheck/9x/` and create `DO-NOT-SHIP.txt` there
on each run. Both builds remove legacy driver and installer outputs from
out/host/9x/ while preserving the host test outputs. The move-check binaries
contain platform controller code and are for move checks only.
Keep them out of packages and installations.

- `tests/host/9x/test.cmd` passed 101 HID mouse and option checks,
  489 VxD lifecycle checks, 162 Have Disk checks and 20 core I2C checks.
  The I2C owner and resolver tests, header contract compile and three
  package INF checks passed. The declaration comparison was skipped
  because no WINUSB 1.4 snapshot header was supplied.
- `tests/host/9x/run.cmd` passed 120 Winfix checks.
- `stage.py` verified the input hashes. The full `modtest.py` run passed
  the PS/2, SMBus, I2C HID, ACPI, owner and resolver tests. The ALPS
  and PTP mutation checks caught all 54 and 1 mutations, respectively.
- `src/dos/build.cmd` built `PLATCORE.BIN`, `PLATDRV.SYS`, `PLAT.386`
  and `PLAT.VXD`. The USB-symbol map checks and the DOS core SMBus-symbol
  check passed.
- `src/dos/build-win.cmd` built `PLATMOU.DRV`, `PLATMO12.DRV`,
  `PLATWHL.EXE`. It compile-checked `PLATINST.EXE` and `PLATUNIN.EXE` in
  a per-run directory under `out/movecheck-tmp/`, printed their SHA-256
  hashes to the build output and removed the per-run directory.

The 9x host suite and both builds exited 0 at platform pin 32c99db7.
The move-check directory contained the seven expected binaries, the marker
and driver build intermediates. The build assertion passed. In isolated
fixtures it rejected each installer executable, both INF spellings, and a
missing marker or a directory in place of the marker. Legacy cleanup
preserved the host test files. A staging fixture confirmed that dropping a
layout row removes the previously staged file and that a bad hash fails
before the staged tree is replaced. Ignored
Python cache files (`.pyc`) and ignored `__pycache__` directories containing
only those files are exempt. All other entries reported by Git status in
input directories fail the pin check. See the [NT move build record](nt-move-build.md).

These were host runs. Guest proof is tracked separately in the roadmap.

## Move-check SHA-256 comparison

`src/dos/build.cmd` exited 0 with Open Watcom and NASM against the
platform at 32c99db7. All seven move-check binary hashes matched the
pre-build inventory. The values below were read before and after the
rebuild.

| File | SHA-256 before and after |
|---|---|
| `PLAT.386` | `2ecc35b45c66acf837c040bd7f805569ce46db03536b578d9e5e407f6de8c985` |
| `PLAT.VXD` | `af1c6c1e419c07db572bdf90443d51674edb124685058aface11ffc2f0090a18` |
| `PLATCORE.BIN` | `559beddfecc952299312d196f19d770f2b7483dd712ab9995148cfaee1213326` |
| `PLATDRV.SYS` | `d8981624ef94518c8e3ebecd990fb1b8885b96288039664dd612d260115af46f` |
| `PLATMO12.DRV` | `19262edaf18721c08893bbed9cfd04d77dac4aabbe6705af194a27eefd5b08f8` |
| `PLATMOU.DRV` | `cdd0466c37504035b547d4644d45971a29270d7ba30d301ee199ba4aafc7396e` |
| `PLATWHL.EXE` | `d9549078dd71634ee33196106954f93f448c7e08f3b3f57b11294972e7d9631d` |

## DOS and WIN9X capability markers

On the Windows host with Open Watcom 2, NASM and platform pin b2af035, whose pinned files matched 8718e66 at the time of the reading,
the original loader failed the pre-Step-A marker check with 0122h and
8000001Fh. The assembled PLATDRV.SYS in out/movecheck/9x now stores
0121h and 8000000Fh (VALID, INPUT, BUS, RING and EXT). The DOS core's
WINF_INFO fixture initially read 0122h and now reads 0121h. RDCHDRV.SYS
leaves the platform capability field zero.

The move-check PLATDRV.SYS retains the pre-Step-A 8042 injection path.
It is not the DOS Step A provider. The host fixture checked ring
initialization and reset at 0121h and refusal at 0120h. No pointer
delivery through the ring was read. DOS ring reader integration and
checks on the actual Step A provider remain open.

The prior capability check accepted a coordinated downgrade of
WIN_VERSION to 0121h. The host suite now catches all 29 capability
mutations, including a coordinated downgrade and paired C and NASM
promotion of the move-check DOS marker to 0122h and 8000001Fh.
The lifecycle fixture rejected an assembled 0121h VxD service response.
With the expected producers, the suite passed 1053 move-check and
3773 RDCHID lifecycle checks and all 35 core I2C checks.

Changing either the PS/2 SMBus recovery signature or the SMBus owner
retirement signature in a scratch copy compiled before the definition
included the host declarations. Both changes now fail compilation with
a parameter type mismatch.

The platform pin, names, settings and log inventory checks exited 0.
The host suite and 9x VxD, 386, DOS move-check, DOS RDCHID and DOS Win16
builds exited 0. No guest runs were made.

### Assembled loader and lifecycle marker checks

On the Windows host with Open Watcom 2, NASM and platform pin b2af035, whose pinned files matched 8718e66 at the time of the reading,
the DOS build checked the emitted PLATDRV.SYS init stores for version
0121h and capabilities 8000000Fh. The host suite assembled a fresh
loader and rejected two independent mutations that hid a store with
NASM %if 0. NASM exited 0 for each mutant and the image checker exited 1
when run on each resulting image. The checker also caught all 29 source mutations.

Before the clean run, a scratch copy of the VxD source returned 0121h
from PM API function 0 and wrote 0121h into the standalone control
block. Each lifecycle executable exited 1 and reported failures for
both assertions. The clean move-check PLAT.VXD and PLAT.386 fixtures
read 0122h and 80000013h from their assembled Get Version service,
PM function 0 and standalone control block. The RDCHID fixture read
0122h and zero from the standalone control block, and 0100h and
80001F0Fh from PM function 0 with all input routes available, per the
separate RDCHID version API in record 0007, section 8.4. The clean
lifecycle totals were 1052 for PLAT.VXD, 20 for PLAT.386 and 3774 for
RDCHID, all with zero failures.

The RDCHID.386 build used the shared platform pin gate. A scratch
copy at the pin passed the gate before an untracked vxdhost.h was
added to a referenced platform include directory. The build then
exited 1 before compiling and named that header. The pin, names,
settings, log keys, VxD host suite, RDCHID.VXD build, RDCHID.386 build
and DOS move-check build all exited 0 with the clean pinned checkout.

## Move-check build at platform pin 8718e66

On the Windows host with Open Watcom 2 and NASM, the platform pin,
names, settings and log key checks exited 0 at platform pin
`8718e6647d146190a06688a72aeee310e6e790e7`. The 9x host suite and
`src/dos/build.cmd` exited 0. The DOS build checked the capability
markers in the assembled loader and produced the four images below.

Before the installer planner fix, the new host test refused PLAT.VXD
0.2.0.0 with a served I2C pad. It correctly refused PLAT.VXD 0.1.x with
the same log. The installer test exited 1 with 182 passed and 1 failed.
With the planner using the pinned version floor, both cases passed and
the installer test finished with 181 passed and 0 failed.

| File | SHA-256 |
|---|---|
| `PLATCORE.BIN` | `d2b887927bec8ea9d0d36b31e72708fcf8cf827413121f22269340436fd53edd` |
| `PLATDRV.SYS` | `ec52ecf8d8499e50f850895b1cb53ce8ae55d6af7ca682b09b923c08b29fdc60` |
| `PLAT.386` | `0a36ed1277ac8618dfe6fb8de20d980c43d5f8f6c902bc315f7f4932363f7af8` |
| `PLAT.VXD` | `b00644812b7a239036b6eeae9431cbf2fcdeadd1847bbb2ba88f6c7c9ed655c0` |
