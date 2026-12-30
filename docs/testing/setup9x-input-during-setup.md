# The built-in keyboard and pad while Setup runs on 95, 98 and Me
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

Emulator readings, one run of each row. QEMU with its Synaptics PS/2 pad
model, keys through the PS/2 keyboard, the pad moved without pause while Setup
installed and again at its restart question. The pointer is judged by screen
pictures, the keyboard by the restart question's choice moving, and port 64h
was sampled during the installations. "Keyboard works" means that a key moved
that choice; typing while Setup installed was not judged.

The SMBus machine is the `pc` board with an ICH9 SMBus function added by a test
build of QEMU, the PS/2 model naming an InterTouch companion and the RMI4 SMBus
model at 2Ch. The two models are not coupled: the PS/2 one does not fall silent
by itself when the SMBus one is taken, and nothing of an embedded controller or
a TrackPoint behind the pad was played.

The fixed kit is release 0.0.1.0 with `SETUP.EXE` and `RDCHDI.EXE` of the
folder built from the change. The 98 and Me rows of the fixed kit were read
before 95 took the same job flag, which did not change their code, and before
the changes to when a run asks for a restart, which these rows do not cover.

| Guest | Kit | During the installation and at the restart question | After the restart | Removal | After its restart |
|---|---|---|---|---|---|
| 98 SE, PS/2 | 0.0.1.0 | Pointer gone, keyboard works | Both work | Not read | Not read |
| 98 SE, PS/2 | Fixed | Both work | Both work | Pad works during it and at the question | Windows' driver moves the pointer |
| 98 SE, SMBus | 0.0.1.0 | Pointer gone, keyboard works | Pad works over SMBus | Not read | Not read |
| 98 SE, SMBus | Fixed | Both work | Pad works over SMBus | Pad works during it and at the question | Windows' driver moves the pointer |
| Me, PS/2 | 0.0.1.0 | Pointer gone, keyboard works | Not read | Not read | Not read |
| Me, PS/2 | Fixed | Both work | Pointer works | Run through | Windows' driver moves the pointer |
| 95 retail, PS/2 | 0.0.1.0 | Pointer gone, keyboard works | Not read | Not read | Not read |
| 95 retail, PS/2 | Fixed | Pad works | Pointer works | Pad works at the question | Windows' driver moves the pointer |

Port 64h read 1Ch in every sample of the installations: no sample showed a byte
waiting in the output buffer. On 98 SE the mouse's `LogConfig` under its Enum key was the same
after the restart with both kits.

Not read: a removal that binds a saved SMBus driver again (the SMBus
controller of these guests had none), the upgrade over 0.0.1.0, a Setup that
fails after the bind, Windows 95 OSR2, an SMBus pad on 95, and real hardware.
