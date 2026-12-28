<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHMON host checks

The initial run of `python -u src/nt/test/hosttest.py` on Windows used MSVC 6.0,
the NT 4.0 DDK, WDK 7.1 and the pinned platform checkout. The suite
exited zero. It printed 314 passing step records, including 89 regular
steps, 15 mutation summaries and 210 individual mutation checks.
There were zero failed steps. Both `rdchmon host` and `rdchmon build`
passed.

For the follow-up, the NT host suite ran in portions on the same kits
and pinned platform checkout after Windows process startup delays.
The final tally was 311 passing step records (86 regular steps, 15
mutation summaries and 210 individual mutation checks) and zero
failures. Both RDCHMON steps passed. The three local Git fixture steps
(`pin clone`, `pin clean clone`, `pin staged addition`) were skipped
because the run prohibited Git writes. The image checks passed on a
rerun with the installed `pefile` package on the Python path.

Before the helper logic was implemented, compiled the new fixture with
temporary placeholder functions in the build output directory. The test
executable exited 1 after 24 failed assertions. Those failures covered
the key strings (7), executable-list matching (5), the Windows version
table (8) and the autoscroll speed curve (4). The arrived USBWIN parser,
compiled separately against the key assertions, failed on the unknown
name in `Alt+Bogus+Left`, the five-key chord and `Alt+0xG4`. The
finished logic passed all 24 assertions.

The follow-up logic fixture covers 40 assertions. Its nine Windows
version rows check both the feature flags and the X-button default,
including NT 3.5 and the NT 4.0 SP3 boundary. Six assertions cover the
middle-button policy, including mode 2 with a vertical bar, a horizontal
bar and neither. In a scratch build using the old version default and
middle-button predicates, four X-button defaults failed (2000, XP,
Vista and 7) and two mode 2 cases failed (vertical and horizontal
bars). The updated fixture reported zero failures.

With mocked device calls (not in the suite), the previous helper
dropped a one-`LONG` wheel answer and failed to reapply base capture
when the mouse wait reported that it had been dropped. The updated routines passed those
cases, the two-`LONG` reply, a complete and a partial mouse event, and
the optional capture reply in immediate and pending completions. The
fixture also checked that an absent capture reply is accepted and a
partial reply is rejected.

Source checks outside the suite found the old timer name and no capture output buffer
in the previous helper. Both revisions passed the check for
`GENERIC_READ` with read/write sharing. The updated helper uses
`HelperTimer` under the machine key, with default 1. Source checks
also verified the updated settings documentation and USBWIN provenance.
All six SHA-256 hashes matched the first-arrival Git blobs.

The MSVC 6.0 build linked a 32-bit Windows subsystem 3.10 executable with
`/NODEFAULTLIB`. The import check accepted the production executable.
In the earlier manual check outside the suite, a scratch build replaced
the indirect call of `GetVersionExA` with a direct call and used the
same link flags and libraries.
`build.py --check-imports` exited 1 and reported
`kernel32.dll!GetVersionExA is absent from the NT 3.1 export list`.

## Button events, startup retries and settings

The NT host suite ran on Windows with MSVC 6.0, the NT 4.0 DDK, WDK 7.1
and the pinned platform checkout. It exited zero with 321 passing step
records (89 regular steps, 16 mutation summaries and 216 individual
mutation checks) and zero failures. All three RDCHMON steps passed.
The three Git fixture steps (`pin clone`, `pin clean clone` and
`pin staged addition`) were not run because they require Git writes.

The monlogic fixture covers 51 assertions, including both ends of each
settings range and all three middle-button modes. In a scratch MSVC 6.0
build with the previous default-on-out-of-range behavior and the legacy
middle-button predicate, the current fixture failed five assertions.
The two settings each failed below and above their range, and mode 1
failed without a scroll bar on the legacy path. The current fixture
passed all 51 assertions.

