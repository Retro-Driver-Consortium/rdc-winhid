# ps2tp

The PS/2 mouse and touchpads on the 8042 auxiliary port, for DOS, Windows 3.x
and Windows 95, 98 and ME.

rdc-winhid builds this code for Windows 95, 98 and Me only; DOS and Windows
3.x are out of this repository (design record 0046).

- `ps2tp.c`: Synaptics, ELAN and ALPS v2 touchpads
  are switched from mouse emulation to their absolute protocols (as Linux's
  `synaptics.c`, `elantech.c` and `alps.c`): clickpads, the second finger, TrackPoint
  pass-through. Fingers go to WINUSB's gesture engine. A pad with an SMBus
  side may be handed to `../../smbus/dos9x`.
  ALPS v2 supports the Latitude D600 and D800 DualPoint and the other v2
  models in the E7 table. It reports one finger to the gesture engine,
  which handles taps with hardware tapping off. Starting a touch in the
  rightmost eighth enables vertical edge scrolling until lift. DualPoint
  stick motion uses the shared stick path, including middle-button
  scrolling. Wheel and back/forward reports work on models with those
  controls. The four separate scroll keys on FOUR_BUTTONS models are ignored.
  Unsupported ALPS models and failed initializations fall back to mouse mode.
- `kbc.c`: the 8042 seen from the mouse side: commands to the auxiliary
  device with the aux interrupt off.
- `ps2.c`: the PS/2 mouse driven by the VxD (Windows 3.x 386 enhanced mode and
  95, 98 and ME): IntelliMouse and IntelliMouse Explorer modes (wheel, buttons
  4 and 5); packets go the way of WINUSB's USB mice, to `WINMOUSE.DRV`. The
  keyboard stays with VKD.

In WINUSB 1.4 this was part of `WINUCORE.BIN`, `WINUSB.386` and `WINUSB.VXD`.
`WINMOU.INF` installed `WINUSB.VXD` for the PS/2 mouse on 95, 98 and ME.
WINUSB's switches `/NOPS2` and `/NOTP` turned it off.

## Files

| File | What it is | From WINUSB 1.4 |
|---|---|---|
| `ps2tp.c` | The touchpad protocols | `src/core/ps2tp.c` |
| `kbc.c` | The 8042, aux side | `src/core/kbc.c` |
| `ps2.c` | The VxD's PS/2 mouse | `src/vxd/ps2.c` |
| `test/ps2test.c`, `test/tp.h` | Host test: Synaptics, ELAN and ALPS v2 models | `src/tests/host/tp/` |
| `test/qemu/alpspad.c`, `test/qemu/alpspad_core.h` | ALPS v2 touch pad and stick model | Platform additions |
| `test/qemu/synpad.c` | A Synaptics PS/2 TouchPad for QEMU (the HP Mini 5103's) | `src/tests/qemu/synpad.c` |
| `test/qemu/tptest.c`, `tptestw.c` | DOS and Windows test programs for it | `src/tests/qemu/` |
| `test/qemu/README.TXT` | WINUSB's notes on its QEMU helpers; the part about `synpad.c` applies here | `src/tests/qemu/README.TXT` |

## Building

None on its own. All three include WINUSB's `usb.h`, and `ps2.c` its `vxd.h`;
they call WINUSB's gesture engine (`src/core/engine/dos9x/ptp.c`) and, for `ps2.c`, its
VxD. With WINUSB 1.4's `usb.h` and `vxd.h` on the include path all three
compile to objects with Open Watcom 2.

## Status

ALPS v2 is a platform driver addition to the WINUSB 1.4 code.
WINUSB 1.4's record: the HP Mini 5103 pad model
passed in QEMU under DOS 6.22 with CTMOUSE 2.1 and Windows for Workgroups
3.11. The ALPS v2 host tests exercise detection, fallback, absolute motion,
tapping, buttons, scrolling and stick packets. The harness calls the ALPS
flush routine at the 20 ms deadline for ambiguous interleaved packets.
The production host calls `ps2tp_tick` from the core poll to flush these
packets. On Windows 98 SE in QEMU, the ALPS v2 D800 model passed all 41
checks on 2026-12-16, including finger drag, stick motion, edge scrolling
and the return to mouse mode after uninstall. The ALPS v1 model passed as
a plain mouse on 2026-12-15. See the
[ALPS emulator readings](../../../../docs/testing/alps-v2-readings.md).

## Licence

WINUSB 1.4's code, under GPL version 2 ([LICENSE](../../../../LICENSE)). The protocols
follow Linux's drivers, as the file says. `synpad.c` is written for QEMU, GPL
version 2 or later; `tptest.c` and `tptestw.c` say "GPL-2.0-only". See
[NOTICE.md](../../../../NOTICE.md).

## A host that leaves the keyboard alone

`kbc.c` has a run-time option, `kbc_no_capture`, off unless a host sets it. With it, a
transaction holds the keyboard off (`ADh`, `AEh`) and no more: no keyboard byte is read,
so none is saved or replayed, no `20h` is sent and no `60h` write is made, and the host
gives the command byte in `kbc_host_ccb`. A keyboard byte already waiting refuses the
transaction and is left to its interrupt. `test/run-kbcopt.sh` runs its test.
