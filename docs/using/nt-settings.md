<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT input settings

Image names below refer to the PS/2 (`RDCPS2`), SMBus (`RDCSMB`), HID over
I2C (`RDCHIDI`) and serial touch (`RDCTSER`) services. Machine values go under
`HKLM\SYSTEM\CurrentControlSet\Services\<image>\Parameters`.
The shared host and winhid settings readers try the service key when a
value is absent from Parameters. Driver values are DWORDs unless a table says otherwise. Restart the
driver or reboot after editing machine values.

## Image settings

| Name | Images | Default | Range | Meaning |
|---|---|---|---|---|
| `DebugLevel` | ps2,smb,hidi,tser | 1 for winhid, 2 for the shared host before Init | 0 to 2 | Shared host's raw load default is 2. Winhid treats an absent value as 1 and maps 0, 1 and 2 to host levels 0, 2 and 4. |
| `BootWaitMs` | ps2,smb,hidi | 1500 | 0 to 200000 | Time in milliseconds that DriverEntry services devices before the class drivers connect. |
| `NoPollTimer` | ps2,smb,hidi | 0 | 0 to 1 | Skip the shared host's legacy poll timer. PS/2 can still use interrupts. |
| `TimerResolution` | ps2,smb,hidi | 1 | 0 to 1 | Reserved. It has no effect yet. |
| `ClockCheck` | ps2,hidi | 1 | 0 to 1 | Check the legacy RTC when one is available. |
| `ReportWheel` | smb,hidi | 1 | 0 to 1 | Advertise wheel support from HID input. |
| `DisableKeyboard` | ps2,hidi | 0 | 0 to 1 | Suppress the keyboard port or child. On Windows 2000 through 7, RDCHIDI reads this setting. |
| `DisableMouse` | ps2,smb,hidi | 0 | 0 to 1 | Suppress the mouse port or child. On Windows 2000 through 7, RDCSMB and RDCHIDI read this setting. |
| `MouseSpeed` | ps2,smb,hidi | 100 | 10 to 1000 | Relative pointer speed in percent. |
| `MouseAccel` | ps2,smb,hidi | 0 | 0 to 1 | Enable driver acceleration for relative pointers. |
| `MouseInvertWheel` | ps2,smb,hidi | 0 | 0 to 1 | Reverse vertical and horizontal relative wheel motion. All three images read this setting on Windows 2000 through 7. Pinch direction is independent of this setting. |
| `MouseSwapButtons` | ps2,smb,hidi | 0 | 0 to 1 | Exchange the left and right mouse buttons. |
| `TouchpadTap` | ps2,smb,hidi | 1 | 0 to 1 | Enable tap to click. |
| `TouchpadTapTime` | ps2,smb,hidi | 250 | 80 to 1000 | Maximum tap duration in milliseconds. |
| `TouchpadTapDrag` | ps2,smb,hidi | 1 | 0 to 1 | Enable tap and drag. |
| `TouchpadScroll` | ps2,smb,hidi | 2 | 0 to 2 | 0 no two-finger scroll, 1 natural (content follows the fingers), 2 traditional (moving fingers down scrolls down, including at the edge). |
| `TouchpadSpeed` | ps2,smb,hidi | 100 | 10 to 1000 | Pad pointer speed in percent. |
| `TouchpadScrollSpeed` | ps2,smb,hidi | 100 | 10 to 1000 | Pad scrolling speed in percent. |
| `TouchpadAccel` | ps2,smb,hidi | 1 | 0 to 1 | Enable pad pointer acceleration. |
| `TouchpadSwipe` | ps2,smb,hidi | 1 | 0 to 1 | Enable the pad swipe gesture. |
| `TouchpadTwoFingerRight` | ps2,smb,hidi | 1 | 0 to 1 | 1: a two-finger tap, or pressing the pad with two fingers on it, is a right click; 0: a left click. |
| `TouchpadCornerRight` | ps2,smb,hidi | 1 | 0 to 1 | 1: pressing the bottom right corner of a clickpad is a right click; 0: a left click. |
| `TouchpadEdgeScroll` | ps2,smb,hidi | 2 | 0 to 2 | 0 off, 1 on, 2 automatic for single-finger pads. |
| `TouchpadGestures` | hidi | 1 | 0 to 1 | Request Precision Touchpad gesture mode. |
| `Ps2` | ps2 | 2 | 0 to 2 | 0 off. On Windows NT 3.1 to 4.0, 1 and 2 both take the controller when i8042prt is disabled or absent, and leave it to an enabled i8042prt. Either nonzero value enables the WDM filter path. |
| `Ps2Byd` | ps2 | 0 | 0 to 1 | Read the PS/2 touch pad as a BYD one. |
| `Ps2Touchpad` | ps2 | 1 | 0 to 1 | Enable PS/2 touchpad detection. |
| `Ps2MouseRate` | ps2 | 100 | 10 to 200 | PS/2 reports per second. Hardware rates are 10, 20, 40, 60, 80, 100 and 200. |
| `Ps2MouseResolution` | ps2 | 2 | 0 to 3 | Select 1, 2, 4 or 8 counts per mm. |
| `Smbus` | smb | 1 | 0 to 2 | 0 off. Legacy NT uses 1 for listed InterTouch and newer ELAN pads, or 2 to try all supported SMBus-capable pads, bypassing the InterTouch list and newer-ELAN requirement. WDM uses 1 to probe listed Synaptics ACPI IDs, or 2 to broaden Synaptics discovery and try ELAN. |
| `SmbusTouchpad` | smb | 0 | 0 to 65535 | Address overrides in the low byte for Synaptics and high byte for ELAN. On legacy NT a zero byte uses the usual address during hand-off. On WDM a nonzero word probes its specified addresses on owned controllers and skips a protocol with a zero byte. |
| `I2cHid` | hidi | 1 | 0 to 2 | 0 off, 1 normal discovery, 2 ACPI-declared targets only. |
| `TouchpadDragLock` | ps2,smb,hidi | 0 | 0 to 1 | 1 keeps a moving tap-drag held after lift. Touch again within TouchpadTapTime to resume, or tap to release. |
| `TouchpadPinch` | ps2,smb,hidi | 0 | 0 to 1 | 1 emits Ctrl plus wheel for a pinch when a pinch route is available. Spreading zooms in and closing zooms out, one detent per 5 mm after the gesture selects zoom. |
| `WheelMode` | ps2,smb,hidi | 0 | 0 to 2 | 0 automatic, 1 mouse class only, 2 helper only. |
| `SmbOwnedCount` | smb | 4294967295 | 0 to 8 | Legacy controller ownership list size. An absent value allows the legacy discovery path. |
| `SmbOwned0` | smb | 4294967295 | 0 to 4294967295 | Legacy controller ownership list PCI function key. An absent value leaves the slot unused. |
| `SmbOwned1` | smb | 4294967295 | 0 to 4294967295 | Legacy controller ownership list PCI function key. An absent value leaves the slot unused. |
| `SmbOwned2` | smb | 4294967295 | 0 to 4294967295 | Legacy controller ownership list PCI function key. An absent value leaves the slot unused. |
| `SmbOwned3` | smb | 4294967295 | 0 to 4294967295 | Legacy controller ownership list PCI function key. An absent value leaves the slot unused. |
| `SmbOwned4` | smb | 4294967295 | 0 to 4294967295 | Legacy controller ownership list PCI function key. An absent value leaves the slot unused. |
| `SmbOwned5` | smb | 4294967295 | 0 to 4294967295 | Legacy controller ownership list PCI function key. An absent value leaves the slot unused. |
| `SmbOwned6` | smb | 4294967295 | 0 to 4294967295 | Legacy controller ownership list PCI function key. An absent value leaves the slot unused. |
| `SmbOwned7` | smb | 4294967295 | 0 to 4294967295 | Legacy controller ownership list PCI function key. An absent value leaves the slot unused. |