A scratch MSVC 6.0 fixture with mocked Win32 calls (not in the suite)
ran the button-event and timer paths. The previous helper reopened on an unsolicited
button event and missed both timer retries, failing three of ten
assertions. The updated helper passed all ten. An
unsolicited button event was reset without reopening. A failed
completion and a short reply still reopened the device. The first
retry started a device at five seconds, and the next retry probed only
devices that had no worker.

The suite's `rdchmon planted import` step builds a scratch copy of the
helper through its normal build entry point with a direct call to
`GetVersionExA`. The step requires exit status 1 and the missing NT 3.1
export diagnostic. In a scratch run of the same step with the build's
call to the import check removed, the helper build exited zero and the
step reported FAIL.

No guest or hardware run was performed.

## Slice 7b dispatch and request lifetime

The MSVC 6.0 fixture uses the PS/2 control image's real dispatch, channel
and pinch agent entry. The Win32 shim builds buffered IRPs and can delay
completion notification after the driver completes an IRP. The fixture
passed 101 checks, including bit 20 negotiation, a pending wheel wait and
a gathered zoom reply, Ctrl make and break at the 150 ms quiet boundary,
physical Ctrl preservation, refusal of a second file, and cancellation
on IRP_MJ_CLEANUP before IRP_MJ_CLOSE.

The capability mutant failed the bit 20 assertion. The third-LONG mutant
failed the pending zoom reply assertion. Five request lifetime mutants
also exited 1 with assertions: waiting before close, omitting the wheel,
mouse or control wait during drain, and omitting close on reopen. The
fixture diagnostic strings are draft wording.

The complete NT host suite ran on Windows with MSVC 6.0, the NT 4.0 DDK,
WDK 7.1 and the pinned platform checkout. It exited zero with 451 passing
step records: 135 regular steps, 35 mutation summaries and 281 individual
mutation checks. All three disposable Git fixture steps passed. The
production helper passed the NT 3.1 import check, and the planted direct
GetVersionExA import was rejected. No guest or hardware run was performed.

## Port policy, capture and retry

On the pinned platform checkout, MSVC 6.0, the NT 4.0 DDK and WDK 7.1,
the NT host suite and focused reruns accounted for 488 passing step
records, including 133 regular checks, 315 individual mutation checks and 40
mutation summaries. The three local Git fixture steps were omitted
because they write the fixture repository. WDM x86 and amd64 builds,
legacy image checks, and the RDCHMON NT 3.1 import gate passed. No
guest readings were taken.

The baseline checks reproduced the public and internal port policy
mismatches, suppression on a read-only capture, an out-of-range button
source, the stalled name-collision retry, cross-port button pairing,
and keyboard-child zoom entering the ordinary wheel path. The helper
fixtures also reproduced stale state after device loss, replay of an
observed middle click, and suppression by the low-level hook without
a writable capture handle.

The passing checks cover both port requestor modes, the PS/2 filter
refusals, and the 808h read-only downgrade while 806h and 807h remain
available. The UI fixture rejects an invalid source, clears replay,
autoscroll and zoom on loss, and passes through observed middle clicks.
The collision fixture frees the name without a host service pass and
checks last removal and unload. The two-port fixture pairs a release
across a capture reset. With WheelMode 2 and a pending helper wait,
the keyboard-child wheel reaches the mouse class without completing
that wait. The direct route is also checked with Ctrl held.

The lower power fixture pends D3 and fails it before the PDO. The
request's lower completion belongs to the pinned host and is not
visible to the wrapper. The baseline showed no immediate rollback.
The fallback check verifies that new makes stay blocked and a
successful D0 reaching the PDO reopens the route. The fixture
also checks release of the host remove lock after the failure.

## Handle access and retry thread creation

The RDCHMON dispatch fixture models the I/O manager's per-handle access
check ahead of the real control dispatch and input channel. A reduced
grant uses the same file object as the original writable handle. On the
baseline, 808h accepted the grab bit from that duplicate and the helper
used 808h on the writable handle. The updated fixture passed 125 checks.
The duplicate can observe through 808h and is denied 809h. RDCHMON uses
809h on a writable handle and 808h on a read-only handle. The fixture killed
mutants that used the file object's write mark for 808h, removed the write
access field from 809h, always used 808h in the helper, or skipped the
809h input length check.

