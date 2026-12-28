<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT Status lifecycle host tests

- `tstatus` passed under WSL. It checked the wire layout, capacities,
  view transitions with identical rows, and separate revision wraps.
  The Open Watcom 16-bit and 32-bit compile-only checks passed.
- `tcontrol` passed in the legacy NT, WDM SMBus and WDM I2C fixtures.
  The raised-IRQL request returned `STATUS_INVALID_DEVICE_STATE` with
  zero provider calls. The WDM fixtures removed a sampled instance
  while the shared control was open and a second instance remained.
  The next read saw the post-removal census and last-instance removal
  made the old handle fail. The WDM PS/2 `twdm` fixture separately
  stopped and removed the selected filter with a second filter started
  and checked the real provider's empty selection. Omitting the
  selection clear in a staged copy failed the stop assertion.
- `tinputops` passed on the WDM path with a synthetic requestor session
  and console ID. It checked Windows 2000 session zero, XP handoff,
  no attached console and a return to session zero.
- The native and legacy `trdclife` Status cases passed. On the native
  path the producer admitted held input, while the published NT rows
  withheld retained activity. A detach and reattach to the same
  console ID between reads kept the published row and revision stable.
  A hybrid frame with a down contact before handoff and an inactive
  continuation afterward remained ineligible for Status. A switch
  after the row sample selected the withheld view. Two Status readers and removal were interleaved with
  fibers. The first reader completed before retirement and the second
  got `STATUS_NO_SUCH_DEVICE`. The cases also checked native start and
  stop. Both dispatch fixtures covered capacities 0, 15, 16, total
  minus one and total. The broader RDCTOUCH runner passed with the
  expected `frame-missing` negative case.
- `ti2cpm` passed with synthetic screen and pen state and the real I2C
  Status row producer. The combined device shared an ID and generation
  across rows, suppressed hover while suspended and advanced both rows'
  generations on restart. `ti2cstart` built and passed with the Status
  include available in the shared host-test options. `ti2cstatus`
  passed with a combined screen and pen descriptor fed through the
  real HID bridge. It checked the cross-console hybrid frame, replay
  before the repeat threshold, freshness after a distinct packet,
  initial pointer fallback, and runtime mode loss. WDM sleep kept
  both generations and cleared Enabled and hover. WDM wake advanced
  both generations and readmitted both rows. The PTP fixture passed
  a down contact before handoff and an inactive continuation after it.
  `ttouchhost` passed with admitted screen contact, pen hover,
  tip-down and lift reports.
- `twdm` passed with two Status readers and the real PS/2 provider.
  With one filter still started, the selected filter stopped after
  the first read sampled its row. The second reader waited for the
  Status gate. The real session predicate used a controlled console
  ID. The first reply selected the withheld view on handoff and the
  second returned the new console's post-stop census.
- The legacy and WDM NT images and the native and legacy RDCTOUCH
  images passed their build and import checks. The log argument and
  inventory checks passed. These are host results. No guest or
  physical-device run was performed.

The full NT host run built and ran all I2C fixtures. It reported the
old keyboard log inventory seal and three mutation cases whose source
patterns had moved. After updating those entries, the log inventory
check and the affected NT touch, WDM touch and I2C HID mutation groups
passed on separate runs (17 of 17, 17 of 17 and 22 of 22). The full
suite ran once.

## Console and producer regression checks

The legacy NT Status control path reads ProductOptions ProductSuite once
at control-device creation. The host fixture supplied a Terminal Server
suite, a different suite, a missing key, an unreadable value and a
missing value on an existing key. Terminal Server and failed reads of
an existing key selected the withheld view for every caller. The
missing key and a readable suite without Terminal Server permitted
activity. Hosted RDCTOUCH uses the same check. Its legacy fixture
confirmed a withheld reply after a screen down report and one suite
read, and failed when every hosted caller was treated as active.
Record 0009 section 3 documents the lack of a requester-session
export on NT 4.0 Terminal Server Edition.

Windows 7 and later resolve the WDK session notification routines at
runtime. Host fixtures delivered local disconnect and connect with the
same active console ID and checked that the epoch advanced. They also
checked registration, unregistration and that remote notifications
for a different session leave the epoch alone. RDCTOUCH checked that
the notifications clear retained native screen and pen activity and
disqualify a hybrid frame split across the handoff.

