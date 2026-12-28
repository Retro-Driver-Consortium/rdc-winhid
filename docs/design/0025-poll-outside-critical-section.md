# 0025. Windows 9x input polling while the critical section is held

Status: Accepted. Built for Windows 95, 98 and Me in release 1.

This record extends records 0007 and 0024.

## 1. The limit before this change

The 9x I2C input read ran from the Appy reservation, as record 0024
traces it. The poll waited twice: first for the 6Bh priority event, then
for Appy time. A critical-section holder (a DOS box or a system thread)
blocked the first wait; a 16-bit program that does not yield blocked the
second. Pointer delivery to the mouse driver used a 4Bh event, which
also waits for the critical section and for nested execution. While
either held, the touch pad stopped. Readings: 6.5 s in the Me control,
4 to 7 s in the 98 SE emulator captures, and 5 to 22 s in the emulator
pointer readings below.

## 2. Measurement

An emulator reading (TCG) moved a pointer without a break and read its
position from the guest screen about every 40 ms. Windows' own PS/2
pointer was the control. The longest time the pointer stood still, in
ms, Windows 98 SE / Me, one boot per row:

| Situation | PS/2 control | Appy read, 4Bh delivery | read and delivery at 29h, boost 1000h | read and delivery at 29h, boost 200000h | read at 29h, 4Bh delivery |
|---|---|---|---|---|---|
| startup | 520 / 480 | 11521 / 22160 | 98 / 400 | 80 / 120 | 10040 / 10040 |
| idle | 280 / 80 | 9999 / 7280 | 81 / 81 | 64 / 81 | 6920 / 7720 |
| Win16 program not yielding | 200 / 56 | 8041 / 8160 | 80 / 81 | 80 / 81 | 1041 / 1000 |
| DOS program spinning | not measured / 42 | 8200 / no pointer | 42 / 80 | 70 / 81 | 8080 / 8760 |
| disk work in DOS boxes | 521 / 865 | 16680 / 20041 | 441 / 360 | 521 / 641 | 10000 / 10041 |
| DOS box starts | 81 / 80 | 2121 / 2159 | 119 / 81 | 81 / 81 | 1040 / 1001 |
| critical section held 5 s by the system VM | 839 / 200 | 7081 / 5039 | 490 / 80 | 80 / 81 | 5001 / 5001 |
| critical section held 5 s by a DOS VM | 81 / 80 | 5080 / 5039 | 5039 / 5080 | 120 / 81 | 5039 / 5000 |

- The read and the delivery must both leave the gates. A read outside
  them with 4Bh delivery gains nothing.
- The event needs a boost above Critical_Section_Boost (100000h).
  Otherwise a DOS VM that holds the section stops it. It stays below
  Time_Critical_Boost (400000h), which PEF_WAIT_NOT_HW_INT would not
  pass.
- At 200000h every row is at or near the PS/2 control. The PS/2 control
  shows that Windows' own pointer delivery is not held by the critical
  section either; how VMOUSE schedules it is not public.
- The rig's device has no GPIO line, so gpio_get was not exercised.

### 2.1 Reading of the change as built

The same rig, on fresh disks per boot set, TCG, one boot per column.
The longest time the pointer stood still, in ms. Each boot set measures
Windows' own PS/2 pointer and then the RDCHID I2C pointer on the same
installed disk. "Before" is the build before the review fixes of this
change, which already had the 29h event. "Built" is the build named
below.

| Situation | 98 SE PS/2 | 98 SE before | 98 SE built | Me PS/2 | Me before | Me built |
|---|---|---|---|---|---|---|
| startup | 800 | 120 | 120 | 280 | 480 | 240 |
| idle | 200 | 80 | 80 | 240 | 80 | 120 |
| Win16 program not yielding | 121 | 81 | 80 | 160 | 42 | 48 |
| DOS program spinning | 80 | 119 | 80 | 80 | 55 | 79 |
| disk work in DOS boxes | 520 | 480 | 440 | 360 | 521 | 400 |
| DOS box starts | 80 | 119 | 81 | 121 | 81 | 81 |
| critical section held 5 s by the system VM | 199 | 120 | 80 | 120 | 79 | 80 |
| critical section held 5 s by a DOS VM | 57 | 120 | 240 | 82 | 80 | 81 |