BootWaitMs, NoPollTimer, TimerResolution, ClockCheck, Ps2MouseRate and
Ps2MouseResolution apply to the legacy path. On Windows 2000
through 7, RDCSMB and RDCHIDI read MouseSpeed, MouseAccel and
MouseSwapButtons.
SmbOwnedCount and its slots are legacy SMBus ownership inputs. A count of
zero excludes all controllers. Each slot identifies a PCI function as
`(bus << 8) | (device << 3) | function`. Without a list, RDCSMB
discovers and claims its own bus 0 I/O resources.
On WDM the I2C bus supplies ACPI-declared targets only, so I2cHid 1 and 2
behave alike. On legacy NT, mode 1 may try known fallback addresses if
the bus allows it, and mode 2 uses only the declared candidates. An
eligible fallback address can take up to 300 ms to answer during discovery.
I2cHidAml and I2cHidGpio are settings of the platform controller.

TouchpadDragLock applies when TouchpadTapDrag is enabled. TouchpadPinch
works on NT 4.0 SP3 and later service packs in the PS/2 and HID over I2C
images when the image provides a keyboard port. Earlier systems
have no wheel messages, and a pinch there scrolls.

On Windows 2000 through 7, SMBus and HID over I2C use a keyboard
child connected to kbdclass. Install `RDCSKBD.INF` for the SMBus keyboard
child. Enable TouchpadPinch and restart Windows
so the driver can enumerate the child. Ctrl is pressed just before a
zoom detent burst and released after 150 ms without a detent or when
the gesture ends, whichever comes first. A key or click during that
interval can still receive Ctrl. If you hold Left Ctrl on another keyboard
during the pinch, it is released when the pinch ends.