Earlier NT uses the sampled console ID because those systems provide
no supported kernel API for these session transitions. A console can
leave and return with the same ID between samples without invalidating
retained activity. Activity is withheld when sampling observes a
handoff.

The WDM PS/2 fixture checked decoded down and lift, idle and partial
input after a console handoff, a delayed ALPS frame on both sides of a
handoff, and fault rows with Enabled clear for restore pending or
reset debt. The I2C bridge checked both manual-off digitizer rows from
the setting. The SMBus and I2C legacy fixtures checked down and lift
through the report paths. RDCTOUCH checked native screen down and lift,
pen tip, hover and departure, and reason 4 for resource and USB
transport errors during Start.

The core status fixture rejected reason bit 8 in the final run and
failed that assertion when the original reason mask was restored.
A staged build with the old activity-drop function exported its
symbol. The final status object has no such export. The existing
capacity fixture still covers the header-only reply from 16 bytes up
to the full reply size.

The status fixture passed 21 cases and both Open Watcom compile checks.
The three control fixtures passed 989, 1203 and 1202 checks. The
focused WDM PS/2, legacy input and WDM input fixtures passed 2341, 213
and 254 checks. Both RDCTOUCH lifecycle builds and their import checks
passed. The frame-missing case reported its expected assertion
failure.

The full NT host run caught the producer, Start failure, Terminal
Server and console notification mutants. All six WDM input builds and
the legacy SMBus and I2C images passed the build and import checks.
The full run reported unreconciled keyboard and log-key seals and the
legacy PS/2 failures also recorded before these changes: the isolated
compile lacks the wire transport header, and MSVC 6 rejects warnings
in the ALPS sources during the legacy build and its build mutants.
The monitor dispatch fixture initially lacked the routine lookup stub.
After adding it, the monitor dispatch fixture passed 1517 checks and
its mutation groups passed on a focused rerun. The shared legacy suite
check, hosted RDCTOUCH and input images were checked on focused reruns.

## Console epoch, legacy suite and I2C fallback regression checks

The focused WDM PS/2 fixture links the real packet decoders and queues
bytes through the ISR hook. On the original filter, a down packet queued
before handoff and a packet split across two polls both set Touching in
the new epoch. An expired ALPS frame also set Touching when the arriving
byte was rejected. All three assertions passed after the fix. The fixture
also checked a fresh down, a timer flush and ALPS lookahead, including
delivery of the new frame after consuming its lookahead header.

The original NT input code admitted Windows 7 activity with a missing
session export and with a failed registration. The original RDCTOUCH
Status reply lacked the Withheld flag with a missing export. The fixed
fixtures checked withholding, registration retry and epoch advancement
across a same-ID reconnect. The RDCTOUCH fixture suspended a disconnect
callback inside the session query, started Unload and observed retirement
waiting inside unregister. After the callback returned, Unload completed.

The original ProductSuite parser admitted an early terminator followed by
a Terminal Server entry and admitted NT 4.0 when ProductOptions was
absent. It withheld on NT 3.51 when just the value was absent. The fixed
tests passed those three assertions and checked odd lengths, an absent
final empty string, a valid empty list and an unreadable value.

The original combined I2C fixture emitted screen and pen input with
TouchEnable zero while both Status rows were disabled. Record 0002
section 21.2 preserves that delivery through DigiReport. Both fallback
rows now report Enabled and activity unavailable. A combined descriptor
with an independent mouse and keyboard emitted input from those
collections, and the screen and pen without a routed fallback reported
manual off and delivered no events.

The core Status fixture and both Open Watcom compile checks passed.
The three control fixtures passed 989, 1203 and 1202 checks. The focused
WDM PS/2, legacy input and WDM input fixtures passed 2343, 219 and 257
checks. The I2C Status fixture passed. The RDCTOUCH lifecycle builds,
cases and import checks passed, and the frame-missing negative case
reported its expected assertion failure.

The full NT host suite caught the PS/2 epoch and RDCTOUCH session
notification mutants. Bypassing unregister made the held-callback
fixture fail because Unload returned before the callback finished.
Both WDM architectures passed for PS/2, SMBus and I2C. The two updated
DOS/9x mutation anchors also passed their focused PS/2 decision runs.

The full NT host suite exited with the expected keyboard data and
log-key seal failures, the isolated legacy ntps2 compile missing
wh_transport.h, and the legacy PS/2 ALPS warnings treated as errors.
The rdcps2 link-map check and legacy mutex and alignment mutants could
not build that image. The missing-frame negative case was caught.
