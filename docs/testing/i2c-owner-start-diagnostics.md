# I2C owner start diagnostics

Ran on the Windows build host with Open Watcom 2, NASM and the platform
checkout at a1f3859362c35c10e8ace42278dce117d73045e0.

- `scripts/check-platform-pin.ps1` passed for 73 platform files.
- `src/vxd/test/test.cmd` passed the 9x host checks, including the owner,
  resolver and interface tests, the header contract compile and the INF
  checks. The optional snapshot header comparison was skipped.
- `python src/vxd/test/modtest.py` and the separate `--i2c` run passed.
  Each ran 86 I2C checks. The owner start case observed the uncertain ACPI
  device name and controller path in the refusal, no usual-address probe,
  and one controller-open refusal for a second PCI function. Both retries
  were quiet even when interleaved. A successful start let the first
  function log its next refusal. The full suite caught all 54 ALPS
  mutations and the single PTP mutation.
- `src/dos/build.cmd -PlatformDir <platform checkout>` built
  `PLATCORE.BIN`, `PLATDRV.SYS`, `PLAT.386` and `PLAT.VXD` in
  `out/movecheck/9x/`. The build's link checks passed.

These were host runs. Guest proof remains tracked under roadmap task 4.5.

## Platform AML walker

Ran with Open Watcom 2, NASM and the platform checkout at the pinned
commit with the AML term-list walker and its opaque-code rules.

- `scripts/check-platform-pin.ps1` passed for 73 platform files.
- `src/vxd/test/test.cmd` passed, including the resolver, owner and
  interface tests, the header contract compile, the INF checks and the
  touch settings check. The optional snapshot header comparison was
  skipped.
- `python src/vxd/test/modtest.py --i2c` passed 101 checks, and the full
  `python src/vxd/test/modtest.py` run passed. The I2C harness covers PCI
  function missing, controller open failure, full ACPI inventory, partly
  read ACPI tables, uncertain ACPI owner and HID setup failure, each logged
  once per owner and reason until a successful start clears the owner.
- `src/dos/build.cmd` and `src/dos/build-win.cmd` with `-PlatformDir`
  built `PLATCORE.BIN`, `PLATDRV.SYS`, `PLAT.386`, `PLAT.VXD`,
  `PLATMOU.DRV` and `PLATWHL.EXE`. The link checks passed.

The Windows 98 SE and Me emulator readings for roadmap task 4.8 are in
[I2C touch pointer installation](i2c-touch-pointer-install.md#windows-98-se-and-me-guest-readings).