On XP through 7, PS/2 pinch uses the RDCHMON control channel while
RDCHMON is running and has session notifications. Windows 2000 lacks
that helper route. On Vista and 7 elevated windows zoom only when
RDCHMON also runs elevated. Two-finger scrolling remains available
without a pinch route.

WheelMode 0 sends vertical detents to the mouse class on NT 4.0 SP3 and later and to RDCHMON
on earlier systems. It sends horizontal detents to RDCHMON before
Vista and to the mouse class on Vista and 7. Use 1 to send both
axes to the mouse class. An axis that Windows has no messages for
is dropped. Use 2 to send both axes through the RDCHMON channel.
Touchpad pinch routing is independent of WheelMode.

## Stick settings

The PS/2 image applies these settings to a TrackPoint on the aux port or
behind a Synaptics touch pad's pass-through port, and the SMBus image to a
TrackPoint behind the touch pad's PS/2 pass-through (RMI4 F03). They are
applied after each detection and each reset, with no power-on reset of the
stick.
Setup writes each register value as 4294967295 (0xFFFFFFFF), which is
outside every range and means not set: the stick keeps its own value. A
value inside the range is written to the stick, even when it equals the
power-on value. Restore defaults in the settings program writes the
power-on values listed below. `StickMiddleButton` and `StickExtDevice` name
the enabled state, so their power-on value is 1. TrackPoints other than IBM
have only `StickSensitivity` and `StickPressSelect`. A stick that does not
answer the TrackPoint identification gets none of these settings. An IBM
TrackPoint first has its two-handed mode turned off and its middle button
turned on, unless `StickTwoHand` or `StickMiddleButton` says otherwise. When
a write fails, the values written before it stay and the next reset writes
the whole set again. In the SMBus image an interrupted write turns the stick
off until Windows is started again; the touch pad goes on.

`StickMiddleScroll` is applied by the drivers, not written to the stick, in
both the PS/2 and the SMBus image. A TrackPoint on the aux port gets these
settings with `Ps2Touchpad` at 0 as well.

