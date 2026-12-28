<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCTOUCH on Windows 98 SE: the reset at a touch or pen unplug

Diagnosis and proposed fix for roadmap task 5t.5a. It is written for design review
before code. The guest readings of the fix are recorded at the end once they run.

## 1. Summary

The reset is not caused by the legacy worker thread. It is an unbounded mutual
recursion between the Windows 98 SE HID class driver and RDCTOUCH's read dispatch.
The recursion overflows the ring-0 stack. The double fault then faults on the
same stack, and the processor resets.

- After the reader sees the device gone, or halts after repeated read failures,
  RDCTOUCH completes every new `IOCTL_HID_READ_REPORT` at once, inside the dispatch
  call, with `STATUS_DEVICE_NOT_CONNECTED`.
- The Windows 98 SE HIDCLASS.SYS read completion routine handles
  `STATUS_DEVICE_NOT_CONNECTED` in two steps. It completes the clients' pending
  reads, then sends a new read to the minidriver from inside the completion routine.
  For every other failure it waits one second before it retries.
- Each new read therefore completes inside the call that sent it, and each
  completion sends another read. Nothing stops the cycle until the stack runs out.

The proposed fix changes one rule in the read dispatch. A read that arrives while
the reader is halted or gone stays queued and cancellable, as it does while the
device is powered down. It is never completed in the dispatch with
`STATUS_DEVICE_NOT_CONNECTED`. The worker thread stays.

The Windows Me HID class has the same immediate re-send, so the same fix covers
the Me unplug. It does not explain the Me hang at the pen's installation, which
happens before any unplug. That hang stays open, and a probe is specified in
section 9.3.

## 2. Evidence

### 2.1 The readings

Record 0002 section 5.4 and `touch-t3-guests.md` list the readings. In each 98 SE
reading in which the device was running, the guest reset after an unplug: 98se-4
and 98se-5, dgphys-2, dganchor-1 and dganchor-2, dgpark-1 and dgstack-1 at the
touch unplug, and dgphys-1 at the pen unplug. The 98 first-edition readings
98fe-1 to 98fe-3 and 98fe-dgphys-1 ran the same unplugs with a running device and
did not reset. All of them are emulator readings on test machine A.

### 2.2 "No worker, no reset" was a confound

In 98se-1 to 98se-3 and in me-3, NTKERN refused PsCreateSystemThread
(C00000F1). RDCTOUCH then refused Start with the "worker thread not created"
refusal (reason 99, detail 5), and the pointer did not move (`s54 bound`
NOT-MOVED). Those devices never served a HID class read, so these readings do
not separate the thread from the running reader.

All four diagnostic variants kept the reader running, and all four still reset:
the longer pause after WorkerEnded, the parked worker that never called
PsTerminateSystemThread, the worker frame reduced to 64 bytes, and the anchor
device object.

### 2.3 The CPU logs

QEMU's interrupt log (`-d int,cpu_reset`) ends the same way in three readings: a
page fault at CPL 0, a double fault at the same EIP and stack pointer, then a
triple fault.

| Reading | EIP | ESP | EBP | CR2, error code | Flags state before the fault |
|---|---|---|---|---|---|
| dgpark-1 | FF04A0C5 | D375B000 | D375B00C | D375AFFC, write | `sub`, operand 0Ch, result D375B000 |
| dganchor-2 | FF04A0C5 | D3759000 | D375900C | D3758FFC, write | the same pattern |
| dgphys-2 | FF04AC05 | D36F0FE8 | D36F1000 | D36F0FFF, read | `sub`, operand 18h, result D36F0FE8 |

In each case the faulting access is the first touch of the page below a stack
page boundary. In dgpark-1 and dganchor-2, less than one timer tick before the
fault, the same stack had its pointer 6.2 and 6.5 KB higher (D375C848 and
D375A99C), with no interrupt in between. That is a fast descent, as a cycle of
calls makes. Earlier stack pointers on the same stacks put their tops about
8 KB above the faulting page. This last point is an inference from the sampled
interrupts, not a measurement.

Registers ECX (dgpark-1, dganchor-2) and EDX (dgphys-2) hold C000009D,
`STATUS_DEVICE_NOT_CONNECTED`, at the fault.

### 2.4 The faulting code is HIDCLASS.SYS

The earlier record said the FF04xxxx code was outside the driver image. On
98 SE, WDM images are loaded at FF0xxxxx. Both faulting EIPs fall in the retail
98 SE HIDCLASS.SYS (23,520 bytes, SHA-256
`2432b4d46c3d9291b49f47fc035da182150d41cab46d938df5924f4603bbd9df`, section
alignment 10h) at one load base, FF049D00:

