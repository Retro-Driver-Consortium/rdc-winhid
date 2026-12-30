<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0020 supplement: more pad families in rdcupad.sys

Status: Proposed

Roadmap task 8.15, the family half. It adds to record 0020; nothing in that record changes for the pads it already serves: their ids, start sequences, options, report descriptor and reports stay as they are.

## 1. Which families

Only those Windows' own drivers do not serve well. From the reference drivers, not from readings:

| Family | What Windows does with it | What this driver adds |
|---|---|---|
| Original Xbox pads (XID) | No driver on any system | The whole pad |
| DualShock 3, Sixaxis, Navigation | hidusb binds; the pad sends no input until it gets a feature request | The request and the mapping |
| Switch Pro Controller, Joy-Con grip, SNES and N64 online pads | No usable input over USB without a handshake | The handshake and the mapping |
| DualShock 4, DualSense | Served by hidusb from Windows 2000; Windows 98 SE is expected to refuse the Rx and Ry axes (not read) | Windows 98 SE and Me only, after a reading |

Left to Windows: Xbox 360-protocol pads on Windows 8 and later, and on XP to 7 wherever Windows or another maker's driver serves one (record 0020, sections 2 and 4, which also give what Windows 2000 replaces and how rdc-usb-windows' driver is taken over); Logitech DirectInput pads and wheels, SideWinder USB pads, other plain HID pads.

Each family has its decoder in its own file, its start sequence, host fixtures and a profile of the simulator, and is added alone.

## 2. Original Xbox pads

- Interface: class 0x58, subclass 0x42, protocol 0, one interrupt IN and one interrupt OUT endpoint. The interface counts as vendor specific for the whole-device rule (record 0020, section 2). No start packet and no control request.
- Ids: the XTYPE_XBOX rows of `xpad_device[]` in Linux v6.12 `drivers/input/joystick/xpad.c` (SHA-256 44a90b0c8e4e5a054d0f463bf251c478b50ad811a77e2aef307c2738caf6852f), less 0xFFFF:0xFFFF, which would take any device with those ids.
- INFs: all three (Windows has no driver for these pads on any system), with the model name of the other pads; no new string.
- Report: 20 bytes, byte 0 zero. The report to HID is that of the Xbox 360 pads with the same options. White is the left bumper (button 5) and Black the right bumper (button 6). An analog face button counts as pressed from any pressure above zero, as in Linux. The pad has no Guide button, so the report leaves it out (10 buttons, 12 with trigger buttons), whatever `RdcUsbPadGuideButton` says.
- Dance pads: left and right, or up and down, pressed together cancel in the hat, as for the Xbox 360 dance pads now.
- Rumble, memory units and the headset are not served. A real pad holds a USB hub of its own, which Windows' hub driver serves, and needs a passive plug adapter.

## 3. DualShock 3 and Sixaxis

- Id 054C:0268 on USB. Its interface is HID class, so it is the pad's by the ids in the device table alone; no other HID class device is taken. Such a pad has one interface; a device with more is refused.
- Start: GET_REPORT of feature report 0xF2 (17 bytes), then of 0xF5 (8 bytes); after the first input report, output report 1 with the player's LED lit and both motors off, by SET_REPORT on the control pipe without its id byte, as `hid-sony.c` v6.12 does for a Sony pad. A Sony pad sends input only after its PS button is pressed. A failed request does not stop the sequence. The sequence runs again after a return to D0. Compatible pads that need a write on the interrupt endpoint are not served.
- The player numbers for the lights are shared by all pads that have one, so a wired Xbox 360 pad plugged in after this pad shows the next number.
- Input report 0x01, 49 bytes. Cross, circle, square and triangle are A, B, X and Y; L1 and R1 the bumpers; L2 and R2 the trigger axes; Select is Back; PS is Guide. Motion sensors and button pressures are not reported.
- The PlayStation Navigation controller and pads of other makers that imitate the DualShock 3 under their own ids are not served.
- INFs: all three. Windows binds its own HID driver to this pad, which leaves it silent.
- The source file follows `hid-sony.c` and carries its GPL-2.0-or-later statement.

## 4. Switch Pro Controller

- Id 057E:2009 on USB, a HID class interface taken by its ids alone.
- Start, as `hid-nintendo.c` v6.12 does: USB command 0x02 (handshake), 0x03 (baud rate), 0x02 again, 0x04 (stay on USB); a flash read of the factory stick calibration and one of the user's; report mode 0x30; the player light. The device start does this with each answer waited for (200 ms), five timeouts at most for the handshake and the report mode; the baud rate change and the calibration reads are left out after three. A cancelled transfer is waited for, as for the other requests of the start. What is not done then, and the start after a return to D0, is driven by the pad's reports: a step is sent again after 32 other ones. A pad that sends nothing at all from then on is not asked again until it is plugged in again.
- Input report 0x30. The face buttons go by their place, as on the other pads: B (bottom) is button 1, A (right) 2, Y (left) 3, X (top) 4. L and R are the bumpers; ZL and ZR are digital, so they move the trigger axes to their ends and are buttons too; minus is Back, plus Start, HOME Guide. Capture, motion sensors and rumble are not served.
- Not served: the Joy-Cons, their charging grip and the other Switch Online pads.
- INFs: all three.

## 5. Tests

Host: `padtest.py` (parser, configuration walk, device table, the driver's start and input path, INF check, simulator, altered copies). Guest: readings with JOYTEST over the simulator, recorded in `docs/testing/` as emulator readings. No real pad has been read.