| Name | Images | Default | Range | Meaning |
|---|---|---|---|---|
| `StickPressSelect` | ps2,smb | not set | 0 to 1 | Enable pressure-to-select on supported sticks. Power-on 0. |
| `StickSensitivity` | ps2,smb | not set | 0 to 255 | TrackPoint sensitivity. Power-on 128. |
| `StickSpeed` | ps2,smb | not set | 0 to 255 | IBM TrackPoint speed. Power-on 97. |
| `StickInertia` | ps2,smb | not set | 0 to 255 | IBM TrackPoint negative inertia. Power-on 6. |
| `StickReach` | ps2,smb | not set | 0 to 255 | IBM TrackPoint press backup. Power-on 10. |
| `StickDragHyst` | ps2,smb | not set | 0 to 255 | IBM TrackPoint drag hysteresis. Power-on 255. |
| `StickMinDrag` | ps2,smb | not set | 0 to 255 | IBM TrackPoint minimum drag force. Power-on 20. |
| `StickThresh` | ps2,smb | not set | 0 to 255 | IBM TrackPoint minimum Z press. Power-on 8. |
| `StickUpThresh` | ps2,smb | not set | 0 to 255 | IBM TrackPoint click threshold. Power-on 255. |
| `StickZTime` | ps2,smb | not set | 0 to 255 | IBM TrackPoint press sharpness. Power-on 38. |
| `StickJenks` | ps2,smb | not set | 0 to 255 | IBM TrackPoint double-click curvature. Power-on 135. |
| `StickDriftTime` | ps2,smb | not set | 0 to 255 | IBM TrackPoint hands-off time before drift correction. Power-on 5. |
| `StickMiddleButton` | ps2,smb | not set | 0 to 1 | Enable the IBM TrackPoint's middle button. Power-on 1. |
| `StickTwoHand` | ps2,smb | not set | 0 to 1 | Enable IBM TrackPoint two-handed mode. Power-on 0. |
| `StickSkipBack` | ps2,smb | not set | 0 to 1 | Suppress movement after an IBM TrackPoint drag release. Power-on 0. |
| `StickExtDevice` | ps2,smb | not set | 0 to 1 | Enable the IBM TrackPoint's external pointing device. Power-on 1. |
| `StickMiddleScroll` | ps2,smb | 1 | 0 to 1 | Scroll while the stick's middle button is held; a press released without scrolling stays a middle click. 0 turns scrolling off. |
| `StickResetCheck` | smb | 1 | 0 to 1 | When data from the TrackPoint was lost and it has been silent for a second, ask it whether it is still on, and set it up again if not. 0 never asks: a stick that reset itself unnoticed then stays off until Windows is restarted. |

## Stick settings with no effect yet

These settings are reserved for stick support.

| Name | Planned images | Default | Range | Meaning |
|---|---|---|---|---|
| `StickEnable` | ps2,smb,hidi | 1 | 0 to 1 | Enable stick input. |
| `StickGain` | ps2,smb,hidi | 100 | 10 to 1000 | Software pointer gain in percent. |

## Touch screen settings

The HID over I2C image uses the following touch settings. See
[RDCHIDI settings](rdchidi-touch.md) for the NT touch-screen route.

