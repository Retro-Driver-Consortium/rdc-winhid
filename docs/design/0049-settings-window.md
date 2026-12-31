<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0049: The RDC WinHID Settings window

Status: Proposed

One window replaces the Devices window and the touch pad page of `RDCHCF32.EXE` and `RDCHCFN.EXE`. On the left stands a list of the devices our drivers serve here, each with its topics, and General; on the right one page. Each setting has a picture and an explanation, each device a live part (record 0047) and a place to try it. The pictures of all pages are approved by the maintainers; the texts are drafts until the maintainers approve them.

## 1. What stays

Every command line switch and its exit code, the report, the snapshot, the quick save and its key, the log and its window, the calibration window and its hand-over, `Ctrl+S`, the applet, the window class `RdcHidControl` (the applet and the 9x start look for it), and `/padsettings` for the start with administrator rights. `/touchpad`, `/trackpoint`, `/touchscreen` and `/pen` open the device's page; without such a device General: Devices opens and says so. `/DIAGNOSTICS` opens Reports and log and asks for the report's name. The File menu goes; its entries are on Devices, Reports and log, and Calibrate. The control of the log level stays on Reports and log, with today's rules for each driver. Which place each driver reads and how a value is written stays as in the touch pad page; its `padset.c`, `padpage.c` and `padfind.c` go, `padmodel.c` stays.

## 2. Parts

| File | Holds |
|---|---|
| `ui/uimodel.c` | The settings: names, ranges, defaults, which device and system has each, what depends on what, the pending edits, Apply and its result. No window, no GDI |
| `ui/uistore.c` | Where each setting is kept: registry keys of the drivers, `HKCU`, `WIN.INI` |
| `ui/uifind.c` | The devices of the list, from what the drivers and Windows told: Status, devnodes, the service lists, and mice, keyboards and game pads from Live. A driver without Live keeps its pages |
| `ui/uireal.c` | Asks the drivers, the registry and Windows on a real PC; the log levels, reload, the direction trial, Live, the pages used last, About |
| `ui/uilive.c` | Reads Live, keeps the newest rows, the trail and the last action |
| `ui/uikit.c` | Font, colours, the controls and their keys |
| `ui/uiart.c` | The small drawings |
| `ui/uipages.c` | What stands on each page |
| `ui/uiwin.c` | The window, the timer, the direction question |
| `ui/uidemo.c` | The build with pretend devices (section 9); not shipped |

The window reaches the PC only through `struct ui_env`: the devices, reading and writing a store, asking a driver to read again, live rows, and the actions (report, snapshot, quick save, log, calibration, elevation). The program has the real one, the demo and the tests have their own.

## 3. Drawing

One window without child windows, except the edit field of a value or a key, which is Windows' own `EDIT`. All other controls are drawn and driven by `uikit.c`, so that NT 3.1 and 3.5, which have no list, tree or slider, show the same as Windows 7. A list that drops down is a small window of its own. The frame, the colours (`GetSysColor`) and the font are those of the system. Nothing is asked of `COMCTL32`, `UXTHEME` or a later `USER32`; the import lists of the two programs stay the check.

This gives up what Windows' own controls tell a screen reader: the kind, value and focus of a control. The maintainers chose the same look everywhere; the settings can also be changed as `SETTINGS.TXT` describes, and the report, the snapshot and the quick save have command line switches.

A page is laid out in pixels of 96 to the inch in an area of 592 by 380. At another font size of Windows everything is multiplied by its ratio, unless the window would then be larger than the work area; then it is not. With the frame the window is at most 600 by 416, for 640 by 480 with a taskbar at the bottom. Where the work area is smaller still (a taskbar at the side), the window takes the size of the work area and gets Windows' own scroll bars, and the focused control is scrolled into view.

Font: `MS Sans Serif` of 11 pixels, from Windows 2000 `Tahoma`; made with `CreateFontA`, bold for headings. A page is drawn into a bitmap of the display and copied, so that the live part does not flicker. Without memory for the bitmap it is drawn directly.

Colours: apart from the system's, only the sixteen of a VGA. Pressed, chosen and focused are told by a filled shape, inverse text and a dotted frame, never by a colour alone. On a display of two colours grey text is drawn black with the word "off" state still told by the empty box; the system's `COLOR_GRAYTEXT` of 0 is taken as "no grey".

## 4. Keys