The PS/2 columns come from the boot sets of the built kit. Every row of
the built kit is at or below 440 ms, against a bar of about 640 ms.

- Windows 95 was read too. This kit kept it on the Appy read and 09h
  delivery, so its pointer stood still for seconds as before the 29h
  event. Section 3.4 gives the readings of the change that moves it to
  the input event.
- Wheel during a hold: in a separate boot on the built kit the rig sends
  40 wheel detents on a schedule, from 2 s to at most 5.81 s after it
  reads the guest's marker for the 5 s hold by the system VM. The guest's
  probe finds the hold as its first silence of 4.5 s or more, and counts
  as inside the hold the detents posted within 150 ms after the first
  message that ends the silence. Neither the rig nor the probe sees
  the release itself. At least 30 must arrive there, and all 40 must
  arrive. The host's timing of the detents is a limit of the rig: detents sent after the release can be counted as
  held, 2 per 60 ms of the window and of the time from the release to
  that first message. 98 SE: all 40 arrived, 37 inside and
  3 before the hold. Me: all 40 arrived, 39 inside and 1 before. The
  held detents were posted within 150 ms of that first message on 98 SE
  and within 110 ms on Me.
- Not read: dragging through an SMBus touch pad recovery, an I2C touch
  mode resend, and a 5 s hold with tilt and back and forward. The rig
  has no way to make these faults. Host fixtures cover them: smbtest.c
  for the recovery, tparity.c and the busy mode resend case in
  thidi2c.inc for the resend, and twinwheel.c for tilt and keys queued
  in a raised call.
- Build: two clean builds of commit ab0dc36a gave the same RDCHID.VXD
  (SHA-256 c7d72e60819ac7d2ba1ea47336a0626cd2e3cbf94488ca657278a9e217802e70),
  RDCMOU.DRV (4e9bb44eed89cdd5e0a15c030e2b371218602275cff3afd065934c4bdd0cf17d)
  and RDCWHL.EXE (1f1a4245add489bd46ab045fd3f883c576ec5bd1119bdd66b23ba51729883afb).
  RDCHCF32.EXE differed only in its link time stamps. RDCHID.VXD carries
  the commit id, so a build of a later commit that changes no source
  differs only there.

#### On the release line

The change was carried onto the release line with the serial touch
module. Two builds of commit 28860bac gave the same RDCHID.VXD (SHA-256
e579c8bfc79d280a963ef318a8ef01679e847046c3c5c6bfacb8a1a350044e44), and
the same RDCMOU.DRV and RDCWHL.EXE as above. RDCHCF32.EXE differed only
in its link time stamps; its import list is the release line's. The
same rig on that kit, one boot set per system:

| Situation | 98 SE PS/2 | 98 SE built | Me PS/2 | Me built |
|---|---|---|---|---|
| startup | 160 | 81 | 479 | 440 |
| idle | 121 | 81 | 81 | 80 |
| Win16 program not yielding | 120 | 82 | 81 | 81 |
| DOS program spinning | 81 | 80 | 80 | 68 |
| disk work in DOS boxes | 561 | 561 | 361 | 560 |
| DOS box starts | 161 | 121 | 81 | 81 |
| critical section held 5 s by the system VM | 160 | 80 | 80 | 80 |
| critical section held 5 s by a DOS VM | 282 | 121 | 81 | 84 |

Every row is at or below 561 ms, against the bar of about 640 ms.

- Wheel during a hold, same judgement as above. 98 SE: all 40 arrived,
  31 inside and 2 before the hold. Me, three boots: all 40 arrived with
  39 inside; all 40 arrived with 21 inside; 16 arrived, all inside. A
  boot of the earlier kit (commit ab0dc36a) on the same rig afterwards
  got 2 of 40 on Me. So in some boots of both kits, Me lost wheel
  detents sent during a hold or posted them late; the symptom was
  there before the port.