| Name | Images | Default | Range | Meaning |
|---|---|---|---|---|
| `TouchHoldTime` | hidi | 900 | 0 or 200 to 5000 | Press and hold threshold in ms. Zero disables hold. Nonzero range is 200..5000. |
| `TouchTwoFingerTapTime` | hidi | 350 | 50 to 2000 | Longest two-finger tap in ms. |
| `TouchDoubleTapTime` | hidi | 500 | 100 to 2000 | Maximum interval to the second tap in ms. |
| `TouchTapSlop` | hidi | 1000 | 50 to 20000 | Movement threshold for a tap or hold in units of 1/65536 of the screen. |
| `TouchDoubleTapSlop` | hidi | 2500 | 0 to 20000 | Maximum separation of the two taps in screen units. |
| `TouchScrollStep` | hidi | 2600 | 200 to 30000 | Finger travel per wheel notch in screen units. |
| `TouchZoomStep` | hidi | 15 | 2 to 200 | Change in finger separation per zoom notch, in percent. |
| `TouchRotation` | hidi | 0 | 0 to 270 | Clockwise screen rotation in degrees. Allowed values are 0, 90, 180 and 270. |
| `TouchSwapXY` | hidi | 0 | 0 to 1 | Swap the X and Y axes. |
| `TouchInvertX` | hidi | 0 | 0 to 1 | Invert the X axis. |
| `TouchInvertY` | hidi | 0 | 0 to 1 | Invert the Y axis. |
| `TouchXMin` | hidi | 0 | 0 to 65535 | Raw X coordinate mapped to the left edge. |
| `TouchXMax` | hidi | 65535 | 0 to 65535 | Raw X coordinate mapped to the right edge. |
| `TouchYMin` | hidi | 0 | 0 to 65535 | Raw Y coordinate mapped to the top edge. |
| `TouchYMax` | hidi | 65535 | 0 to 65535 | Raw Y coordinate mapped to the bottom edge. |
| `TouchHold` | hidi | 1 | 0 to 1 | Press and hold produces a right click. |
| `TouchTwoFingerTap` | hidi | 1 | 0 to 1 | Two-finger tap produces a right click. |
| `TouchTwoFingerScroll` | hidi | 1 | 0 to 1 | Two-finger motion scrolls. |
| `TouchPinchZoom` | hidi | 1 | 0 to 1 | Pinch produces Ctrl plus wheel. |
| `TouchNaturalScroll` | hidi | 1 | 0 to 1 | Scroll content follows the fingers. |
| `TouchHorizontalScroll` | hidi | 1 | 0 to 1 | Set TouchHorizontalScroll to 0 to turn off horizontal scrolling on every system. |
| `TouchDoubleTapSnap` | hidi | 1 | 0 to 1 | Place the second tap at the first tap's location. |
| `TouchPenHold` | hidi | 0 | 0 to 1 | Enable press and hold for pen input. |
| `TouchMultiFinger` | hidi | 1 | 0 to 1 | Enable three- and four-finger taps and swipes. |
| `TouchThreeFingerTap` | hidi | 1 | 0 to 10 | Action for a three-finger tap. |
| `TouchThreeFingerLeft` | hidi | 3 | 0 to 10 | Action for a three-finger swipe left. |
| `TouchThreeFingerRight` | hidi | 2 | 0 to 10 | Action for a three-finger swipe right. |
| `TouchThreeFingerUp` | hidi | 4 | 0 to 10 | Action for a three-finger swipe up. |
| `TouchThreeFingerDown` | hidi | 5 | 0 to 10 | Action for a three-finger swipe down. |
| `TouchFourFingerTap` | hidi | 0 | 0 to 10 | Action for a four-finger tap. |
| `TouchFourFingerLeft` | hidi | 6 | 0 to 10 | Action for a four-finger swipe left. |
| `TouchFourFingerRight` | hidi | 7 | 0 to 10 | Action for a four-finger swipe right. |
| `TouchFourFingerUp` | hidi | 0 | 0 to 10 | Action for a four-finger swipe up. |
| `TouchFourFingerDown` | hidi | 0 | 0 to 10 | Action for a four-finger swipe down. |
| `TouchNative` | hidi (Windows 7) | 0 | 0 to 2 | 0 automatic, 1 native, 2 translate. HID over I2C currently translates input in every mode. |
| `TouchZoomCtrlHold` | hidi | 0 | 0 to 10000 | Time in ms to keep Ctrl down after zoom. On Windows 95, 98 and Me the default is 1500 for I2C and serial screens; a USB touch screen has 0. |
| `TouchEnable` | hidi | 1 | 0 to 1 | Enable touch-screen input. Values outside 0..1 use the default. |

## Helper settings

The helper settings are for the wheel and button helper. HelperTimer
is in `HKLM\Software\RDC\WinHid`. The remaining values are in
`HKCU\Software\RDC\WinHid`. BackKeys, ForwardKeys and NoAutoScroll
are REG_SZ. XButtons defaults to 1 on NT 3.x and 4.0 and 0 from Windows
2000 onward. On Vista and 7 the helper cannot send autoscroll or back
and forward input to an elevated window.

