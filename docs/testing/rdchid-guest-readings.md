<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHID and RDCHCF32 guest readings

Emulator readings for roadmap tasks 3.2 and 3.9-R (record 0007, section
11): QEMU with the `synpad` Synaptics model (`profile=nav50`) under TCG,
through the rig of [tests/guests/rdchid-readings](../../tests/guests/rdchid-readings/README.md).
Nothing here was read on real hardware.

## The readings at the merge head

Round `rdchid3b` ran the ten driver legs, and round `rdchid3c` ran the three
`cf32` legs, all on test machine A under TCG, through the guest queue. The packages
were built from this branch:

| Round | Commit of the package | `RDCHID.VXD` SHA-256 | `RDCHCF32.EXE` SHA-256 |
|---|---|---|---|
| `rdchid3b` | `33a4989` | `bb1fd300d574f7d22eb8a5997baee585ac1b41417746054be5354fbfe7f9cbcb` | `dcd1b9ffca0f3d875dfb6ee44f6be56bc35bebc205e8fe17bab42383106c476f` |
| `rdchid3c` | `33df42d` | `e2dd238486b51632b10157eed12b9aef3eff30827a9196dbc023683195440a82` | `49a45185a0412a0c48ec7d0d3be290c979223cbe487e1df59c902e776c4a6790` |

After `33a4989`, `RDCHID.VXD` changed only in how the refusal record of an
I2C device on a firmware-owned controller is saved and read back, which no
leg can reach (no such device in these guests); host tests cover it. After
`33df42d`, `RDCHCF32.EXE` changed only in the Setup-log allow-list, which
the report does not call (record 0006, 6.4); host tests cover it.

| Job | Leg | Verdict | Notes |
|---|---|---|---|
| `rdchid3b-ptr-98se` | `ptr-98se` | PASS | tap 1915 ms; NOTE: stayed on after the stage boot's shutdown, before RDCHID was loaded |
| `rdchid3b-ptr-me` | `ptr-me` | PASS | tap 1743 ms |
| `rdchid3b-ptr-95` | `ptr-95` | PASS | tap 1913 ms |
| `rdchid3b-ptr-98fe` | `ptr-98fe` | PASS | tap 1908 ms |
| `rdchid3b-levels-98se` | `levels-98se` | PASS | |
| `rdchid3b-levels-me` | `levels-me` | PASS | |
| `rdchid3b-noirq-98se` | `noirq-98se` | PASS | polled tap 1794 ms |
| `rdchid3b-noirq-me` | `noirq-me` | PASS | polled tap 1956 ms; NOTE: stayed on once after the stage boot (no RDCHID) and once after the refusal boot (RDCHID installed); each boot was run again and passed |
| `rdchid3b-noirq-95` | `noirq-95` | PASS | polled tap 1937 ms |
| `rdchid3b-coex-98se` | `coex-98se` | PASS | |
| `rdchid3c-cf32-98se` | `cf32-98se` | PASS (judged again, see below) | |
| `rdchid3c-cf32-xp` | `cf32-xp` | PASS (judged again) | |
| `rdchid3c-cf32-nt4` | `cf32-nt4` | PASS (judged again) | |

The three `cf32` legs ended with `config.window` failed: the guest
reported the visible foreground window with the right title, but the
runner's second look at the saved picture searched a folder named
`shots`, while the shared rig saves a run's pictures in `screens`. The
runner was corrected (a test now compares the name with the shared rig),
and `run_rdchid.py check` on the saved runs, which does not run a guest,
gave PASS for all three.

The ten driver legs ran the client of `33a4989`, which still copied
Setup's log into the report. Judged with the final judge, which wants no
Setup text at all, only their report checks fail, on that section: with
the section replaced by `Setup log unavailable.` all ten give PASS. The
client's report itself is read by the three `cf32` legs on the final
client.

Tap durations are guest milliseconds between press and release, measured
from the probe window's messages: the driver holds the button 300 ms, and
the guest clock of the loaded TCG emulator runs that long. This is not
taken as a defect (it was not read on real hardware).

`NOTE` rows are Windows staying on after its shutdown, kept as notes and
not failures: in `ptr-98se` and `noirq-me` at the stage boot, before
RDCHID was first loaded; in `noirq-me` also once at the refusal boot with
RDCHID installed. See the probes below: the stop happens without RDCHID as
often as with it.

## Pending guest readings

- Setup applying the INFs on install and upgrade over the platform's input
  build, then restoring the original bindings and settings on uninstall,
  needs the 9x Setup adapter of task 5.8. The
  [installer host checks](rdchid-install-host.md) cover the plans.
- The I2C touch pad readings on 98 SE and Me need the platform to define
  capability bit 4 (`PLAT_CAP_INTREE_I2C`) at `WIN_VERSION` 0122h
  or later and leave its in-tree I2C client off.

## Earlier rounds