- FF04A0C5 is RVA 3C5h. This is the first instruction, `push ebx`, after the frame
  set-up `push ebp / mov ebp,esp / sub esp,0Ch` of the routine at RVA 3BFh. A push
  at ESP D375B000 writes D375AFFC, which matches the write fault and the flags
  state.
- FF04AC05 is RVA F05h. This is the first instruction after the frame set-up
  `sub esp,18h` of the read completion routine at RVA EFFh. The instruction is
  `and byte ptr [ebp-1],0`, and with EBP D36F1000 it reads D36F0FFF. That matches
  the read fault and the flags state.

The same base in three boots of two different RDCTOUCH builds fits HIDCLASS
loading before RDCTOUCH. The dgphys-2 pattern (`sub esp,18h` followed by a
read at EBP-1) occurs in no other image checked, and only HIDCLASS places both
patterns at one common base. The images checked were NTKERN, USBD, HIDUSB,
HIDPARSE, UHCD, USBHUB, MOUHID, VMOUSE and the RDCTOUCH builds.

### 2.5 What the HID class does with a failed read

These readings come from disassembly of the retail files, used to understand
the behaviour. The Windows 98 DDK leaves the class's handling of minidriver
read failures unspecified (record 0002 section 25.6).

Windows 98 SE HIDCLASS.SYS:

- The class sends its continuous read (`IOCTL_HID_READ_REPORT`, set up at RVA
  C90h to CD0h) with completion routine RVA EFFh.
- On success, the completion routine processes the report and sends the next
  read from inside the completion routine (RVA C20h).
- On `STATUS_DEVICE_NOT_CONNECTED`, it calls RVA 466h, which runs RVA 3BFh for
  each collection to complete the clients' pending reads. It then sends the next
  read at once, from inside the completion routine.
- On any other failure it arms a one-second timer and does not send a read.
- The send routine (RVA C20h) sends only while the device state is started and
  the read is not being cancelled.
- Removal sets the state to "removing" (RVA 51B9h). It then cancels every
  outstanding class read with IoCancelIrp and waits for each with no timeout
  (RVA 11B2h, then 10FDh), and only after that forwards IRP_MN_REMOVE_DEVICE to
  the minidriver. A device power-down runs the same cancel-all first (RVA 2905h).
- Stop sets "stopping" and forwards IRP_MN_STOP_DEVICE at once (RVA 3B43h). It
  does not cancel the reads first.

Windows Me HIDCLASS.SYS (25,584 bytes, SHA-256
`07b5d374224b17ac148cf328cccc2a8425fcbd8027a2ffaa9fc0de3f95d159cb`): the
completion routine at RVA 15D2h follows the same policy. On
`STATUS_DEVICE_NOT_CONNECTED` it completes the clients' reads (RVA 758h) and sends
again at once (RVA 1765h, then 133Ah). The send routine checks only its
cancellation count, not the device state. Stop (RVA 3C5Bh), removal (RVA 549Fh)
and device power-down (RVA 2E9Eh) all go through RVA 17A2h before the request is
forwarded. That routine raises the cancellation count, cancels every outstanding
class read with IoCancelIrp and waits for each with no timeout.

So on 98 SE and Me, a read that RDCTOUCH holds is finished at removal (both),
stop (Me) and power-down (both) by the class's own cancellation. The class
waits for it without a timeout. A held read must therefore always carry a
working cancel routine: one that did not would stop the system at the unplug
(invariant I7).

Windows 98 first edition HIDCLASS.SYS (19,616 bytes, SHA-256
`c561d157a8dd4970bbcd8f6a0414eca7fa98db72893ef42dbe1e8afb4c00878c`): the
completion routine at RVA 85Dh arms the retry timer for every failure,
`STATUS_DEVICE_NOT_CONNECTED` included. It never sends again from inside the
completion. This is why 98 first edition passed the same unplugs.

### 2.6 What RDCTOUCH does

In `src/wdm/rdctouch.c`:

- The `IOCTL_HID_READ_REPORT` case of the internal device control dispatch
  completes the read at once. It uses `STATUS_DEVICE_NOT_READY` when Stopping is
  set and `STATUS_DEVICE_NOT_CONNECTED` when ReadHalted is set.
- HaltReader sets ReadHalted. It is called when the interrupt read reports a
  removal status (ReaderDisconnected and the read completion) and when
  CountReaderFailure reaches READ_FAILURE_LIMIT.
- At the halt, CompleteDisconnectedReads completes the reads already queued with
  `STATUS_DEVICE_NOT_CONNECTED`.

### 2.7 The cycle

