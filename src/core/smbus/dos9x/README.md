# smbtp

Touchpads on the SMBus for DOS, Windows 3.x and Windows 95, 98 and ME: pads on
the SMBus of Intel chipsets (the i801 host) that are PS/2 touchpads too. The
PS/2 driver (`../../ps2/dos9x`) finds them and asks this one to take over.

rdc-winhid builds this code for Windows 95, 98 and Me only; DOS and Windows
3.x are out of this repository (design record 0046).

- Synaptics InterTouch (address 2Ch): RMI4 over SMBus, as Linux's
  `rmi_smbus.c`; functions F01, F11 or F12, F30 / F3A; the interrupt status is
  polled.
- ELAN (address 15h), as Linux's `elan_i2c_smbus.c`: absolute mode, reports by
  block read when the pad's Host Notify arrives.

Fingers and buttons go to WINUSB's gesture engine. When the pad stops
answering it goes back to PS/2. WINUSB's switch `/NOSMB` turned it off.

In WINUSB 1.4 this was part of `WINUCORE.BIN` and `WINUSB.VXD`.

## Files

| File | What it is | From WINUSB 1.4 |
|---|---|---|
| `smbtp.c` | The i801 host and the two pad protocols | `src/core/smbtp.c` |
| `test/smbtest.c`, `test/tp.h` | Host test: RMI4 and ELAN on an i801 SMBus model | `src/tests/host/tp/` |

## Building

None on its own: it includes WINUSB's `usb.h` and calls WINUSB's gesture
engine (`src/core/engine/dos9x/ptp.c`). With WINUSB 1.4's `usb.h` on the
include path it compiles to an object with Open Watcom 2.

## Status

The RMI probe diagnostic omits the version byte because the responder
has yet to be identified as a touch pad. The `smbtest` host fixture
rejects an unknown RMI responder and compares the full probe log.
Run it through `python -B src/vxd/test/modtest.py`.

## Licence

WINUSB 1.4's code, under GPL version 2 ([LICENSE](../../../../LICENSE)). The protocols
follow Linux's drivers, as the file says. See [NOTICE.md](../../../../NOTICE.md).
