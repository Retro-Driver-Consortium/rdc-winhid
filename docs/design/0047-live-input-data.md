<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0047: Live input data for the settings window

Status: proposed

The settings window of 0.1.1.0 shows what a device does while it is used: the fingers on a pad or a screen with their places, a pen and its pressure, the motion of a stick or a mouse, the buttons down now, and for a keyboard only that keys arrive. This record adds one read-only call for that to the interface of record 0013. It changes no call and no answer of 0.1.0.0.

## 1. The call

| | |
|---|---|
| Live | 8D422078h (81Eh, any access), in 0 bytes, out 32 to 5920 bytes |
| Get Version | capability bit 27 (08000000h) |

Every driver that has Status has Live on the same device object, with the same capability word; Windows 95, 98 and Me use the DIOC route. On 2000 to 7 the serial screen answers on the pipe of record 0013, section 5.4. The USB touch pad driver and the game pad driver have no Status (section 5). There is no PM or V86 entry.

A program polls, 20 to 50 times a second, while it shows the data. There is no wait, no queue and no history: an answer is the newest state, and counters that grow, so that a tap or a click between two reads is still seen.

A buffer below 32 bytes fails with no bytes. A buffer too small for the rows gets the header alone, whose total is the size to ask with, as in Status.

## 2. The block

Little-endian, no pointers or strings. `src/core/status/rdchlive.h` has the layout and both the writer and the reader; programs use that reader (`rdch_live_head`, `rdch_live_read`).

| Offset | Type | Header, 32 bytes |
|---|---|---|
| 0, 2 | u16 | Version 1, header size |
| 4 | u32 | Total |
| 8, 10 | u16 | Entry size (368), count (0 to 16) |
| 12 | u16 | Bits: 0 live, 2 withheld, 3 more devices than rows |
| 14, 16 | u16 | Size of an entry's fixed part (128), of a contact (24) |
| 20 | u32 | Period (section 3), 0 in a withheld answer |
| 24 | u32 | The driver's millisecond clock |

| Offset | Type | Entry |
|---|---|---|
| 0, 4 | u32 | ID and generation. For a pad, screen, pen and stick those of the Status row, so that both name one device |
| 8 | u16 | Kind: 1 pad, 2 screen, 3 pen, 5 stick as in Status; 6 mouse, 7 game pad, 8 keyboard |
| 10 | u16 | Contacts that follow, 0 to 10 |
| 12 | u32 | Flags: 0 the driver delivers this device, 1 input came in this period, 2 ranges, 3 the contacts are known, 4 pressure, 5 contact size, 6 place on the screen, 7 two contacts are the corners of a box, 8 the pad is its own button, 9 Windows' touch support has it, 10 a calibration has it, 11 TrackPoint settings, 12 hardware buttons |
| 16, 18 | u16 | Fingers counted, also those without a place; most contacts |
| 20 | u32 | Hardware buttons down: left, right, middle, 4, 5; a pen: bit 1 barrel, 2 eraser; a game pad: its buttons 1 to 32 |
| 24 | u32 | Buttons sent to Windows, so what a tap or a press in the corner gave |
| 28 | u32 | Input events of the period: frames and what was sent |
| 32 | u32 | Milliseconds since the last one, FFFFFFFFh when none came |
| 36, 40 | u32 | Touches begun and ended |
| 44 | 5 u16 | Presses of each sent button, 1 to 5 |
| 54, 56 | u16 | A screen's last gesture (`TWE_*`) and its number |
| 58 | u16 | Largest pressure |
| 60, 62 | u16 | Width and height in 0.1 mm, 0 not known |
| 64 | 4 i32 | X and Y ranges |
| 80, 84 | i32 | The last motion sent |
| 88, 92 | i32 | Sum of the motion sent |
| 96, 100 | i32 | Sums of the wheel and the sideways wheel, in notches |
| 104 | 6 u16 | A game pad's axes X, Y, Z, R, U, V, 0 to 65535 |
| 116, 118 | u16 | Which axes it has; the hat in 0.01 degree, FFFFh centred |
| 128 | | Contacts of 24 bytes: i32 x, y; u16 place on the screen x, y (0 to 65535); u16 width, height, pressure, ID, flags (0 touching, else a pen in range) |

Unused fields are zero. A value is given only when the device tells it; the flags say which. Y grows towards the user or down the screen.

**Growth.** A later release may lengthen the header, the fixed part, a contact or the entry, and add kinds and flags, without a new version. Readers take the sizes from the header and skip what they do not know. A change of an existing field is Version 2.

Counters and sums have a meaning only as a difference between two answers of one period. A finger that already rests when a period begins counts as one touch at its first report.

**Sent.** The motion, wheel and buttons are what the driver's decoder or gesture engine gave, before the `Mouse*` settings and the choice of a wheel channel change them for Windows. A stick's row is the stick's own: its motion and its middle button also show while that button turns them into wheel steps, which are not counted.

## 3. Collected only when asked

A driver collects nothing by itself. An allowed request starts a period or keeps it going; collection ends 1000 ms after the last request. The period number changes when collection had stopped, and when the console went to another session (the epoch of record 0013), and everything collected before is then dropped.