After a halt or a disconnect:

1. RDCTOUCH completes a queued class read with `STATUS_DEVICE_NOT_CONNECTED`. It
   does this from the read completion, the worker, Start, Stop or a synchronous
   request.
2. HIDCLASS completes its clients' reads and sends a new read to RDCTOUCH.
3. RDCTOUCH sees ReadHalted and completes that read inside the dispatch with
   `STATUS_DEVICE_NOT_CONNECTED`.
4. HIDCLASS's completion routine runs nested and goes back to step 2.

The HID class's state stays "started" until removal reaches it. Windows 98
sends no surprise removal, so nothing in the cycle changes state. The cycle runs
on whatever thread completed the first read, and it overflows any stack.
Stopping does not loop, because `STATUS_DEVICE_NOT_READY` takes the one-second
timer path.

Successful completions also nest once. Drain can complete a read inside the
dispatch, and the class's re-send re-enters the dispatch. The Draining flag
returns the nested Drain at once, and the outer Drain takes the new read in its
loop. That path stays at one nested level.

### 2.8 What the evidence does not settle

These points are inference only:

- **The thread.** Which thread ran the cycle in each reading. The cycle does not
  need the worker.
- **The touch unplug in dgphys-1.** Why that unplug passed. Probably no class read
  was queued when the reader saw the removal, or Stop came first.
- **The 4 s delay.** It fits the reader seeing the removal only when the hub
  reports the port change and the interrupt read completes.

## 3. Windows Me

The unplug: the Me HID class re-sends at once on `STATUS_DEVICE_NOT_CONNECTED`
(section 2.5), so a Me guest would reset at an unplug in the same way. No Me
reading reached an unplug. The fix covers this case.

The pen installation hang (me-4, me-5, me-dgphys-1, me-dgpark-1, me-dgstack-1):
the touch install returned, and the pen install, `job-2`, never did. No unplug
happens before it, so the cycle above does not explain it. The "no worker"
reading me-3 has the same confound as the 98 SE readings (section 2.2), so
the thread is not implicated either.

The cause is unknown. Two possibilities are open:

- **A wait that never ends.** The Me installer may stop or remove the running
  touch device to reload the shared image. Stop then waits for WorkerEnded,
  Idle and PowerClear.
- **A busy loop.** Something may be looping at raised IRQL.

The probe in section 9.3 tells these apart. Me stays outside release 1 until its
own readings pass (record 0002 section 5.4).

## 4. Proposed fix

Rule R1: the read dispatch never completes a HID class read with
`STATUS_DEVICE_NOT_CONNECTED`. While the device is not stopping, a read that
arrives with the reader halted or gone is queued like any other read:

- it is marked pending;
- it gets ReadCancel;
- it holds one rundown reference until it completes.

Drain delivers nothing while ReaderReady is false.

A held read completes in one of three ways:

- **D0 after a halt.** A successful D0 after a halt that was not a disconnect
  clears ReadHalted in PowerDone, as it does today. The next Drain then delivers
  input to a held read. On 98 SE and Me the power-down before that D0 has
  already cancelled the held reads (section 2.5), so the reads served after D0
  are fresh class reads. The host model and 98 first edition can still deliver
  to the held read itself.
- **Stop.** Stop's TakeReads and CompleteDisconnectedReads complete the read with
  `STATUS_DEVICE_NOT_CONNECTED`, as they do today. This is the 98 SE and 98 first
  edition path: their classes forward the stop without cancelling, and by then
  they are in "stopping" and do not send again. The Me class cancels every read
  before it forwards the stop, so no class read is pending or sent again at
  Stop on Me.
- **Cancellation.** The 98 SE and Me classes cancel every read and wait before
  they forward removal (both), stop (Me) and power-down (both). ReadCancel
  completes the held reads with `STATUS_CANCELLED`. This is the main way held
  reads finish at an unplug.

A halt that is not a disconnect (the failure limit, or the cancellation limit in
the read completion with ReadGone clear) stays terminal until a successful D0
or a new Start. The worker's HaltPending only writes the refusal record. Held
reads wait until a suspend and resume, a stop and start, or an unplug. Nothing
waits on them, so nothing stops.

A device that is still present can be taken as gone. DeviceGone also accepts
`STATUS_DELETE_PENDING`, `STATUS_NO_SUCH_DEVICE` and `USBD_STATUS_DEVICE_GONE`.
Such a device now keeps its reads held until it is replugged or Windows
restarts, with no hang. This is accepted: 98 first edition and NT end the same
way today.

