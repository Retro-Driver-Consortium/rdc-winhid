# How each driver was evaluated on arrival

Nothing here has been run since it arrived. `win4g` was built here (its README, "Building").
The other cells give what WINUSB 1.4's own records say, which were tests in
QEMU and on the build host; its release record says no physical hardware was used.

| Driver | Here | WINUSB 1.4's record |
|---|---|---|
| `win4g` | Built; the image is byte for byte WINUSB 1.4's `WIN4G.VXD` | Not recorded |
| `pcirelocnt` | Not built | Not recorded |
| `i2chid` | Not built (needs WINUSB's `usb.h`); compiles to objects with it | Host tests in its tree (`test/i2ctest.c`, `acpitest.c`), no result recorded |
| `i2chidnt` | Not built (needs WINUSB's NT headers); compiles to objects with them, but for `aml.c` under MSVC 6.0 (a) | NT 3.1 in QEMU with an I2C touch pad (b) |
| `smbtp` | Not built; compiles to an object with WINUSB's `usb.h` | A host test in its tree (`test/smbtest.c`), no result recorded |
| `smbtpnt` | Not built; compiles to objects with WINUSB's NT headers | A host test in its tree (`test/tsmbtp.c`), no result recorded |
| `ps2tp` | Not built; compiles to objects with WINUSB's `usb.h` and `vxd.h` | QEMU, a Synaptics pad model: DOS 6.22 with CTMOUSE 2.1, Windows for Workgroups 3.11 (c) |
| `sdhcint`, `rtsxpcint` | Removed: SD card readers live in rdc-mmcwin; history only | SDHCI in QEMU on NT 3.1 (b) |
| `ps2nt` | Not built; `ps2pad.c` compiles to an object with WINUSB's NT headers | Host tests passed: `test/tps2pad.c`, and the engine's `tptp.c` (17 gestures) |

- (a) MSVC 6.0 rejects the `ULL` constants in `aml.c`. WINUSB built its NT
  driver with MinGW-w64 too.
- (b) WINUSB 1.4's `RELEASE-1.4-STATUS.md`: `usbtree` on NT 3.1 with xHCI,
  SDHCI and an I2C touch pad.
- (c) WINUSB 1.4's README: the HP Mini 5103's pad (Synaptics 7.4, two
  buttons), with WINUSB's touchpad mode and with `/NOTP`, `/NOPS2`,
  `/NOKBC`.