The input path tests one flag. Clear, it does nothing else: no clock is read, no lock taken, nothing copied. Set, it adds to counters in the device's own state, under the lock that path already holds (the PS/2 filter has one of its own for the packets of i8042prt), with no allocation, no wait and no copy for a reader. What a driver's decoder keeps anyway (the contacts of a pad, the state of a game pad) is read when the program asks and not collected at all. Two kinds of values were thrown away before and are now stored in one byte beside the rest: the pressure a PS/2 or SMBus pad sends with its position, and the pressure of a HID contact.

A read takes the locks Status takes. Input that arrives meanwhile waits no longer than for a Status read.

## 4. Who gets it

The rules of Status (record 0013, section 3.1): on 2000 to 7 the session at the console, by `IoGetRequestorSessionId`, and on Windows 7 only with the session notifications armed; on NT 3.1 to 4.0 the one session, and nobody on Terminal Server Edition. Everybody else gets a header with the withheld bit, no rows and no period, and such a request starts no collection. The epoch is sampled again before the answer goes out.

Input counts only for the session that asked: the PS/2 filter compares the epoch each queued byte arrived in, and drops a packet with a byte of another.

The rows follow Status: contacts are given only for a row that shows Touching or Pen in range, so a device with a fault, one switched off, one of a stale epoch or one under calibration gives none. While a calibration has the lease the row says busy.

A service or a scheduled task in the console's own session is not told apart, as in Status.

## 5. Sources

| Driver | Rows |
|---|---|
| RDCPS2 (NT 3.1 to 4.0), the PS/2 filter (2000 to 7) | Pad and stick as in Status; the mouse on the relative route; the keyboard on NT 3.1 to 4.0 |
| RDCSMB | Pad and stick |
| RDCHIDI | Pad, screen, pen, mouse, keyboard |
| RDCTSER, RDCHMON's serial reader | The serial screen |
| RDCTOUCH | Screen and pen, translated and native |
| RDCHID.VXD | PS/2, SMBus and I2C pads and sticks, I2C and serial screens and pens, mice, I2C keyboards |
| RDCUTPAD | Each USB touch pad: `\\.\RdcTPadL` |
| RDCUPAD on Windows 95 and NT 3.1 to 4.0 | Each game pad: `\\.\RdcUsbPad`, the device of record 0037 |

IDs of a mouse are 100h plus its place, of a keyboard 200h plus its place. A mouse keeps generation 1 until its driver sets it up again.

A pen row counts the pen's touches, clicks and wheel and a screen row the fingers', so that a hand and a pen that take turns are told apart. A screen or pen that RDCHIDI serves without the touch engine has its row too, with the one contact it follows.

RDCUTPAD gets a control device of its own, which exists while a pad does. Its x86 image serves Windows 95 to 7 and may import only what Windows 98 exports, so on 2000 to 7 it looks for `IoGetRequestorSessionId` in the export table of the running kernel; without it a request is withheld. The search is made at the first request, not when the driver starts. It asks who has the console, and does not register for session notifications: for it a change of the console is a change of the session number. A session that came and went between two requests is seen by its input: before a report counts, the session at the console is compared with the one that asked, and another ends the collection. Contacts and buttons are given only after a report of the present period. `\\.\RdcTPad`, which RDCHMON opens for the wheel on the hosted systems, stays as it is.

RDCUPAD has a control device on Windows 95 and NT 3.1 to 4.0 already, with the state of each pad for the joystick bridge. Live gives that state, after layout and dead zone, on the same device: buttons, axes and hat, without counters or an age, since nothing is collected. On 98 and later a program reads a game pad through Windows (`joyGetPosEx`), which gives the same values; the driver gets no control device there.

## 6. Keyboards

A keyboard row has its ID, its kind, whether the driver delivers it, whether keys came in this period, and a count. The count is not one of keys: time is cut into steps of 250 ms by the driver's clock, a step in which a key came adds one, and the count shows it when the step is over. So neither the number of keys nor the moment of one can be read from it, however often a program asks. The time of the last key is not given. `rdch_live_key` has no parameter for a key, and `rdch_live_answer` writes only these fields for this kind whatever the row holds.

## 7. Tests

`src/core/status/test/tlive.c`: the layout byte by byte, the window and its end, clocks that wrap or are read early, periods and sessions, counters, sizes and overflow, a block of a later release, malformed blocks. The keyboard test compares the answers of one key and of nine within a quarter second byte by byte, and those of a key at the start and at the end of a step at every millisecond, and checks that every other byte of a row filled with a pattern is zero. Each of these has altered copies that must fail.

Each producer has cases in its host fixture: rows with the IDs of Status; nothing collected before the first request and after the window; a withheld caller starts no collection; contacts, buttons and motion of a known report; nothing while a calibration has the device; and that Status, before and after, is the same. The search of the kernel's export table has its own test over an image made there.

In guests: `rdcprobe` reads Live beside Status on 95, 98 SE, Me, NT 3.1, 3.51, 4.0, 2000, XP and 7 for one device of each kind the system has, with QEMU's models; two sessions on XP.