A separate question is recorded for record 0002 section 25, not widened into
this change. A halt on a present device still completes the reads it takes with
`STATUS_DEVICE_NOT_CONNECTED`, so clients see "not connected" on a device that
is present. Whether that halt should use another status is open.

The code change is in the `IOCTL_HID_READ_REPORT` case only. The ReadHalted
branch goes. The Stopping branch (`STATUS_DEVICE_NOT_READY`) and the missing
buffer branch (`STATUS_INVALID_PARAMETER`) stay. A comment at the case cites
this note.

The disconnect completion of reads already queued stays. It runs outside the
dispatch: in the read completion, the worker, Start, Stop or a synchronous
request. The one re-send it causes now stays queued, so the nesting stops at one
level. This keeps the clients' prompt "device gone" result on every system.

The change applies to the NT images as well. One rule keeps a single read
semantics for both images, and it is the usual minidriver pattern: a read waits
until there is input, cancellation or stop. The Me class, which is derived from
the NT class, shows the same immediate re-send. NT is therefore not assumed
immune. Section 9.4 lists the NT legs that check it.

The fix leaves these unchanged:

- the worker thread and its start and stop;
- WorkerEnded and the 10 ms pause in Stop (record 0002 section 25);
- the attributes of PsCreateSystemThread.

The diagnostic variants (the longer pause, the parked worker, the 64-byte frame,
the anchor on the legacy image) do not ship.

## 5. Invariants

- **I1.** No HID class read is completed with `STATUS_DEVICE_NOT_CONNECTED` inside
  the read dispatch.
- **I2.** While Stopping is clear and the reader is halted or gone, every class
  read is queued, cancellable and counted in the rundown. It completes only
  through Drain after the reader is ready again, through Stop, or through
  cancellation.
- **I3.** Stop sets Stopping under Lock before TakeReads, so no read is queued
  after Stop has taken the queue. This is unchanged.
- **I4.** Drain does not nest. A completion inside Drain that leads to a new read
  enters Drain again, finds Draining set and returns. This is unchanged.
- **I5.** Stack bound: whatever event starts the sequence, the read dispatch is
  entered at most twice nested on one stack. The entries counted are the
  dispatch call that the event's own completion causes, plus one nested Drain
  re-entry. The bound holds under a class model that re-sends from its
  completion routine on success and on `STATUS_DEVICE_NOT_CONNECTED`.
- **I6.** The read dispatch completes reads synchronously only with
  `STATUS_DEVICE_NOT_READY`, `STATUS_INVALID_PARAMETER` or `STATUS_CANCELLED`, or
  with input through the non-nesting Drain. None of these makes a 98 FE, 98 SE or
  Me class re-send at once.
- **I7.** Every read in Reads has ReadCancel set, or its ReadCancel has already
  been called and is waiting for Lock (the window between `IoSetCancelRoutine` and
  the `Irp->Cancel` test), whenever Lock is not held, whatever the halt or gone
  state. The 98 SE and Me classes wait without a
  timeout for the reads they cancel (section 2.5). A held read without a working
  cancel routine would stop the system at the unplug.

The same rule applies to every WDM HID minidriver this repository ships on
98 SE or Me: the USB touch pad and game pad minidrivers of roadmap tasks 8.3 to
8.5.

## 6. Alternatives rejected

- **A legacy image without the system thread.** This would mean timers and DPCs,
  completion-routine state machines, or doing the work in the PnP dispatch.
  NTKERN on 98 exports no work items. It does not touch the cause, and it is a
  large asynchronous rewrite of the reset, power-down and reprogramming paths.
- **Ending the thread before removal continues, by waiting on the thread object
  or changing NTKERN thread teardown.** The thread is not involved (section 2.2).
  The 98 SE NTKERN also refuses SYNCHRONIZE access to the thread.
- **Answering a halted read with another error, such as
  `STATUS_DEVICE_NOT_READY`.** This is bounded on 98 FE, 98 SE and Me through the
  one-second timer. But the class would then poll a halted device every second
  until removal. The rule would rest on each class version's retry policy for
  each status. The resume after D0 would also wait for the class's back-off.
- **Completing halted reads from a DPC or a timer.** A late
  `STATUS_DEVICE_NOT_CONNECTED` still makes the class re-send at once. That turns
  the recursion into a loop at DISPATCH_LEVEL until removal, which on one
  processor stops the system. DPC delivery under NTKERN is also not documented.
- **Counting nesting depth and holding the read past a limit.** This adds state
  and is no better than always holding.
- **Applying the rule to the legacy image only.** This gives two read semantics,
  and the NT class family shows the same re-send logic (section 4).
- **Also keeping the reads already queued at a disconnect, instead of completing
  them.** This is workable, but it changes what the class and its clients learn
  at a disconnect on every system. It stays a fallback.

