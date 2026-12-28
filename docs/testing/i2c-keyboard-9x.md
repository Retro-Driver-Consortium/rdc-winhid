<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# I2C HID keyboard on Windows 98 SE and Me

Emulator readings (QEMU `i2c-hid` kind `kbd` behind `dw-i2c-pci`, polled, no
GPIO interrupt), RDCHID.VXD beside PLAT.VXD, installed by hand. The
keyboard under test is bound to the display device's input; a PS/2
keyboard stays in the machine. One run per system.

| Reading | 98 SE | Me |
|---|---|---|
| Letters, digits, Shift in Notepad, saved with Alt+F, S | read | read (typed; save seen on screen only) |
| Caps Lock from the I2C keyboard, its light following | read | read |
| Alt+Enter to a full-screen DOS box, typing there | read | read |
| PS/2 keyboard typing in the same session | read | read |
| A held key repeats | not read: failed with the first build, fix not yet read in a guest | not read |
| Ctrl+Alt+Del from the I2C keyboard | nothing opened; the PS/2 control is not read | not read |

The first build released a held key after three idle reads: a polled
keyboard answers FFFFh when it has no report. A host check covers it.
