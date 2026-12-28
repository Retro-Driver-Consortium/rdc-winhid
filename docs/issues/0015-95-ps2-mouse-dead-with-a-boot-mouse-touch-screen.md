# 0015 - Windows 95: the PS/2 mouse is dead while a USB touch screen that says it is a boot mouse is attached
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Closed, no change to the product: seen without any software of ours. The cause named below is inferred.

**Observed** (emulator readings only). Windows 95 OSR2 with an xHCI controller and
the simulated Panasonic CF-F3 touch screen (HID, interface 03/01/02: boot
subclass, mouse protocol) attached from power-on. No rdc-winwdm, no
rdc-usb-windows, no rdc-winhid, so nothing in Windows drives the controller or
the screen. The PS/2 mouse does nothing: 8 moves and 21 clicks sent, no mouse
message. The keyboard controller's command byte reads 0x61 (mouse port disabled,
its interrupt off) and no IRQ 12 is counted.

**Control.** The same guest and screen with the interface as 03/00/00, the only
change: command byte 0x43, IRQ 12 counted, moves and clicks arrive.

**Inferred, not proven.** The emulator's BIOS (SeaBIOS) takes the screen for its
USB mouse at power-on and serves the BIOS pointing-device calls from it, so that
the PS/2 port is never enabled when Windows sets up its mouse. SeaBIOS's source
was not read for this.

**With rdc-winhid installed** and the screen selected, the PS/2 mouse works:
RDCHID.VXD starts the PS/2 port itself. After a removal it is dead again, as
before the installation.

**A real machine.** The real CF-F3 screen is also 03/01/02. A BIOS with USB
legacy support could do the same with it; what it does depends on that BIOS.
Not tried on hardware.

**Test rule.** The 95 touch reading (`tests/guests/setup9x-readings/run_touch95.py`)
requires the PS/2 mouse to work while rdc-winhid is installed, and to be before
the installation and after the removal the same, works or dead. Its
`--plain-screen` run, with the screen as 03/00/00, requires it to work all
three times.
