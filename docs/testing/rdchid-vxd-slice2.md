# RDCHID identity and build host reading

Record 0007, slice 2. Windows build host with Open Watcom 2 and NASM, using
the platform checkout at the commit in `src/platform.commit`.

- `src/vxd/test/test.cmd` passed. The move-check VxD life test passed 1041
  checks. The Have Disk fixtures passed 162 and Windows 3.x poll recovery
  passed 16. The RDCHID life test passed 18 checks against the assembled DDB,
  including the service register results, relative and absolute pointer
  delivery, a short pointer block, Win32 control results and PM/V86 behaviour.
- `src/vxd/test/run.cmd` passed 120 checks.
- `src/dos/build.cmd` and `src/dos/build-win.cmd` passed both before and after
  the change. The SHA-256 hashes matched for PLATCORE.BIN, PLATDRV.SYS,
  PLAT.386, PLAT.VXD, PLATMOU.DRV, PLATMO12.DRV and PLATWHL.EXE, and for the
  temporary PLATINST.EXE and PLATUNIN.EXE.
- `src/vxd/build.cmd` linked RDCHID.VXD. The DDB checker first rejected the
  baseline PLAT.VXD (6D41h, PLAT, version 1.3, init order 15000000h, two
  services). It accepted RDCHID.VXD (6D42h, RDCHID with two trailing spaces,
  version 1.0, init order 15000001h, three services).
- The RDCHID map passed the controller symbol and object check. A separate
  link with the pinned DesignWare controller, GPIO and ACPI objects, the
  unsplit PCI object and a test definition of the controller busy word
  completed. The check rejected that map with exit code 1 and reported
  dwi2c.obj, i2c_bus_mode, PCI relocation and the GPIO and ACPI objects.
  The regular RDCHID build passed again.
- `src/vxd/build-win.cmd` built RDCMOU.DRV and RDCWHL.EXE.

This reading covers host execution and binary inspection. Loading the
driver and its helpers on Windows 95, 98 or Me awaits a guest reading.

## Final host rerun

Open Watcom 2, NASM, Windows PowerShell, Python and WSL were used.
The platform pin check accepted all 73 files. The guest batch and its
staging were left alone.

| Command | Result |
|---|---|
| `src/vxd/test/test.cmd` | 2,138 counted C assertions passed. HID mouse and options 101, DOS ring 244, DOS loader 69, move-check VxD life 1,041, Have Disk 162, control numbers 21, RDCHID life 403, Windows 3.x poll recovery 16, core I2C 29 and installer 52. The wheel, capability, ring layout, LPSS IDs, I2C module, header, draft inventory and INF checks also passed, including 80 no-clobber defaults. No snapshot header was supplied for the optional comparison. |
| `src/vxd/test/run.cmd` | 120 Winfix checks passed. |
| `src/vxd/build.cmd` | RDCHID.VXD built with 34 preload pages. Link map, log, keyboard logging and DDB checks passed. The DDB exposes 6D42h and three services. |
| `src/dos/build.cmd` | Built PLAT.386, PLAT.VXD, PLATCORE.BIN and PLATDRV.SYS. All seven move-check binary hashes matched the before-run inventory, including the three helper outputs already present. |
| `src/win32/test/test.cmd` | 109 C checks, three subsystem checks, five zipfile checks and two streaming ZIP members passed. The static VxD open check passed. |
| `src/win32/build.cmd` | RDCHCF32.EXE built. The import check found 78 imports from five modules. |
| `wsl -e sh src/vxd/test/build.sh` | 36 coexistence checks passed. |
| `wsl -e sh src/core/diag/test/build.sh` | 685 diagnostics checks passed. The Watcom VxD compile-only check passed. |
| `python -B tests/guests/rdchid-readings/test_judge.py` | All 25 tests passed. |

| Move-check binary | SHA-256 before and after |
|---|---|
| `PLAT.386` | `2ecc35b45c66acf837c040bd7f805569ce46db03536b578d9e5e407f6de8c985` |
| `PLAT.VXD` | `af1c6c1e419c07db572bdf90443d51674edb124685058aface11ffc2f0090a18` |
| `PLATCORE.BIN` | `559beddfecc952299312d196f19d770f2b7483dd712ab9995148cfaee1213326` |
| `PLATDRV.SYS` | `d8981624ef94518c8e3ebecd990fb1b8885b96288039664dd612d260115af46f` |
| `PLATMO12.DRV` | `19262edaf18721c08893bbed9cfd04d77dac4aabbe6705af194a27eefd5b08f8` |
| `PLATMOU.DRV` | `cdd0466c37504035b547d4644d45971a29270d7ba30d301ee199ba4aafc7396e` |
| `PLATWHL.EXE` | `d9549078dd71634ee33196106954f93f448c7e08f3b3f57b11294972e7d9631d` |

## ACPI identity fixtures at platform pin 9c85322

The Windows host run of `src/vxd/test/test.cmd` returned 0. The staged
resolver and both builds of the I2C interface test passed. The interface
tests read `ident-join.bin` and `ident-drop.bin` from the module test
working directory. A separate host run of the staged `acpitest` and
`acpiidtest` also returned 0. All 24 generated identity fixtures matched
byte for byte across the two runs.

The log key check against the same platform pin and the names, settings
and Setup source checks each returned 0.