| Key | In the list of pages | On the page |
|---|---|---|
| Up, Down | the page before and after | in a list, a group of choices or a slider: the value |
| Left, Right | close and open a device | slider, choices |
| Home, End, Page Up, Page Down | first, last, | first, last, a tenth |
| Tab, Shift+Tab | to the page | the next control, then the buttons at the bottom, then the list |
| Space | | tick, press |
| Enter | OK | OK; on a button that button; closes an open list with its value; in an edit field takes the value and stays |
| Esc | Cancel | closes an open list, else Cancel |
| Alt and a letter | the control with the underlined letter, once on a page | |
| Ctrl+S | save a report | |

The page follows the list at once; the focus stays in the list. The explanation follows the focus. While a page with nothing to set is open, letters do nothing.

## 5. Settings

One table in `uimodel.c` has a row per setting: name, kind (tick, choice, slider, number, text), range, default, the positions of its slider, what "not set" means, group, and the test of system and driver that shows it. Pads and sticks go on using `padmodel.c`: its positions, the unset stick values and where pinch exists. The names, ranges and defaults come from `rdchset.h`, `touch-settings.tsv` and the game pad driver's option table; a host test compares them.

A value outside its range is shown as its driver uses it. The kernel drivers of Windows NT and later and `RDCTOUCH` move it to the nearest limit, except the hold time and rotation of a touch screen, which take their defaults; `RDCHID.VXD`, the touch part of `RDCTSER` and the serial reader take the default; a USB pad's speeds take 100, its other values the nearest limit. A pointing stick value outside its range counts as not set.

A value of a type a driver would not take counts as missing. Each store says which types its reader takes (`REG_DWORD`, or also four bytes of `REG_BINARY`). An accepted old value keeps its type; anything else is replaced by a `REG_DWORD`.

Not shown, because they can leave a PC without a keyboard, a pointer or a driver: `DisableKeyboard`, `DisableMouse`, `Ps2` and `Smbus` 0, `I2cHid`, `TouchEnable`, `/NOPS2`, `/NOSMB`, `/NOHIDI`; nor debug output, `SmbOwned*`, `SmbusTouchpad`, `SerialDevice`, `NoPollTimer`. A stored value of these is never touched, not by Page defaults either. `Smbus` 0 shows "off, see SETTINGS.TXT" and cannot be changed here.

Stores:

| Devices | 95, 98, Me | NT 3.1 to 4.0 | 2000 to 7 |
|---|---|---|---|
| PS/2, SMBus and I2C pads and sticks | `HKLM\Software\RDC\WinHid` | `rdcps2`, `rdcsmb`, `rdchidi` `\Parameters` | the same |
| USB pads | each pad's class key | `WDMHOST\Drivers\RDCUTPAD\Parameters` | `RDCUTPAD\Parameters` |
| I2C screen, pen, mouse | `HKLM\Software\RDC\WinHid` | `rdchidi\Parameters` | `rdchidi\Parameters` |
| USB screen, pen | `Parameters` of each device's class key | `WDMHOST\Drivers\RDCTOUCH\Parameters` | `RDCTOUCH\Parameters` |
| Serial screen | `HKLM\Software\RDC\WinHid` | `rdctser\Parameters` | `HKLM\Software\RDC\WinHid`, the port in `Serial\Parameters` below |
| PS/2 and SMBus mice | - | `rdcps2`, `rdcsmb` `\Parameters` | `rdcsmb`, `rdcps2` (wheel only) |
| Wheel, middle and side buttons | `WIN.INI` `[WinWheel]` | `HKCU\Software\RDC\WinHid` | the same |
| Game pad | each pad's class key | `WDMHOST\Drivers\RDCUPAD\Parameters` | each pad's class key |
| Icon, quick-save key, sound | `HKCU\Software\RDC\WinHid` | the same | the same |
| Start-up | `HKLM\Software\RDC\WinHid` | the images' `Parameters` | the same |

NT drivers look in the service key when `Parameters` has no value; so does the window when it reads. `RDCTSER` reads its touch settings from `Parameters` alone. It writes to `Parameters`. The serial reader of 64-bit Windows uses the registry's 64-bit view, and so does the window for that store. A game pad's value in the devnode's `Device Parameters` wins over the driver key; it is shown, and changed there when it is there.

The wheel has two readers on Windows 95: `RDCWHL.EXE` (`WIN.INI`: lines 1 to 20, reverse, side buttons on or off, autoscroll on or off, its speed, window classes left out) and the status program for USB touch pads (`HKCU`: lines 1 to 50, target). The page writes the lines to both within the range of each. On 98 and Me there is only the first. The names left out are window classes on 95, 98 and Me and program names elsewhere, and the page says which.