## 7. Other rdc drivers

rdc-winwdm and rdc-usb-windows ship no HID minidriver on 98, so they have no
shared mechanism to reuse.

The HID minidrivers in rdc-usb-function-drivers already hold reads while the
device is gone but still open. They complete `IOCTL_HID_READ_REPORT`
synchronously with `STATUS_DEVICE_NOT_CONNECTED` only in two dispatch-time
branches:

- `src/basic/hid/rdcuhdmw.c`, HmRead, once Open is clear;
- `src/manufacturer/gamepad/rdcupad/rdcupdmd.c`, ReadReport, when not started or
  stopping.

No class read reaches either branch on 98 SE or Me:

- On 98 SE the class is in "stopping" or "removing" there and does not send.
- Me cancels every read before it forwards a stop or a removal. Its completion
  routine then sees the cancellation count and does not send again.

Their rundown completions are bounded in the same way. There is no Me exposure
for stop and removal.

For consistency of invariant I6 across the repositories, that repository's next
round should make one small change, with a host check: answer
`STATUS_DEVICE_NOT_READY` instead of `STATUS_DEVICE_NOT_CONNECTED` in those two
branches. Every class version takes its timer path on that status. This is not
a release blocker and needs no Me guest leg. No change is made there from this
branch.

## 8. Host tests

The HID class model is `src/wdm/test/trdcclass.c`, included by `trdclife.c`. The
NT host suite (`src/nt/test/hosttest.py`) runs its cases as `class-POLICY-CASE`
in both the NT build (`trdclife.exe`) and the legacy build (`trdclegacy.exe`).

The fixture's IoCompleteRequest is a function, not a counter. For a read that
the model sent, it calls the model. The model can then send again through
DispatchIoctl from inside the completion. A send past a nesting depth of 16 is
recorded as a failure and is not made, so an unbounded cycle fails the test
instead of overflowing the host stack.

The model has three policies (section 2.5):

- `98se`: sends again on success and on `STATUS_DEVICE_NOT_CONNECTED` while
  started. Other failures arm a retry while started.
- `me`: sends again on both with no state check, only the cancellation flag.
  Other failures arm a retry.
- `98fe`: sends again on success while started. Every failure arms a retry while
  started.

Before it dispatches a removal (98 SE and Me) or a stop (Me), the model cancels
every read it has outstanding. It then asserts that each one completed with
`STATUS_CANCELLED` before the request reaches RDCTOUCH. Whenever the fixture
releases Lock during a model case, it checks invariant I7 over Reads. The
existing checks needed no change: none of them sent a read after a halt.

1. After a halt, `IOCTL_HID_READ_REPORT` returns `STATUS_PENDING`, and the read is
   in Reads with ReadCancel set (`ClassCheckHeld`).
2. The maximum nesting of class sends is at most 2 in each of these cases:
   - a disconnect with two class reads queued, as the class sends two
     continuous reads (`gone`);
   - a halt at the cancellation limit (`halt`);
   - a synchronous request that finds the device gone (`sync-gone`);
   - Stop with held reads (`stop-held`);
   - a burst of 32 queued reports delivered to a class that sends again
     (`burst`).
3. Held reads, then Stop (`stop-held`). On 98 SE and 98 first edition each read
   completes once with `STATUS_DEVICE_NOT_CONNECTED`. On Me it completes with
   `STATUS_CANCELLED`. In both cases Idle is set and Outstanding is zero.
4. A held read, then cancellation (`cancel-held`). ReadCancel completes it with
   `STATUS_CANCELLED` and releases its reference. Its cancel routine is cleared,
   so a second cancellation does nothing. The other held read stays queued.
5. A halt that is not a disconnect, then a successful D0 (`halt`). ReadHalted
   clears and a held read receives the next report through Drain.
6. Every case runs under the 98 first-edition policy too.
7. The host suite checks the source: the `IOCTL_HID_READ_REPORT` case of the
   dispatch names no `STATUS_DEVICE_NOT_CONNECTED`. A source mutation that
   restores the halted-read branch must fail `class-98se-gone` and
   `class-me-gone` on the depth cap. A mutation that queues a halted read without
   its cancel routine must fail I7.

## 9. Guest legs

All legs run on test machine A through the guest queue, as the earlier T3 readings did.
Each leg records the SHA-256 of RDCTCH9X.SYS and the branch head. A leg passes
when the guest does not reset or stop responding and the stated checks pass.

### 9.1 Windows 98 SE (proves the fix)

QEMU's `-d int,cpu_reset` log stays on for these legs, so that any further reset
can be diagnosed from the same run.

