<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# USB game pad driver from this repository's build: guest readings

Record 0020. Every reading is an emulator reading: QEMU 11.1 under TCG on the shared guest queue, Windows' own UHCI driver on `piix3-usb-uhci`, and a simulated pad (`src/wdm/pad/test/sim/rdcupdem.py`) over usbredir. No real pad. Each is single, on a fresh overlay of its base image. The rig is the function-drivers `devnode` case (stage the INF, plug the device, wait for the node to start, read the tree, unplug), kept outside this repository, with the simulator joined to QEMU at the plug and, on 98 SE, a settle, a registry read and `JOYTEST.EXE` added to its guest leg.

## What was read

The package is this repository's `src/wdm/pad/build.py` output: `rdcupad.sys` x86, SHA-256 `a34063a26a76c88694de858bfb00404cac814e195792160a4bfc4fd8bb19c037`; the stamped INFs `rdcupad9.inf` `d7b480a07fd70ce06ffbf7e57eab041cdfc257c606cc8032ebd858d2740b349f`, `rdcupad2.inf` `c831707375dfce75c87e003479fd9df46c2c530618d938822587d1bf5296b6e7`, and the x86 `rdcupadx.inf` `a151d71514e862ce0cbcca98cc0d2fc6757bca2790d2dff9f731a452d05e4974`; `JOYTEST.EXE` `c5dddd2ac46356b3238d590f44c65d6715c36f8a0efb984322572b5d44b0b07f`. The image equals the function-drivers build of the same sources outside the version resource, the checksum and the link time stamp. The first Windows 2000 bind reading used an earlier build of the same sources (`rdcupad.sys` `e05a677fd977ace3b319992430c333877de9b111fd0d2b316568d0bbdb3e9b38`) and the same `rdcupad2.inf`; the Windows 2000 JOYTEST reading used the build above.

## Observed

| System | Package | Result |
|---|---|---|
| Windows 98 SE | `rdcupad9.inf`, simulated Xbox One pad (`045E:02EA`) | Installed with the installation disc's WIN98 folder offered to the copy dialogs. After 60 s of settling with no dialog open (the screen was kept: desktop only, the poller idle) the tree read: the node `USB\VID_045E&PID_02EA\SIM0001` "Game Pad (RDC)", problem 0, status `19886ACE` (driver loaded and started); its driver key `HIDClass\0000` has `NTMPDriver=rdcupad.sys`; the HID child "HID-compliant game controller" problem 0, status `39886ACE` (started), served by `joyhid.vxd`. `JOYTEST` (WinMM `joyGetPosEx`, 60 s) PASS: one id, 11 of 11 buttons, X, Y, Z, R and U at both ends, the four POV directions and centre. Both nodes were gone after the unplug. The rig's own `started` line reads FAIL because it takes its snapshot when the node first appears, before the first-time install of the HID child has closed: the USB node already read `19886ACE`, while the HID child, still installing `joyhid.vxd`, read `398062A4` (no loaded or started bit yet); the settled read above is the criterion. |
| Windows XP SP3 (x86) | x86 `rdcupadx.inf`, same pad | The node "Game Pad (RDC)" status `0180600A` and its HID child started, problem 0, service `rdcupad` state 4 RUNNING; both nodes gone after the unplug. After a 60 s settle `JOYTEST` (WinMM `joyGetPosEx`, 60 s, three runs on this build) PASS each time: one id ("Microsoft PC-joystick driver"), 11 of 11 buttons, X, Y, Z, R and U at both ends, the four POV directions and centre. |
| Windows XP SP3 (x86) | `rdcupad2.inf` alone, simulated Xbox 360 pad (`2DC8:3106`) | The node `USB\VID_2DC8&PID_3106\SIM0001` "Xbox 360-protocol pad - SIMULATED" is present with problem 1 (no driver) and no `rdcupad` service: the INF's decorated models leave the pad to Windows. |
| Windows XP SP3 (x86) | control: a copy of `rdcupad2.inf` whose `[Manufacturer]` line is `%Provider%=Models`, same 360 pad | The node binds "Game Pad (RDC)", problem 0, started, with its HID child, service `rdcupad` RUNNING, both gone after the unplug: the same device and rig do bind an INF that has no decorated sections. |
| Windows 2000 SP4 | `rdcupad2.inf` | "Game Pad (RDC)" bound, service `rdcupad` RUNNING, both nodes problem 0, both gone after the unplug: Windows 2000 reads the undecorated models. `JOYTEST` (same settle, 60 s) PASS: one id named "Game Pad (RDC)", 11 of 11 buttons, X, Y, Z, U and V at both ends, the four POV directions and centre. |
| Windows XP SP3 (x86) | x86 `rdcupadx.inf`, same pad, one replug | After the first plug and its `JOYTEST` PASS the pad was unplugged and plugged again (a second simulator on a fresh port): the node and its HID child came back, both problem 0, status `0180600A` and `0180200A`, and `JOYTEST` (60 s) PASS again: one id, 11 of 11 buttons, X, Y, Z, R and U at both ends, the four POV directions and centre. |