The WDM SMBus and HID over I2C control fixtures failed the first thread
creation with STATUS_NO_MEMORY. On the baseline the driver tried during
install, missed the control failure report, and made no second attempt.
The updated fixtures passed 484 and 483 checks respectively. The first
publication attempt within AddDevice reported the thread failure through
the log and refusal hook. The next AddDevice publication attempt created
the thread. Both fixtures killed the mutants that skipped the next
attempt or omitted the failure report.

The NT host suite used MSVC 6.0, the NT 4.0 DDK, WDK 7.1 and the platform
checkout at 0becd7e. It exited zero with 498 passing step records
(133 regular steps, 322 individual mutation checks and 43 mutation
summaries). The three disposable Git fixture steps were skipped because
they write Git metadata. The legacy link maps, WDM x86 and amd64 builds
and RDCHMON NT 3.1 import gate passed. This was a host run.

## Capture-loss notice

The affected fixtures from the NT host suite used MSVC 6.0, the NT 4.0
DDK and the pinned platform checkout. On the original code, the input
and dispatch fixtures missed the expiry, overflow and console handover
notices. The window fixture left the lost source's state in place.

The legacy input fixture passed 112 checks. The WDM fixture passed
185 on the Vista and Windows 7 version rows and 182 on each of the
other seven version rows. The dispatch fixture passed 173 checks.
It observed expiry and overflow notices through 807h, verified the
next press after the helper reapplied capture, and checked that a
wait pends when the caller ignores the notice. The old helper model
reapplied capture from the reply flags alone. The window fixture passed
seven checks, including retrying the loss post before capture reapply
and clearing that source's replay and autoscroll while preserving zoom.

The fixtures caught all 36 capture-loss mutants and all existing
mutants for the affected fixtures. The full suite and guest runs
were outside this run.

## Ctrl ownership during pinch

The focused NT host run used MSVC 6.0, the NT 4.0 DDK, WDK 7.1 and
the pinned platform checkout. Before the change, the new monlogic
checks exited 1 with two failures. A burst released Left Ctrl while
the user held it, and a silently dropped make still produced a wheel
and a break.

With the change, tmonlogic reported zero failures. Its model checked
the Ctrl state visible to applications, including physical Left and
Right Ctrl, AltGr, dropped and refused input, and failed or vanished
hooks. The dispatch fixture passed 173 checks. The window fixture
passed 215 checks, including cleanup while Left Ctrl was held, the
release timer, the 8-byte wheel wait after a failed hook probe, the
exception filter, and release before scroll, shortcuts or autoscroll.

The affected fixtures caught all 87 mutants in the focused run. The
RDCHMON image passed the NT 3.1 import check. The full NT host suite
and guest runs were outside this run.

## Older peers and mouse hook recovery

The focused run on Windows used MSVC 6.0, the NT 4.0 DDK and the pinned
platform checkout, with the same options as the RDCHMON steps of the NT
host suite. WDK 7.1 was configured. With the helper code unchanged, the
new dispatch checks failed on both immediate and pending 809h rejection.
The window fixture failed on Ctrl events eaten by the downstream hook,
worker and hook posts to a full queue, the exclusion cache, hook
replacement, and autoscroll cleanup on position failure and session
changes.

The updated dispatch fixture passed 270 checks. Its writable older peer
rejected 809h both immediately and at completion. The helper repeated
capture on the same handle with 808h, stripped grab, and received both
wheel and button events. Other errors and Stop did not trigger fallback.
The window fixture passed 309 checks. It drove the real worker, window
and hook procedures with simulated Win32 calls. It observed the loss
post retry before the next mouse wait, release pairing across hook
replacement, driver capture after an installation failure and a return
to the hook. It also checked the legacy capture path, zoom when session
notifications are unavailable, and the message pump during hook
shutdown.

