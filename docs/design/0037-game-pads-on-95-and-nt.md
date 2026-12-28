<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0037: USB game pads on Windows 95 and Windows NT 3.1 to 4.0

Status: Proposed

Roadmap task 8.4 and the NT 3.x part of task 8.15. It builds on record 0020
and leaves that driver's images for Windows 98 SE and later unchanged.

## 1. What a program uses there

A program reads a game controller on these systems through WinMM
(`joyGetPosEx`; NT 3.1 and 3.50 have `joyGetPos` alone). The pad driver
under rdc-winwdm cannot reach WinMM by itself: the HID class stand-in
starts a game pad's minidriver and takes no report from it
(rdc-usb-function-drivers record 0023). Each system has its own way in.

- **Windows NT 3.1, 3.50, 3.51 and 4.0.** WinMM opens the installable driver
  named `joystick` (`Drivers32`), once for each of two devices (the second
  `DRV_OPEN` parameter is the device number), and sends it
  `JDD_GETNUMDEVS`, `JDD_GETDEVCAPS`, `JDD_GETPOS`, `JDD_SETCALIBRATION`
  and, from NT 3.51, `JDD_GETPOSEX` and `JDD_CONFIGCHANGED` (the Windows
  NT 4.0 DDK's `mmddk.h`; the calls were also read as data in the retail
  `WINMM.DLL` of NT 3.1 and 4.0, and the exports and the driver name in
  those of 3.50 and 3.51). The driver is a user mode DLL. So NT 3.x does
  have a joystick interface a program can use, the same one as NT 4.0.
  WinMM serves two devices there.
- **Windows 95.** WinMM's joystick driver is `msjstick.drv` over
  `VJOYD.VXD`. VJOYD takes a mini-driver VxD named by the `OEMCallout` of
  the configured joystick; on `SYS_DYNAMIC_DEVICE_INIT` the VxD calls
  `VJOYD_Register_Device_Driver` with a poll, a configuration, a
  capabilities and an identifier routine (the Windows 95 DDK's `VJOYD.H`,
  `VJOYD.INC` and `MSJSTICK` sample; nothing is copied).

`msjstick.drv` is not replaced, and on NT a `joystick` entry that names
another driver is not overwritten.

## 2. One pad core

The pad's protocols, options and axis, hat and button synthesis stay in the
files of record 0020. `rdcupbrc.c` (portable C) takes the report
`XpBuildReport` makes, with the Windows 98 SE usages, and reads it as
Windows 98 SE's HID joystick driver does: X, Y, Z as X, Y, Z; Rz as R;
Slider as U; Dial as V; the hat as the point of view; axes over 0 to 65535.
A program so sees the same pad on 95 and NT as on 98 SE, and the settings of
`docs/using/game-pad-driver.md` mean the same.

It also keeps a table of four slots (`rdcupbr.h`). A connected pad takes the
lowest free slot and keeps it until it goes, but for the move of section 4
from a slot no program reaches; a receiver's empty channel takes none. The slot is the joystick number.

## 3. The legacy bridge image

`src/wdm/pad/build.py legacy` builds `legacy/rdcupad.sys` from the same
sources with `XP_WITH_BRIDGE`, x86 and WDM 1.0 only. It is the image for the
hosted route on Windows 95 and NT 3.1 to 4.0. On each change of a pad it
writes the table. The images of record 0020 are built without `XP_WITH_BRIDGE`.

- **NT:** a control device `\\.\RdcUsbPad`, there while a pad's device
  exists, answers one buffered request, `IOCTL_RDCUPAD_BRIDGE`, with the
  table. It takes no input and changes nothing.
- **95:** the table is in the memory of the VJOYD mini-driver
  `RDCUPAD.VXD`, which the image finds with the VMM's `Get_DDB` at each
  write, so a VxD that VJOYD has unloaded is not written to.

On NT the image hands the whole Plug and Play start to a system thread of
its own and waits for it (`BrStart` in `rdcupbrk.c`). Under `WDMHOST.SYS` the
start arrives with a quarter of the thread's 8 KB kernel stack used. On
NT 3.51 what is left ran out twice (a triple fault): first in the transfers
the minidriver submits, then, with only those on a thread of their own, in the
HID class stand-in, which reads the report descriptor on the host's thread
while the pad's first transfers complete in a DPC on the same stack. What the
host and the stand-in use of that stack is rdc-winwdm's and
rdc-usb-function-drivers' to look at.

## 4. NT: RDCUPJOY.DLL