| Name | Images | Default | Range | Meaning |
|---|---|---|---|---|
| `HelperTimer` | - | 1 | 0 to 1 | Request a 1 ms timer while the helper runs on NT 3.x through XP or Server 2003. |
| `WheelLines` | - | 3 | 1 to 50 | Lines per detent when sending scroll messages. |
| `WheelTarget` | - | 0 | 0 to 1 | 0 the window under the pointer, 1 the focus window. |
| `MiddleButton` | - | 1 | 0 to 2 | 0 middle click, 1 autoscroll, 2 autoscroll where there is a scroll bar and middle click elsewhere. |
| `XButtons` | - | 1 on NT 3.x and 4.0, 0 on 2000 to 7 | 0 to 1 | Send BackKeys and ForwardKeys for the X buttons. |
| `BackKeys` | - | Alt+Left | text | Back chord with up to four keys joined by a plus sign. |
| `ForwardKeys` | - | Alt+Right | text | Forward chord with up to four keys joined by a plus sign. |
| `AutoScrollSpeed` | - | 100 | 10 to 1000 | Autoscroll speed in percent. |
| `NoAutoScroll` | - | empty | text | Semicolon-separated executable names whose middle button is left to the application. |

## Other settings with no effect yet

| Name | Default | Range | Meaning |
|---|---|---|---|
| `PciReloc` | 1 | 0 to 2 | PCI relocation is a setting of the platform drivers. |
| `TouchFeedback` | 1 | 0 to 1 | Reserved for visual feedback from RDCHMON. |

## Serial touch on NT 3.1 through 7

| Name | Default | Type | Meaning |
|---|---|---|---|
| `SerialTouch` | empty | REG_SZ | On NT 3.1 through 4.0, selects the COM port, optional baud rate and controller. |
| `SerialDevice` | empty | REG_SZ | Optional absolute NT device path overriding the COM link for RDCTSER. |

On Windows 2000 to 7 the status program reads the screen (see
[Device status](status.md)). A serial touch screen moves no pointer until it
is calibrated: start "Calibrate touch screen" (the keyboard alone is
enough).

Setup cannot detect a serial touch screen. In the Setup window select
**Serial touch screen**, then the port and the controller, and restart
Windows when Setup asks. In unattended runs use
`RDCHCMD.EXE /yes` with `/SERIAL=COMn[,baud][,controller]` or `/NOSERIAL`. Setup writes the
choice to `SerialTouch`, for example `COM2 9600 elo`. With `auto` on Windows 2000 to 7 the controller is found at the first touch,
and a saved calibration applies from the next touch. `SerialDevice` is for
NT 3.1 to 4.0 only. The controller can be `auto`, `elo`, `mtouch`,
`penmount`, `egalax`, `elo6b`, `elo4b`, `elo3b`, `penmount6000` or
`penmount3000`. Leaving the baud rate out uses the controller default:
38400 for `penmount3000`, 19200 for `penmount` and `penmount6000`, and
9600 for the others. A nonempty `SerialDevice` such as `\Device\Serial0` overrides
the COM link in a valid `SerialTouch` setting. A port held by another
driver or application stays with its owner. RDCTSER uses the documented
touch translation settings from its own Parameters key. Serial
controllers supply one contact. `TouchNative` and `TouchFeedback`
have no effect on this route.

## NT installation files

On Windows NT 3.1 to 4.0 Setup finishes by itself after the restart. This can
take several minutes. Wait until Setup shows that it has finished, or what is
still to do, before you start it again.

| Service | Image | WDM packages | NT 4.0 | NT 3.1 to 3.51 |
|---|---|---|---|---|
| `RDCPS2` | `rdcps2.sys` | `RDCPS2.INF` | `RDCPS2.REG` | `RDCPS2.INI` |
| `RDCSMB` | `rdcsmb.sys` | `RDCSMB.INF`, `RDCSMOU.INF`, `RDCSKBD.INF` | `RDCSMB.REG` | `RDCSMB.INI` |
| `RDCHIDI` | `rdchidi.sys` | `RDCHIDI.INF`, `RDCHIDK.INF`, `RDCHIDM.INF` | `RDCHIDI.REG` | `RDCHIDI.INI` |
| `RDCTSER` | `rdctser.sys` | - | `RDCTSER.REG` | `RDCTSER.INI` |

Each file supplies the defaults for its image and target systems. Setup
moves values from an installed platform input service and disables that
service after saving its Start value (record 0001, 7.7, task 5.8).

