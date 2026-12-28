# Notice

This repository is distributed under the GNU General Public License version 2
([LICENSE](LICENSE)).

Every driver here so far comes from WINUSB 1.4 by ages2001, the snapshot of
it dated in its folder name `WINUSB-20261116` (also known as WINUSB 1.4-pre:
it has no git commit). Its files are copied as they are, byte for byte, but for
line endings. The host of the 9x line (`src/host/9x`) carries
WINUSB 1.4's front-end files (`dos/`, `core/corent.c` and `blk.c`, `vxd/`,
`pdr/`, `win/`, `tools/winsetup.c`, `inf/`), which arrived the same way and
are then reduced to their non-USB parts in commits of their own
(`src/host/9x/README.md`). None of the copied source files carries a copyright or licence
line of its own except the test files named below. WINUSB 1.4 is at
https://github.com/ages2001 (WINUSB, and USBNT for its older NT line).

## Files with other sources or licence lines

| Files | Where they come from | Licence |
|---|---|---|
| `src/i2c/i2chid/gpiotab.h`, `src/i2c/i2chidnt/gpiotab.h` | Data generated (by `mkgpio.py` or WINUSB's `gengpio.py`) from Linux `drivers/pinctrl/intel` (and `pinctrl-baytrail.c`, `pinctrl-cherryview.c`, `pinctrl-amd.c`), as each file says | GPL-2.0 (Linux) |
| `src/i2c/i2chidnt/lpssids.h` | Intel LPSS I2C PCI ids and clocks generated from Linux's `intel-lpss-pci` driver | GPL-2.0 (Linux) |
| `src/smbus/smbtp/smbtp.c`, `src/smbus/smbtpnt/smbtp.c`, `smbus.c`, `smbtpdec.c` | Protocols and PCI ids as Linux's `rmi_smbus.c`, `elan_i2c_smbus.c`, `i2c-i801.c` and `i2c-piix4.c` have them, as the files say | GPL-2.0 (Linux, for what follows it) |
| `src/input/ps2tp/ps2tp.c`, `src/input/ps2nt/ps2pad.c` | Protocols "after Linux" `synaptics.c`, `elantech.c`, `alps.c`, `psmouse-base.c`, as the files say | GPL-2.0 (Linux, for what follows it) |
| `src/input/ps2nt/ps2pad.c` (ALPS v2 model data and protocol) | E7 signature data, mode setup and packet handling follow Linux `drivers/input/mouse/alps.c`, as the file says | GPL-2.0 (Linux, for what follows it) |
| `src/input/ps2nt/test/tps2pad.c` (ALPS v2 fixtures) | Mock E7 signatures and packet formats follow Linux `drivers/input/mouse/alps.c` | GPL-2.0 (Linux, for what follows it) |
| `src/input/ps2tp/test/qemu/tptest.c`, `tptestw.c` | WINUSB 1.4's test programs; "Copyright (C) 2026 ages2001. GPL-2.0-only." | GPL-2.0-only |
| `src/input/ps2tp/test/qemu/alpspad.c` | QEMU device uses the ALPS v2 model data and wire rules from Linux `drivers/input/mouse/alps.c` through `alpspad_core.h` | GPL-2.0 (Linux, for what follows it) |
| `src/input/ps2tp/test/qemu/alpspad_core.h` | QEMU device model data and wire rules follow Linux `drivers/input/mouse/alps.c` | GPL-2.0 (Linux, for what follows it) |
| `src/input/ps2nt/test/talpsmodel.c` | ALPS v2 fixtures use model data and wire rules from Linux `drivers/input/mouse/alps.c` | GPL-2.0 (Linux, for what follows it) |
| `src/input/ps2tp/test/ps2test.c` (ALPS v2 fixtures) | Mock model data and wire rules follow Linux `drivers/input/mouse/alps.c` | GPL-2.0 (Linux, for what follows it) |
| `src/input/ps2tp/test/qemu/synpad.c`, `src/i2c/i2chidnt/test/qemu/i2c_hid_dev.c` | QEMU device models written for WINUSB's tests; "licensed under the terms of the GNU GPL, version 2 or later" | GPL-2.0-or-later |
| `src/smbus/smbtpnt/test/qemu/smbus-touchpad.patch`, `src/input/ps2nt/test/qemu/*.patch` | Patches to QEMU 8.2 files (`hw/input/ps2.c`, `hw/i2c/`), which keep their QEMU notices | GPL-2.0-or-later (QEMU) |

Linux's code is GPL version 2 only; the files that follow it are distributed
here under version 2.