The logic fixture reported zero failures. All 120 RDCHMON mutants were
caught. The production executable passed the NT 3.1 import check, and
the planted direct GetVersionExA import was rejected. The full NT
host suite and guest runs were outside this run.

## Capture negotiation, device loss and a stalled window

The focused Windows run used MSVC 6.0 with the NT host suite's
tmonmessages options. The window fixture ran the helper's worker,
window and hook code with simulated Win32 calls. Before the helper
change it exited 1 with 16 failed assertions. The older peer swallowed
a zero-capture click, the worker posted device loss with the old handle
still open, and the stalled hook continued taking new presses.

The updated fixture passed 350 checks. With XButtons off, both writable
peers received an initial zero-flag 809h request before the wheel wait.
The older peer returned invalid function and received an 808h request
on the same handle. Its press and release reached the hook chain and
were posted as observed events. The current peer's click was swallowed.
On device loss the worker dropped its hook writer, closed the handle
and drained the requests before the first post attempt. The queue
refused that attempt. The worker reopened only after the retry was
accepted and negotiated capture on the new handle.

With an active grab and a stalled window whose queue still accepted
posts, new clicks reached the chain without any posts. The release of
the previously swallowed press was posted and stayed swallowed. The
first passed press advanced the epoch once per stall. When the timer
resumed, it ended the autoscroll and an older queued press had no
effect. The fixture also checked the first click before the timer,
the 500 ms and 1000 ms boundaries, and tick-count wrap.

The window fixture caught all 89 mutants, including 19 added for
these rules. The production executable passed the NT 3.1 import check.
The full NT host suite and guest runs were outside this run.

## Button capture handover and exit retry

The focused Windows run used the configured kits, the pinned platform
checkout and the NT host suite options for both fixtures. Before the
helper change, both fixtures built and exited 1. The dispatch fixture
saw an 808h request after 809h rejection and mouse waits continue while
the window tick was stale. The window fixture saw duplicate middle
button handling, missed left and right clicks during read-only
autoscroll, and failed to retry /exit when the queue was full.

With the helper change, tmondispatch passed 340 checks and tmonmessages
passed 386. The dispatch fixture uses the real PS/2 channel with a
simulated clock and Win32 calls. It observed wheel delivery during the
stall and a single click reaching the class after capture expired.
After the window resumed, the worker posted the loss notice before
reapplying grab. The window fixture checked both middle press orders,
a ready driver reply during handover, reverse handover, both bits of
the asynchronous button state, and /exit with a draining or persistently
full queue.

The earlier expectations for an 808h retry, a hook press before the
first timer turn, and ending driver-started autoscroll at hook recovery
were updated to record 0009. The recovery fixture still checks that
hook replacement clears hook-owned state and pairs a swallowed release.
It also checks that a click through the returning hook ends an
autoscroll started by the driver.

The two fixtures caught all 146 mutations. The RDCHMON logic checks
and the NT 3.1 import check passed. The import check rejected the
planted direct call. The full NT host suite and guest runs were
outside this run.

## Stale capture, held drag and X-button routing

The focused Windows run used MSVC 6.0, the NT 4.0 DDK and the pinned
platform checkout with the NT host suite's fixture options. Both
fixtures built against the previous helper and exited 1. A pending
807h wait kept the old capture in force during a window stall. The
previous helper dropped a held drag's capture on hook return,
requested driver X capture on Windows 2000 and later, released held
shortcut modifiers and posted autoscroll while owning pinch Ctrl.

The updated dispatch fixture passed 747 checks. It ran the real
PS/2 channel and the helper's worker and mouse hook. A hardware
edge went to the channel first and surviving class edges went to the
hook when the version supported it. The fixture checked middle, left,
back and forward in the NT 4.0 SP2, NT 4.0 SP3, Windows 2000 and Windows 7
version rows with writable and read-only handles. It checked the driver-owned
middle release when the hook returned, including a held drag and an
ordinary middle click. On the modern driver fallback, two X presses
in one grab reply ended autoscroll without sending a shortcut.

