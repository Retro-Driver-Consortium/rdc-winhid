<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# HID over I2C touch on Windows 95, 98 and Me

When RDCHID serves a supported I2C screen or pen itself, it can
use the touch engine. RDCHID's I2C client needs a compatible I2C bus
driver. Setup installs the one in the package (`PLAT.VXD`); there is nothing
separate to install. A controller driver that
another package installed stays in place and must be a compatible one.

A supported touch-only device without the Device Mode feature
can use the touch engine without a mode switch. If the device needs a
mode switch and cannot switch, or if you set `TouchEnable` to 0, RDCHID
uses the HID mouse or digitizer path where the device provides one. Precision touchpads use their own
settings and engine.

## Installation

Setup installs the I2C controller driver with the input driver; see
the [RDCHID installation and removal guide](rdchid-install.md). A
computer whose firmware puts the I2C controller above 4 GiB gets no
I2C touch pad or touch screen. RDCHID needs `RDCMOU.DRV` for pointer delivery. If an
older platform input build already serves the HID device, switch to
the client-free build before giving RDCHID the device. With the
compatible 0.2.x platform input build, pointer delivery can use
RDCMOU.DRV, but the platform client does not use the RDCHID touch engine.

## Settings

An I2C screen or pen works without calibration. If touches land beside the
finger, run `RDCHCF32 /CALIBRATE`. `RDCHCF32` also offers Reset, which
returns to the screen's own mapping. On some laptops, ThinkPads most often,
an I2C screen cannot be calibrated; it still works.

When RDCHID serves a touch screen or pen itself, it reads
`TouchEnable` from `HKLM\Software\RDC\WinHid` when the device starts,
and the other Touch settings when it sets up the touch engine.
Precision touchpads do not use these settings. `RDCMOU.INF` and `RDCSMBD.INF` write missing defaults as four little-endian bytes of type `REG_BINARY`. The VxD also accepts
four-byte `REG_DWORD` values. Restart the device or Windows after
changing them.

| Settings | Purpose |
|---|---|
| `TouchEnable` | Defaults to 1. Set to 0 to turn off the touch engine. |
| `TouchHoldTime`, `TouchHold`, `TouchPenHold` | Press-and-hold timing and right-click switches. A hold time of 0 disables touch hold. |
| `TouchTwoFingerTapTime`, `TouchDoubleTapTime`, `TouchTapSlop`, `TouchDoubleTapSlop`, `TouchDoubleTapSnap` | Tap timing, movement tolerances and second-tap positioning. |
| `TouchRotation`, `TouchSwapXY`, `TouchInvertX`, `TouchInvertY`, `TouchXMin`, `TouchXMax`, `TouchYMin`, `TouchYMax` | Orientation and coordinate range. |
| `TouchTwoFingerTap`, `TouchTwoFingerScroll`, `TouchNaturalScroll`, `TouchHorizontalScroll`, `TouchScrollStep` | Two-finger right click, scroll direction and scroll distance per detent. |
| `TouchPinchZoom`, `TouchZoomStep`, `TouchZoomCtrlHold` | Ctrl+wheel pinch zoom, zoom step and the Ctrl release delay. The delay defaults to 1500 ms for I2C and serial screens; a USB touch screen has its own key, with 0. |
| `TouchMultiFinger`, `TouchThreeFingerTap`, `TouchThreeFingerLeft`, `TouchThreeFingerRight`, `TouchThreeFingerUp`, `TouchThreeFingerDown`, `TouchFourFingerTap`, `TouchFourFingerLeft`, `TouchFourFingerRight`, `TouchFourFingerUp`, `TouchFourFingerDown` | Three- and four-finger tap and swipe actions. |

See the [touch settings table](../../src/include/touch-settings.tsv) for
ranges and action codes. The VxD translates touch into absolute pointer
events and queues the scan codes for pinch zoom and multi-finger shortcuts
through VKD. VKD delivers them to the virtual machine that owns keyboard
focus once it is ready.

On Windows 98 and Me, RDCWHL delivers vertical wheel input to a focused
Win32 program through Windows. For legacy scrolling, WIN.INI
`[WinWheel]` `Lines` sets the number of scroll lines per notch (default
3, range 1 through 20). `Invert` reverses the wheel direction on either
route (default 0).