1. **Two main readings.** Each runs the T3 main reading: install, gestures,
   `ctl-held`, `ctlget`, `ctldeny`, `diag`, touch unplug, the pen exercise, pen
   unplug, the `TouchHoldTime` write, restart, and the final phase. Pass: no reset
   at either unplug, and E0 END reached. Two readings are needed because a single
   touch unplug passed once by chance (dgphys-1).
2. **One replug and suspend reading.**
   - Bind the touch device, unplug it and plug it in again. After the replug the
     device has problem 0 and `s54 bound` moves.
   - Repeat the unplug and replug three times, then once with the pen.
   - Suspend with the touch device bound, then resume. After the resume
     `s54 bound` moves.
   - Unplug the touch device after the resume.

   The replug and suspend steps need rig steps: a replug, and a Standby through
   the existing nap helper. These are added before the reading.
3. **Evidence.** The `diag` read after each unplug shows the disconnect logged
   once. The device leaves the tree, with no refusal recorded for the unplug.

### 9.2 Windows 98 first edition

One main reading. It is required before any 9x package ships. 98 first edition
stays outside release 1 for USB touch, but RDCTCH9X.INF cannot exclude it by
edition, and the changed read path leaves held reads outstanding at its removal.
The note's disassembly of the 98 first-edition class covers its completion
routine only, not its removal and stop path. The reading shows that an unplug does
not hang there.

### 9.3 Probe for the Me installation hang

Variant dgtrace is the fix of section 4 plus a trace written to I/O port E9h
with the compiler's port-output intrinsic. 98 NTKERN does not export
WRITE_PORT_UCHAR, so the intrinsic is used. The rig already captures port E9h
as `debugcon-*.log`. One short line is written:

- at DriverEntry and AddDevice;
- on entry and exit of each PnP minor and each power IRP, with the device number;
- at each Start step: descriptors read, worker created, WorkerReady;
- at each Stop step: worker signalled, WorkerEnded, Idle, PowerClear, FreeConfig
  done;
- at worker wake and exit;
- at each ReadCancel entry;
- with the number of held reads, at each PnP and power entry;
- for read dispatch outcomes (queued, held while halted, synchronous status).
  Read outcomes are rate-limited to the first 8 and then every 256th. The
  `STATUS_DEVICE_NOT_READY` lines after Stopping is set are not rate-limited.

Every line carries the KeQueryTickCount value.

The trace does not ship.

Jobs, in the same form as the earlier dg jobs:

- machine box3, kind windows, guests 1, priority 40, max_minutes 240;
- not release-blocking;
- command: the rig's `leg.ps1`;
- QEMU `-d int,cpu_reset` on;
- manifest `MANIFEST-t3-dgtrace.sha256.txt`.

| Job | args | Reads |
|---|---|---|
| `winhidf-t3-me-dgtrace-1` | `me`, `build/pkg-dgtrace` | The last trace line before the stall. |

A 98 SE dgtrace job would repeat the legs of section 9.1. It runs only if 9.1
fails.

On the Me job, when the pen installation step passes its usual time, the rig
takes ten QEMU monitor `info registers` samples one second apart:

- EIPs in HIDCLASS or RDCTOUCH at raised IRQL mean a loop.
- EIPs in the idle path mean a wait, and the trace names the wait.
- If the trace shows, for example, "REMOVE or STOP never entered, last line =
  read held", the wait is in the class's cancel-all.
- Idle EIP samples together with a last trace line that is an exit mean the
  wait is outside RDCTOUCH. The next step is then a guest debugger or a probe at
  NTKERN level.

### 9.4 NT regression

One reading each of the T2 touch unplug and replug on Windows XP x86 and
Windows 7 x64, with the NT image built from the same source. The read dispatch
change is shared. NT sends surprise removal, and the held read must complete
through the class's cancellation there.

### 9.5 Windows Me

Once the installation hang has its own fix, the legs of section 9.1 run on Me.
Until then, Me is covered only by the analysis in section 3 and by the probe.

## 10. Documents

The cause and the rule are in record 0002 sections 5.4 and 25.7. The Open items of
`touch-t3-guests.md`, the surprise-removal text of `src/wdm/README.md`, the index of
`docs/testing/README.md` and roadmap task 5t.5a point here.

## 11. Readings

### 11.1 Host tests against the unfixed read case

The model of section 8 ran against `src/wdm/rdctouch.c` before rule R1, with
its ReadHalted branch still in the read case. Both builds were tested: the NT
build (`trdclife.exe`) and the legacy build (`trdclegacy.exe`). Every case
other than the new ones passed (295 runs). The new cases gave the same result
in both builds.

