<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Game pads on Windows NT 3.1 to 4.0 and Windows 95: guest readings

Record 0037. Every reading is an emulator reading (QEMU under TCG on the
shared guest queue) with no real pad. Each is on a fresh overlay of its base
image.

## Windows NT 3.1 to 4.0

Rig `tests/guests/pad-nt-readings`: the released
rdc-winwdm 1.7 and rdc-usb-windows 0.2.1.0, the legacy bridge image of `rdcupad.sys`, `RDCUPJOY.DLL` as WinMM's
`joystick` driver, and the simulated wired Xbox 360-protocol pad on
`qemu-xhci`. Setup was not used: the rig wrote the keys of record 0037,
section 7, and started the host after the logon. `JOYPROBE.EXE` read
joysticks 1 and 2 for 60 s.

| System | Result |
|---|---|
| NT 4.0, NT 3.51 | Joystick 1 is "Game Pad (RDC)", 11 buttons seen through `joyGetPosEx`, the four directions and centre of the point of view, X, Y, Z, R and U at both ends; joystick 2 is unplugged (error 167) |
| NT 3.50, NT 3.1 | Joystick 1 is "Game Pad (RDC)"; `joyGetPos` gives X, Y and Z at both ends and the first four buttons (these systems have no `joyGetPosEx`); joystick 2 is unplugged |

All six readings (NT 3.51 three times) passed; NT 3.1's drive
is NTFS, those of 3.5, 3.51 and 4.0 are FAT. The driver was the image before it
read its settings from the `Parameters` key.

NT 3.51's `joyGetDevCaps` (ANSI) gives the old capability fields alone and
fills what a caller asks for past them from its own stack; a program built
for NT 3.51's headers asks for the old fields.

### Through Setup

Rig `run_padsetup.py`: Setup installs, upgrades to a kit with another driver
image and removes, with the simulated pad there in the two starts between.
Every drive is NTFS. Single emulator readings.

| System | rdc-winwdm | Install, pad, upgrade, pad |
|---|---|---|
| NT 3.1, NT 3.50, NT 3.51 | 1.7 | Passed |
| NT 3.51, NT 4.0 | a test build of 1.8 | Passed |

With the 1.8 build no `HOSTCTL` command was typed. With 1.7 on NT 3.1 to 3.51
Setup first installed everything but the pads and named the command; after
`HOSTCTL host register`, a restart and one more run of Setup to finish the
first, Setup installed the pads.

These rows speak for the driver, its entry, the DLL and the pad. On NT 3.1,
3.50 and 3.51 every run of Setup that installs or upgrades also said "Not
done" for the Program Manager group's three items and for the status program's
item in Startup, and they were not made: that was a fault of Setup, not read as
passed here. On NT 4.0 nothing was left.

With that fault corrected, one more reading each on NT 3.1, 3.50 and 3.51 asked
Program Manager itself. On a first installation Setup puts its helper into
Startup and still names the four items as "Not done"; at the next logon the
helper makes them and says so in a box that waits for OK. Then the group has
Settings, Read Me and Uninstall, Startup has the status program, and its
helper runs. After the removal the group and the Startup item are gone. The
pad, the upgrade and the removal passed in the same readings.

More single readings with the 1.8 build. NT 3.51 and NT 4.0 on FAT passed the
same way, removal included. With the host's early start switched off by hand
on NT 3.1 and NT 4.0, Setup's plan named `HOSTCTL early on`, Setup ran it, and
the pad was read after the restart; the removal left the host as it was,
because the drivers of rdc-usb-windows are in it too. That Setup takes the
early start back when no other driver uses the host was not read. With the
host unregistered by hand on NT 3.51, Setup left the pads out, named the
command to run and wrote nothing of them: the installed kit has no folder to
register the host from.

A power cut 9 s (NT 4.0) and 16 s (NT 3.51) into Setup, with the 1.8 build:
the next run undid or finished what was there, the one after it ended with
the pads installed, and the pad was read after the restart.

The removal did not finish in the first readings: `RDCUPJOY.DLL` could not be
deleted after the restart while `Drivers32` still named it. Setup now takes
the name first. With that, NT 3.1 and 3.50 (1.7) and NT 3.51 and 4.0 (1.8)
passed once each from the installation to the end of the removal, with nothing
of the pads left; the Program Manager items of NT 3.x are again not part of it.

### Two resets on NT 3.51, solved

In two of three readings of an early build of the bridge image, NT 3.51
reset (a triple fault) about 0.2 s after the host added the pad's device:
the kernel stack was used up, because the transfers of the pad's start ran
deep in the host's own calls. The image then started the pad on a thread of
its own, and readings with rdc-winwdm 1.7 passed.

With a test build of rdc-winwdm 1.8 it reset again, in three of four starts.
The dump showed the stack at its end once more, this time in the HID class
driver's part of the start with the pad's transfers completing on top. Now
the whole start has a thread of its own (record 0037, section 3): five
starts with the 1.8 build and two with 1.7 passed.

## Windows 95

Rig `tests/guests/pad95-readings`, the test build of `RDCUPAD.VXD` that
reports one fixed position, with no USB. On Windows 95 RTM and OSR2, VJOYD
loaded the mini-driver on a root device with no game port: joystick 1 read
the fixed position with ten buttons and six axes, joystick 2 had no pad, the
settings were on the device's key and the Control Panel's joystick page
opened.

### The pad over USB, through Setup

Rig `run_padsetup95.py` of the same folder: rdc-winwdm 1.7, the drivers of
rdc-usb-windows 0.2.1.0 installed by a test build of the 0.2.2.0 installer,
this repository's Setup, and the simulated wired 360-protocol pad
(`2DC8:3106`) on `qemu-xhci`. One emulator reading each on OSR2 and on the
first release: after the restart JOYPROBE saw 11 of 11 buttons, the hat,
five axes at both ends and no read error; joystick 2 was unplugged. Setup
asked Windows for its joystick files, and `/yes` named them as missing.

With the signed rdc-usb-windows 0.2.2.0 package the whole reading passed once
each on OSR2 and the first release: the pad after the restart and after a
second plug, the removal, and one more plug after it.

With the released 0.2.1.0 installer no pad was read: it puts `HIDCLASS.SYS` in
`SYSTEM32\DRIVERS`, and `WINWDM.386` reads libraries only from its own folder.
After an unplug and a second plug the pad was read again, and Setup's removal
took its files and settings away. The pad's node still named the deleted
driver after it, as on Windows 98: that removal had no part yet for devices
Windows binds later.

With that part in, one more reading each on OSR2 and the first release passed
to the end: after the removal and a restart the pad was plugged in again, and
no driver key named `rdcupad.sys`. On the first release Windows had kept its
own copy of our INF, `INF\OEM1.INF`, while the pad was in use; the removal
took it. OSR2 made no copy.

On the first release Windows does not look in `INF\OTHER` by itself: its New
Hardware Found box had to be told the folder.

## Not read on either

A real pad, an unplug and replug, two pads, the wireless receiver, and the
new pad families on these systems.
