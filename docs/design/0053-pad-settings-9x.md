<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0053: Drag lock, pinch and pointer acceleration on Windows 95, 98 and Me

Status: proposed

The NT drivers have `TouchpadDragLock`, `TouchpadPinch` and `TouchpadAccel`. RDCHID.VXD does not, so the settings window leaves them out on Windows 95, 98 and Me. The maintainers want the same settings on every Windows. This closes G6 and the rest of G7 of record 0001 for that line.

## 1. The settings

Names, limits and defaults are those of `src/include/rdchset.tsv`: drag lock 0, pinch 0, acceleration 1. They hold for the PS/2, SMBus and I2C pads together and count from the next touch on (record 0048). A computer without any value gets the defaults too.

Acceleration is on by default, as on NT. A pad that worked with 0.1.0.0 therefore moves the pointer differently after the update: 70 percent for a very slow finger, 100 percent at about 3 counts a report, up to 220 percent for a fast one. `TouchpadAccel` 0 is the old behaviour.

`RDCMOU.INF` and `RDCSMBD.INF` write every pad and stick value RDCHID.VXD reads: the thirteen `Touchpad*` and four `Stick*` ones, 0.1.0.0's as well as the three new ones. Each has the number the driver works with when the value is not there: `TouchpadTapTime` 300, as the engine of this line has always had, and FFFFFFFF, which is out of range and counts as not set, for `StickSensitivity` and `StickSpeed`. The flag keeps a value that exists, whatever its number or type, so an update and a repair change nothing the user set. Setup runs the section of `RDCSMBD.INF` through Windows or, without its helper, writes the same lines by the same rule. The values go with the key when the user has Setup remove the settings. `scripts/check_settings.py` compares the driver, its Reload, both INFs and `docs/using/rdchid-options.md`.

## 2. The behaviour

`src/include/ptpgain.h` holds what both engines use: the gain for a finger's speed, the travel that makes two fingers a pinch or a scroll, the travel of one zoom step.

- Acceleration: the speed is counted in the NT engine's unit, 1600 counts across the pad at `TouchpadSpeed` 100, so that the same finger gets the same gain. The pointer's own scale (8 counts a millimetre) stays.
- Drag lock: when the finger of a tap and drag lifts after it moved more than a tap may, the button stays down for `TouchpadTapTime`. A finger that comes down meanwhile drags on; a tap lets go without a click. A second finger in the drag ends the lock.
- Pinch: while it is on, two fingers first show whether they pinch (more than 8.3 mm, and more than they moved together) or scroll (more than 4 mm). What they moved until then counts. A gesture that scrolls never becomes a pinch.

## 3. Ctrl and the wheel

The left Ctrl key goes the way of an I2C keyboard's keys, through VKD. The wheel goes through the mouse driver. The engine holds a wheel step back until VKD has taken the key, and drops it when that takes more than 150 ms: a zoom step without Ctrl would scroll. All pads share the key: the last one lets it go.

A window gets the wheel late on these systems, so Ctrl stays down for 1.5 seconds after the last step, as for a touch screen's zoom. The next touch, a press of the pad's button, a reset of the pad and the driver's end let it go at once. A key or a click of another device in that time gets Ctrl. If the user holds the left Ctrl key on another keyboard, the end of the pinch releases it, as on NT.

## 4. Tests

`src/core/engine/dos9x/test/tptp9.c` with altered copies: the gain at each speed against the NT table, the drag with and without lock, the pinch, its limits and everything that lets Ctrl go. The lifecycle test reads the values from the registry. In guests: a PS/2 pad on 95 OSR2, 98 SE and Me with a program that zooms with Ctrl and the wheel.