The stall trial observed 250 ms wakes with the mouse wait parked,
a zero-flag capture request past the one-second boundary, a complete
middle click reaching the class, and wheel delivery continuing. The
worker parked without a timeout after capture reached zero and
reapplied capture after the window accepted a retried loss post. This
replaces the earlier test that withheld new waits until driver expiry.

The window fixture passed 456 checks. It checked the published X
setting, paired releases after failed posts and stalls, the complete
modifier sample before injection, and the order of modifier release.
Autoscroll advanced its clock without posting during pinch and
resumed after Ctrl release. Esc, a left click and loss of the pointer
position still stopped it during the pause.

The two fixtures caught all 176 mutants. The RDCHMON logic fixture
reported zero failures. The production executable passed the NT 3.1
import check. The full NT host suite and guest runs were outside this run.

## Lost middle release, queued dismissal and Ctrl on close

The focused Windows run used MSVC 6.0, the NT 4.0 DDK and the pinned
platform checkout with the NT host suite's RDCHMON options. All three
fixtures built against the previous helper and exited 1. The dispatch
fixture left the middle press held after capture went to zero. The
window fixture saw a queued press send a shortcut or restart
autoscroll after dismissal. It missed X clicks in the fallback, rearmed
the retry timer for a detent, and quit with a Ctrl break still owed. The logic
fixture saw a wheel and a later break deadline while the keyboard hook
needed renewal.

The dispatch fixture ran the real PS/2 channel. With an unread completed
middle press, the worker applied zero capture before posting the press.
The program saw the subsequent physical release without a driver
reply. The next tick cleared the hold for a click and ended autoscroll
for a drag. The fixture also checked delayed Windows press state, both
asynchronous key-state bits and a late release message.

The window fixture used the key state and input counts seen by a program.
Two queued X clicks or two queued middle clicks only dismissed
autoscroll. Either X button could dismiss it through the fallback, and
an old press could not dismiss a new autoscroll. The existing hook
checks now expect the grab flag on presses taken during a grab. The
replay cleanup checks use a press taken under the ordinary middle
policy.

A detent while a break was owed and the hook needed renewal sent no
input, left the break deadline alone and did not rearm the timer. During
close, autoscroll stopped at once and a second close kept the original
deadline. The window quit after a renewed hook released Ctrl, or at
five seconds with Ctrl still down when all breaks were dropped.
The window also checked the immediate close paths and one break attempt
at end of session.

The dispatch fixture passed 825 checks and the window fixture passed
559. The logic fixture reported zero failures. The three fixtures
caught all 231 mutations. The production executable passed the NT 3.1
import check. The full NT host suite and guest runs were outside this run.

## Middle handover, observed X presses and the origin marker

The focused Windows run used MSVC 6.0, the NT 4.0 DDK and the pinned
platform checkout with the NT host suite options for tmondispatch and
tmonmessages. With the helper unchanged, both fixtures built and exited
1. The dispatch fixture failed two assertions for queued X presses.
The window fixture failed 19 assertions on the duplicated middle press,
its release, the marker, nested scroll bars and a queued X press.

The updated dispatch fixture passed 1515 checks. The real PS/2 channel
reported X buttons on a read-only handle in the simulated NT 4.0 row.
The helper sent keys before any autoscroll and for presses posted after
dismissal. Two downs in one observation posted at the tick of dismissal
sent no keys. Two observations posted before tick-count wrap and
dispatched at and after wrap also sent no keys.

The window fixture passed 602 checks. Hook-first and device-first
middle presses left the original hold in place. Its release ended a
drag or left click-started autoscroll running until a later press. An X
press already in the queue when a timer ended autoscroll sent no keys.
The marker stayed hidden through the topmost refresh when only the
cursor was needed, and showed at the origin when a writer was available
or the cursor API was absent. Vertical and horizontal scroll messages
went to the immediate parents of nested controls.