#### The wheel after a hold

A trace build of the kit above changed RDCMOU.DRV and RDCWHL.EXE only.
They wrote each PostMessage, each ring drop and, for each detent, the
focus lookup and the delta to the emulator's debug port. Three boots on
Me and one on 98 SE showed the same pattern:

- All 40 detents reached RDCWHL, in one or two notifications before and
  in the hold and one of 37 or 38 detents when it ended.
- No ring entry was dropped, and every PostMessage succeeded.
- For every detent the focus lookup chose the native route to the
  probe's window.
- The device model's count of reports read kept pace with the reports
  the rig sent all through the hold, so RDCHID read every report.

RDCWHL sent one wheel event per detent. For the notification at the end
of the hold, the first and last of those events were 48, 80 and 163 ms
apart on Me (36 of the 38 within 3 ms on the first boot) and 230 ms
apart on 98 SE; the trace output itself adds to these times. The probe
got 5, 13 and 32 of the 40 detents on Me. On 98 SE it got all 40, but
only 15 within 150 ms of its first message after the hold. The trace
does not show where between the events and the probe the detents were
lost or delayed. It shows that RDCHID, RDCMOU and RDCWHL passed them all
on. The probe also received deltas of 240 and 360 while RDCWHL sent 120
in each event.

Section 3.1 now sends one event per notification. Two builds of commit
8c00c70e gave the same RDCHID.VXD (SHA-256
de03670add133f8b0d4b8e0196f6640fdc972a452b24f5ab383796c26a43f6a5),
RDCMOU.DRV (unchanged, as above) and RDCWHL.EXE
(c67ff214aa104027b8ed038526810239fa670fdd225c2a846fe6fe93ea1c7e27).
The same rig on that kit, judged as above, each boot on its own fresh
disk:

| Boot | Arrived | Before the silence | Inside the hold, as the probe counts it |
|---|---|---|---|
| Me, first | 40 of 40 | 1 | 39 |
| Me, second | 40 of 40 | 0 | 40 |
| Me, third | 40 of 40 | 2 | 38 |
| Me, fourth | 40 of 40 | 4 | 36 |
| 98 SE | 40 of 40 | 7 | 33 |

- No boot lost a detent, none got one in the other direction, and none
  got one after the probe's 150 ms window. As said above, detents sent
  after the release can be counted as held. The images read back from
  each guest's disk after the run have the hashes of the kit.
- One more Me attempt gave no reading. The rig timed out waiting for the
  guest in the boot after its own setup, with the desktop on the screen;
  the disk read back afterwards held none of the kit's drivers.
- The pointer was read on 98 SE in the same boot set: at most 560 ms
  with RDCHID (disk work), 361 ms with PS/2, and at most 121 ms in every
  other situation with RDCHID. On Me it was not read apart from the
  wheel on this kit.
- In the wheel boots themselves the pointer stood still for up to 520 ms
  during disk work in the first two Me boots, but 724 ms on 98 SE and
  819 and 796 ms in the other two Me boots, over the bar of about
  640 ms. The cause is not established. The host was at or near full
  load for much of those three disk phases, and in the two Me boots its
  own sampling had gaps of 790 and 770 ms, so both may contribute; on
  98 SE the sampling was regular during the pause. There is no PS/2
  reading under the same load. No wheel is sent during the disk work.

## 3. Design

### 3.1 Windows 98 and Me

- Each poll timer tick marks the input read due and queues one system
  VM priority event: flags 29h (PEF_WAIT_FOR_STI, PEF_ALWAYS_SCHED,
  PEF_WAIT_NOT_HW_INT), boost 200000h. No PEF_WAIT_NOT_CRIT and no
  PEF_WAIT_NOT_NESTED_EXEC.
