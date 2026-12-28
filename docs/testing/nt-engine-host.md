<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT gesture engine and ALPS v7 host checks

The fixtures ran on Windows with MSVC 6.0, the NT 4.0 DDK and WDK 7.1.
The NT host suite uses the pinned platform checkout. The pin-clone,
clean-clone and staged-addition checks were skipped because that block
writes Git state.

## Before the engine changes

Built the updated tptp fixture against the original ptp.c and ptp.h.
It exited 1.

| Fixture | Original engine observation |
|---|---|
| Drag lock, enabled | Failed to hold the button after lift, resume movement with the button held, release at the next tap without another click, and start the timeout with the button held. |
| Drag lock, disabled | Released the button at lift. |
| Pinch, enabled | Failed the spreading and closing Ctrl-wheel assertions and the additional 5 mm detent assertion. Parallel movement still scrolled. |
| Pinch, disabled | Separation left Ctrl and the wheel idle. |
| G14 | Two clicks with no output motion when the second touch moved within the tap threshold. |

In the initial thidin run the original parser accepted ten hybrid contacts,
timed a tap from the host clock with no Scan Time, built the Input Mode
report with the latency-mode feature present, and preserved the logical
ranges with no physical extents. The separate Button 2 and Button 3
press/release assertion failed. The fix preserves their separate report
fields through the I2C pad setup and emits right and middle transitions.

## Gesture and protocol observations

- Drag lock held after lift and resumed during TouchpadTapTime. The next
  tap released it without sending another click. Leaving the pad alone
  through TouchpadTapTime also released it.
- Pinch selected zoom after the separation threshold and accumulated one
  detent per 5 mm. With a 10 mm change, the callback sequence was left Ctrl
  make, two signed wheel detents, and left Ctrl break. A further 5 mm
  added one detent. Parallel movement still produced vertical scroll.
  With no physical extents, the HID fixture used the 60 mm assumed pad
  height for the vertical pinch.
- The ALPS v7 fixture checked exact coordinates in a TWO packet,
  firmware-based stick and buttonpad detection, the bottom-right clickpad
  mapping, and a trackstick packet with X -65, Y -74 and a left-button
  press and release. Packet fields follow Linux alps.c v6.12.

## Suite result

The suite exited zero. It passed 319 steps and ran 23 host executables,
with eight additional version runs of the WDM input fixture. All 215
mutations were caught, including two drag-lock and three pinch mutations.
All three legacy image builds and all eight WDM image builds passed their
build, import and map checks. The settings check reported existing
omissions for other values. A separate MSVC 6.0 build of the pad parity
fixture passed all 17 cases across three engines.

The host fixtures record the engine's key and wheel callbacks. No guest
or hardware run was performed.

## Keyboard route, Pad Type and zero-range fixes

The NT host fixtures were built on Windows with MSVC 6.0, the NT 4.0 DDK
and WDK 7.1 against the pinned platform input files.

- With the original engine, setting TouchpadPinch to 1 generated Ctrl
  and zoom callbacks in the fixture with no keyboard path and produced
  no suppression notice. The fixed engine leaves separation idle on
  that path, logs once at level 1 and still scrolls when both fingers
  move together. With a keyboard path, Ctrl make and break still bracket
  the wheel detents. The input fixtures check the legacy port and the
  WDM route decision.
- The original engine reported a left press on a three-button ClickPad
  for both the two-finger press and the bottom-right corner press.
  Both the legacy and WDM HID fixtures now report right. They also
  exercise physical right and middle buttons, including middle while
  the mapped right button is held. Pad Type 2 reports the three buttons
  directly. The I2C fixture checks the command and an extended report ID
  and verifies that a mismatched reply leaves the ClickPad fallback.
- The original engine substituted fallback dimensions for zero ranges.
  The contact and HID fixtures now check that both ranges are one. The
  contact fixture also checks the Ctrl-wheel output of a distance change
  with those ranges.
- The Ctrl and wheel ordering is only a callback observation. The engine
  source documents that kbdclass and mouclass can expose a plain wheel
  to a program even when the engine brackets it with Ctrl.

The NT suite exited zero with 342 passing steps and no failures. It ran
24 host executables, with eight additional WDM input version runs, and
caught all 221 mutations. The three legacy images and eight WDM images
passed the build, import and link-map checks. A separate pad parity
build passed all 17 fixtures across three engines.

The pin clone, clean-clone and staged-addition checks require writes to
Git state and were skipped. No guest or hardware run was performed for
these fixes.
