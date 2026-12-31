<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0048: Settings that take effect without a restart

Status: proposed

In 0.1.0.0 a driver reads its settings when it starts, and the settings window says that a changed one needs a restart. The maintainers want a change to take effect at Apply where that is possible, and the window to say so where it is not.

## 1. The call

| | |
|---|---|
| Reload | 8D42A07Ch (81Fh, write access), in 0 bytes, out 32 to 2080 bytes |
| Get Version | capability bit 28 (10000000h) |

The device objects and the access rule are those of Set level: on NT the handle must be opened for writing, which takes an administrator, as writing the settings does. Windows 95, 98 and Me have no such rule. RDCUTPAD keeps the access Windows gives its device, which may let any user open it for writing: such a user can only make it read what an administrator stored. A program writes the stored values first and then sends Reload to each driver whose settings it changed. An older driver without the bit keeps its old answer: restart.

The driver reads its whole set of values again; there is no list of names or groups in the request, and no value travels through the call. When the values cannot be read the call fails and everything stays as it was.

## 2. The answer

`src/core/status/rdchreload.h` has the layout, the writer and the reader. A header of 32 bytes: version 1, header size, total, flags (0 done, 1 some values wait for the end of a touch or a button, 2 more names than fit), the number of settings whose new value the driver took over (with flag 1 some of them from the end of the touch on), the number that wait, the entry size, and three words of groups: those the driver has, those with a setting that waits for a restart of Windows, those that wait for the device. Then an entry of 32 bytes for each setting that waits: its registry name (28 bytes, zero at the end) and what it waits for, 1 a restart of Windows, 2 the device's next start.

It is the state after the request. The driver compares the stored value with the one it works with, so a setting stays in the answer until a restart, or until its old value is stored again.

Groups: 0 pad (`Touchpad*`), 1 stick (`Stick*`), 2 touch (`Touch*` but the next), 3 direction and edges (`TouchRotation`, `TouchSwapXY`, `TouchInvertX`, `TouchInvertY`, `TouchXMin` to `TouchYMax`), 4 mouse (`Mouse*`, `WheelMode`, `ReportWheel`), 5 game pad, 6 the rest, read when a driver starts. The block grows as that of record 0047.

## 3. What each setting needs

| Setting | RDCPS2, RDCSMB, RDCHIDI | PS/2 filter, RDCSMB, RDCHIDI on 2000 to 7 | RDCHID.VXD | Others |
|---|---|---|---|---|
| `Touchpad*` but the next two | read again | read again | read again; `TouchpadEdgeScroll` 0 and 2 | RDCUTPAD: read again, every pad |
| `TouchpadPinch` | read again | read again; restart when it is turned on and the pad has no keyboard child to hold Ctrl | read again | RDCUTPAD: turned on without a keyboard collection: device |
| `TouchpadGestures` | restart: the pad's mode | restart | | RDCUTPAD: device |
| `StickMiddleScroll` | read again | read again | read again | |
| The other `Stick*` | restart: sent when the stick is set up | restart | restart | |
| `Mouse*`, `WheelMode` | read again | read again | | |
| `Touch*` | RDCHIDI: read again | RDCHIDI: read again | read again | RDCTOUCH, RDCTSER: read again. The serial reader in RDCHMON reads its own every second or so, without a request |
| `TouchEnable` | restart: which collection is used | restart | restart for I2C, read again for a serial screen | RDCTOUCH: read again. RDCTSER: restart |
| `TouchNative` | no effect | no effect | | RDCTOUCH: device, the presented descriptor |
| `DebugLevel` | read again | read again | read again | read again |
| Everything else (`Ps2`, `Smbus`, `I2cHid`, `DisableKeyboard`, `BootWaitMs`, ...) | restart | restart | restart | `SerialTouch`, `SerialDevice`: restart. RDCHID.VXD reads its serial port again too: a changed one is opened as a retry opens it |
| Game pad settings | | | | RDCUPAD has no Reload: a pad reads them when it is plugged in or Windows starts |

## 4. While input arrives

The stored values are read without any lock of the input path, at passive level, into a set apart. Then, under the lock the input path holds while it decodes, the driver takes the new values whole.

A gesture engine takes them only between touches: at once when no finger is on the pad, no button is down and no tap click is pending, else when that is so for the first time. Until then it works with the old values. So a finger that drags or scrolls while Apply is pressed keeps its meaning, and a button that went down goes up. The answer then has flag 1; such a setting counts as taken over, and is not named, for nothing more is to be done for it. A touch screen's engine is released as at a calibration's end: every button and key it holds goes up first.

But for the serial port of RDCHID.VXD no device is set up again. A stick that is reset for a new sensitivity would lose its input for up to a second, on a port that may carry a touch pad's packets as well, so those values wait for the restart and the answer names them.

A calibration in progress keeps its lease: a touch driver answers busy. While a Reload runs, no calibration begins; its request is answered busy. On Windows 95, 98 and Me a Reload that meets a suspension either fails with ERROR_NOT_READY, and nothing has changed (ask again after the resume), or is carried out in full, and the serial port follows at the resume.

Any program may ask on Windows 95, 98 and Me and on `\\.\RdcTPadL`: no value travels. A request reads the registry, takes no memory and leaves the touch in progress alone however often it comes.

Known limit, SMBus stick on Windows 95, 98 and Me: a stick that is off turns a held middle button wired to the pad into a plain one. When setting the stick up again fails and then succeeds while such a button is held for scrolling, the programs get one middle click.

## 5. Tests

`src/core/status/test/treload.c` covers the block. The settings fixtures check for every row of the settings table that a changed value is either in force after the call or named in the answer, never neither and never both, that a value stored back leaves the answer, and that a failed read changes nothing. The engine tests press Reload in the middle of a tap, a drag, a scroll, a pinch and a held button, and compare the output with that of a run without it up to the lift. Altered copies: the values taken at once, a waiting setting not named, a restart setting taken over.

In guests: the pad and screen settings changed on 98 SE, NT 4.0 and XP while a script moves the finger; a stick setting on NT 4.0.
