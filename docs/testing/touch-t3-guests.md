<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Touch T3 on Windows 98 and Me: guest readings

Record 0002 section 25: the x86-legacy RDCTOUCH.SYS, installed by RDCTCH9X.INF on the in-box
HID and USB stacks of Windows 98 first edition, 98 SE and Me. Every reading below is an
emulator reading: QEMU 11.1 with the usb-mtouch and usb-mpen models, the host playing the
gestures, each reading run once on one virtual machine image. Nothing here is a reading on
real hardware.

USB touch on Windows 98 SE is in release 1, as decided by the maintainers,
once the touch and pen unplug resets are fixed and the fix is read on 98 SE
(roadmap task 5t.5a).
The build retains `--test-9x-package` for guest testing until that reading.
The Physical range fixed the divide-by-zero on Windows 98 first edition,
and its dgphys-1 reading passed. Windows 98 first edition is in release 1 for
USB touch (maintainers): Setup offers it there. Windows Me stays outside release 1: rule R1 covers
its unplug, and the hang at the pen's installation is still open.

## What each reading checks

The main reading (98 first edition, 98 SE, Me) installs RDCTCH9X.INF on the touch device and
the pen with RDCUDI. After the install restart it checks pointer movement (`s54 bound`), HID
capabilities (`caps`), every gesture, the control device during a held touch (`ctl-held`),
settings (`ctlget`), a request the control device must refuse (`ctldeny`), and diagnostics
(`diag`). The next steps are to unplug the touch device, exercise the pen, write a changed
`TouchHoldTime` as a four-byte binary value, and restart. The final phase reads the settings
(`ctlget-after-restart`) and plays two press-and-holds. A reset at the unplug can reach this
same final phase before the settings write.

The pick reading (98 SE) lets Windows choose the driver. Before the touch device is plugged
in, the device tree has no RDCTOUCH.SYS and no USB HID minidriver (98 ships HIDCLASS.SYS and
HIDPARSE.SYS). The host answers Windows' own New Hardware wizard with this package's folder,
and Windows ranks RDCTCH9X.INF against its own HID INF.

## Readings

The table lists the readings of the final legacy image and the ones that found its faults.
The branch heads are on `wt/winhidf-touch`.

| Reading | System | Package | Result |
|---|---|---|---|
| 98se-pick-4 | 98 SE | fdf21be2 | Windows chose RDCTCH9X.INF. The device started with problem 0, `ctlget` passed, and a tap and a drag arrived as mouse messages |
| 98se-pick-5 | 98 SE | da673743 | As 98se-pick-4: problem 0, `ctlget` passed, the tap and drag arrived |
| 98se-4 | 98 SE | fdf21be2 | After the install restart, `s54 bound` (moved), `caps`, `ctl-held`, `ctlget`, `ctldeny` and `diag` passed. The guest reset 4 s after the touch device was unplugged, before the pen and `TouchHoldTime` write. `ctlget-after-restart` passed after the unplug reset |
| 98se-5 | 98 SE | da673743 | As 98se-4, with `ctlget` after the install restart and `ctlget-after-restart` after the unplug reset. HoldTime was 900 ms in both reads. The gesture window logged 25 moves, 4 left, 2 right and 1 middle clicks for the 12 gestures. Both press-and-holds after the unplug reset gave right clicks |
| 98fe-4 | 98 first edition | fdf21be2 | Install passed and the device started; during the second touch of `s54 bound` the system stopped at "exception 0D in VxD VMM(01)+5DC, called from NTKERN(01)+E23D" |
| 98fe-5 | 98 first edition | da673743 | The same moment: "exception 00 in VxD MOUHID(02)+84C, called from NTKERN(01)+E23D" |
| me-4, me-5 | Me | fdf21be2, da673743 | The touch device's install returned, then the pen's install did not return for about an hour, until the readings were stopped. In me-3, where the worker was never created, both installs returned at once |

SHA-256 of RDCTCH9X.SYS: fdf21be2 3a411a7a5d5f4fbc9ca8115797038a0bd29d75613a252cac42fcca8db91b98a1,
da673743 990d3dcff3149cecab1360c24f182148f2bf2191d1fdd19e68353d6db9a311ec. RDCTCH9X.INF
46bedc8d91583792ee946975a3ee11cb0208fe77c1b7446a5df425b2e631324c in both.

The separate 98 first-edition diagnostic reading (`98fe-dgphys-1`) used a patched diagnostic
build, variant `dgphys`. Its RDCTCH9X.SYS SHA-256 was
`c3bd35de7139eca8bd4bd8e7a4531e3edc15b24c4eb232a1aaf54da03a0316af`.
After the install restart, `ctlget` reported 900 ms. The registry dump recorded a four-byte binary
`TouchHoldTime` of 2500 ms. `ctlget-before-restart` still reported 900 ms after the write,
and `ctlget-after-restart` reported 2500 ms after the subsequent restart.

## Defects the readings found

- The legacy image's device worker was not created on 98. NTKERN refused PsCreateSystemThread
  with STATUS_INVALID_PARAMETER_3 for object attributes, and with STATUS_INVALID_PARAMETER_2
  for SYNCHRONIZE as the access. The legacy image now passes THREAD_ALL_ACCESS and no object
  attributes (record 0002 section 6).
- The legacy image now waits for the worker's WorkerEnded signal and pauses 10 ms
  (record 0002 section 25). It previously waited on the worker's thread object.