The joystick driver: a DLL for subsystem 3.10 with no C runtime, importing
`kernel32` and `winmm` alone. It opens the control device for each request
and closes it again, so that it holds no handle across an unplug. A slot
with no pad answers `JOYERR_UNPLUGGED`. The two joysticks WinMM reaches are
slots 0 and 1; when one of those frees, a pad from a later slot moves into
it, so a third pad is not lost when the first goes, and a pad a program
already reads does not move. Without
`JOY_RETURNPOVCTS` a diagonal on the hat is given as forward or backward.
`dwButtonNumber` is the lowest button down, as `msjstick`'s is. Calibration
messages are accepted and ignored: the pad's axes are already scaled. The device's name is the
driver's, `Game Pad (RDC)`.

## 5. Windows 95: RDCUPAD.VXD

A dynamically loaded VxD (`src/vxd/pad95`), the VJOYD mini-driver named by
the joystick's `OEMCallout`. It registers the poll, capabilities, joystick
id and configuration routines with VJOYD. It touches no hardware.

- **The table.** The pad image calls `XpBr95Send` (`rdcupv95.c`) at every
  change, and once a second while a pad's device exists, so that a VxD which
  VJOYD loaded after the pad arrived sees an idle pad. The call looks the VxD
  up by its name (`Get_DDB`) and sends it a private system control message;
  the VxD copies the table. No pointer is kept on either side, so either can
  go at any time. The image does this only where the ring 0 code selector is
  that of the Windows 9x VMM.
- **Two pads.** The k-th joystick id VJOYD gives the VxD shows slot k.
  Joysticks 1 to 4 all name the VxD: VJOYD then asks its devnode for no
  resources.
  A program that asks for the buttons alone gets the button number from
  VJOYD itself, which knows buttons 1 to 4; a mini-driver cannot give it one.
- **Interrupt time.** A program may poll from a timer callback. The VxD's
  code and data are locked, the table is read and written with interrupts
  off, and the poll calls no service.
- **Unplug.** A slot without a pad fails the poll; the program sees the
  joystick unplugged.
- **Ranges.** VJOYD takes an axis without calibration to run from 0 to 655,
  so the VxD gives that range. The Control Panel needs no calibration, and a
  calibration records the same range.
- **Loading.** A root device of its own has VJOYD as its driver, as
  `msjstick`'s INF does, without a port resource, so that no gameport is
  needed. `vjoyd.vxd`, `msjstick.drv` and `joy.cpl` come from Windows.

## 6. Tests

Host: the mapping and the slot table with altered copies, and the DLL's
message handling against a stated table. Guest: the pad simulator of record
0020 over usbredir, `JOYTEST`, on the hosted rig. A system not read is said
not to be read.

## 7. What Setup and others need

Setup on NT 3.1 to 4.0 (record 0011, section 7.6.9) treats the pad driver as a
second row of its table of hosted drivers, beside `RDCTOUCH.SYS`: the image in
`system32\drivers`, the `Services\WDMHOST\Drivers\RDCUPAD` entry
(`ImagePath`, `HardwareIds`, `Start`, and `AddReg\<id>\Class` for the pads
that are HID devices, so that a host that starts early does not give them to
the generic driver first), the DLL in `system32`, and
`joystick=rdcupjoy.dll` under `Drivers32` when no other joystick driver is
named. It needs rdc-winwdm 1.7 or later and the USB drivers of
rdc-usb-windows. Setup itself runs rdc-winwdm's `HOSTCTL` where the driver
host is not registered or does not start early. No change is asked of
rdc-winwdm.

In guests on NT 3.1 to 4.0 the DLL could not be deleted after a restart
while `Drivers32` still named it, with no program running that uses a
joystick: something Windows starts at the logon holds it. So a removal takes
the name before its restart, with the entry's `Start`, and the file after it.
An upgrade with the same DLL changes nothing there. One with another
DLL would meet the same lock, so Setup has two names for it,
`RDCUPJOY.DLL` and `RDCUPJOB.DLL`: the new one is placed under the name
that `joystick=` does not give, and the line is turned to it. Windows
loads it at its next start; until then the earlier one serves. The
earlier file stays and is removed with the pads. A further upgrade
before that start would find the other file still held.
The 0.0.1.0 release has only the first name.

The settings. A hosted driver has no device key a user can find on these
systems, so on NT the bridge image reads the values of
`docs/using/game-pad-driver.md` from the entry's `Parameters` subkey
(`BrSavePath`, `XpBrSettings` in `rdcupbrk.c`), where Setup writes the
missing ones at their defaults. One set serves all pads.

The IDs are those of `rdcupad9.inf`: the driver serves every family on these
systems, as on Windows 98 SE.