| Round | State |
|---|---|
| `rdchid1` | Not run. The stage lacked the QEMU folder, so all 13 legs ended with exit 4 within a second. The rig was the one at `ce32e6f`, with the earlier exit codes (2 meant that a person has to look). |
| `rdchid3` | Not run. The runner could not load its judge (the allow-list tables were not staged); every leg ended within a second without starting a guest. The stage now carries them and the dry run loads the judge. |
| `rdchid2` | Evidence only: the stage held `3edc044`, seven legs were submitted and two of them were cancelled. `cf32-xp` passed. The driver checks of `coex-98se` passed. `noirq-98se` and `noirq-me` passed the refusal boot and, on Me, the restart, then stood at the desktop without the batch. `noirq-95` did not get through set-up. `cf32-98se` did not switch off. |

The stops at the desktop in `rdchid2` and the Windows 95 set-up came from
the rig. The run folders, with the guests' medium in them, lay inside the
staged folder, and staging again while guests ran deleted their batch
files. The three removals in the staging log match, to the second, the
changes of the medium folders, and each guest stopped right after one.
The note `dialog98 copy-files` of the 95 leg only names a window that the
98 screen reader does not know: it was the Run box. The run folders now
lie beside the stage, and the runner compares the medium's hashes after
every boot and reports a change as a rig fault. With that, the same boots
passed.

## Windows that does not switch off, or stops at start

98 SE and Me can stay on after Windows has shut down in this emulator, and
Me can stop at the desktop or on a blue screen at start. These probes
count it. They are not readings of the driver: both arms ran the same
batch on the same machine, one with RDCHID installed and one without any
file of it.

| Probe | System | RDCHID installed | Boots | Stayed on after shutdown | Stopped before the batch |
|---|---|---|---|---|---|
| 1, VxD of `3edc044` | 98 SE | yes | 28 | 1 | 0 |
| 1 | 98 SE | no | 28 | 0 | 0 |
| 1 | Me | yes | 28 | 3 | 0 |
| 1 | Me | no | 29 | 1 | 0 |
| 3, VxD of `534f47a` | 98 SE | yes | 126 | 0 | 0 |
| 3 | 98 SE | no | 126 | 1 | 1 |
| 3 | Me | yes | 126 | 4 | 4 |
| 4, VxD of `534f47a`, another machine | Me | yes | 126 | 2 | 2 |
| 4 | Me | no | 129 | 5 | 3 |

- Over the rows that have both arms, 6 of 308 boots stayed on with RDCHID
  and 7 of 312 without it. In every dump, with and without it, the processor is in Windows'
  own VxDs (VMM, VTD, VWIN32) and never in RDCHID. rdc-usb-windows records
  the same stop on 98 SE with none of its files (its issue 0074). The cause
  in Windows or the emulator is not known.
- Three of the four Me boots of probe 3 that stopped early show a blue
  screen, `0E:016F:BFF62170`, in KERNEL32. The arm without RDCHID was not
  run on that machine, so this is not compared. Probe 4 did not show it in
  either arm. The same address faulted (`0D`) at the end of a set-up boot
  before RDCHID was first loaded, and rdc-usb-windows' issue 0021 has it
  with the platform drivers, with no cause found. Whether RDCHID makes it
  more frequent is open.
- The other early stops are the rig's start-up batch ended by Windows or
  hanging at the desktop, with and without RDCHID.
- No boot of any probe stopped between the first line of the poller and
  its batch, where `rdchid2` had stopped.

## The event restriction of `Call_Priority_VM_Event`

RDCHID queues its system VM work with `Call_Priority_VM_Event` and flags
6Bh, which hold `PEF_WAIT_NOT_NESTED_EXEC` (40h). The 98 DDK help lists
that flag only for `Call_Restricted_Event`. A probe VxD (`RDCNEST.VXD`,
written for this question from the public DDK headers only, outside this
repository) queued an event with each flag set while a nested execution
block was open, in two rounds on 95, 98 SE and Me (probe rounds
`nestprobe1` and `nestprobe2`, test machine A, each case twice).

| Nested block | Flags without 40h (09h, 0Bh, 2Bh) | Flags with 40h (49h, 4Bh, 6Bh) |
|---|---|---|
| Protected mode (`Begin_Nest_Exec`), opened from a thread or inside an event | ran inside the block, on the nesting thread, within 2 ms | never ran on the nesting thread while the block was open; ran when it closed (or, on Me, on another system VM thread that was not nested) |
| V86 (`Exec_Int`); the critical section is held | 09h ran inside; 0Bh and 2Bh waited (they wait for the critical section) | waited for the end of the block |
| None (control) | ran within 2 ms | ran within 2 ms |

`Call_Priority_VM_Event` and `Call_Restricted_Event` behaved the same in
every case. So VMM honours 40h in `Call_Priority_VM_Event`, and the events
that read the registry cannot run on a thread that is already in it
(record 0007, 8.1, Events).