- The event first reads, once per device, the I2C devices, with v1 xfer
  only (`core_poll_input`, `hid_i2c_poll_event`). A device with a GPIO
  line is read from the event once gpio_get has answered for its line
  in task context (setup or the Appy poll): platform record 0009 then
  guarantees a cached, lookup-free gpio_get. Until then it stays on the
  Appy read. The event then polls the SMBus touch pad and runs the PS/2
  touch pad and precision touch pad tap timers.
  It never writes a touch mode and never falls back from touch to the
  mouse collection, because the fallback frees the touch host. Those
  steps go to the Appy poll with the device: a mouse-collection report
  that triggers them is kept until Appy processes it, and a busy mode
  resend leaves the same report with Appy for its next poll before any
  new read.
  It shares the pointer lock with the Appy poll: an event that nests
  over the Appy poll skips the read for that tick.
- It then delivers the accumulated pointer to the mouse driver in the
  same event, nested, as the 4Bh event did before. All reads come before
  the first call into the system VM. Every pointer source (I2C, SMBus,
  PS/2 and the platform's HID_Pointer_Deliver) uses this event on 98
  and Me.
- Time budget: the event's time, read and delivery together, is counted
  per second, and charged before the event releases its reservation.
  After 200 ms in a second the event is queued at boost 1000h for the
  rest of that second. One event makes at most eight calls; the rest
  goes to a new event. Reaching the time or call limit defers work.
- The event does no teardown. When it drops the last hold on the I2C
  client and devices are closing, it marks the reap due. The Appy poll
  runs the reap (sleep commands, frees, owner and image releases).
  Dynamic unload is refused while the reap is due. A held report from
  a busy mode resend pauses touch input for that device until the next
  Appy poll retries it.
- The SMBus poll uses port I/O with bounded waits (5 ms for the host
  semaphore, 30 ms per transaction). When the pad stops answering, the
  setup retry, the stop and the diagnostics run from the Appy poll.
  On successful RMI setup the engine discards the old touch and synthetic
  gesture state. The mapped physical button stays held until a valid sample
  reports a change. An unreadable sample is retried on later polls.
- The input event is queued each tick only while there is something to
  read or time: an I2C device it may read, an SMBus touch pad, or a
  PS/2 pointer the VxD drives. Otherwise it runs only to deliver.
- Only Mouse_Event runs at the raised boost (DI flag HID_MOUSE_RAISED).
  The mouse driver holds PostMessage notifications (wheel, tilt, middle
  button and autoscroll) and back and forward key presses in one ordered
  ring of 64 entries. AH reports the pending count. A nonzero count
  requests the gated 4Bh event, retried by the key timer if the event pool
  is full. In that call (DI=HID_MOUSE_KEYS) the driver sends PostMessage
  and USER.keybd_event in order, including entries added by a raised call
  that nests during delivery. Gated notifications drain the ring before
  sending the current item. Wheel, tilt and autoscroll messages accepted
  during a hold can arrive after later clicks because Mouse_Event for
  later batches still runs during the hold.
  A wheel or tilt delta can merge into an entry of the same type and
  window at the tail, or just before the tail when the tail is the
  other axis for the same window. This can reorder wheel and tilt
  messages relative to each other while preserving their order against
  keys, middle button and autoscroll. The sum must be within -32767 to
  32767. A zero sum at the tail removes that entry; a zero sum merged into
  the entry before the tail still posts a zero-delta message. If no merge applies,
  the new delta needs its own entry. If the ring is full, the newest
  item that needs an entry is dropped and counted. Disable sends no
  queued entry: before AX=2 it empties the ring with interrupts off and
  counts each entry as dropped, so AX=2 carries the full count to RDCHID,
  which logs a nonzero count. An entry a raised call queues later in
  Disable, or while the driver stays disabled until a repeated Disable, is
  counted the same way, after the report. Enable empties the
  ring, clears the drop counter and releases a drain reservation left set.
- A mouse driver registers for this key protocol with DI=HID_PM_MOUSE_KEYS
  at AX=1. A driver that does not (an older RDCMOU) calls PostMessage and
  keybd_event in its callback, so its pointer delivery comes from a separate gated
  4Bh event; the read still runs at 29h. The keys event keeps its
  reservation until the call returns, so no second keys call nests into
  it, and RDCMOU does not start a key send inside another.
- RDCWHL sends the detents of one wheel notification as one native
  wheel event (`mouse_event` with MOUSEEVENTF_WHEEL), with a delta of
  120 for each detent. The delta word of WM_MOUSEWHEEL is signed, so one
  event carries at most 273 detents (32760); a larger count is sent as
  several events of 273 detents and one with the rest. Before this
  change RDCWHL sent one event per detent; section 2.1 gives the reading
  that showed what that does after a hold, when the ring has merged the
  held detents into one notification.
- RDCWHL chooses the route once per notification, when it arrives. The
  native route is taken on Windows 98 and Me when RDCWHL found the calls it
  needs at start and the focus belongs to a process built for Windows 4.0
  or later. The other route sends scroll lines for each detent to the
  window under the cursor, as before. A focus change during the
  notification, for example made by a program's scroll handler, takes
  effect with the next notification.
- WM_MOUSEWHEEL's delta is documented as a multiple of 120 for whole
  detents, so a larger delta is valid. A program that acts once per
  message whatever its delta can scroll fewer steps for a merged
  notification, where it got separate messages before; the probe got
  some multi-detent messages from the old sender too. Merged notifications
  come from delivery that was held back (a hold, or a busy system);
  without a hold each report is usually its own notification.

#### 3.1.1 When the poll goes to Appy time

An Appy event runs in MSGSRV32, a 16-bit program that Windows has to wake
for it. Until this change every tick of the 16 ms timer asked for one, on
every machine with RDCHID loaded, although the reads above no longer need
it. Readings on Windows Me found MSGSRV32 with an event waiting in a third
of the samples; without RDC WinHID it was 0.4 %. In some restarts it then
slept on: our event stood first in the queue of SHELL.VXD, two steps of
Windows' own shutdown waited behind it, and the restart never came (issue
0012). Why the wake-up is lost is an inference from Windows' code: a 16-bit
task is woken by the one that ran before it, and programs end during a
shutdown.

