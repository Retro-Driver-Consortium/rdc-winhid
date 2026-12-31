<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHID options on Windows 95, 98 and Me

`RDCHID.VXD` reads the `Options` string in `HKLM\Software\RDC\WinHid`
when it initializes. The default is empty. Separate switches with spaces
and restart Windows after changing the value.

| Switch | Effect |
|---|---|
| `/NOPS2` | Leaves the PS/2 pointing port to its existing owner. |
| `/NOSMB` | Keeps touch pads off the SMBus route. |
| `/NOTP` | Uses mouse mode on the PS/2 port. |
| `/NOSTICKSCROLL` | Turns off scrolling with the middle button of a PS/2 TrackPoint. The middle button can then be held and dragged like the other buttons. |
| `/NOHIDI` | Turns off RDCHID's HID over I2C client. |
| `/D` | Enables debug output. |
| `/COM1` | Uses COM1 for debug output. |

The `[PLATDRV]` options in `SYSTEM.INI` and the PLATDRV.SYS option words
describe the platform driver's state. Changes there affect the coexistence
checks. Set RDCHID's own options in its registry value.

Set the `DebugLevel` DWORD in the same key to control the VxD log. RDCHID also
accepts a four-byte binary value. `RDCMOU.INF` and `RDCSMBD.INF` use that
form for `DebugLevel`, `Ps2Poll` and the touch, touch pad and stick defaults. Both INFs preserve
existing values, including `Options`.

Level 0 turns off RDCHID messages. Level 1 (the default) records errors, settings,
detected devices and decisions. Level 2 adds protocol steps, retries, state
changes and pointer or touch reports. Values above 2 use level 2. The
shared runtime's allocation and free errors go to the ring at every
level. The log never includes keyboard scan codes or key states.

Set `Ps2Poll` as REG_DWORD or four-byte REG_BINARY in the same key and
restart Windows:

> Reads the PS/2 mouse port without its interrupt when the interrupt never
> arrives, at a lower pointing device rate. 0 off (default), 1 on.

See the [install and upgrade rules](rdchid-install.md) before changing drivers.

While this mode runs, RDCHID requests a 1 ms system timer period and a
2 ms poll. The Windows 98 DDK estimates that a 1 ms system timer costs
about 10 percent of machine throughput and increases disk I/O time by
about 50 percent. The controller can hold a keyboard byte behind an
unread pointing byte for up to one poll interval.

## Touch pad and pointing stick settings

RDCHID.VXD reads these values in `HKLM\Software\RDC\WinHid` (REG_DWORD or
four-byte REG_BINARY) for a built-in touch pad or pointing stick (PS/2,
SMBus, I2C). Restart Windows after a change made by hand. A change made in
RDC WinHID Settings counts from the next touch on; `StickResetCheck`,
`StickSensitivity` and `StickSpeed` need a restart in any case. A value that
is missing, out of range or of another type has no effect.

- `TouchpadTap` 1 (0, 1): tap to click.
- `TouchpadTapTime` 300 (80 to 1000): longest tap in ms, and how long a tap
  waits for a drag.
- `TouchpadTapDrag` 1: tap, touch again and move to drag.
- `TouchpadDragLock` 0: 1 keeps the button of a drag that moved down after the
  finger lifts. Touch again within `TouchpadTapTime` to drag on, or tap to let
  go. It needs `TouchpadTapDrag`.
- `TouchpadTwoFingerRight` 1: a two-finger tap, or pressing the pad with two
  fingers on it, is a right click; 0: a left click.
- `TouchpadCornerRight` 1: pressing the bottom right corner of a clickpad is a
  right click; 0: a left click.
- `TouchpadScroll` 2: two-finger scrolling, 0 off, 1 natural, 2 traditional.
- `TouchpadScrollSpeed` 100 and `TouchpadSpeed` 100 (10 to 1000): percent.
- `TouchpadAccel` 1: a slow finger moves the pointer less and a fast one more,
  70 to 220 percent; 0: the same at any speed.
- `TouchpadPinch` 0: 1 zooms when two fingers move apart or together, with the
  left Ctrl key and the wheel, one wheel step for each 5 mm. Ctrl stays down
  until the next touch, 1.5 seconds at most.
- `TouchpadSwipe` 1: three fingers sideways go back or forward.
- `TouchpadEdgeScroll` 2: 0 turns off edge scrolling on PS/2 pads that have it
  (one-finger pads and ALPS version 2).
- `StickMiddleScroll` 1: 0 stops middle-button scrolling, as `/NOSTICKSCROLL`
  does.
- `StickResetCheck` 1: when data from a TrackPoint on an SMBus touch pad was
  lost, the driver asks it whether it is still on; 0 never asks.
- `StickSensitivity` and `StickSpeed` (0 to 255, unset): sent to a pointing
  stick that takes them.
