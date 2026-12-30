# The game pad driver

`rdcupad.sys`, "Game Pad (RDC)": Xbox-protocol USB game pads, the DualShock 3 and the Switch Pro Controller as ordinary game controllers.

| System | What it serves |
|---|---|
| Windows 95, 98, ME, 2000 and NT 3.1 to 4.0 | Xbox 360-protocol wired pads, the wireless receiver, Xbox One and Series wired pads, original Xbox pads, the DualShock 3 and Sixaxis on a cable, the Switch Pro Controller on a cable |
| Windows XP, Server 2003 and XP x64 | Xbox 360-protocol wired pads and the wireless receiver that have no driver, Xbox One and Series wired pads, original Xbox pads, the DualShock 3 and Sixaxis on a cable, the Switch Pro Controller on a cable |
| Windows Vista and 7, x86 and x64 | Microsoft's own Xbox 360 wired pad (`045E:028E`) and wireless receiver (`045E:0291`, `02A9`, `0719`) that have no driver, Xbox One and Series wired pads, original Xbox pads, the DualShock 3 and Sixaxis on a cable, the Switch Pro Controller on a cable |

A pad is served when its id is in the INF. On Windows XP to 7, Setup offers this driver for an Xbox 360 pad or receiver only when it has no driver. A pad that runs Windows' own HID driver (`HidUsb`) is offered too, unticked. Microsoft's driver, or any other that serves the pad, stays. The exception is the pad driver of rdc-usb-windows: Setup offers to replace it, and the removal tries to put it back while its INF is still on the computer; if that fails, Windows chooses a driver. On Windows XP the removal can show Windows' question about an untested driver. With several pads, when `SETUP /restore` gives one of them back to the driver of rdc-usb-windows, `rdcupad.sys` changes for the others too; run Setup again then. With this driver the pad is an ordinary game controller, without rumble and XInput. Windows Vista and 7 serve many Xbox 360 wired pads themselves, and on them Setup offers nothing for another maker's pad. Windows 8 and later serve these pads themselves. The receiver appears as four game controllers, whether or not a pad is switched on.

An original Xbox pad needs a plug adapter to USB. It has no Guide button, so it shows 10 buttons (12 with the trigger buttons): White is button 5 and Black button 6. On a DualShock 3, Cross, Circle, Square and Triangle are buttons 1 to 4 and the PS button is button 11; press the PS button to start the pad. On a Switch Pro Controller, B, A, Y and X are buttons 1 to 4 (by their place, as on the other pads), HOME is button 11 and ZL and ZR are buttons 12 and 13; the Capture button does nothing.

There is no rumble, no force feedback and no XInput.

## Windows 95

Install rdc-winwdm 1.8 or later and the USB drivers of rdc-usb-windows 0.2.2.0 or later first, and restart Windows. Then run Setup and select Game pads. The pad appears under Joystick in Control Panel and needs no calibration. Setup uses only joysticks that are not set up yet. Windows may ask for its CD for its own joystick files. On the first release of Windows 95, a New Hardware Found box opens when you plug in the pad: choose "Driver from disk provided by hardware manufacturer" and type `C:\WINDOWS\INF\OTHER`. If Windows then shows a list of other devices, the pad is not supported: choose Cancel.

## Windows Me

If Windows shows no game pad at the first start after Setup, unplug the pad and plug it in again, or restart Windows once more.

## Windows NT 3.1 to 4.0

Install rdc-winwdm 1.8 or later and the USB drivers of rdc-usb-windows first, and restart Windows. Then run Setup and select USB game pads. Programs read the pad through Windows' joystick functions. Windows NT 3.51 and 4.0 give them all axes, buttons and the hat; Windows NT 3.1 and 3.5 give three axes and the first four buttons. Windows has room for two joysticks there. Setup does not replace another joystick driver: remove that one first. A change of a setting takes effect after a restart; the settings are in `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\WDMHOST\Drivers\RDCUPAD\Parameters`.

## Settings

In the device's driver key. On Windows 95, 98 and Me it is `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\HIDClass\nnnn` or `...\Services\Class\HID\nnnn`: the key whose `DriverDesc` is "Game Pad (RDC)". On Windows 2000 and later it is `...\Control\Class\{745a17a0-74d3-11d0-b6fe-00a0c90f57da}\nnnn`; a value of the same name in the device's `Device Parameters` key wins. Every INF writes all six at their defaults, never over a value already there. A value is a `REG_DWORD`, or on Windows 95, 98 and Me its four bytes as a binary value. A change takes effect when the pad is plugged in again or the device restarted.

| Value | Default | What it does |
|---|---|---|
| `RdcUsbPadLayout` | 0 | 0: the triggers together on Z, the right stick on its own two axes; 1: four axes, the right stick on Z and Rz, the triggers as buttons unless `RdcUsbPadTriggerButtons` is 0; 2: each trigger on its own axis. On Windows 98 First Edition it is always 1, because that Windows reads only four axes |
| `RdcUsbPadTriggerButtons` | FFFFFFFF | 1: the triggers are also buttons; 0: they are not; FFFFFFFF: the driver chooses (buttons in layout 1, and on pads whose triggers are buttons) |
| `RdcUsbPadTriggerThreshold` | 30 | How far a trigger is pressed, of 255, for its button; above 254 is taken as 254 |
| `RdcUsbPadTopUsage` | 5 | 5: shown to Windows as a game pad; 4: as a joystick; any other value is taken as 5 |
| `RdcUsbPadGuideButton` | 1 | 1: the Guide button is button 11; 0: it is left out, and trigger buttons become 11 and 12 |
| `RdcUsbPadDeadzone` | 0 | A dead zone round each stick's centre, 0 to 32767; above is taken as 32767 |

The right stick is on Rz and Slider on Windows 98 SE and ME (Slider and Dial in layout 2), and on Rx and Ry on the others, in layouts 0 and 2. On Windows 98 First Edition it is on Z and Rz, and with the default settings the triggers are buttons 12 and 13. Button order: A, B, X, Y, the two shoulder buttons, Back, Start, the two stick presses, Guide, then the trigger buttons.

On Windows 2000, programs that use the older Windows joystick functions see the right stick's left and right on the V axis and its up and down on the U axis.
