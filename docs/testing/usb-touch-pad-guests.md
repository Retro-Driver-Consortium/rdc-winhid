<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# USB touch pad driver: guest readings

Record 0034. Every reading is an emulator reading: QEMU under TCG on the shared guest queue, Windows' own UHCI driver on `piix3-usb-uhci`, and a simulated precision touch pad (`src/wdm/usbpad/test/sim/rdcutpsim.py`) over usbredir with the test id 1209:000C. No real pad. Each is single, on a fresh overlay of its base image. The rig is the function-drivers `devnode` case, kept outside this repository: stage the package, plug the pad, wait, run `PADPROBE.EXE` for 60 s (`src/wdm/usbpad/test/guest/padprobe.c`), unplug. The pad plays its gestures again and again while the probe runs.

## What was read

`rdcutpad.sys` x86, SHA-256 `abacf7e980fc6bb48e77b18fc196e9ea165ef85fb52ff04cd0e5b5e11d3843c8`, an earlier build than the one with the later power, start and release changes; the built INF with the test id added as a model line.

## Observed

| System | Result |
|---|---|
| Windows 98 SE | Installed on plugging in. The USB node "USB Touch Pad (RDC)" and its HID child (mouhid.vxd) started, problem 0; the installed image equals the package's. The program got pointer motion, 9 left clicks, 4 right clicks (two-finger taps) and wheel steps both ways (15 up, 35 down); both nodes gone after the unplug. |
| Windows 2000 SP4 | Plugging in leaves the pad on Windows' own HID driver. After `PADINST.EXE` (UpdateDriverForPlugAndPlayDevices) the service `rdcutpad` ran and both nodes had problem 0. The program got pointer motion, 9 left clicks, 5 right clicks and wheel steps both ways (12 up, 28 down); both nodes gone after the unplug. |

Pointer motion was read as a sum to the right only: the probe returns the pointer to the middle after each move, and the pad's one-finger gesture goes right.

## Unplug and replug on Windows 98 SE

A later build, installed by Setup: `rdcutpad.sys` x86, SHA-256 `f0aa9351f32944871486ddc146373dc40d44bee4f31533f1b5199e0cb98ced43`, source head 72b11390. The same emulator, controller and simulated pad. One run for each time between unplugging and plugging in again, three rounds in each run, one tap after each plug.

| Pad out for | Result |
|---|---|
| 5 s | Every round: the pad on the same node with problem 0, one tap, one click. In rounds 1 and 3 the driver was not seen to have let go before the pad came back: the look ended 2.1 s after the unplug. |
| 20 s | Every round as above; The driver had let go in between. |
| 45 s | As for 20 s. |
| 135 s | As for 20 s. |

The driver let go of the pad 2.2 to 2.9 s after the unplug in the ten of twelve unplugs where this was read. A memory image after the last round shows the driver object, the driver's image at its address and one entry of the HID class for it unchanged, and with the pad out only the driver's own device object left. No window waited for the user. A build without its own device object lost the driver at a later plug (record 0034, section 3).

## Not read

Windows XP (two runs: one before the simulated pad reported every finger's lift, one stopped before it ended), Windows Me (stopped before it ended), XP x64, Server 2003, Vista and 7, the build with the later changes on any system, pinch zoom, three fingers, tap and drag, the pad's button, sleep and resume, shutdown, a replug on another system than 98 SE. The gestures' output is checked by the host test `src/core/usbpad/test`.
