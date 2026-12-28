# Windows 9x I2C read trace host evidence

The Step A host suite ran 66 cases with one optional staged early-9x
comparison skipped. The trace cases checked package selection for both
new reading names and verified that item 2 retains setup and heartbeat
lines, deduplicates overlapping captures, and computes counts and gaps.

The three existing diagnostic results for Windows 98 SE reported an
active level-2 log before the I2C descriptor and TCH0 start messages.
The Step A SSDT names only an I2C serial bus resource for TCH0 and
leaves data-ready unwired. The shipped setup messages require a GPIO
resource, so the Step A setup decision was absent from the text log.

With RDCH_I2C_TRACE=1, the Windows host VxD lifecycle executable
passed 4179 checks. The poll fixture observed the heartbeat, a no-GPIO
read and the count including a skipped poll. It also retained the test
that reads on keyboard-bearing devices produce no report log. The ring
fixture exercised wrap and short reads at the trace size. The trace VxD
passed its stack, log and DDB checks. The matching Win32 client passed
its manifest and import checks. The normal binary lacked the trace marker.

The full quick host run returned zero for the 386 build, 9x build,
Windows VxD tests, and WSL coexistence suite. The normal VxD passed
4176 lifecycle checks. The source log checks passed for the pinned
platform.

The initial host checks had no Windows 98 SE or Me guest observations.

With the Win32 waits, run-host.sh reported 67 tests with one optional
early-9x comparison skipped. The batch fixture checked that every wait
uses STEPAUX sleep with a numeric argument.

Replaying the saved t_b2 and t_b3 emulator traces through the Win32-wait
change's host judge gave maximum read-or-heartbeat gaps of 3209, 4424 and
5437 ms for t_b2 and 8781, 8833 and 10037 ms for t_b3, in boot, pre-HOME
and post-HOLD capture order. The overlapping captures predate the Win32
waits. Later runs with the rebuilt STEPAUX.EXE still showed stalls.

## Timer trace

In the saved Windows 98 SE emulator logs, the longest intervals between
consecutive heartbeat lines in the post-HOLD captures were 6782 ms,
10025 ms and 10039 ms for w32a, w32b and t_b3, respectively. Those logs
predate the timer records and show when the polls stalled. The timer-entry gap and the pending poll age are now measured
independently of the read-or-heartbeat gaps.

The Step A host suite ran 67 tests with one optional comparison skipped.
The fixture retained timer records in item 2, deduplicated overlapping
captures while preserving repeated records within a capture, and checked
recovery outcomes and both timer maxima.

## Step A item 2 emulator outcomes

| Rig or kit | Box | Runs | Pass | Fail | Not observed |
|---|---:|---:|---:|---:|---:|
| Ungated rig | 3 | 9 | 5 | 4 | 0 |
| Gated rig with retry | 3 | 16 | 9 | 0 | 7 |
| Trace kit before Win32 waits, isolated | 2 | 4 | 2 | 0 | 2 |
| Trace kit with Win32 waits, isolated | 2 | 1 | 0 | 0 | 1 |
| Trace kit with Win32 waits | 3 | 2 | 1 | 0 | 1 |
| Timer-trace kit, isolated | 2 | 3 | 1 | 0 | 2 |

The stalls persisted with Win32 waits and with a single guest on test machine B.
The isolated timer-trace readings t13_1 and t13_3 had no arm-zero,
queue-failed or entry-gap records. EV_POLL remained pending for 6414
and 6435 ms, respectively, while the timer kept running. The longest
poll gaps were 6435 and 6446 ms. The readings locate the stall in the
dispatch path that includes Appy time. The guest-side blocker remains
unidentified. See [record 0024](../design/0024-i2c-read-trace.md).

## Host verification after the timer retry revert

The quick host run returned zero for build-386, build-9x, vxd-test.cmd
and wsl-build.sh. The shared VxD lifecycle harness passed 1084 checks,
two fewer after removal of the immediate retry fixture. RDCHID life
passed 4176 checks normally and 4179 with RDCH_I2C_TRACE=1. The trace
VxD and matching Win32 client built successfully. The normal VxD
lacked the trace marker and the trace VxD contained all five timer
markers. The source log inventory check passed against the pinned
platform. The Step A host suite ran 67 tests with one optional
early-9x comparison skipped.

## Poll stage trace

With platform pin dae4c82, the normal and trace Windows 9x VxDs and
the matching trace Win32 client built. The stage and pending markers
were present in the trace VxD and absent from the normal VxD. The
trace RDCHID lifecycle fixture passed 4184 checks. It held the
priority event and the Appy callback separately, checked both entry
ages, and observed one pending maximum and one stage summary for
the sampled window. A later window retained the short entry ages.

The Step A host suite ran 67 tests with one optional early-9x
comparison skipped. The overlap fixture checked the per-capture
stage maxima and the appy, event and unknown labels. The WSL host
suite passed on retry after correcting the temporary directory path
in the launch environment. No guest stage reading was taken.

## Win16 blocker control

The Step A host suite ran 71 cases with one optional early-9x comparison
skipped. The old-kit fixture recorded an 8000 ms in-block read gap and no
held drag, classified blocker-control. The new-kit fixture recorded a
100 ms gap and passed the held drag and disable/release checks. The
suite also rejected a 500 ms gap and incomplete block evidence.
Open Watcom produced a Windows NE BLOCK16.EXE. No blocker guest
reading was taken on Windows 98 SE or Me.