`Ps2Touchpad` and `Ps2Byd` are not offered on 95, 98 and Me, where `RDCHID.VXD` does not read them.

A setting several drivers read (the start-up page, and the mouse page where two drivers serve mice) shows the first driver's value and is written to each that is installed. A value keeps the registry type it had. An I2C screen and a serial screen of 95, 98 and Me share one store; both pages say so.

## 6. Changes and Apply

Values and pending edits belong to a store, not to a device: two devices that share a store show the same values and the same edit. All USB touch pads are one store that is written to the key of each installed pad, also of those not plugged in, as today; USB screens of 95, 98 and Me likewise. Where they differ the page shows the first one's value and says that a change goes to all. Each game pad that is plugged in has a store of its own. Two game pads of one model cannot be told apart by the joystick functions: their live pages may stand with each other's settings. A store has the values as loaded and as they are on the page; the difference is the pending edit. It stays when another page is opened, and Look again keeps it while the store is there. "Changes not applied yet" stands at the bottom while any store has one. Cancel and Esc drop them without asking.

Page defaults sets the shown page's settings to the defaults and is a pending edit too. It changes nothing that the page does not show. Where several devices or drivers have different values, it writes the default to all of them, also when the shown one has it already.

Apply and OK:

1. Every pending value is checked against its range, the two edges of an axis, if one was changed, for being different (left larger than right turns the axis round and is allowed), and the key texts with the parser of the status program, which gets an answer for valid, empty and wrong. A key text has at most 127 characters. The first fault opens its page with the focus on it, and nothing is written.
2. Each store is written, only what differs, one value after another. A value counts as saved when its own write worked. After a failure the remaining values of that store stay pending; the other stores are still written.
3. Every driver whose store has a saved value is asked to read again (record 0048), also after a failure. A driver that could not be asked stays on a list, and the next Apply asks it again although nothing differs. The answers are joined: in force, after the device is plugged in again, after a restart. If not all is in force, one message says what was saved and what waits. The settings that wait are marked on their page until the window closes.
4. Direction and edges are one change; if only a part of it could be written, the old values go back before the driver is asked. Their old values, with type or absence, and the new ones are first written to one value `SettingsTrial` in the same store; if a write fails, the old ones are put back at once. When the driver has them in force, the direction question comes: Put it back has the focus, Esc and 15 seconds without an answer do the same. Keep and Put it back delete `SettingsTrial`. The window that finds one when it starts, because the PC went off or the program ended, puts the old values back and says so. A mutex (`RdcHidTrial`) is held while a question is open, so that a second window, also in another session, leaves the values on trial alone. Each key has its own note. Before a new note is made the direction of an older one is put back; if that fails, the new change is refused. If a part cannot be put back its note stays. A key that then has neither the whole old nor the whole new direction has a mixture, and while there is one no driver is asked to read again. Look again finds a note as the start does, for a screen that was unplugged then. If the note could not be written there is no question, and an older note is removed. The status program of 2000 to 7 reads the settings of a serial screen again by itself, so the question comes there too. If a driver could not be asked just now, a calibration for one, the old values go back and the message says that not all was saved. While another window has a direction on trial no driver is asked. The status program reads each of its values by itself every half second, and can take a part of a new direction for that long. Where the driver cannot take them live there is no question, and the message says that a restart is needed.

A screen with a calibration in force takes its place from that alone; rotation and edges have no effect there. The Direction page is then grey and says "The calibration sets the direction. Remove it first."; the Calibrate page has the button.

Without the right to write (Windows NT, 2000 and later) the settings of the drivers are grey and the live part works. The per user settings (icon, key, sound, wheel, buttons) can still be changed. On Vista and 7 "Change as administrator..." starts the program with `/padsettings P`, as today, or `/padsettings P.T.U` with the page and the user (T and U numbers the program checks), and this window closes, unless it has pending edits of the user: then it stays. If the start fails or is declined it stays as well. Per user pages are not offered in the elevated window when its user is another one.

Per user values are changed at Apply too, with the notice to the status program that the window sends today.

## 7. Asking a driver to read again

`RDCHCTL_RELOAD` of record 0048. A driver without its capability bit, or that refuses, counts as "restart", a USB device as "plug in again or restart". `RDCHMON` follows its registry key by itself. `RDCWHL.EXE` reads `WIN.INI` when it starts: restart.

## 8. Live

