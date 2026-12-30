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

## 8. HID game pads from the class stand-in

An ordinary USB HID game pad has no driver of this repository: on Windows 95
and NT 3.1 to 4.0 the HID minidriver of rdc-usb-windows takes it, under the
HID class stand-in of rdc-usb-function-drivers, which reads its reports and
gives their state up in a table. This section is the interface between that
stand-in and the readers here (`rdcuphpt.h`, `rdcupmrg.c`). Its test vectors,
`src/wdm/pad/test/host/hidpadv.h`, are carried unchanged by both
repositories. It is final: both sides have run together on Windows 95 and on
NT 4.0. What may change later and what may not is in section 8.10.

### 8.1 What a pad is

One top-level application collection of Generic Desktop usage 0x04 (joystick)
or 0x05 (game pad), of a device the stand-in hosts; several such collections
in one device are several pads, in descriptor order.

### 8.2 The table

A head and entries, every field 32 bits, little endian. Version 1 is 272
bytes: the head `Size`, `Version` = 1, `HeadSize` = 16, `EntrySize` = 64,
then 4 entries. An entry is `Present`, `Serial`, `Vid`, `Pid`, the `XP_JOY`
of `rdcupbr.h` (`Axes`, `NumButtons`, `X`, `Y`, `Z`, `R`, `U`, `V`, `Pov`,
`Buttons`) and two reserved words of zero. A reader takes only `Present` = 1
for a pad; an entry without one is all zero. `Serial` is not 0, new at every
admission, kept when a pad moves between entries, and unique until Windows
restarts (past 0xFFFFFFFF no pad is admitted).

- Axes run from 0 to 65535; an axis the pad has not reads 32768 with its bit
  clear. X and Y are always given.
- `Axes`: 1 Z, 2 R, 4 U, 8 V, 0x10 the pad has a hat or a direction pad (set
  for its whole life).
- `Pov` is WinMM's: hundredths of a degree clockwise from forward, 0 to
  35999 (right 9000, back 18000, left 27000), 0xFFFF centred or no hat.
- Button usage n is bit n-1, n from 1 to 32; `NumButtons` is the highest n
  declared, at most 32.

The stand-in's mapping: X, Y, Z; Rz as R; Slider as U; Dial as V; then Rx
and Ry into a free U or V; the simulation page's rudder as R where free, its
throttle as the first free of Z, U, V. Absolute fields alone; a value is held
to the logical range, signed or not, and scaled as (v - min) * 65535 /
(max - min), rounded down; a range with max not above min is passed over; of
two fields for one axis the first counts. Buttons are bits or arrays. A hat
switch of 4 or 8 positions (outside its range, centred) comes before the
direction pad usages 0x90 to 0x93 (opposite ones cancel). A report keeps the
controls of other report IDs; a field not wholly inside a short report keeps
its value.

Growth without a new version: fields appended to the entries or the head, and
more entries. Added bytes and the reserved words are zero until a later
definition (meant for buttons 33 to 64 and for capability flags, such as
force feedback). Output to a pad would be a new request. `Size` never exceeds
2048. Unknown bits are ignored.

A reader reads nothing without 16 bytes returned or supplied. It takes a table
only if `Version` = 1, 16 <= `HeadSize` <= `Size` <= 2048, `Size` is no more
than those bytes, `HeadSize` and `EntrySize` are multiples of 4, `EntrySize`
is at least 64 and, with payload = `Size` - `HeadSize`, payload %
`EntrySize` = 0 and payload / `EntrySize` >= 4 (by division: a product could
wrap). It reads its known prefix of the first 4 entries. Otherwise, as when
the open or the request fails, the state is not known, which is not the same
as empty. A change that breaks this is a new request and message, never a
changed version 1.

### 8.3 NT 3.1 to 4.0: the request

The stand-in's control device `\\.\RdcuHidClass` (rdc-usb-function-drivers
record 0023, section 13) answers IOCTL `0x00222304` (`FILE_DEVICE_UNKNOWN`,
function 0x8C1, buffered, any access). Input is ignored. An output under 16
bytes is refused (`STATUS_BUFFER_TOO_SMALL`); else the first min(output,
`Size`) bytes of a copy taken under the writer's lock are given, and that
count returned. With no pad the request succeeds with the entries zero. An
older stand-in refuses it. A reader opens with access 0, sharing read and
write, and passes 2048 bytes. Any program may ask, as any may call
`joyGetPosEx`: the table holds pads' state and IDs, no pointer, handle, path
or uninitialised byte, and a caller writes nothing.

### 8.4 Windows 95: the message

