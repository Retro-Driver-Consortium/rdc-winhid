# The USB touch pad driver

`rdcutpad.sys`, "USB Touch Pad (RDC)": USB precision touch pads with taps, scrolling and the other gestures.

| System | Needs |
|---|---|
| Windows 98, Me, 2000, XP, Vista and 7 | Nothing else |
| Windows 95 and NT 3.1 to 4.0 | rdc-winwdm 1.8 or later and rdc-usb-windows 0.2.2.0 or later |

## Installing

Plug the pad in and run Setup. Setup finds the pad and selects "USB touch pads".

On Windows 98, Me and 2000 to 7, Setup can also install drivers for some USB touch panels, Wacom pen tablets and Apple trackpads. They are untried. Touch panels and Wacom tablets share one row and Apple trackpads have their own; Setup does not tick them by itself.

After removing this driver from a Magic Trackpad 2, unplug it and plug it in again.

Setup installs the driver for the pads that are plugged in. When you use another pad, or plug the pad into another USB port and it no longer scrolls, run Setup again. Until then it works as a mouse.

A USB device with a touch pad and a keyboard on one USB interface keeps the driver of Windows, so its pad works as a mouse there.

On Windows 2000 to 7: if the pad does not work after the restart, run Setup again. If it still does not work, remove RDC WinHID: the pad then goes back to Windows.

### Windows 95 and NT 3.1 to 4.0

Install rdc-winwdm and rdc-usb-windows first, restart Windows, and plug the pad in. Then run Setup. When Setup does not find the pad, unplug it, plug it in again and run Setup again. If that does not help, update rdc-usb-windows. When you remove RDC WinHID, the pad goes back to rdc-usb-windows.

On these systems the status program (RDCHMON) does the scrolling. Setup installs it together with the driver. Without it the pad moves and clicks, but scrolls only on Windows NT 4.0.

A pad that is not a precision touch pad works as a mouse with this driver too.

On Windows 95 with rdc-usb-windows 0.2.2.0, a double tap or a double click of a USB touch pad's button may count as a single click.

## Gestures

One finger moves the pointer. A tap clicks: one finger left, two fingers right, three fingers middle. Tap and then drag holds the left button. Two fingers scroll up and down, and sideways too except on Windows 98, Me, 2000 and XP. On Windows 2000 to 7, three fingers swiped sideways go back or forward. With pinch zoom on, two fingers moved apart or together zoom (Ctrl and the wheel).

## Settings

The settings are in the registry:

| System | Key |
|---|---|
| Windows 2000 to 7 | `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\rdcutpad\Parameters` |
| Windows NT 3.1 to 4.0 | `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\WDMHOST\Drivers\RDCUTPAD\Parameters` |
| Windows 95, 98 and Me | `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\HIDClass\nnnn`, the pad's own key |

A value is a `REG_DWORD`; on Windows 95, 98 and Me it can also be a binary value of four bytes. Setup writes every value at its default and does not change a value that is already there. A change takes effect after you plug the pad in again or restart Windows. All USB touch pads of a computer use the same settings.

| Value | Default | What it does |
|---|---|---|
| `TouchpadGestures` | 1 | 0 leaves the pad a mouse |
| `TouchpadTap` | 1 | 1: a tap clicks; 0: off |
| `TouchpadTapTime` | 250 | The longest tap, in milliseconds (80 to 1000) |
| `TouchpadScroll` | 2 | 0: no two-finger scrolling; 1: the content follows the fingers; 2: fingers down scroll the page down |
| `TouchpadEdgeScroll` | 2 | Scrolling along the right or bottom edge: 1 on, 0 off, 2 on only for pads that do not count fingers |
| `TouchpadSpeed` | 100 | Pointer speed in percent (10 to 1000) |
| `TouchpadAccel` | 1 | 1: pointer acceleration; 0: linear |
| `TouchpadScrollSpeed` | 100 | Scrolling speed in percent (10 to 1000) |
| `TouchpadSwipe` | 1 | 1: three-finger swipes are back and forward (Windows 2000 to 7); 0: off |
| `TouchpadTapDrag` | 1 | 1: tap and drag |
| `TouchpadTwoFingerRight` | 1 | 1: a two-finger tap, or pressing the pad with two fingers on it, is a right click; 0: a left click. |
| `TouchpadCornerRight` | 1 | 1: pressing the bottom right corner of a clickpad is a right click; 0: a left click. |
| `TouchpadDragLock` | 0 | 1: a moving tap and drag resumes when the finger comes back within the tap time |
| `TouchpadPinch` | 0 | 1: pinch zoom |
