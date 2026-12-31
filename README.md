# rdc-winhid

rdc-winhid is a set of input device drivers, with an installer and a settings program, for Windows 95 to 7. It covers built-in laptop touch pads, pointing sticks and touch screens, and USB touch screens, pens, touch pads and game pads.

This is a community project with AI assistance, so bugs are not unexpected.

<p align="center"><img src="docs/images/usage/touch-screen-98se-p14s.gif" alt="A finger draws the letters HID in Paint on the touch screen of a laptop running Windows 98 SE, beside the properties of USB Touch Device (RDC)." width="640"><br>The touch screen of the ThinkPad P14s Gen 1 in use on Windows 98 SE.</p>

<p align="center"><img src="docs/images/usage/touch-screen-98se-p14s.jpg" alt="Photo of the laptop: Paint shows the letters HID drawn by touch, beside Device Manager, the properties of USB Touch Device (RDC) and the Windows 98 version box." width="640"><br>Windows 98 SE on a ThinkPad P14s Gen 1: "HID" drawn on its touch screen in Paint.</p>

**Contents:** [Screenshots](#screenshots) - [Supported systems](#supported-systems) - [Supported devices](#supported-devices) - [Requirements](#requirements) - [Installation](#installation) - [Known limitations](#known-limitations) - [The settings program](#the-settings-program) - [Architecture](#architecture) - [Repository layout](#repository-layout) - [AI usage](#ai-usage) - [Credits](#credits) - [Licence](#licence)

## Screenshots

<table>
<tr>
<td width="50%" valign="top"><img src="docs/images/usage/setup-xp-devices.png" alt="RDC WinHID Setup 0.1.1.0, Devices page: a PS/2 touch pad and two USB touch screens found and ticked." width="100%"><br>Setup on Windows XP: the devices it found.</td>
<td width="50%" valign="top"><img src="docs/images/usage/setup-check-98se.png" alt="RDC WinHID Setup on Windows 98 SE, Check page: what Setup will install, and what to note before it starts." width="100%"><br>Setup on Windows 98 SE shows what it will do before it does it.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/images/usage/setup-nt31-devices.png" alt="RDC WinHID Setup on Windows NT 3.1, Devices page." width="100%"><br>Setup on Windows NT 3.1.</td>
<td width="50%" valign="top"><img src="docs/images/usage/touchpad-live-xp.png" alt="RDC WinHID Settings, live view of a touch pad: two fingers drawn at their places, with their positions beside them." width="100%"><br>Live view: two fingers on a touch pad, on Windows XP.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/images/usage/touchpad-settings-xp.png" alt="RDC WinHID Settings, Scrolling page of a touch pad: the settings, a picture that explains them, and two fingers in a small live view." width="100%"><br>Touch pad settings on Windows XP.</td>
<td width="50%" valign="top"><img src="docs/images/usage/touch-screen-live-xp.png" alt="RDC WinHID Settings, live view of a touch screen with the fingers that touch it." width="100%"><br>Live view: fingers on a USB touch screen.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/images/usage/calibrate-98se.png" alt="Calibration screen: a red target near the top left corner and the instruction to touch and hold it." width="100%"><br>Calibration: touch each target as it appears.</td>
<td width="50%" valign="top"><img src="docs/images/usage/status-icon-xp.png" alt="Menu of the RDC WinHID status icon beside the clock: Touch pad, Touch screen, Settings, Calibrate and other entries." width="100%"><br>The status icon and its menu.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/images/usage/quick-save-98se.png" alt="Message above the clock on Windows 98 SE: the report was saved, with the name of the folder." width="100%"><br>Quick save on Windows 98 SE: click the message to open the folder.</td>
<td width="50%" valign="top"><img src="docs/images/usage/icon-in-use-xp.png" alt="The status icon beside the clock, enlarged: a green touch pad and a green screen." width="100%"><br>The status icon turns green while the touch pad (top) or the touch screen (bottom) is in use.</td>
</tr>
</table>

## Supported systems

* Windows 95, 98 (first edition and SE) and Me
* Windows NT 3.1, 3.5, 3.51 and 4.0
* Windows 2000, XP, Server 2003, Vista and 7, 32-bit and 64-bit

Windows 8 and later are not supported: they have their own support for touch pads and touch screens. Setup runs there, but leaves SMBus and I2C devices and USB touch screens to Windows.

## Supported devices

- **PS/2:** mice with wheel and five buttons, pointing sticks, and touch pads from Synaptics, ALPS, Elantech, Cypress, Sentelic and FocalTech (FocalTech not on Windows NT 3.1 to 4.0); keyboards on Windows NT 3.1 to 4.0. Touch screens of the Fujitsu Lifebook B series, the Hitachi FLORA-ie 55mi and the Panasonic CF-28, CF-29 and CF-72 on Windows Vista and 7
- **SMBus:** Synaptics (InterTouch) and ELAN touch pads, in laptops that connect the pad this way. On Windows 2000 to 7 an ELAN pad works as a PS/2 touch pad, unless you set `Smbus` to 2 (see `SETTINGS.TXT`)
- **HID over I2C** (built into many newer laptops): mice, touch pads, keyboards, touch screens and pens. Setup cannot find these devices on Windows 95 and NT 3.1 to 4.0, and not always on 98 and Me: tick them yourself. On Windows 2000, Device Manager must show an ACPI computer under "Computer", not "Standard PC"
- **Serial:** touch screens on a serial port, on Windows 95 and later. Setup cannot find them: tick "Serial touch screen" and choose the port
- **USB:** touch screens and pens that use the standard USB HID protocol, precision touch pads, and Xbox, Xbox 360, Xbox One and Series, DualShock 3 and Switch Pro game pads.

USB keyboards and mice are not covered here: use [rdc-usb-windows](https://github.com/Retro-Driver-Consortium/rdc-usb-windows).

## Requirements

USB touch screens, touch pads and game pads on Windows 95 and NT 3.1 to 4.0 need these first:

- [rdc-winwdm](https://github.com/Retro-Driver-Consortium/rdc-winwdm) 1.8 or later
- [rdc-usb-windows](https://github.com/Retro-Driver-Consortium/rdc-usb-windows) 0.2.2.0 or later

If Microsoft's USB supplement for Windows 95 is installed, Setup does not install these USB devices.

64-bit Windows Vista and later load these drivers only in test-signing mode. The `readme.txt` in the package shows how to turn it on. Keep it on as long as RDC WinHID is installed: without it your keyboard, touch pad or touch screen can stop working.

## Installation

1. Download the package from the [releases](https://github.com/Retro-Driver-Consortium/rdc-winhid/releases) and unzip all of it.
2. Read step 1 of its `readme.txt` for your Windows.
3. Run `SETUP.EXE` in the top folder. It starts the Setup for your Windows.
4. Tick the devices you want. Nothing is ticked the first time, and "Next >" stays grey until you tick something. On a later run, what is installed is ticked.
5. Restart when Setup asks.

To update from an earlier version, run the new Setup over it. You need not remove the old version first.

To uninstall, use Add/Remove Programs (Programs and Features on Vista and 7), or on Windows NT 3.1 to 3.51 "Uninstall RDC WinHID" in Program Manager. More: the [guides](docs/using/README.md).

## Known limitations

- **Xbox 360 game pads:** On Windows XP, Setup can set up a wired pad or the wireless receiver that has no driver, as an ordinary game controller without rumble or XInput. On Windows Vista and 7 it sets up Microsoft's wireless receiver, while Microsoft's wired pad already works with the driver in Windows.
- **USB touch screens with their maker's own protocol,** such as older eGalax, 3M MicroTouch and Elo screens: they do not work on Windows 95 and NT 3.1 to 4.0. On Windows 98, Me and 2000 to 7, Setup offers a driver for some of them under "USB touch panels and Wacom tablets". You select it yourself.
- **USB touch screens on Windows Me:** if the screen does not react after the first restart, unplug it and plug it in again, or restart once more.
- **HID over I2C:** the package does not support the I2C controller of every computer.

### To be fixed in later versions

**Setup**

- Windows 95 to Me: an I2C device that is not set up yet starts unticked where Setup cannot look for it. Tick it again.
- Windows 2000 to 7: on some computers you can tick an ELAN I2C touch screen only after the I2C controller is installed. Tick the controller, finish Setup, restart, and run Setup again.
- Windows 2000 to 7: if Setup reports that it could not copy a driver, it can still show the device as "Installed already" the next time. Run Setup again, or remove RDC WinHID and install it again.
- Windows 2000 to 7: if our driver does not start, Setup puts the earlier driver back. If it says that it could not, install the driver from the computer's maker again.
- Windows 95 to Me: if the power fails during Setup, do not use `/yes` (Setup without questions) for the next run. It could install a device you left out.
- Windows NT 3.1 to 4.0: do not switch the PC off while Setup updates RDC WinHID. If the power fails and the keyboard does not work afterwards, wait a minute at the logon screen, then switch off and on once more. If it still does not work, or Windows stops with a blue screen that names rdcps2.sys, start from a DOS disk and copy RDCPS2.SYS from the package's nt3-4 folder to System32\Drivers in the Windows folder (FAT disks only).

**Touch pads and pointing sticks**

- Windows 95 to Me: if transfer errors, which are rare, go on, an SMBus touch pad and its pointing stick can stop until you restart Windows.
- If a transfer error hits an SMBus touch pad while its pointing stick is being set up, the stick can stop until you restart Windows.
- On some USB and I2C touch pads with separate buttons, the left button gives a right click while a finger rests at the bottom right of the pad.

## The settings program

"RDC WinHID Settings" lists your input devices on the left. Each has its own pages, with a picture and an explanation for each setting, and most have a live page that shows the position, the touches and the buttons as you use the device. It also calibrates touch screens and saves a report. Most changes take effect at once; the window says when one needs a restart or the device plugged in again. After you change the direction of a touch screen, it asks if it is right, and puts the old one back after 15 seconds without an answer.

For a right click, tap or press the touch pad with two fingers. If the whole pad clicks when you press it (a clickpad), you can also press its bottom right corner. You can switch off each of the two.

The program is in the Start menu (in Program Manager on Windows NT 3.x). There is also an icon in Control Panel, except on 64-bit Windows and Windows NT 3.1 and 3.5.

The status icon beside the clock shows the device you used last, and is green while you use it. "Quick save" in its menu saves a report and shows where it is. Click that message to open the folder. On Windows NT 3.x, it only shows where the folder is.

## Architecture

![rdc-winhid architecture](docs/architecture.svg)

How the drivers, Setup and the settings program work together on each Windows: [Architecture](docs/architecture.md).

## Repository layout

| Folder | What is in it |
|---|---|
| `src/` | The drivers, Setup and the programs, with their tests |
| `tests/` | Test scripts that run inside virtual machines |
| `scripts/` | Scripts that build, check and package |
| `docs/` | User guides, architecture, how to build and test, roadmap, design notes, known issues, test records and where the code came from |
| `releases/` | The files of each release, with their SHA-256 checksums |

If you want to change the code, read `AGENTS.md` first.

## AI usage

This project is developed with substantial help from AI coding agents. Its developers direct the work and approve what goes in. [AGENTS.md](AGENTS.md)

## Credits

- **Yeo Kheng Meng**, co-developer. [@yeokm1](https://github.com/yeokm1)
- **Atakan Gesmeli**, co-developer. [@ages2001](https://github.com/ages2001)

## Licence

GNU General Public License, version 2 or later (GPL-2.0-or-later); the text is in `LICENSE`. Code from other projects keeps its own notices; `NOTICE.md` lists where each part came from.

These drivers are experimental, and so far mostly tested in emulators and on some real machines only. They may not work with every device and can make Windows unstable.
