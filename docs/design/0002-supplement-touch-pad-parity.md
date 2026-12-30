# TOUCHWIN touch pad parity

Record 0002, section 5.1 assigns pads to PTP. This comparison covers
the pad dispatch in the TOUCHWIN core and the NT and DOS/9x versions of
`ptp.c`. GAP identifies a missing feature, a different policy, or an
input the contact interface cannot represent.

## Shared host fixtures

`src/core/touch/test/host/build.sh` runs `tparity` with a normalized 0..65535
range on each axis. NT uses ClickPad mode and enables automatic edge
scrolling by using the one-finger pad flag for the edge fixture. DOS
and 9x use a shared switch on a 100 by 60 mm pad. The transform fixtures
each change one TOUCHWIN setting and reuse the same one-finger motion
on both PTP engines. The palm fixture submits a raw low-confidence
contact to TOUCHWIN only.

Frames start at 10 ms and are spaced 10 ms apart. Each pinch fixture
pauses before lift for 300 ms of ticks to let Ctrl settle and to exceed
the tap window. Ticks continue every 10 ms for 400 ms after the last
frame. For each engine, the runner checks the complete ordered callback
trace, including time, motion, buttons, detents and keys, even for
repeated or zero-motion callbacks. It checks motion and detent totals,
buttons pressed, the final release time and that no button or modifier
remains held. The table summarizes the observed callbacks.

| Behavior | TOUCHWIN pad mode | NT PTP | DOS and 9x PTP |
|---|---|---|---|
| One-finger motion during a possible tap | Relative (24, 12) at 20 ms and (122, 61) at 30 ms. | Suppresses the first move while the contact qualifies as a tap. Relative (268, 134) at 30 ms. | Relative (12, 3) at 20 ms and (61, 18) at 30 ms. |
| Single tap | Left down at 20 ms and up at 50 ms. | Left down at 20 ms and up at 270 ms. | Left down at 20 ms and up at 320 ms. |
| Two-finger tap | Right down at 20 ms and up at 50 ms. | Right down at 20 ms and up at 60 ms. | Right down at 20 ms and up at 70 ms. |
| GAP in three-contact tap mapping | Right down at 20 ms and up at 50 ms. | Middle down at 20 ms and up at 60 ms. | Middle down at 20 ms and up at 70 ms. |
| Two-finger scroll down and right | Wheel +2 at 20 and 30 ms. Pan -1 then -2. | Wheel -2 at 20 and 30 ms. Pan +1 then +2. | Wheel -2 and pan +3 at 20 and 30 ms. |
| GAP in right-edge scrolling | Pointer motion at 20 and 30 ms. No scroll event. | Wheel -2 at 20 and 30 ms. | Pointer motion at 20 and 30 ms. No scroll event. |
| GAP in physical button release after a tap | A press on touchdown held through lift qualifies as a tap in this fixture. Left down at 10 ms and up at 50 ms. | Left down at 10 ms and up when the switch releases at 30 ms. | Left down at 10 ms and up when the switch releases at 30 ms. |
| GAP in ClickPad bottom-right mapping | Left down at 20 ms and up at 30 ms. | Right down at 20 ms and up at 30 ms. | Left down at 20 ms and up at 30 ms. |
| GAP in low-confidence contact input | `TouchFrame` receives `TW_CF_NOCONF` but `track` uses the tipped contact. Left down at 20 ms and up at 50 ms. | `PTP_TOUCH` carries only ID and position. The fixture skips submission and expects no event. | `ptp_contact` carries only ID and position. The fixture skips submission and expects no event. |
| GAP in pinch zoom | Centered pinch gives Ctrl down at 20 ms, six zoom detents at 170 ms and Ctrl up at 350 ms. | No event. | Zero-motion callbacks at touchdown and lift. No zoom event. |
| GAP in scroll gating during pinch | A pinch whose centroid also moves down produces the same Ctrl and zoom trace as the centered pinch. No scroll event. | Scrolls two detents down at 20 and 30 ms. No zoom event. | Scrolls two detents down at 20 and 30 ms. No zoom event. |
| GAP in tap-and-drag | The timed click is still down during motion at 40 ms and expires at 50 ms while the finger is moving. | Holds left during motion at 40 and 50 ms and releases it on lift at 60 ms. | Holds left during motion at 40 and 50 ms and releases it on lift at 60 ms. |
| Double tap | Left down at 20 and 60 ms, up at 50 and 90 ms. | Left down at 20 ms, up and down at 60 ms, up at 100 ms. | Left down at 20 ms, up and down at 60 ms, up at 110 ms. |
| GAP in pad coordinate transforms | The 90-degree rotation, swap, X inversion and Y inversion each change the one-finger deltas at 20 and 30 ms. | All four fixtures repeat the one-finger baseline. `PtpFrame` and `PtpReport` supply no per-pad transforms. | All four fixtures repeat the one-finger baseline. `ptp_contacts` and `ptp_input` supply no per-pad transforms. |

The TOUCHWIN button, wheel and modifier callbacks in these fixtures
use absolute coordinates (32768, 32768). PTP reports relative events.

## Source-only comparisons

| Behavior | TOUCHWIN pad mode | NT PTP | DOS and 9x PTP | Evidence |
|---|---|---|---|---|
| GAP in speed and tap controls | `PadSpeed` is linear. `TapSlop` sets the movement threshold. `TapTime` and `TwoFingerTapTime` set separate limits. | `Settings` offers configurable speed with optional acceleration and a shared `TouchpadTapTime`. `Frame` uses a proportional tap slop. | `ptp_new_abs` and `frame` use physical speed, tap distance and a fixed tap time. | source reading, no fixture |
| GAP in scroll controls | `two_move` uses a configurable step, a natural direction toggle and an independent horizontal toggle. | `Settings` offers direction and speed. Both axes are enabled together. | `frame` uses fixed traditional direction and physical steps on both axes. | source reading, no fixture |
| HID confidence filtering | `tw_hid_input` filters out unconfident contacts before it hands off a frame. | `PtpReport` filters by confidence. | `ptp_input` filters by tip and confidence. | source reading, no fixture |
| GAP in pad calibration | `track` calls `tw_cal_scale` after applying orientation. | `PtpReport` uses the HID range. `PtpFrame` takes caller-supplied coordinates. | `ptp_input` uses the HID ranges. `ptp_contacts` takes caller-supplied coordinates. | source reading, no fixture |
| GAP in optional delayed Ctrl release | `zoom_ctrl_up` can defer Ctrl release after a pinch. | No pinch zoom. | No pinch zoom. | source reading, no fixture |
| GAP in pad switch policy beyond the single-contact corner | `pad_frame` maps a lone left press to right with two or more contacts when it accepts a switch change. | `PadClick` uses zones and contact count. A HID pad whose descriptor has no Pad Type and reports a second button and no third takes no zone for a press of one or two fingers: fingers in the button area are not counted. A pad with a Pad Type keeps its zones whatever buttons it lists, also while the type could not be read; type 2 clicks as pressed, as before. The DOS and 9x engine drops the corner for either extra button, whatever the type. | `frame` excludes the bottom button area when counting contacts for a shared switch. | source reading, no fixture |
| Direct-touch-only features | `touch_frame` and `touch_end` provide hold, double-tap snapping and configurable three- and four-finger actions on the direct-touch path. The pad dispatch bypasses that path. | The PTP path uses its own pad gestures. | The PTP path uses its own pad gestures. | source reading, no fixture |