- The timer asks for the Appy poll at once only when something is due there:
  an I2C device the event cannot read (`hid_i2c_appy_wanted`), a reap, an
  SMBus pad to set up again (`smbtp_appy_wanted`), the gesture timers of a
  serial screen in use, a key or button its gestures still owe, and a serial
  packet begun, for which the same tick queues the serial event that drops it
  after the idle time (`sertouch_tick_wanted`), a resume, a load that waits
  for Windows, a poll put off before, or a pad or controller to restart
  (`pnp_poll_due`): a PS/2 device that reset itself, the way back from SMBus
  to PS/2, a new SMBus grant, a timed new try, and a controller whose restart
  could not be scheduled, which keeps its 500 ms between tries.
- Otherwise it asks once a second (`APPY_IDLE_MS`), to look after the
  devnodes: owners that are gone and devices to start.
  The check of the owners ran in every poll before, the other steps every
  500 ms. An SMBus controller that is taken away without a stop message is
  asked about after a second, and looked at when SHELL runs the request; while
  programs end that can be 31 s.
  A poll that is asked for because something is due does all of this too: what
  waits while programs end is only the poll that has nothing due. With an
  SMBus pad in use, whose ports the input event reads, it does not wait: the
  owner of the controller is then asked about once a second.
- This look also waits while programs end: until no thread has ended for 3 s,
  and never longer than 30 s in a row. The sign for it is TERMINATE_THREAD,
  which VMM sends for every thread that ends. That is a guess and not the
  start of a shutdown, for which VxDs get no message: it also comes when one
  program is closed, and a shutdown in which nothing ends for 3 s gets a look.
  So nothing is switched off for good: after a cancelled restart, a standby or
  a new clock the look comes back by itself. Work that is due does not wait.
- A look that was reserved before the first program ended is dropped when its
  event runs. One that SHELL already holds stays there. To cancel it would not
  help: the wake-up of MSGSRV32 was sent with it, and other requests wait for
  the same wake-up. It was made while programs still ran as usual.