The two fixtures caught all 210 mutations, including the four added for
these rules. The production executable passed the NT 3.1 import check.
The full NT host suite and guest runs were outside this run.

## Full queue recovery and brief autoscroll drags

The focused Windows run used MSVC 6.0, the NT 4.0 DDK and the pinned
platform checkout with the NT host suite options for tmondispatch and
tmonmessages. Both fixtures built against the previous helper and
exited 1. The dispatch fixture failed two assertions for a drag that
ended before the release tick. The window fixture failed 14 assertions
on refused worker posts, the origin marker and releases before the
first tick.

With the updated helper, tmondispatch passed 1514 checks and
tmonmessages passed 672. The simulated queue refused a button post, a
Count 0 capture-loss notice and a stall-recovery notice in separate
trials. In each trial the worker closed the old handle and both waits
were collected before the queue accepted device loss. The worker then
reopened, reapplied capture and posted the next press.

The earlier notice checks now expect one post and capture reapply on
the same handle when the queue accepts the notice immediately. The
lost-release check now expects an out-of-zone pointer at release to
end autoscroll, including when the tick infers the release. The window
fixture also checks that a held drag can return to its origin, an
unreadable position adds no drag, and movement after a latched release
leaves autoscroll active. Losing the last writable handle hid the
hook-started marker on the next tick, and a returning writer left
the marker hidden.

The two fixtures caught all 213 mutants across 36 groups. The full NT
host suite and guest runs were outside this run.

## Remote connect to a console session

The window fixture sends a disconnect, a remote connect and a middle
press. Before the change autoscroll did not start again and the check
failed. It passes with the change, and the mutant that ignores the
remote connect is caught.

## Esc dismissal on NT 3.x

The focused Windows host run built tmonmessages with MSVC 6.0 and the
NT suite options. The fixture makes the NT 3.x poll return zero while
another program has focus and delivers the Esc message only to the
registered window. With the original helper, both the normal and
message-loop exit runs failed. Held and latched autoscroll did not end
on Esc, and the exit trials saw no registration to release.

The updated helper passed 762 message checks and 5 message-loop exit
checks. On NT 3.x, Esc ended both kinds of autoscroll and released the
hot key. Button presses, drag release, loss of a target, capture or
device, hook state loss, a disabled mode, session changes and close
also released it. The message-loop exit released it before destroying
the helper window. A refused registration left button dismissal
working, and the late message had no effect. The NT 4.0 row kept the
poll and made no registration.

The fixture caught all 169 message mutants, including 15 for the hot key.
The production RDCHMON.EXE passed the NT 3.1 import check. The host run did not exercise a guest.

## Drivers that Windows did not start

`src/win32/rdchmon/test/build.sh` (WSL, gcc) passed. Its new fixture runs
46 cases of the start check of record 0009, section 4.4: the systems, the
services, the problem codes, both looks, unreadable codes and lists,
Setup running at each look, right before the box or under an open one, the
mark of the logon and its return, the program's end at each step and
several devices. It rejected all 20 altered
copies of `monstart.c`. The production build passed the NT 3.1 import
check, and its import list is the same as before the change.

A second fixture runs the whole check with `startwin.c` on imitated
Windows calls, 7 cases: a box that is answered, does not come up, has no
timer, is closed for Setup while its mutex stays or is gone again, is
closed by the program's end with no Setup in sight, and a second run in
the same logon. The mark stays only after an answer. It rejected all 5
altered copies of `startwin.c`.

A scratch program, not in the suite, ran the calls of `startwin.c` as a
32-bit program on one x64 PC with a Windows later than those served. It
listed the present devices and read each one's status, none of which had
a problem. It saw the mutex of Setup while it was held and not otherwise,
found the logon's mark at the second try and not after it was taken back.
An open box closed within a second of the mutex and did not count as
shown; the end of the program closed the next one. No guest was run: a real
failed start, the message on Windows 2000 to 7 and the calls on x64
editions of XP to 7 are not read. Nor are two logons of one account and a
thread that outlasts the two seconds.