A thread of the window's own asks for Live, one request at a time, so that a slow serial pipe cannot hold the window. While a page with a live part is open it asks every 40 ms, with another window in front every 250 ms, and not at all when the window is minimized or shows another page. It asks only the driver of the page's device. An answer carries the number of the page visit it was asked for; one of an earlier visit is dropped. On 2000 to 7 a serial screen's answer must fit the pipe's limit of 796 bytes, which holds two rows.

Rows are matched by driver, ID, generation and kind. States:

| Seen | Shown |
|---|---|
| no Live call | "This driver gives no live data." |
| failed or short answer, or none at all | the last picture, after one second "No answer from the driver." |
| withheld | "Live data is not available to this session." |
| no such row, and no overflow bit | "Not connected." |
| row says a calibration has it | "In use by a calibration." |
| not enabled | "Switched off." |
| no input in this period | "Waiting for input." |

When the row, the session or the page changes, contacts and trail are cleared. A value whose flag is clear shows a dash.

The first answer of a period is the base; later ones are compared with it, also over the end of a counter. "Last seen" comes from the difference of two answers: presses of a sent button, wheel, sideways wheel, touches, and a screen's gesture. If two things came between two reads it names the button before the movement. A click between two reads is therefore shown; wheel steps that cancel each other are not.

Keyboard: the row has a count that steps at most four times a second and nothing else. The page draws no key, takes no letter itself, and stores and reports nothing. It shows how far the count went since the page opened.

The trail is kept in memory, at most 256 points, and goes with the page.

A game pad is shown from Live on 95 and NT 3.1 to 4.0. On 98 and later its driver has no control device, and the page reads the joystick functions of Windows (`joyGetPosEx`, from `WINMM.DLL` loaded at run time); the joystick is found by the vendor and product numbers of the pad. Two pads of one model are both listed.

The page used last of each kind of device is kept in `LastPages` under `HKCU\Software\RDC\WinHid`, and the next start opens there.

## 9. The build with pretend devices

`RDCHDEMO.EXE` is the same window with an environment of its own: devices, a store and drivers in memory. It opens no driver, no registry key for writing and no file but the pictures. `RDCHDEMO /pc=NAME` chooses the pretend PC (all, pad, padstick, none, noright, serial, nt31, nt, xp), `/look=98` the font of the older systems, `/dpi=N` and `/work=WxH` another font size and work area, `/colors=16` the pictures of a VGA; `/pictures=FOLDER` writes a bitmap of each page with fixed input and ends; `/test=FILE` goes through every page and key, writes what is wrong and ends. The check of the import list has a list of its own for it, without a function that writes the registry. It is built by the test and is not in the package.

## 10. Sound

`TouchSound` (0 or 1, at a touch), `TouchSoundLift` (0 or 1, when it ends), `TouchSoundKind` (0 beep, 1 to 5 the system's sounds), `TouchSoundPitch` (37 to 10000), `TouchSoundLength` (10 to 1000 ms) in `HKCU\Software\RDC\WinHid`. The status program makes the sound for touch screens and pens. It reads Live every 50 ms, only while the setting is on, and compares the counters of touches and lifts. More than one touch between two reads gives one sound. The first answer of a period makes none. A finger over the screen that does not touch it makes none. The beep is made on a thread of its own, which takes no second one while it plays. On 95, 98 and Me the beep has neither pitch nor length, and both are grey there. The serial screen of 2000 to 7 is served by the status program itself, which looks at its own counters. At its end the program waits one second for a driver that does not answer. The setting is a third reason, beside the icon and the key, for the status program to start and stay on 98 and Me; the window starts it after Apply.

## 11. Tests

Host tests: the model (every setting on every system: shown, range, default, stored type; pending edits over pages; Apply with a failing write at each step; shared stores; joined answers and a driver asked again; the direction question with keep, put back, time and a trial found at the start), the store and the look at the PC against a registry, a `WIN.INI` and drivers held in memory (never those of the PC the test runs on), finding devices from made-up Status and Live blocks, the live part (matching, wrap of the counters, states, that a keyboard row shows a count only), keys (every control of every page reached by Tab and by its letter, no letter twice, Esc and Enter), and the layout at 96, 120 and 144 dots with the fonts of the host: no text outside its place, none over another. Altered copies of the sources must fail, by a check and not by a crash. Every test program of the client is linked with stand-ins for what could reach the PC it runs on, and is checked before it runs (`src/win32/test/guard.py`). Import, stack, manifest and string checks as for the present programs.

Guests: each page's picture on 95, 98 SE, Me, NT 3.1, 3.5, 3.51, 4.0, 2000, XP, Vista and 7 at 640 by 480 and 16 colours; one setting changed by keyboard and read back in the registry; the switches of section 1.