| Case | 98 SE | Me | 98 first edition |
|---|---|---|---|
| `gone` | FAIL: depth cap (`!class_overflow`) | FAIL: depth cap | FAIL: read not held |
| `halt` | FAIL: depth cap | FAIL: depth cap | FAIL: read not held |
| `sync-gone` | FAIL: depth cap | FAIL: depth cap | FAIL: read not held |
| `stop-held` | FAIL: depth cap | FAIL: depth cap | FAIL: read not held |
| `cancel-held` | FAIL: depth cap | FAIL: depth cap | FAIL: read not held |
| `burst` | pass | pass | pass |

- **98 SE and Me.** These cases reached the nesting cap of 16. That is the
  cycle of section 2.7, reported as a test failure and not a host crash.
- **98 first edition.** This policy never sends again from a completion, so its
  nesting stayed bounded. Its cases failed only because the read sent after the
  notice was completed at once rather than held (`ClassCheckHeld`).
- **`burst`.** This case passes before and after the fix. It guards the Draining
  flag.

The cases are built and run by the NT host suite, `src/nt/test/hosttest.py`
(steps `trdcclass ...` and `trdclegacy class-...`). A fixture run of one case
is `trdclife.exe class-98se-gone` or `trdclegacy.exe class-98se-gone`.

With rule R1 in the read case, every run passes in both builds: the 295
earlier runs and the 36 model runs. The host suite's source check of the read
case passes. Three source mutations fail as required:

- Restoring the halted-read branch fails `class-98se-gone` and `class-me-gone`
  on the depth cap.
- Queueing a halted read without its cancel routine fails `class-98se-gone` on
  invariant I7.

### 11.2 Guest readings

The legs ran on test machine A through the guest queue, one reading each unless a row says
otherwise. Every row is an emulator reading. The 98 SE and 98 first edition legs
ran the legacy x86 package built from the merge of `wt/winhid-98touch`
(`7cd1df23`); `RDCTCH9X.SYS` is the same file at the merge that followed it
(`1a76ca7e`), which changed only the replug probe. The NT legs ran the NT image
built from `25630411`, the commit that `1a76ca7e` merged.

| Package file | SHA-256 |
|---|---|
| `RDCTCH9X.SYS` (98 SE, 98 first edition) | `f9b3071431f697f59ee7b9faa31aa3e8568b2b92505365988ac32ba639420aa1` |
| `RDCTCH9X.INF` | `8ade8e73c23554b3448fae46a3f4a1f4f079dc9b51bab0ae18919cddae275235` |
| `RDCPROBE.EXE` | `27ba12f58d2d4ca0521825a7e9c48b04e3ca7992d1688ef65b57b3bc5f4aab98` |
| `RDCPRB4.EXE` | `ab868d4ff64fb9076fdfcb4420fd11d4e4d646d271e26baf6e26c39c6022c9bc` |
| `RDCTOUCH.SYS` x86 (XP) | `bd64262fdf7ae509d36e92e597a324c175d8f44a3bf26719a4e87445d58d2309` |
| `rdctouch.sys` amd64 (7 x64) | `81393d90c86b00813e9bbca5436d54a376fa70800d3f5e9e13e00080ff749980` |

| Reading | System | Result |
|---|---|---|
| 98se-main-1, 98se-main-2 | 98 SE | Install, gestures, `ctl-held`, `ctlget`, `ctldeny`, `diag`, touch unplug, the pen exercise, pen unplug, the `TouchHoldTime` write, restart and the final phase. `s54 bound` moved. Three starts each ended normally, no reset at either unplug, E0 END reached |
| 98fe-main | 98 first edition | The same main reading. The unplugs did not hang it; three starts ended normally, E0 END reached |
| 98se-replug (first) | 98 SE | Failed at the standby step: the standby request returned FALSE (error 183) before QEMU left the running state. The base had no ACPI power management (section 11.3). The steps before it had passed |
| 98se-replug, standby step left out | 98 SE | Touch unplug and replug three times, then the pen once. After each unplug `diag` showed the disconnect logged once, the device left the tree and no refusal was recorded; after each replug the device had problem 0 and `s54 bound` moved. All 18 checks passed. The CPU log shows a reset only at each start |
| xp-2 | Windows XP x86 | The unplug and replug of the T2 control routine: `ctl-replug`, `unplug-loaded`, `replug-tree` and `same-load` passed |
| 7x64-2 | Windows 7 x64 | The same four checks passed |

