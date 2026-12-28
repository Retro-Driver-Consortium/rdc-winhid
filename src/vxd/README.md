# VxD hosts

This folder holds the Windows 95, 98 and Me VxD host, its Plug and Play code and its INFs.

Recorded forks from rdc-platform-drivers at 4dbd3ec

- `platvxd.c` from `src/host/9x/vxd/platvxd.c`
- `pnp.c` from `src/host/9x/vxd/pnp.c`
- `vxdent.asm` from `src/host/9x/vxd/vxdent.asm`

The forked files arrived byte-identical. The Windows 95, 98 and Me build uses
the RDCHID identity and the PS/2, SMBus and pointer paths. Run `build.cmd` for
the VxD and `build-win.cmd` for its mouse driver and wheel helper. Both write
to `out/9x/`. The I2C HID client uses the platform's bus table. See the
[9x install and upgrade rules](../../docs/using/rdchid-install.md) for the
INFs and the uninstall order while the platform still carries input.

Serial touch uses VCOMM. Run `sh src/vxd/test/build.sh` under WSL for
coexistence, I2C, serial touch and altered copies. Pass `--gcc-only` to
run the GCC suites without the assembled lifecycle tests. Run `src/vxd/test/test.cmd`
with Open Watcom and NASM for the Windows host gates.