When the running platform development driver `platnt` is detected,
`RDCPS2`, `RDCSMB` and `RDCHIDI` log why they leave input to the
platform. On NT 4.0 the legacy images stay loaded without creating
input ports, and on Windows 2000 to 7 they skip attaching to the
device stack. On NT 3.x the combined driver in the pinned platform
build has no named marker, so disable that service before using
these input drivers. On NT 3.x and 4.0 `RDCPS2` also stays idle
when the separate `platps2` driver is running. On Windows 2000 to
7 a mouse that lists `platps2` as an upper filter keeps that
filter without an `RDCPS2` attachment.

### The Setup log

Setup writes each of its steps to `RDCHINST.LOG` in the root of the drive
Windows is on, or in the `Temp` folder under the Windows folder when that
fails. The last window names the file. `/log` with a file name chooses
another file. To read the steps without changing anything, run
`RDCHCMD /list`.

The log leaves out most user names and the last part of device IDs. Check it
before you post it in public. When it is over 256 KB, the next run renames it
to `RDCHINST.OLD` and starts a new one.

On a FAT or HPFS drive Windows cannot restrict who changes files. There,
anyone who can use the computer can also change Setup's record of the
earlier drivers. On NTFS only administrators can.

### I2C touch pads and touch screens on Windows NT 3.1 to 4.0

Setup cannot detect an I2C device on these systems. Select **I2C touch
pad, touch screen or keyboard** in the Setup window if the computer has
one, and restart Windows when Setup asks. Setup adds RDCHIDI and the I2C
controller driver `plati2c`. While another item stays ticked, clear the check
box in a later run to remove both; the uninstall removes them too. In unattended runs use `/I2C` and
`/NOI2C`. A controller driver that Setup did not install stays as it is.
When Setup removes the one it installed, settings you added under
`plati2c\Parameters` go with it.

### Installing and removing on Windows NT 3.1 to 4.0

Install and remove these drivers with Setup. On Windows NT 3.5, an empty
RDC WinHID program group stays after the removal. It does no harm; you can
delete it in Program Manager.

To change a setting by hand, sign in as an administrator, open the key named at
the top of this page in Regedit, or Regedt32 on NT 3.1 to 3.51, and add or
change the value. Numbers are `REG_DWORD`; text values are `REG_SZ`. Restart
Windows afterwards.

### SMBus and PS/2

On Windows 2000 to 7, ELAN pads use SMBus only with the
setting `Smbus` = 2 (see `SETTINGS.TXT`). Otherwise
they work as PS/2 touch pads.

On NT 3.1 to 4.0, keep RDCPS2 installed for laptop hand-off when the
i8042 also serves the keyboard. With i8042prt enabled, use an explicit
SMBus address only for a pad with no active PS/2 side. A dual-mode
InterTouch or ELAN pad can otherwise report motion and taps twice.
With RDCPS2 configured or running, an explicit probe waits for
successful hand-off or confirmation that RDCPS2 has no aux device.
The hand-off policy still applies with an override. If hand-off fails,
the pad stays on PS/2. Standalone automatic discovery requires both
PS/2 services to be disabled or absent. Use that route only if the
keyboard has another driver.

On Windows 2000 through 7, leave i8042prt enabled. RDCPS2 adds gestures
to the stock mouse stack and RDCSMB serves pads already answering on
SMBus. Neither driver changes the pad's bus mode on this path. An
automatic ACPI ID match can probe a pad still served by i8042prt. To
stop that probe, turn off RDCSMB discovery and restart. Use an
explicit address only when the pad is already in SMBus mode and its
PS/2 side is idle.

### PS/2 filter on Windows 2000 through 7

1. Sign in as an administrator. Keep a working keyboard for Device
   Manager. Use `RDCPS2.INF` and `rdcps2.sys` from the same build,
   x86 for Windows 2000 and XP x86 or amd64 for XP x64.
2. Under **Mice and other pointing devices**, open the existing PS/2
   mouse under i8042prt. Choose **Update Driver**, manual selection
   and **Have Disk**, then select **PS/2 Pointing Device (RDC)** from `RDCPS2.INF`.
