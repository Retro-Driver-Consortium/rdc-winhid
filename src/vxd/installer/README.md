# Installer

This folder holds the Windows 1.x to 3.x installer and uninstaller source (`winsetup.c`) and its setup headers
(`mouseini.h`, `ps2pre.h`, `setupini.h`, `winfix.h`).

`rdchup.c` and `rdchup.h` plan the Windows 95, 98 and Me install and
uninstall. See the [install and upgrade rules](../../../docs/using/rdchid-install.md).

The Windows 95, 98 and Me `SETUP.EXE` of
[record 0033](../../../docs/design/0033-9x-setup-engine.md) is built from
the `s9x*.c` files: `s9xargs.c` reads the switches, `s9xwin.c` is the Win32
system layer behind the `s9xsys.h` table, `s9xmain.c` the entry, and the
other `s9x*.c` files the engine that gathers the facts, applies the
planner's plan, keeps the install record and removes what it owns
(`s9xser.c` the serial touch screen; `/serial=` is parsed by
`src/nt/setup/setupargs.c`).
`build9x.cmd` builds one image for `95/` and one for `98-me/`, checks their
imports against `s9x-imports.allow` (`check-imports9x.py`), and copies the
pinned platform tree's `PLAT.VXD` and `PLATDEV.INF` to `out\platform\9x`.

`di/` holds `RDCHDI.EXE`, the Win16 helper through which Setup calls
SETUPX.DLL's device installer, one job per run (install, remove, probe,
index, and `section` for an INF install section with no device node,
optionally without its files). It arrived from rdc-usb-windows with its
provenance rows; `di/build.cmd` builds it against the Windows 98 DDK and
checks its imports. `build9x.cmd` builds it once with the same build id as
`SETUP.EXE`, checks the stamp and puts a copy beside each `SETUP.EXE`.

The host tests are `test/t_s9xargs.c`, `test/t_s9x.c` with the fake system
`test/t_s9xfak.c` (`test/run-s9x.cmd`) and `di/test/t_rdchdi.c`
(`di/test/run.cmd`); `src/vxd/test/test.cmd` runs all three.

Recorded forks from rdc-platform-drivers at 4dbd3ec

- `winsetup.c` from `src/host/9x/setup/winsetup.c`

The forked files arrived byte-identical. Reduction on the winhid side is pending in Stage 3.