- A poll that a program asks for (function 2) is not held either. From
  Kernel32_Shutdown on, also for a load made after it, or once the Configuration Manager announces the
  shutdown, no poll goes to Appy time, due or not, however RDCHID was loaded;
  one that SHELL still holds does nothing when it runs. Kernel32_Initialized
  ends this for the VxD's own mark; the Configuration Manager's announcement
  stays as it was before this change, and so does the one that
  Kernel32_Shutdown itself sets for a static load on 98 and Me.
- The rules are for this poll. The other Appy requests of RDCHID (a start of a
  controller, a device that arrives, the serial port, diagnostics) are made
  only for work of their own, not by the clock.
- As before, one request is outstanding at most, and none is made once the
  system VM ends. A timer that cannot be armed again is noted in the same
  tick, whether or not that tick asks for a poll. When neither it nor the
  key retry timer can be armed, nothing would ask again: the tick then
  reserves its event, due or not, and a request that would be held back goes
  on to Appy time, except after the shutdown began. From there the poll is
  put off or suspended as before this change. A further refusal, of the
  priority event or by SHELL, leaves the poll marked as put off for the next
  callback that looks at the mark, also as before this change.
- A request that SHELL holds and never runs stays outstanding: no further
  poll is made and a dynamic unload waits for it. The change asks much less
  often and so meets that far less; it does not remove it.
- The event marks the reap as due only when something is closing. It did so
  after every read, which kept a dynamic unload waiting without need.

### 3.2 Ownership

The VxD owns the registration and any delivery in flight. The mouse
driver only says on (AX=1) or off (AX=2); neither is retried.

- AX=1 and AX=2 advance a registration generation under the interrupt
  gate. AX=2 always returns 0.
- A delivery takes the selector, offset, generation and the previous
  button level under the interrupt gate. In the nested execution it
  checks the generation and exit again and, with interrupts still
  disabled, stages the call (Simulate_Far_Call) and writes the button
  baseline, so exit never starts between the last check and the staged
  call and sees the staged buttons. Resume_Exec then runs the client; a
  client registered during the call sets its own baseline over this one.
  The PS/2 ready completion and the 4Bh keys call check the generation
  and stage the same way.
- The event can nest into any system VM nested execution, including the
  mouse driver's own PS/2 ready completion and the 4Bh keys call. The
  mouse driver takes its decisions under cli and keeps the recorded
  keys under cli.
- Once a mouse client has registered, RDCHID is not unloaded until
  Windows exits. Unload is also refused while the keys event is queued.
- Exit: the closing flag set at system VM termination stops new events
  and is checked at event entry.

### 3.3 Provider revoke during the read

The platform's detach callback marks the owner's devices closing under
the interrupt gate before it drops the owner pin. A read admitted
before that holds the client's active count, so the image reference and
the device storage are released only by the reap, after the read. The
transfer itself re-checks the device and the binding under the gate
before and after the call. The owner pin itself is covered by the
provider's teardown order (platform record 0006): the owner is marked
stopping before detach, and the controller waits for the owner's
in-flight transfers before it turns off. An event that nests over a
detach either finds the device closing or is refused by the provider.

### 3.4 Windows 95 and 3.x

Windows 3.x keeps the Appy read and 09h pointer delivery.

Windows 95 (VMM 0400h) uses the input event of section 3.1. The one
difference is the gated event, which drains the notification ring,
sends the keys and serves a mouse driver without the key protocol: it
uses flags 09h (PEF_WAIT_FOR_STI, PEF_ALWAYS_SCHED), because an event
with PEF_WAIT_NOT_NESTED_EXEC never ran in the Windows 95 readings. 09h
was the Windows 95 pointer delivery before this change, which made the
same PostMessage and keybd_event calls from that event.

Readings, Windows 95 emulator (TCG), the same pointer reading as
section 2, the longest time the pointer stood still in ms. The PS/2
control and the input event come from three paired runs, one boot for
each column in each run; the Appy read with 09h delivery from one boot
of the previous build:

| Situation | PS/2 control | input event | Appy read, 09h delivery |
|---|---|---|---|
| startup | 680 / 641 / 720 | 201 / 281 / 240 | 7880 |
| idle | 440 / 280 / 201 | 80 / 81 / 81 | 6520 |
| Win16 program not yielding | 400 / 360 / 400 | 159 / 161 / 159 | 16080 |
| DOS program spinning | 118 / 161 / 80 | 81 / 80 / 80 | 2400 |
| disk work in DOS boxes | 1521 / 1639 / 1640 | 1839 / 1999 / 1799 | 37840 |
| DOS box starts | 360 / 440 / 281 | 321 / 360 / 360 | 1721 |
| critical section held by the system VM | 281 / 239 / 201 | 561 / 920 / 600 | 246680 |
| critical section held by a DOS VM | 177920 / 4720 / 11000 | 7841 / 8480 / 72560 | 204241 |

- In the disk and system-VM rows the pointer still stands still up to
  about 0.6 s longer than the PS/2 control. In a timing trace of the
  event (one boot) it typically ran every 29 ms and started within 1 or
  2 ms of its queueing outside DOS VM holds; that trace did not time the
  call into the mouse driver, so where the remaining time goes is not
  yet measured.
  The investigation continues under roadmap task 5.14.
- The DOS-VM row varies from boot to boot for both the control and the
  input event; the PS/2 control itself stood still for 178 s in one
  boot.
- VMOUSE was tried and dropped. The Windows 95 DDK documents the VMOUSE
  minidriver services (VMD_Post_Pointer_Message,
  VMD_Post_Absolute_Pointer_Message) and VMDAPI_SET_MOUSE_EVENT_CALLBACK,
  the path Windows' own PS/2 pointer takes. A prototype that posted the
  pointer through them from the input event froze Windows 95 at its
  first post. With the Win16 registration corrected, three later
  readings (the post from the input event, with and without a mouse
  instance, and from the poll timer) never reached a post. The DDK does
  not say whether VMOUSE accepts a post from a VxD that is not its
  minidriver, and VMOUSE carries no level for the back and forward
  buttons. The input event calls the mouse driver directly instead.

## 4. Dependencies

- **Platform.** The provider proof is recorded in platform record 0009
  (branch wt/plat-gpioev): the v1 xfer worst case, and the gpio_get
  bound path for a path and pin already answered in task context. It is
  documentation only; the pinned platform code is unchanged.
- **Readings still owed.** What a DOS VM loses while the event runs at
  the raised boost (a DOS-box disk copy and a timer-paced DOS loop with
  the touch pad moving and still); suspend and exit with a button held;
  a modifier gesture combined with a click; three boots per row; a
  GPIO-wired SSDT; an SMBus touch pad; real hardware.

## 5. The earlier attempt

A parked branch gave input its own reservation and ran the read in a
non-interrupt system-VM priority event (flags 29h) outside the critical
section gate. A probe on 98 SE measured that event's dispatch at 8 to
22 ms at most under the DOS-box and idle holders, against 6678 ms for
the 6Bh event with the same holders (emulator, TCG). On Me the maximum
was 481 ms: a DOS VM owned the critical section, which a boost above
Critical_Section_Boost passes (section 2). A later 298 ms wait had no
owner, and the poll timer itself was late by the same time.
Windows 95 was not probed.

The branch is not shipped, for these reasons:

1. Its Win16 mouse driver registered with the VxD only after a helper
   program ran, which starts from WIN.INI after the shell. The touch
   pad would not move at the Windows logon prompt, or at all when the
   helper is absent.
2. The default build did not contain the improvement: the 29h read was
   off by default, so the read still ran from Appy while the build
   carried about 1500 changed lines in the VxD and the Win16 driver.
3. Its module pin served the delivery option, which was also off. With
   delivery on the 4Bh event, which waits for the critical section and
   nested execution, a 29h read gives no visible gain on 98 and Me.
4. The pin had four owners (the caller, the mouse driver, the helper
   and the VxD) and every hand-over needed a retry. Eleven review rounds
   each found the next hand-over without one.

Roadmap task 5.14 carries the readings.