- On 98 first edition, the in-box MOUHID divided by zero on the absolute pointer report.
  The dgphys variant added a Physical range for X and Y. The 98 first-edition reading
  passed in full. The 98 SE unplug results are below.
- Open: on 98 SE, a surprise removal while the legacy worker is running reset the system. The
  cause is a recursion between the system's HID class driver and the read dispatch, not the
  worker; rule R1 (record 0002 section 25.7) ends it and passes its host tests. The guest
  readings of the fix are owed; see `rdctouch-98se-unplug.md`. In the earlier readings where
  the worker was never created, no class read reached the driver, so the unplug did not reset.
- Open: on Me, with the worker running, the pen's install after the
  touch device's did not return. Rule R1 covers the Me unplug; this hang happens before any
  unplug and stays open, with a probe specified in `rdctouch-98se-unplug.md`.

## Installed by Setup, and the mouse beside it

Emulator readings, one run each, on QEMU's stock build with the CF-F3
screen simulated over usbredir (`tests/guests/setup9x-readings/cff3emu.py`:
`USB\VID_0430&PID_056A`, its own 105-byte report descriptor, synthetic
reports), run by `run_usbtouch9x.py`.

On 98 SE Windows' own HID driver took the screen first. `SETUP.EXE` then
installed `RDCTOUCH.SYS`; after its restart a drag arrived at the position
played, also after an unplug and replug and after another restart, and
Setup's removal gave the screen back to `HIDUSB.SYS` and removed the image
and the staged INF. The one `HID` node of the inbox binding stayed through
the install and the removal; the driver's further collections appeared
beside it.

The `mouse=` line (record 0033 section 5) was read with a plain USB mouse
and a PS/2 mouse. With `*vmd` written there, 98 SE loaded a `VMD` 3.0 with
three services and stopped with an invalid VxD dynamic link call from
MOUHID, and Me loaded no device 0Ch and its USB mouse did not move. With
`RDCMOU.DRV` registering with VMOUSE and Windows' own line kept, 98 first
edition, 98 SE and Me moved and clicked with both mice. The check logs the
wheel count without requiring one, does not count how often a movement
arrives, and records the installed `mouse=` line without asserting it. It
retries after an unexpected restart, so the number of starts is not part of
its result. It does check that the line after the removal is the one from
before the install. Windows' own drivers did not move the PS/2 mouse beside a
USB mouse on these guests (alone on 98 SE it moved), before the install and
after the removal alike. Not read: which mouse moves the pointer of a DOS box.

A second USB mouse plugged in after the install moved and clicked
on 98 SE and Me (`run_usbtouch9x.py --mouse --standby`, one reading each;
98 SE after its Add New Hardware wizard). On 98 SE the first USB mouse and
the PS/2 mouse went on working after it.

Standby and resume are not read. 98 SE did not stand by when `STANDBY.EXE`
(`SetSuspendState`, hibernate off) asked, with Setup's drivers or without
Setup. Me stood by and was woken with `system_wakeup`, and the reading after
it failed: without Setup twice with QEMU gone when the rig spoke to the
guest, with Setup once the same way and once with QEMU running and the test
window never starting. `rundll32 powrprof.dll,SetSuspendState` switched Me
off instead of standing by.

## Windows staying on after shutdown

In the 98 SE touch readings the guest sometimes stayed on after Windows had shut down. The
rig's POWEROFF step then reported "not off 60 s / 300 s after POWEROFF". In dgphys-2 this
happened in boot b1, before the touch driver was ever loaded. It also happened in later boots
of other readings with and without the driver. Record 0007 section 11 and rdc-usb-windows
issue 0074 name this stop as an emulator behaviour of 98 and Me with and without winhid.
It is not read as a defect of RDCTOUCH.

## Windows 98 SE reset at an unplug (diagnostic readings)

The conclusions below were drawn before the cause was found. The cause and the fix are in
`rdctouch-98se-unplug.md`: the reset is a recursion in the class driver's read completion, and the
worker thread, the delay, the anchor object and the frame size did not matter.

In the 98 SE dgphys-1 reading, the touch unplug completed and the later pen unplug reset
the guest. The dgphys build used a 2 s delay after the worker signalled WorkerEnded. The reset
persisted with the longer delay. The dgphys-2, dganchor-1 and dganchor-2 readings still had
the Physical range, and each reset at the touch unplug. All four readings ran on test machine A
under TCG. In dgphys-2, QEMU's CPU log ends in a page fault at the top of a thread stack
(EIP FF04AC05, CR2 D36F0FFF), a double fault and a triple fault. The unnamed anchor device
object on the legacy image did not change the reset.

Windows Me stopped responding at the pen device's installation after the touch device's,
528 s into the reading, in dgphys-1.

In dgpark-1, the parked worker never called PsTerminateSystemThread, and the 98 SE guest
reset with the same fault. The Me guest stopped responding at the pen installation 551 s
into the reading. With the worker stack frame reduced from 1196 to 64 bytes in dgstack-1,
the 98 SE guest reset 4 s after the unplug. The Me guest stopped responding at the pen
installation 540 s into the reading.

## Not read

- Windows Me past the install, with the final image.
- The pen and the `TouchHoldTime` change on 98 and Me with the packages in the table.
- 98 SE and Me after the remaining failures are fixed.
