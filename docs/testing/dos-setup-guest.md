<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# DOS-line Setup: guest readings

Single emulator readings of `RDCHINST`, `RDCHUNIN` and `RDCHWIN` (record 0010
section 6), one per leg of the [rig](../../tests/guests/setup-readings/README.md).
The SHA-256 values of the kit begin with 97f7e80d (RDCHINST.EXE), c7901170
(RDCHUNIN.EXE), 3a2621e7 (SETUP.EXE), a592e776 (RDCHWIN.EXE), 017ff7e1
(RDCHDRV.SYS), de6f6c04 (RDCHCORE.BIN), 39f1d9f5 (RDCHID.386), b2e286bd
(RDCMOU.DRV), ae39cedf (RDCMO12.DRV), and for the platform pair ef8b810e
(PLATDRV.SYS), 1133d5ca (PLATCORE.BIN) and 84e58f67 (PLAT.386). The legs marked
(before) ran the same drivers with the Setup before the choice by device kind.
The two legs marked (Keyboards row) ran when that row could still be selected
on DOS. It cannot now: the I2C driver serves pointers and touch only. The rig's
`kinds-i2c` and `stops-kinds` add and take out the I2C part by touch pads
instead and have not been read in that form.
The pointing device is the emulator's PS/2 mouse. The legs that need an I2C
controller also have an I2C touch pad, whose input is not read.

| Leg | Observed |
| --- | --- |
| MS-DOS 6.22, FreeDOS 1.4 | A PS/2 device selects touch pads and mice. Preview, install, a repeated install that changes nothing, the resident after a restart, an upgrade into the second directory and its resident, removal with every other file byte for byte as before. The file system was whole after each step; SCANDISK agreed on MS-DOS (FreeDOS has none, so only the rig's reader looked). |
| Windows 3.0 real and standard; (before) 3.0 and 3.1 enhanced, 3.1 standard, Windows for Workgroups 3.11 enhanced | The mode, `RDCMOU.DRV` as the mouse module, pointer and button, the group once, removal and `SYSTEM.INI` byte for byte. On 3.1 enhanced the removal ran from the group's Uninstall item. |
| Windows 2.03 | Setup lays the driver out and gives 4; Windows Setup takes it from `C:\RDCHID` by "Other", the pointer moves, `/VERIFY` answers in every state, and after Windows Setup put the earlier mouse back the removal finishes. |
| Menu at DOS | Touch pads turned off with a digit, Enter, consent: the record has mice alone and touch pads as declined, the startup line has `/NOTP`, the driver is resident with it. |
| Changed choice, Windows 3.1 enhanced | `/DROP:TOUCHPAD` writes `/NOTP`; `/ADD:TOUCHPAD` brings the startup file and `SYSTEM.INI` back byte for byte; the dialog of `SETUP.EXE` leaves touch pads out again, Windows closes, RDCHINST asks once and restarts. The pointer moves after each change. |
| (Keyboards row) Keyboards alone and back, Windows 3.1 enhanced with an I2C controller | To Keyboards alone: the I2C files and line, `/NOPS2`, `SYSTEM.INI` byte for byte the original, both residents loaded, Windows with its own mouse driver and a moving pointer. Back: the I2C files gone, `RDCMOU.DRV` bound, the pointer moving. |
| (before) Windows 1.04 | A mouse chosen in Windows Setup refuses the tree and changes nothing. After Windows Setup without a mouse the driver is linked, no other module changes and the pointer moves; removal gives the files back byte for byte and Windows starts without a pointer as before. |
| Power cuts, Windows 1.04 | Six of eight installs and removals were cut. Each time the linked pair was whole, Windows started, with a pointer when the driver was linked, and the next run finished. |
| (Keyboards row) Power cuts while the kinds change, Windows 3.1 enhanced | Six of eight changes between the pointer kinds and Keyboards alone were cut. Each time the startup files named only files that were there, Windows started with a moving pointer, and the next run finished with the lines of its kinds and nothing temporary. |
| (before) Power cuts, Windows 3.1 enhanced | Six of eight installs and removals were cut within their writing time. After each cut the startup files named only files that were there, Windows started with its pointer, the next run finished and left nothing temporary. |

## What a cut leaves in the file system

DOS gives a file its clusters before the folder names them and writes the
two copies of its table one after the other. Five of the six cuts left one
cluster in no file; in an earlier run one left a table sector written in one
copy only.
Setup does not clear such a cluster, SCANDISK does. No later step added to it.

## A fault these readings found

A removal was cut before it reached `WIN.INI`, and Windows wrote that file
when it was started before the next run. The undo then found a file that was
neither the original nor saved, and every later run ended with exit 2. The
undo now leaves a file the stopped run had not replaced as it is. The host
suite runs this case at every stop of an install and a removal; the cuts of
the guest leg fall at measured times and need not meet it again. The other
rules of the undo, for files the user made, changed or moved after a stop,
have host tests only.

The menu leg found that a question was not on the screen until its key was
pressed: the earlier legs had all run without questions. The dialog leg found
the buttons of `SETUP.EXE` below the edge of a 640 by 480 screen. Both are
fixed in the kit named above.

## Not read

- Input of an I2C device through this Setup, and `/ADD:TOUCHPAD` beside a PS/2
  pointing device.
- The replacement of another product's mouse driver, which has host tests only.
- `SETUP.EXE` on a screen of 640 by 350, for which its dialog is laid out.