3. Restart and check the keyboard, mouse, taps and vertical scrolling.
   Ordinary PS/2 mice keep their usual behaviour.

Setting either PS/2 detection switch to zero makes the filter passive.
An inactive device that still lists RDCPS2 in UpperFilters, such as an
undocked mouse port, can leave the pad in relative mode for a short time after startup.

To remove the filter, uninstall the mouse in Device Manager. Before
restarting, identify the package's `oemN.inf` in `%SystemRoot%\inf`
by its Retro Driver Consortium provider and RDCPS2 service. Remove
that INF and its matching PNF if present. Restart and check that
Windows redetects the stock PS/2 mouse.

If uninstall is refused while the filter is running, or Code 39
prevents it from loading, use Regedt32 to remove the RDCPS2 entry
from the affected instance's UpperFilters multi-string under
`HKLM\SYSTEM\CurrentControlSet\Enum`. Keep any other entries.
Delete the value if RDCPS2 was its only entry. Restart and check the
pointer. Updating the driver alone leaves the filter entry in place.

### SMBus on Windows 2000 through 7

1. Sign in as an administrator and keep a working keyboard.
   Use `rdcsmb.sys` and the matching generated INFs from the same
   architecture build.
2. In Device Manager choose **Update Driver**, manual selection and
   **Have Disk** for the supported PCI SMBus controller. Select
   **SMBus Touch Pad Controller (RDC)** from `RDCSMB.INF`.
3. Give the hardware wizard the same folder for the Mouse child.
   For manual binding use **Have Disk** with `RDCSMOU.INF` and
   select **SMBus Touch Pad (RDC)**. Mouclass loads over this child.
   See the [pinch settings](#image-settings) for the optional keyboard.
4. Restart. If children first appear after restart, finish their
   bindings and restart again. Check motion, buttons and scrolling.

Uninstall the touch pad and any keyboard child before the controller.
Windows can defer removal of a running stack until restart. Before
restarting, identify the corresponding RDC packages by provider and
RDCSMB service in `%SystemRoot%\inf`. Remove the matching
`oemN.inf` and `oemN.pnf` files. After restart, check the remaining
pointer devices and restore the original controller driver if it
needs one. Some controllers have no in-box driver.

RDCSMB uses started PCI functions bound to its service. A retained
or disabled instance configured for RDCSMB can delay pad setup.

Intel i801 uses its assigned PCI resources. RDCSMB claims the fixed
ranges of AMD, Hygon and ATI FCH controllers separately. A motherboard
resource device such as PNP0C02 can conflict with the PM window,
decoded SMBus ports or IMC mailbox ports. RDCSMB falls back to indexed
PM when PM MMIO is disabled, unavailable or refused. If it cannot
claim all needed resources, the controller devnode starts without a
Mouse child. Indexed PM masks local interrupts per index/data pair.
Both paths read the live selector. Firmware can still interfere with
PM access and a detected decode change revokes the grant.

If controller restoration fails, RDCSMB stops using that controller
until restart. Device Manager cannot stop or disable it in that state.
Surprise removal does not make the controller eligible again before
restart. The fixed AMD, Hygon and ATI ranges remain claimed, while the
assigned Intel I/O range can be released. The [SMBus driver notes](../../src/nt/smbus/README.md)
describe the block transfer timing and differences between controllers
with and without block buffers.

See the [RDCHIDI guide](rdchidi-touch.md) for
I2C installation and removal.

## For development

| Name | Images | Default | Range | Meaning |
|---|---|---|---|---|
| `DebugPort` | ps2,smb,hidi,tser | 0 | 0 to 65535 | Optional serial I/O port base. Zero disables serial output. RDCTSER accepts the setting and always disables raw UART output. |

## What the drivers write themselves

The diagnostics work reserves `Diagnostics`, `Refusal0`, `Refusal1`,
`Refusal2`, `Refusal3`, `Refusal4`, `Refusal5`, `Refusal6`, `Refusal7`
and `Overwritten` for driver output. RDCTSER stores these values under
`Services\RDCTSER\Diagnostics` as described in record 0006.