## Later readings

Single runs on the same rig, rdcupad.sys x86
`2977b776f68cde187f952db4c7fa78ad9ef127f9aa0dd833b27a687c13da3dcd` and
amd64 `fffcb5897be9e6b5b61df7ac2fc3b12073557c5291d9bf019e6a324fe968b94e`.
On every row the installed image compared equal to the package, JOYTEST
passed after the plug and again after an unplug and a second plug, and
the nodes were gone after the unplug and back after the plug.

| System | Simulated pad |
|---|---|
| Windows 98 SE | Xbox One (`045E:02EA`) |
| Windows 98 SE | wired 360-protocol (`2DC8:3106`) |
| Windows ME | Xbox One |
| Windows ME | wired 360-protocol |
| Windows 2000 SP4 | wired 360-protocol |
| Windows XP x64 | Xbox One |

## The original Xbox pad, the DualShock 3 and the Switch Pro Controller

One start per system with the simulated pads one after the other: an original
Xbox pad, a DualShock 3 and a Switch Pro Controller. Single emulator readings;
the drivers were bound by their INFs, not by Setup.

| System | Result |
|---|---|
| Windows 98 SE, Windows ME, Windows 2000 SP4 | All three passed JOYTEST; the DualShock 3 got its start request and its lamps, the Switch pad its start sequence |
| Windows XP SP3 (x86) | The original Xbox pad passed. The other two are HID devices: Windows gave them to its own driver before the unsigned test INF, so they are not read there |

## Through this repository's Setup on Windows 98

Rig `tests/guests/setup9x-readings/run_pad9x.py`: Setup installs, Windows
restarts, the simulated wired 360-protocol pad (`2DC8:3106`) is plugged in,
unplugged and plugged in again, and JOYTEST runs after each plug. Single
emulator readings.

| System | Result |
|---|---|
| Windows 98 First Edition | JOYTEST PASS three times: 13 of 13 buttons, the hat, X, Y, Z and R at both ends |
| Windows 98 SE | JOYTEST PASS three times: 11 of 11 buttons, the hat, five axes |

`joyhid.vxd` of First Edition tells programs of a fifth axis and never reads
it: in an earlier reading U stood still. The driver therefore always gives
that Windows the layout with four axes, where the triggers are buttons.

Both readings found a fault in the removal. Windows had bound the pad itself
after Setup ran, so Setup had no record of the device and left its node on the
deleted driver.

A second First Edition reading with the corrected removal passed to the end:
the same three JOYTEST passes, and after the removal and a restart the pad,
plugged in again, came up as a "USB Composite Device" without our driver. The
same whole reading passed once on 98 SE. Both base images had `HIDCLASS.SYS`
and `HIDPARSE.SYS` before.

## Not read

The DualShock 3 and the Switch Pro Controller on Windows XP and later.

A replug of the Xbox One pad on Windows 2000, the receiver, a real pad. The function-drivers readings of the same sources (its `docs/testing/game-pad-driver-guests.md`) cover the receiver on 98 SE, ME and 2000.