The system control message `0x70000838` to the VxD `RDCUPAD` (`Get_DDB`,
`Directed_Sys_Control`), ESI the table and EDX the bytes at ESI. The receiver
checks EDX before it reads, copies during the call, keeps no pointer and
preserves the registers. It is sent only from a WDM driver's thread or DPC
under `WINWDM.386` (a VMM thread or global event, never hardware interrupt
time), as `0x70000837` is; IRQL at most DISPATCH_LEVEL; the lookup and the
call are made under the writer's lock with no wait between, so the tables
arrive in order. The receiver is locked code and data, and never waits or
calls back. The message is sent at every change and once a second while a
pad is there, and with an empty table when the last one goes. A VxD starts
with no pads. No answer is expected, and an older VxD or none does nothing.
Either side may load first or be alone. `HIDCLASS.SYS` is not unloaded before
Windows exits.

### 8.5 Never two joysticks for one pad

The pad image with its own bridge marks its `HID_DEVICE_ATTRIBUTES`:
`Reserved[0]` = 0x4452, `Reserved[1]` = 0x5042 (bytes 10 to 13). The stand-in
makes no pad of any collection of a device whose answer has all four bytes,
with both its byte count and its `Size` covering them. A release whose DLL or
VxD reads the table has the marked image and places it with the reader; the
unmarked image of the earlier release comes only with readers that do not
ask. The bridge of sections 3 to 5 (its table, its request, message
`0x70000837`) is not changed.

### 8.6 Entries over a pad's life

A pad takes the lowest free entry at its device's start and keeps it until
stop, removal or unplug. With entries 0 to 3 taken it waits, and enters the
one that frees, the longest waiting first; a later, larger table still fills 0
to 3 first and moves a pad down with its `Serial`. Before its first report a
pad is centred with no buttons. A pad that says nothing keeps its last state.
After a failed read other than "device gone" it is centred with no buttons,
still present. At "device gone", stop and removal the entry is cleared and
the table sent, and no late report brings it back.

### 8.7 The readers' joystick numbers

This and section 8.8 are the readers' own and may change. One set of numbers
covers the pad image's table and the stand-in's. A pad keeps its number while
it lives; a new pad takes the lowest free number (a pad of the pad image its
slot's number where that is free); of pads first seen at once the pad image's
come first. So plugging a pad never moves another. A pad past the joysticks a
program reaches (2 on NT; on 95 as many as VJOYD gave the VxD, up to 4) moves
into a freed one, as in section 4.
This comes before any new pad is numbered, and a pad of a table that did not
come is not moved. Two pads of the pad image with the same IDs cannot be told
apart in its table, so where it moves one between its slots the number that
stays is that of the slot it moved to, as before.
Until a HID pad has been seen the pad image's table is shown as it is, so with
an older stand-in nothing changes. An entry of the stand-in's with the vendor
and product ID of a pad the pad image shows is that pad, and is passed over.

On NT each program has its own copy of the DLL, so a program started after an
unplug may number the pads differently from one that was already running.

### 8.8 What programs see

NT 3.1 and 3.50 (`joyGetPos`): X, Y, Z and buttons 1 to 4. NT 3.51 and 4.0:
all of it, the point of view only for a pad with one. 95: what VJOYD shows for
the joystick's settings; an absent axis reads centred. The `RdcUsbPad*`
settings are the pad image's and do not apply to these pads.

### 8.9 Setup

Setup on NT 3.1 to 4.0 asks the request of section 8.3, and on Windows 95 the
same through `WINWDM.386`'s gateway on `\\.\WDMKIT` (rdc-winwdm record 0029).
The pad part is found, and ticked, where a pad is shown; where the stand-in
answers and shows none, the part can be ticked by hand and starts unticked,
so that a pad plugged in later is served; where nothing answers, nothing
changes. A joystick driver the user has is not displaced.

### 8.10 What may change later and what may not

A reader that has been released cannot be changed, and it may meet any later
stand-in. These therefore stay as they are:

- the head and the entry of section 8.2: every offset, size and meaning
  given there, the ranges of the axes, the point of view and the numbering of
  buttons, and what `Present` and `Serial` mean;
- the rules by which a reader takes or refuses a table (section 8.2);
- the device name, the request code and its answers (section 8.3);
- the message number, its registers, the VxD's name and when a table is sent
  (section 8.4);
- the mark in the attributes of a minidriver that has a joystick path of its
  own (section 8.5);
- the test vectors' expected results, to which vectors may be added.

These may change without a new version:

- fields appended to the head or to the entries, and more entries;
- a meaning for a reserved word or an unused bit of `Axes`, where zero means
  what it means now;
- the stand-in's choice of which controls of a pad become which axes and
  buttons, the pads it takes and its limits;
- the readers' numbering, what programs see and what Setup does (sections 8.7
  to 8.9).

What cannot be done so gets a new request code and a new message number, and
the stand-in goes on serving version 1 to the readers that ask for it.
