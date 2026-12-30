# An SMBus touch pad after a removal on 95, 98 SE and Me
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

Emulator readings for
[issue 0017](../issues/0017-9x-smbus-pad-not-set-up-again.md), one run of each
row. QEMU's `pc` board with an ICH9 SMBus function at 00:1f.3 added by a test
build, a PS/2 pad model that names an SMBus side, and the RMI4 SMBus model with
a TrackPoint behind it. Every start is a cold one, and Setup ran with `/yes`,
except in the last row. Windows' New Hardware wizards had been answered and the
controller had no driver before the first installation.

The controller's key under `Enum` was exported before and after each run of
Setup and at each start. "Served" is the settings program's report, "SMBus RMI4
(RDCHID.VXD) - Served".

| Guest | Steps | Release 0.0.1.0 | With the change |
|---|---|---|---|
| 98 SE | Install, remove, install | The key has no name and no class after the removal; the second installation says "not-present" (read with a later build in place of 0.0.1.0 for that installation) | Name and class are there, no wizard at two starts, served again |
| Me | The same | The same, "not-present" | The same, served again |
| 95 OSR2 | The same | The same, "not-present" | The same, served again |
| 98 SE | 0.0.1.0 installed and removed, then install | | Served |
| 98 SE | 0.0.1.0, installed over, remove, install | | Served after each installation |
| 98 SE, a controller bound before by an INF without a loader, made for this | Install, remove | The job for that INF says "not-present"; the controller has no driver | Bound again to that INF and section |

With an earlier build that had the fault, on the controller as the removal
left it:

- A `DeviceDesc` alone put back: "not-present". A `Class` of `Unknown` alone,
  or both: set up and served.
- The controller's key deleted: it was not there again at the next two starts.
- Device Manager lists the controller with the two values and does not without
  them.

**By the window** (98 SE; 0.0.1.0 removed, a build with the fault installed
over that, then the changed one): both rows were ticked. The PS/2 device was
bound already, the SMBus controller was bound in this run. Keys and pad were
used during the installation; at the restart question the pointer followed the
pad and an arrow key moved the choice. After a restart from Windows the pad was
served over SMBus: pointer, two-finger scroll, the TrackPoint, its left and
right buttons and scrolling with the middle one.

Not read: a real computer, a real chipset INF, 98 first edition and 95 retail,
two controllers, a power cut in a guest.