The first XP and 7 x64 readings (`xp`, `7x64`) failed `ctl-replug`: the replug
probe still expected the control version without the status capability bit, so the
replug was skipped. The probe fix (`25630411`) is what the second readings ran on.
The Windows Me probe leg is not part of this list.

### 11.3 Standby and resume on Windows 98 SE

The suspend and resume steps of section 9.1 first had no reading, and the cause is in the emulator, not in RDCTOUCH.

- **The stock 98 SE base has no ACPI.** `w98se-nonusb.qcow2` installed with the Plug and Play BIOS and APM: its `Enum` has no `ACPI` key and the registry lists `*PNP0C05`. The emulator's BIOS refuses an APM suspend, so `SetSystemPowerState` returned FALSE and the machine never left the running state.
- **ACPI bases enter standby.** Two ACPI installs of 98 SE (one with a third-party USB stack, and `win98-clean.qcow2` with Windows' own USB stack) take the emulator to `suspended` within two seconds when Stand by is chosen in the Shut Down dialog.
- **The stock emulator does not finish the resume.** A wake resets the CPU and the devices and the BIOS jumps to the waking vector, as for a deep sleep. Windows 98 SE entered a light standby and expects to run on after the write that suspended it. It did run again after the wake and the timer interrupt kept arriving, but the Shut Down dialog stayed on the screen, the clock stopped and COM1 stayed silent. A different sleep state table, `-icount`, `-cpu pentium2`, other wake delays, a wake by key press and resuming with stop and cont changed nothing.
- **A wake that keeps the state works.** With one change to the emulator's PC machine, an option `wake-keeps-state` (off by default) that makes a wake return without a reset, Windows 98 SE finishes the resume: the Shut Down dialog goes away, the clock runs and the guest script goes on to its end. This emulator build is used only for the standby step; every other reading uses the unchanged emulator.

Reading with the changed emulator, `win98-clean.qcow2` (Windows' own USB stack), package of 11.2, replug and standby reading:

- The standby with both devices bound went to `suspended` and the wake after 5 s returned the guest to `running`; the guest script reported the standby step done.
- After the resume the touch screen was still bound (problem 0) and moved the pointer. The touch screen unplug after the resume logged the disconnect once, with no refusal and no reset.
- The second and third touch replug and the pen replug passed all their checks.
- **One check failed in one of three readings and is explained.** In the first reading the first touch unplug showed `USB unconfigure request failed (C000009C)` in the diagnostic ring but no `interrupt reader halted` line (check `touch1-diag`). Two repeats with the same package and base passed all 18 checks, and `touch1-diag` showed the `interrupt reader halted` line both times. Every other unplug of the three readings logged it.
  - **Cause in `src/wdm/rdctouch.c`.** On Windows' own USB stack an unplug first fails the pending interrupt read with `C000009C`. The driver retries the read, and after `READ_FAILURE_LIMIT` (3) failures `CountReaderFailure` halts the reader and the worker thread logs `interrupt reader halted`. If the removal reaches `Stop` before the third failure, `Stop` takes and cancels the pending read itself (`TakeReads`), waits for the reader to go idle (`X->Idle`), marks the device stopped in the evidence table and frees the configuration. No halt happened, so no halt line is logged. Because the reader never reached `ReadGone`, `FreeConfig` then sends the unconfigure request, which fails with `C000009C` on a device that is already gone; that failure is logged in both orders.
  - **Effect.** Only the diagnostic line differs. The read is cancelled and completed in both orders, no read is left queued, the device left the tree, the replug bound again with problem 0 and the pointer moved. The check expects a line that a quick removal does not write. This is a timing difference between the removal and the retry delay of the failed reads, not a defect of the unplug handling. A removal that wins the race leaves no disconnect line in the ring, only the stopped state of the device in the evidence table; the check could also accept that state.

### 11.4 The kept image, a replug reading on Windows 98 SE

Emulator reading, one run each: the 9x kit with the anchor of record 0002
section 6.3 (`RDCTOUCH.SYS` SHA-256 `0bbe1638...`) and the kit built without
it (`14c0f178...`), installed by Setup on `w98se-nonusb.qcow2`
with a simulated USB touch screen. After a restart the screen was unplugged and
plugged again four times, held away for at least 62, 22, 39 and 64 seconds
of the host's time. In both runs, after every replug and again after a drag, every
devnode of the screen that was there before the first unplug was back with
problem 0, and each drag arrived. The installed `RDCTOUCH.SYS` compared equal
to the kit's in each run.

The probe helper used numbers its log with a first line that the judge did not
know, so both runs first failed on their drags; the verdicts are from the same
logs judged again with that line skipped.

Not read: whether the image stayed loaded or was freed and loaded again; 98
first edition, Me and 95.
