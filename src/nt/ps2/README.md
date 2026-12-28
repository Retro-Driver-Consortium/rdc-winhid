# ps2nt

PS/2 keyboard, mouse and touch pads for Windows NT 3.1 to 4.0, 2000 and XP
(x86 and x64).

- `ntps2.c` (NT 3.1 to 4.0): the i8042 for WINUSB's input ports, set up the
  way `i8042prt` does it, so that one driver serves every keyboard and pointer
  and the stock `i8042prt` can stay disabled. IntelliMouse and IntelliMouse
  Explorer modes. Registry: `Ps2` = 0 off, 1 on, 2 auto; `Ps2Touchpad` = 0
  plain mouse, 1 native touch pad protocols.
- `wdmps2.c` (2000 and XP): an upper filter of `i8042prt`'s PS/2 mouse, where
  the touch pad makers' drivers sit: touch pads get their native protocols and
  the gestures, every other mouse stays `i8042prt`'s.
- `src/core/ps2`: the native protocols of Synaptics, ALPS and
  Elantech pads, after Linux's `synaptics.c`, `elantech.c`, `alps.c` and
  `psmouse-base.c`.

In WINUSB 1.4 this was part of `winusbnt.sys`. On 2000 and XP,
`usbinst /install` put winusbnt into the mouse's UpperFilters.

## Files

| File | What it is | From WINUSB 1.4 |
|---|---|---|
| `ntps2.c` | The i8042, NT 3.x and 4.0; its start-up diagnostics leave out the keyboard reset result, the controller command byte and the AUX test value | `src/nt/src/ntps2.c` |
| `test/tps2give.c` | Host test of the pad hand-off, give-back, re-arm and start-up logging | written here |
| `wdmps2.c` | The mouse filter, 2000 and XP | `src/nt/src/wdmps2.c` |
| `src/core/ps2` | The touch pad protocols | `src/nt/src/ps2pad.c`, `ps2pad.h` |
| `src/core/ps2/nt/test/tps2pad.c` | Host test of the protocols | `src/nt/test/host/tps2pad.c` |
| `test/qemu/tp-ps2pad.patch` | QEMU models of the pads | `src/nt/test/qemu/tp-ps2pad.patch` |
| `test/qemu/ps2-kbd-absent.patch`, `ps2-mouse-bat.patch` | QEMU changes: a PC with no keyboard; a mouse that does not answer during its self test after a reset | `src/nt/test/qemu/` |

It also uses `ptp.c` from `../../core/engine/nt` and `smbtp.h` from
`src/core/smbus/nt`.

## Building

None on its own: `ps2.h` includes WINUSB's `usbinput.h`, `ntps2.c` its
`ntdrv.h`, `wdmps2.c` its `wdm.h`; none is here. With WINUSB 1.4's NT headers
on the include path, the PS/2 pad sources compile with MSVC 6.0 and the
NT 4.0 DDK headers. `ntps2.c` also needs
the DDK's `kbdmou.h`, which the NT 4.0 DDK copy used here lacks. `wdmps2.c` was
not tried: WINUSB built it with MinGW-w64 for 2000 and XP.

## Status

`src/core/ps2/nt/test/tps2pad.c` passed in WINUSB 1.4's host tests and in this repository's
NT host tests.

ALPS v2 pads (the Linux v2 model table, among them the Dell Latitude D800 and
D600 DualPoint) were added here after Linux's `alps.c`: absolute mode with the
hardware tap off (the gesture engine does taps), one-contact packets, the
DualPoint stick as z 127 packets, bare PS/2 packets and interleaved PS/2, a
shared button state for pad and stick, and a plain mouse for anything not
recognised. `src/core/ps2/nt/test/tps2pad.c` and `src/core/ps2/nt/test/talpsmodel.c` test it on the host with mutants;
the QEMU model is in `src/core/ps2/dos9x/test/qemu/alpspad.c`. See the
[current split-host build record](../../../docs/testing/s1-ps2-split-host.md),
[ALPS emulator readings](../../../docs/testing/alps-v2-readings.md) and the
[real D800 test procedure](../../../docs/testing/alps-v2-d800-check.md).

`alps_v3.c` casts the ALPS trackstick button selection to `UCHAR` after
the conditional expression promotes it to `int`. This matches the
`Stick` parameter and avoids C4761 in the NT kernel build.

`ntps2.c` differs from WINUSB 1.4 by one entry for record 0002, section 5:
`NtPs2SmbusGiveBack` gives a pad that stopped answering on SMBus back to the
PS/2 port. The NT i8042 host registers it through `SmbusSetPs2GiveBack`;
the WDM filter supplies no callback. The NT host enables the AUX port and
sends the enable-reporting command. A synchronized section holds the lock
for at most one controller command (up to two 1 ms ready waits) and a
poll of up to 16 controller bytes. The worker waits outside the lock,
using the same AUX reply queue as mouse re-arm. It retries one RESEND
within a shared 8 ms reply budget and drains for up to 2 ms after a
timeout. PS/2 replies carry no command identifier, so a new give-back
drains a possible late reply for up to 2 ms before sending its command.
A timeout only records reply debt if no AUX byte arrived for the command.
Each timed-out command can still consume one reply for two clock ticks after its
post-timeout drain. Sending the next command preserves these deadlines. AUX data
collected while waiting and data queued behind an acknowledgement are
passed to the input DPC.
A successful acknowledgement clears the SMBus ownership flag and marks
the mouse and controller present.
Mouse re-arm sends each command under controller synchronization and waits
at PASSIVE_LEVEL for its replies and reset self-test. Interrupt and poll
handlers queue AUX replies for the worker during re-arm. The input DPC
holds AUX data separately so it can deliver keyboard make and break codes
during re-arm. It delivers held AUX data and any data behind the final reply
after the worker releases them. If the deferred AUX buffer overruns, the
DPC discards the buffered stream and resets packet framing. The worker's
command replies use a separate queue.
The poll timer serves the mouse when IRQ 12 was never connected. A failure
is returned to `SmbusResume`, which retains the stopped SMBus pad.

## Licence

WINUSB 1.4's code, under GPL version 2 ([LICENSE](../../../LICENSE)). The protocols
follow Linux's drivers, as the file says. The QEMU patches change QEMU files,
GPL version 2 or later. See [NOTICE.md](../../../NOTICE.md).

## Split NT PS/2 image

Record 0004 adds a live hand-off in ntps2.c. The host supplies the SMBus
take-over callback to the combined image and the split image uses the pad
interface. The live path drains pointer input, releases old PS/2 buttons
and uses the existing synchronized aux commands and reply queue. A failed
take-over or successful give-back restores the PS/2 report mode. The
earlier boot-time hand-back path still serves the combined host.