The revised judge was checked with run-host.sh on the Windows host.
The suite ran 79 tests with one optional early-9x comparison skipped.
Replaying the single saved Windows Me emulator reading (hmw3g-bkme-old-2)
classified the 6491 ms gap as blocker-control. The saved Windows 98 SE
emulator reading (hmw3g-bk98-old-2) ends its post-HOLD trace at tick
310500, before the 552654-560654 block. The replay reports incomplete
bracketing evidence. Synthetic 98 SE fixtures exercise the zero-payload
gap with reads on both sides and rejection when a bracket is missing.


## Priority event holder controls (parked branch only)

The holder lines, the E9 mirror, the holder-control fixtures and the 4468-check
figure below describe the parked branch. This tree does not build them, and
the 98se-ctl-* readings do not belong to it.

In the saved Windows 98 SE emulator reading s14_1, the boot, pre-HOME
and post-HOLD captures report event-entry maxima of 6701, 6717 and
6718 ms. All three classify the longest poll gap as event. That places
the observed wait before priority callback entry. The reading does
not identify the VM, the owner of a critical section, or the event's
specific wait condition.

The Windows 98 DDK VMM.INC gives 6Bh as Always_Sched, Wait_For_STI,
Wait_Not_Crit, Wait_Not_HW_Int and Wait_Not_Nested_Exec. The trace
samples only a queued priority event, starting once its age exceeds
200 ms and at least 500 ms apart. Each holder line carries plat_ms,
pending age, current and system VM handles, critical owner and raw ECX
claim word, current-thread nested status, and VMM reentry count. VM
handles are eight hexadecimal digits. The claim word can contain the
V86 mutex count in its high word. Zero claims yield owner zero. Claims
and nested status are -1 when unavailable. A sample in a DOS VM
describes that VM and thread at callback time.

The DDK Other help topics Get_Cur_VM_Handle, Get_Sys_VM_Handle,
Test_Sys_VM_Handle and Get_Execution_Focus mark those queries
as asynchronous. The sample uses the first two. The reentry counter
is the interrupt-time check described by Get_VMM_Reenter_Count.
Time-Out Callback Procedures places ordinary Set_Global_Time_Out
callbacks at unrestricted event time. The sample queries
Get_Crit_Status_No_Block and Get_Nest_Exec_Status there, before the
driver masks interrupts and with a zero reentry count. Their topics
do not mark them asynchronous. Get_Crit_Section_Status can complete a
delayed release and switch VMs, so the trace uses the nonblocking
query. The nested value describes the current thread only. A zero
reentry count or a sample with zero claims leaves other priority
event wait conditions possible.

The trace build emits the same bytes the RDCHID log retains, using
PLAT's byte-write convention and CRLF on port E9. The host judge uses
debugcon-b4.log for all controls. This includes b4 startup and
shutdown, and read gaps are measured between observed reads. The
quiet controls start host taps when the I2C setup trace appears.
The guest wait starts when its Run entry starts, so that first tap
can precede the desktop wait. The full Step A flow remains the heavy
control and exercises the COM1 transfers. A comparison of idle
against DOS box isolates the presence of that DOS VM and its waits.
Comparing DOS box against heavy adds serial traffic and the other
Step A activity together. Comparing the same control under both
actual accelerators tests whether the observed stalls depend on the
accelerator. E9 logging itself adds port writes to each trace build.

The s14_1 post-HOLD snapshot contains 23 event entries over five
seconds, with a median interval of 6724 ms. Across the four saved
s14 snapshots, the post-HOLD maximum ranges from 6169 to 6904 ms,
and all four classify the longest poll gap as event.

The Step A host suite ran 73 cases with one optional staged comparison
skipped. The holder-control fixtures checked the quiet boot exit and
tap schedule, package selection and accelerator argument, and the
judge's percentiles, slow seconds, gaps and dominant handles. The
trace RDCHID VxD lifecycle suite passed 4468 checks, including the
holder age threshold and interval. MSVC6 produced subsystem 4.00
console STEPAUX.EXE and GUI IDLE.EXE. No holder-control guest jobs
were submitted.

## Item 2 startup window

The Windows 98 SE controls measured about 110 seconds of guest uptime
with the system VM in the VMM critical section and the touch poll event
stalled. Item 2 starts HOME and the held-drag probe only after guest
uptime reaches 120 seconds. The 17-pass series starts its item 2 timing
at or after that threshold. Control readings retain their startup flow.

The judge uses the guest tick in position-before-home as
guest_uptime_at_home_ms. A tick below 120000 ms yields NOT-OBSERVED with
classification startup-window. The trace evidence measures subsequent
read gaps and event-entry ages using the post-wait snapshot as a
boundary on the driver clock. The Step A README describes the boundary
and the evidence available from earlier captures.

The Step A host suite ran 76 cases, with the optional early-9x
comparison skipped in the passing run. The new fixtures checked the
batch gate, verdict at either side of 120000 ms, and trace selection
with different clock origins. A separate attempt at the optional
comparison reproduced the same fixture failures on the base revision.
The MSVC6 console build passed host checks for waiting, immediate
return and rejecting an out-of-range target. No guest job was submitted.
