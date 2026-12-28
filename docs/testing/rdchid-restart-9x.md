# Restarts with RDCHID.VXD on Windows 98 SE and Me
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

The reading of [issue 0012](../issues/0012-98-se-and-me-do-not-restart-at-times.md)
after RDCHID.VXD stopped asking for Appy time on every timer tick (record
0025, 3.1.1). Emulator only (QEMU, one processor). Each guest is new: the
rig installs with Setup, restarts five times with one touch each, removes and
restarts five more times. Windows' own USB drivers serve the guest.

The kit was built from the commit that carries the change (RDCHID.VXD SHA-256
b911e376d0a01c7a1f943a90a973f46b19f1c704fbcbb17e179e74675a275ba5); the rig
is `tests/guests/setup9x-readings` with its restart series. A start counts
when it was one start, ended by the guest's own reset, with RDCHID.VXD read in
the VxD chain where it is installed and not where it was removed. The claim is
that no restart hung; it does not show that each shutdown was orderly.

The bar was set before the runs: no stop in at least 60 restarts on Me with
the VxD loaded, and none on 98 SE. Every run counts.

| System | Restarts with RDCHID.VXD loaded | Stopped | Restarts after its removal |
|---|---|---|---|
| Me, nine series | 63 | 0 | 42 came |
| 98 SE, four series | 28 | 0 | 20 came |

Before the change the Me guest stopped in 5 of 44 restarts with the VxD
loaded, and in none of 59 without it.

Three Me runs gave no restart reading for a part of their starts, none of
them a restart with the VxD:

- one stopped in the rig's own set-up boot, before anything was installed
  (the desktop was not yet painted as the rig expects it);
- one stalled in the start in which Setup was to run, before it ran;
- one stalled in the third start after the removal, after 7 restarts with the
  VxD and 2 without had come; its last three restarts were not run.

In the memory of the last two, no VxD of RDC WinHID was loaded and Windows'
Appy queue stood: its flag set and two entries of Windows waiting (issue
0012). So Windows can lose this wake-up by itself.

Not read: a real machine, more than one processor, standby and resume with
the new timing, and pads and screens that are not on USB, which the VxD's poll
serves.
