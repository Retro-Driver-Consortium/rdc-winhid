<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# T5 serial touch on Windows 95, 98 and Me

Record 0002, section 26.1, and record 0007, sections 3, 6 and 8.4.

## Before implementation

The new tests were added and run before the corresponding driver code.
The serial fixture stopped at compile time and the frame fixture stopped
at link time.

```text
src/vxd/test/tsertouch.c:9:10: fatal error: sertouch.h: No such file or directory
compilation terminated.
undefined reference to `TouchHostInitFrames'
undefined reference to `TouchHostFrame'
collect2: error: ld returned 1 exit status
```

The regression cases for retry, port loss, core startup, capability
reporting and unload were run against the unchanged driver. The INF
assertion was also run before removing the installer entry.

```text
serial line 186: opens == 2 && closes == 1 && reason == 55 && status == 6
serial line 348: opens == 2 && !notify
serial line 389: closes == 1 && !notify && reason == 55 && status == last_error && (refusal_flags & RDCH_RF_F_RETRYING)
serial line 413: !opens && !notify
SerialTouch settings check: PLATDEV.INF must omit SerialTouch
FAIL: serial timer queues due work without calling VCOMM
FAIL: serial timer work dispatches at event time
FAIL: serial DIOC version reflects service availability
FAIL: serial PM version reflects service availability
FAIL: serial V86 version reflects service availability
FAIL: serial unload refuses deferred work
FAIL: serial unload refuses notification after the general busy check
FAIL: serial unload closes notification admission before restoring interrupts
RDCHID life: 286 checks, 8 failed
```

## Teardown, capability and INF regressions

The new cases were first run against the original code. These are the
failure lines from that run. Both VCOMM failure cases stopped on the
same handle-retention assertion.

```text
FAIL: serial unload waits for the Ctrl break queued by stop
RDCHID life: 290 checks, 1 failed
serial line 450: serial.port == 0x12345678UL && serial.host == host
serial line 423: !sertouch_serving()
serial line 399: !sertouch_serving()
FAIL SerialTouch INF (indented PLATDEV row)
FAIL SerialTouch INF (unreferenced RDCSMBD row)
FAIL SerialTouch INF (wrong RDCSMBD type)
FAIL SerialTouch INF (reachable REG_SZ row)
SerialTouch INF self-check: 4 cases, 4 failed
```

The lifecycle fixture models a held Ctrl and calls the real `plat_key`
from its teardown stub. It checks that dynamic exit refuses to unload
with the resulting callback pending, and again with a key retry timer
pending if VMM cannot allocate the callback. The unload succeeds after
the Ctrl break reaches VKD. It also checks that an unresolved VCOMM
teardown refuses unload and that a later exit retries it with
notification admission closed.

The real serial module fixture injects removal and close failures
separately. It checks that the handle and engine survive either failure,
touch control returns ERROR_NOT_READY, and a later stop releases the
seeded Ctrl through the real touch host. It checks that a successful
removal is not repeated after a failed close. Serial serving is clear
after a failed open or port loss and after retry expiry, and set with
an open port. The lifecycle fixture checks that DIOC, protected-mode
and V86 Get version map serving to both bits 5 and 19.

The INF checker rejects an indented PLATDEV row, an unreferenced
RDCSMBD row and a referenced row with the wrong type. It accepts a
REG_SZ row reached through StaticInstall with mixed case, indentation
and spaces around separators.

## Host gates

The configured platform checkout was ahead of the repository pin. The
WSL VxD gate ran its GCC cases before stopping at the platform check.
The two Windows VxD commands and the NT gate stopped at the same check.
A read-only comparison found no differences in the 73 pinned build
inputs. Supplemental runs used a scratch copy with its platform pin
set to the checkout revision. The NT scratch run omitted the fixture
that creates a temporary checkout and stages a change.

| Gate | Reading |
|---|---|
| `sh src/vxd/test/build.sh` under GCC in WSL | 36 coexistence checks and 655 serial touch checks passed (346 serial, 164 timed retry, 50 loss and recovery, 13 core startup, 30 serving, 26 notification removal failure and 26 close failure). Eight serial altered copies failed their intended assertions. |
| `src/vxd/test/test.cmd` with Open Watcom and NASM | 655 serial touch, 295 RDCHID lifecycle, 21 control number, 1041 move-check VxD lifecycle, 162 Have Disk, 16 Windows 3.x recovery, 101 HID and option, 244 DOS ring, 69 DOS loader, and 29 core I2C checks passed. The wheel, capability, init-state, ring layout, owner, resolver, INF and 36 touch settings checks passed. All four SerialTouch INF self-checks passed. The SerialTouch check verified its documented reader and absence from PLATDEV.INF. Verification of the SerialTouch writer is deferred while RDCSMBD.INF is absent. The optional snapshot header comparison was skipped because no snapshot was supplied. |
| `sh src/core/touch/test/host/build.sh` under GCC in WSL | 13 gesture scripts, 187 touch core checks, 1505 descriptor and contact checks, 1201 settings checks, 36 settings-map entries, 17 parity fixtures, 441 touch-host checks, 8 model descriptor and protocol fixtures, and 72 hybrid checks passed. The 27 touch-host altered copies, 14 model protocol altered copies and three parser bounds altered copies were caught. The other parser bounds and model descriptor checks passed. |
| `src/vxd/build.cmd` with Open Watcom and NASM | The scratch platform check passed for all 73 files. RDCHID.VXD passed the log, keyboard, link layout and DDB checks. The map contained the serial driver, parser and touch-host objects. The link layout check and its map alteration self-test passed. |
| NT host suite | The supplemental run passed 318 reported steps. All 216 altered copies were caught. The legacy and x86 and amd64 WDM build and import checks passed. |

The VCOMM stub exercised a failed open, a failed port setup, retry and
clear, the RDCHID and PLAT debug switches, and the WINUSB match. It
checked that the notification queued work without reading, and that
event-time reads turned ELO, MicroTouch, PenMount and eGalax packets
into absolute pointer output. The auto decoder reported the detected
controller in evidence. The tap produced left down and up. The still
hold produced right down on the tick's synthetic lift and right up
on a later tick. The serial protocols report a single contact, so the
key test sent a synthetic key event to the serial sink and checked the
E0 make and break bytes at `plat_key` and no pointer output.

The retry cases started the port on a later timer-driven event, checked
the 60 s expiry across timer rollover, and checked that an unconfigured
or stood-down module never retries. The port-loss cases closed the
stale handle on the VCOMM hardware error or after three consecutive
read failures. The startup case kept VCOMM closed until the core was
up. The lifecycle case checked that the timer queues due serial work
and that only the event dispatch runs it.

The altered copies failed their assertions when the notification
parsed bytes itself, the COM1 guard allowed the debug port to open,
the pointer sink lost X, the key sink lost the E0 prefix, and the tick
failed to release a click. The lifecycle altered copies failed when
unload reopened the notification race, system exit skipped the serial
stop, or dynamic unload skipped the serial stop.

The lifecycle fixture dispatched `EV_SERIAL` with and without the
pointer lock available. It verified version bits 5 and 19 through
DIOC and both API entries in the available and unavailable states.
It exercised the W32, protected-mode and V86 touch control entries,
verified serial evidence, refusal clearing and a snapshot with no
PS/2 or SMBus blocks. The serial fixture exercised calibration, mark,
registry reload (including a port change), get configuration and the
access-denied results for `TWC_SETCFG` and `TWC_LOG`. Its level 1
log had no packet text. Its level 2 log did.

## VCOMM and the control header

The service device ID is 002Bh from the Windows 98 DDK's `VMM.INC`.
The zero-based ordinals come from the DDK's `VCOMM.INC` service table.
`VXDWRAPS.H` supplies the C calling convention and arguments.
`VCOMM.H` supplies the ring-0 DCB, event mask, error and modem-line
definitions.

| Ordinal (hex) | VCOMM service |
|---|---|
| 04 | OpenComm |
| 05 | SetCommState |
| 07 | SetupComm |
| 09 | CloseComm |
| 0B | ClearCommError |
| 0E | EscapeCommFunction |
| 10 | SetCommEventMask |
| 11 | GetCommEventMask |
| 13 | ReadComm |
| 14 | EnableCommNotification |
| 15 | GetLastError |

The table covers all 11 VCOMM services called by the serial module. Each
ordinal matches the entry wrapper and the Windows 98 DDK service table.

The shared `rdchctl.h` supplies 810h to 813h and API 35h to 37h.
`sertouch.h` supplies the 16-byte version 1 header shared by the three
API entries and the four W32 control calls. Get configuration is
813h, 8D42204Ch, FILE_ANY_ACCESS. The serial screen uses
index 0.

The Windows runs used host stubs for VCOMM. The serial player and
static-boot guest readings in record 0002, section 26.4, are pending.
No real hardware was exercised.


## Serial teardown, coexistence and poll regression checks

The serial and lifecycle fixtures ran against the original driver
before the corrections. The lifecycle fixture used the real serial
stop and touch host, with VCOMM and VKD stubbed. For the shutdown
key cases it seeded a Ctrl make because the single-contact decoder
cannot produce a modifier gesture. The poll fixture used the RDCHID
build of the real core and a pending left-button release.

| Finding | Failure before the correction |
| --- | --- |
| 1 | `serial line 461: scan_count == 2 && scan_bytes[1] == 0x9d` for both teardown failures. With a failed removal still pending, `serial line 483: sertouch_due(now)` failed at 60 s. |
| 2 | `FAIL: serial PLAT arrival retries the COM1 decision after the locked drain` |
| 3 | `FAIL: serial shutdown waits for a locked drain`, `FAIL: serial shutdown holds the pointer lock for notification removal`, `FAIL: serial system exit delivers Ctrl break despite failed teardown`, and `FAIL: serial critical exit delivers the Ctrl break created during its stop` |
| 4 | `FAIL: serial unload retires deferred work after polling is suspended` |
| 6 | `serial line 500: sertouch_control(RDCHCTL_TOUCH_811, in, sizeof(in), reply, sizeof(reply), &written) == 87 && written == 0` |
| 7 | `serial line 517: reason == 2 && step == 2 && detail == 0`, `serial line 521: !opens && reason == 63 && step == 11 && detail == 0`, and `serial line 527: reason == 55 && waited == 60500 && wait_limit == 60000` |
| 8 | The original driver passed the production poll case. Removing its `sertouch_tick()` call produced `FAIL: serial core_poll delivers the tap release`. |

The notification-removal and close cases observed the Ctrl break
before VCOMM confirmed teardown and saw no second break when the stop
completed. A stalled close kept the VCOMM resources and still expired
the retry window with reason 55, the last VCOMM error and both wait
fields. The lifecycle fixture delivered a PLAT arrival during a
locked serial drain, before VMM could look up the DDB. It observed a
rescheduled COM1 decision after the lock was released. It also forced
poll timer rearming to fail and the core to suspend, then observed
dynamic unload retire the deferred drain with notification admission
closed. System exit deferred the stop while the pointer lock was
held, delivered Ctrl break even on a VCOMM failure, and critical exit
retried the unfinished VCOMM step. The earlier critical-exit-only
fixture reported a break with the mock interrupt mask clear. The
fixture below uses the interrupt mask required at critical exit. The 811h fixture checked zero
returned bytes and error 87 with both full and missing output buffers,
with the port open and unavailable.

| Host gate | Result |
| --- | --- |
| WSL VxD host suite | 36 coexistence and 717 serial checks passed. All nine altered copies failed their intended assertions. |
| Windows VxD host suite | 717 serial, 323 RDCHID lifecycle, 21 control number, 1041 move-check VxD lifecycle, 162 Have Disk, 16 Windows 3.x recovery, 101 HID and option, 244 DOS ring, 69 DOS loader, and 29 core I2C checks passed. All four SerialTouch INF fixtures passed. The installer writer check deferred the absent RDCSMBD.INF. The optional snapshot header was unavailable. |
| Windows VxD build | The pinned platform passed all 73 file checks. RDCHID.VXD linked and passed the log, keyboard and DDB checks. |
| WSL touch host suite | 13 gesture scripts, 187 touch core checks, 1505 descriptor and contact checks, 1201 settings checks, 36 settings-map entries, 17 parity fixtures, 441 touch-host checks, eight model fixtures and 72 hybrid checks passed. The suite caught 27 touch-host, 14 model protocol and three parser bounds altered copies. |
| NT host suite | 320 reported steps passed, including the temporary platform clone and the clean-clone check. All 216 altered copies were caught. The legacy and x86 and amd64 WDM build and import checks passed. The staged-addition fixture was omitted because it runs git add. |

These are host results. No guest or hardware runs were made for these
corrections.

## Calibration, drain, command and installer regressions

The host fixtures ran against the unchanged driver and INF checker
before the corrections. The calibration fixture set a non-default
range and checked both coordinates and the calibration flag. The
port-loss fixture followed an empty successful drain with three
events that each returned bytes before failing. The DIOC fixture held
the pointer lock while sending a short command and a bad header. The
refusal fixture checked the serialized TEXT field. The INF fixtures
checked both missing and unreachable Options rows.

```text
serial line 342: touch.p[0].x == 16380 && touch.p[0].y == 49150
serial line 438: !notify && closes == 2 && reason == 55 && (refusal_flags & RDCH_RF_F_RETRYING)
FAIL: short serial touch command returns invalid parameter with the pointer lock held
FAIL: invalid serial touch command header returns invalid parameter with the pointer lock held
RDCHID life: 327 checks, 2 failed
serial line 407: !strcmp((const char *)refusal_bytes + RDCH_RF_TEXT, "serial touch would use the debug copy port")
serial line 551: !strcmp((const char *)refusal_bytes + RDCH_RF_TEXT, "serial touch port could not be opened, configured or read")
FAIL SerialTouch INF (missing Options row)
FAIL SerialTouch INF (unreferenced Options row)
SerialTouch INF self-check: 6 cases, 2 failed
```

With the corrections, 812h returned (16380, 49150) while calibrating and
(0, 65535) after calibration was turned off. The port stayed open through
the first two partial failures and closed on the third. Both invalid
811h requests returned error 87 and zero bytes with the lock held. A
well-formed header and full command size still returned busy with the
lock held. Both refusal texts reached the serialized records. The INF
checker required both values to be reachable through StaticInstall.

| Host gate | Result |
| --- | --- |
| WSL VxD host suite | 36 coexistence checks and 746 serial checks passed. All nine altered copies failed their intended assertions. |
| Windows VxD host suite | 746 serial, 327 RDCHID lifecycle, 21 control number, 1041 move-check VxD lifecycle, 162 Have Disk, 16 Windows 3.x recovery, 101 HID and option, 244 DOS ring, 69 DOS loader, and 29 core I2C checks passed. All six SerialTouch INF fixtures passed. The installer writer check deferred the absent RDCSMBD.INF. The optional snapshot header was unavailable. |
| Windows VxD build | The pinned platform passed all 73 file checks. RDCHID.VXD linked and passed its log, keyboard, link layout and DDB checks. |
| NT host suite | 320 reported steps passed, with 216 altered copies caught. The temporary local clone and clean-clone check ran. The staged-addition fixture was omitted because it runs git add. The legacy and x86 and amd64 WDM build and import checks passed. |

These are host results. No guest or hardware runs were made for these
corrections.

## Serial exit order

The lifecycle fixture ran against the unchanged driver and then with
the exit-order changes from record 0002, section 26.1. It used the
real serial stop and touch host, with VMM, VCOMM and VKD stubbed.

| Case | Before | After |
| --- | --- | --- |
| 1. Static system exit with the pointer lock held and the event refused | No key timer was armed. The port stayed open. | The 50 ms key timer queued the stop. Notification removal and close each ran once. |
| 2. Dynamic copy at system exit with the same refusals | The poll timer ended and the port stayed open. | The key timer completed teardown after the poll timer ended. Removal and close each ran once. |
| 3. Event and timeout both refused at system exit | A later poll tick did not arm the key timer. | The next poll tick armed the key timer and teardown completed. |
| 4. Close failed on the first event | The stop did not run again. The intervening poll tick also made no attempt. | The intervening tick made no attempt. After the 50 ms period the retry closed the port without removing notification again. |
| 5. Pointer lock still held at critical exit | Critical exit tried the lock once and ignored the late notification. The owed stop remained set and there was no key timer to cancel. | Critical exit tried the lock once, cancelled both timers and dropped the owed stop. The late notification queued no work. |
| 6. Critical exit alone | Removal and close each ran once, with no new asynchronous work. | The same assertions passed. |
| 7. Nested stop succeeded after the outer lock attempt failed | The outer attempt restored the owed stop. | The nested success cleared the owed stop and the outer attempt left it clear. |
| 8. Stop failed twice during one teardown | The serial fixture found two failure log entries. | It found one failure entry for both attempts and another for a new teardown. |
| 9. Dynamic unload refused, then retried | The second request closed the port. The refusal did not mark the stop as owed. | The refusal left an owed stop for the next unload request, and success cleared it. |

The unchanged lifecycle fixture reported 365 checks with 14
failures, and the serial log case failed on the duplicate entry.
After the fix, all 365 lifecycle checks and all 788 serial checks
passed. The WSL VxD host suite also passed 36 coexistence checks and
caught all nine altered copies. The Windows VxD host suite passed
1041 move-check lifecycle checks and 16 Windows 3.x recovery checks.
The VxD build passed the 73 pinned platform file checks and the
RDCHID log, keyboard, link and DDB checks.

All 321 NT host steps passed, including the temporary platform clone and
the staged inputs.

These are host results. No guest or hardware runs were made.


## Serial communications, readiness and suspension

The Windows host fixtures used stubbed VCOMM, VMM and VKD with the
serial driver and touch host. The first run used the unchanged driver
and INF checker.

| Case | Before | After |
| --- | --- | --- |
| Framing error followed by a contact, with either VCOMM return form | The latch kept the good bytes unread. | The drain cleared the latch, discarded the partial packet and delivered the contact on the same port. |
| Persistent line error with either return form, and failure of the clear service | The empty-read path did not recover. The other paths did not clear the error or count the failed clear. | The third failed drain closed the handle. The retry opened it again. |
| Unknown PLAT options on COM1 | COM1 could open before the check succeeded. The failed read did not start a later check. | The next check, after 2 s, recorded reason 56 for the debug copy or opened COM1 for a file without the entry. A permanent failure recorded reason 55 with both wait fields at 60000 ms. A PLAT arrival renewed the window. COM2 opened despite the failed read. |
| Early dynamic initialization | A poll after VxD initialization completed left serial touch and diagnostics unready. | The poll made both ready and opened the port once without Init_Complete. |
| Suspension with a drag and Ctrl held, with the pointer lock free and busy | Input stayed held and 812h still served. | Suspension released the button and modifier, using the key timer when the lock was busy. 812h returned error 21 during suspension and served on the same handle after resume. |
| Critical exit with interrupts disabled on the 98 path | The undeliverable Ctrl break stayed queued. | Critical exit dropped it. System exit delivered a single break even when port teardown needed a retry. The 95 path retains its conditional VKD attempt. |
| Registry reload with deferred close | The close failure named the new port, and deferred close without a replacement left served evidence. | The log named the open port. Deferred close either opened the replacement or published stopped evidence. |
| Serialized refusal text | The text was empty for reasons 2 and 63. | The records carried the reason short names. |
| Reachable installer rows | Overwriting or nonempty Options, an overwriting SerialTouch row and a conflicting one passed. | The checker refused all four forms and reported the skipped StaticInstall checks when RDCSMBD.INF was absent. |
| Silent contact | The contact remained at 250 ms and lifted at the next tick, without a right click. | The same assertions passed. |

The first run reported 398 RDCHID lifecycle checks with 14 failures,
failures in the nine serial regression invocations, and three failures
in eleven INF fixtures. The silent-contact case passed.

| Host gate | Result |
| --- | --- |
| WSL VxD host suite | 36 coexistence and 1109 serial checks passed. All nine altered copies failed their intended assertions. |
| Windows VxD host suite | 401 RDCHID lifecycle, 1109 serial, 1041 move-check VxD lifecycle, 162 Have Disk, 21 control number, 16 Windows 3.x recovery, 101 HID and option, 244 DOS ring, 69 DOS loader, and 29 core I2C checks passed. All eleven SerialTouch INF fixtures passed. The optional snapshot comparison was skipped. |
| Windows VxD build | All 73 pinned platform files passed. RDCHID.VXD linked and passed the log, keyboard, link and DDB checks. |
| NT host suite | All 321 steps passed, including the temporary clone and staged-input check. All 216 altered copies were caught. The legacy and x86 and amd64 WDM build and import checks passed. |

These are host results. No guest or hardware runs were made.

## Pageable serial work and normal shutdown

This run replaces the results in the earlier "Serial exit order" table.
The fixtures for stop at System_Exit, the dynamic copy's key timer at
System_Exit, critical-exit stop with and without the pointer lock, and
nested unload during System_Exit were replaced by the normal shutdown
and crash cases below. The dynamic unload retry and modifier drain
remain covered. The normal shutdown failure case now exercises key
delivery and a paced VCOMM close retry before System_Exit.

| Case | Before | After |
| --- | --- | --- |
| Serial work dispatched by VMM | VCOMM ran from the global event in the failed-open and arrival fixture. | Serial work has a system-VM priority event that waits for the critical section. Every VCOMM stub checks the paging context. The notification and poll timer only queue work. Dynamic unload waits for a queued serial event. |
| Normal shutdown, lock free, and either message first | Neither early message stopped serial or closed admission. | The first of Sys_VM_Terminate and Kernel32_Shutdown closed admission and tried once. The other left the stop unchanged. A failed close kept its resources, delivered the held Ctrl break and retried after 50 ms. |
| Normal shutdown, lock busy, event refused | No early retry was queued or armed. | The key timer queued a stop. When the event and timeout were both refused, the next poll tick rearmed the timeout and event delivery completed teardown. |
| System_Exit with the stop still owed, and System_Exit first on crash | System_Exit attempted VCOMM teardown, including on a crash. The pending handle and buffers could be released there. | System_Exit cancelled the queued serial event and kept an open handle and buffers. It dropped the owed stop. A late callback and a later notification did no VCOMM work. The control path returned error 21. Sys_Critical_Exit did no VCOMM work. |
| Serial event dispatched before the latched PLAT arrival | The retry opened with the cached decision. | The serial event left the port closed. The coexistence check opened it after making its decision. |
| PLAT option sources | Controller debug COM1 with a safe SYSTEM.INI opened COM1. Debug COM1 from SYSTEM.INI with safe controller options already refused it. An unreadable controller value permitted an open. A supplemental check also found the PS/2 software-key gap. | Either direction returned reason 56. PCI, ACPI I2C and PS/2 software options could reserve COM1. The unreadable controller left COM1 closed and was due again after 2 s. The existing 60 s expiry and COM2 cases passed. |
| One down packet, then undecodable bytes every 100 ms | The contact was still down at the tick after the silence limit. | The contact lifted after the last decoded down frame aged past 250 ms. Continued noise and its end produced no right click. |
| StaticInstall reachable DelReg rows | Deletions of SerialTouch, Options, WinHid and its parent passed. A supplemental fixture also passed a deletion reached through Needs. | All five deletions were rejected. The unrelated value and the unreferenced deletion still passed. |
| Unknown fixture arguments | Unknown names fell through to the default suite or matched a family by prefix or substring. | Four misspellings and unknown names each returned 2. Every fixture listed by both runners ran. |
| Timed reopen through the real poll predicate | The lifecycle mock ignored the real due check, so the poll tick missed the retry. | A tick at 1999 ms did not reopen. The tick at 2000 ms queued the event, which retried the open. |
| Serial control reference | The header and design rows referred to section 23. | Both refer to record 0002, section 26.1. All 21 control number checks passed. |

The initial lifecycle run reported 543 checks with 47 failures. The
noisy-contact fixture failed, all four bad fixture names returned zero,
and four of 17 installer fixtures failed. The cases added while tracing
PS/2 options and the local Needs directive each exposed the missing
check before its implementation.

| Host gate | Result |
| --- | --- |
| WSL VxD host suite | Exit 0. All 36 coexistence and 1270 serial assertions passed. All nine altered copies failed their intended assertions. |
| Windows VxD host suite | Exit 0. All 589 RDCHID lifecycle, 1270 serial, 1041 move-check lifecycle, 162 Have Disk, 21 control number, 16 Windows 3.x recovery, 101 HID and option, 244 DOS ring, 69 DOS loader and 29 core I2C checks passed. All 18 installer fixtures passed. |
| Windows VxD build | Exit 0. All 73 pinned platform file checks and the RDCHID.VXD log, keyboard, link and DDB checks passed. |
| NT host suite | Exit 0. The local clone, clean-clone and staged-input checks ran. All 216 altered copies were caught and the legacy and x86 and amd64 WDM build and import checks passed. |

These are host results. Guest and hardware readings remain pending.


## Serial open admission and owed releases

The Windows lifecycle fixtures used the real serial and touch code with
VMM and VCOMM stubbed. The mock dispatcher used the scheduled event's
wait flags. The installer fixtures exercised local AddReg and Needs
reachability from [RDC.StaticInstall].

| Case | Before | After |
| --- | --- | --- |
| /COM1 alone in RDCHID Options, the PLAT DOS control block, SYSTEM.INI, PCI or ACPI controller Options, or PS/2 software Options | All six sources allowed COM1 to open. | All six refused COM1 with reason 56 and port 1. /D alone permitted COM1 in both runs. |
| Arrival during a serial event, after the event selected a retry | The event opened COM1 before the pending check. | The event left COM1 due, and the check refused it with reason 56 before VCOMM opened it. |
| Arrival latched with COM2 serving, then a reload to COM1 | The reload opened COM1 with cached options. | The reload closed COM2, and the check refused COM1 with reason 56 before VCOMM opened it. |
| A second arrival while the first check was preparing to open COM1 | The first check opened with its older facts. | The first check left COM1 due. The newer check refused it with reason 56 before VCOMM opened it. |
| Poll suspension with the pointer lock held, and the serial event and key timer both refused | The drag and Ctrl stayed held and the reset remained owed. | The owner reset the input before unlocking, and the keyboard queue delivered the Ctrl break. The same handle served on resume. |
| Serial callback queued during the critical section | The fixture waited regardless of the scheduled flags and did not assert the context error count. | The normal callback waited. Removing PEF_WAIT_NOT_CRIT dispatched it early and failed the wait, VCOMM context and RDCHID context assertions. |
| Absent RDCSMBD.INF, and missing, unreachable, overwriting, wrong-value or nonbinary Touch defaults | The skip message omitted Touch defaults and all five invalid installers passed. | The skip message named Touch defaults. All five invalid installers failed and a valid set reached through Needs passed. |

The changed fixtures against the original code reported 775 lifecycle
checks with 20 failures and 24 installer cases with six failures. A
manual run against the incoming RDCSMBD.INF passed all 36 Touch defaults
and the SerialTouch and Options rows.

The pointer lock owners are the poll and serial events, the coexistence
event, the control path, and the suspend, shutdown and unload paths.
The timer's direct suspension path is for VMM before 4.0, where serial
touch never becomes ready. The release calls the touch host, whose output
only queues pointer and keyboard work. It does not acquire the pointer
lock. The 9x HID core poll already uses the shared unlock.

| Host gate | Result |
| --- | --- |
| Unix VxD host suite | Exit 0. All 36 coexistence and 1270 serial checks passed. All ten altered copies failed their intended assertions. |
| Windows VxD host suite | Exit 0. All 652 RDCHID lifecycle, 1270 serial, 1041 move-check lifecycle, 162 Have Disk, 21 control number, 16 Windows 3.x recovery, 101 HID and option, 244 DOS ring, 69 DOS loader and 29 core I2C checks passed. All 24 installer fixtures passed. The optional header comparison was skipped. |
| Windows VxD build | Exit 0. All 73 pinned platform files and the RDCHID.VXD log, keyboard, link and DDB checks passed. |
| NT host suite | Exit 0. All 321 steps passed, including the local clone, clean-clone and staged-input checks. All 216 altered copies were caught. The legacy and x86 and amd64 WDM build and import checks passed. |

These are host results.

## Contact gaps, calibration reload and callback ordering

The fixtures ran against the original driver and installer checker before
the fixes. The normal lifecycle run had 687 checks and four failures.
The installer fixtures had 25 cases and one failure.

| Case | Before | After |
| --- | --- | --- |
| A serial down, a 1000 ms gap without a tick, a second down at event time, then a tick and lift | The two contacts produced a right click. | The drain ended the overdue contact before reading the second down. No right click, 33 checks passed. |
| Calibration on, then a port change with immediate close and reopen | Calibration followed the replacement. | The replacement retained raw coordinates and suppressed pointer output. Calibration off restored pointer output and stayed off across another reload. All 61 checks passed in both runs. |
| Calibration on, then a port change with the old close deferred | The replacement lost calibration and emitted pointer output. | The same calibration survived the deferred close, and calibration off ended it. All 66 checks passed. |
| A reachable DelReg row for TouchEnable, with all defaults present | StaticInstall passed despite deleting a checked value. | The installer checker refused the deletion. All 25 fixtures passed. |
| An Appy poll cannot arm its timer, queues a Ctrl break while suspending, and VMM refuses the key event | The pending poll masked the need for a separate key retry, and the break stayed queued. | The 50 ms key timeout was armed and delivered the break through the key event. |
| A running coexistence check publishes dynamic readiness through the PLAT version callback | The nested refresh returned while the check was busy. No fresh check was queued and the port did not open. | The running check left a fresh check queued, and that check opened the port once. |
| Independently armed poll and key timers during a serial callback | The existing cancellation passed with distinct handles. An altered copy cancelling the poll handle failed the timer assertion. | The normal callback cancelled only the key handle. The altered copy still failed the timer assertion. |

The existing lifecycle cases for reason 56 cover /COM1 alone from RDCHID
and the PLAT option sources. The PLAT active debug-port limit in record
0002, section 26.1, is a documentation change.

| Host gate | Result |
| --- | --- |
| Unix VxD host suite | Exit 0. All 36 coexistence and 1430 serial checks passed. All 11 altered copies failed their intended assertions. |
| Windows VxD host suite | Exit 0. All 701 RDCHID lifecycle, 1430 serial, 1041 move-check lifecycle, 162 Have Disk, 21 control number, 16 Windows 3.x recovery, 101 HID and option, 244 DOS ring, 69 DOS loader and 29 core I2C checks passed. All 25 installer fixtures passed. The optional header comparison was skipped. |
| Windows VxD build | Exit 0. All 73 pinned platform files and the RDCHID.VXD log, keyboard, link and DDB checks passed. |
| NT host suite | Exit 0. All 321 steps passed, including the local clone and staged-input checks. All 216 altered copies were caught. |

These are host results.


## Serial unload, control dispatch and refusal evidence

The lifecycle fixture used the shipping serial driver and touch host
with VMM, VCOMM and the registry stubbed. The standalone serial fixture
used a controlled clock. On the original driver, the lifecycle run made
861 checks and reported 14 failures. Both new standalone cases failed
their target assertions.

| Case | Before | After |
|---|---|---|
| PLAT arrival from the VCOMM close stub | Close queued the PLAT event and reported a successful unload. | The arrival was latched with scheduling closed. Unload was refused, the PLAT check ran, and the next exit succeeded. An arrival after a failed close also ran with serial admission closed. |
| Poll suspension with both scheduling calls refused, followed by a refused key event at pointer unlock | The owner released the engine state but left the Ctrl break queued without a timer. | The owner armed the 50 ms key retry after unlocking. The timer delivered the break. |
| Kernel32_Shutdown from the allocation hook before VCOMM open | The open crossed the gate after shutdown closed admission. | The gate rejected the open, freed the allocation and left VCOMM untouched. |
| 36h reload in protected mode and V86 | The call used the registry and VCOMM inline even when VMM would refuse a new event. | Refused scheduling returned busy. Two accepted requests shared one event, and the change took effect there. DIOC reload applied synchronously. Calibration, mark and denied commands made no registry or VCOMM call. |
| Expired VCOMM window followed by an unreadable PLAT options check | The next readable check reopened the port and erased reason 55. | The window stayed expired and an unchanged arrival left it expired. A changed decision, including one established after an options retry, and a changed port setting each allowed a new window. The standalone case passed 44 checks. |
| SerialTouch installer checks | Disabling the SerialTouch row validation let all 25 former fixtures pass. | All 39 fixtures matched their status and diagnostic. Each of 36 altered checker copies was caught by its designated fixture. |
| Deferred close after debug-port refusal | Closing overwrote the DECLINED device evidence with STOPPED. | Closing preserved DECLINED with reason 56. An ordinary deferred stop published STOPPED with reason zero. The standalone case passed 39 checks. |

Record 0007 now quotes the existing reason 56 text from record 0006.
Record 0002 lists the existing level 2 VCOMM line-error log format.

| Gate | Result |
|---|---|
| Unix VxD host suite | Exit 0. All 36 coexistence and 1513 serial checks passed. All 11 altered driver copies failed their intended assertions. |
| Windows VxD host suite | Exit 0. All 862 RDCHID lifecycle, 1513 serial, 1041 move-check lifecycle, 162 Have Disk, 21 control number, 16 Windows 3.x recovery, 101 HID and option, 244 DOS ring, 69 DOS loader and 29 core I2C checks passed. The optional header comparison was skipped. |
| VxD build | Exit 0. The 73 pinned platform files and the RDCHID log, keyboard, link layout and DDB checks passed. |
| NT host suite | Exit 0. The full run included the platform pin clone and its altered-index case, the host fixtures and the build and import checks. |

## Suspended serial input and event retries

The host fixtures ran the serial driver and the Win9x lifecycle with
VCOMM, VMM and the registry stubbed. The shutdown fixtures controlled the
serial event and key timer independently and advanced the clock in
milliseconds.

| Case | Before | After |
|---|---|---|
| A complete MicroTouch tap or a partial packet queued across suspension | The first drain decoded the tap and left the partial packet in the decoder. | Neither produced pointer output or left a partial packet. A later tap pressed and released the left button, and the two-second health check stayed due at the same interval. |
| A receive queue's worth of stale bytes followed by a fresh tap | The first drain decoded the stale tap. | The first drain dropped one queue's worth. The next drain decoded the fresh tap. |
| DIOC changes COM2 to COM1 during a PLAT arrival check, with /COM1 only in a PLAT devnode | An arrival dispatched during the registry query saw no configured port. When the reload instead ran after the check's snapshot, the check applied its facts without a fresh pass. | The first check saw the committed COM2 setting during the query. Both overlaps preserved the notified DDB for a fresh check. COM1 never opened and reason 56 named COM1. |
| Shutdown with both scheduling calls refused at first, then only the key timer refused | Polling retried the key timer and left the stop owed. | The poll tick waited 50 ms from the blocked stop. It retried a refused event on the next tick and closed the port with the key timer still refused. The accepted-key-timer path still queued the pageable stop. |
| First arrival scheduling call refused after an unload attempt, a PLAT notification, or a running check | The DDB stayed latched while polling was stopped. | Each path armed the 50 ms timer, which held unload until it fired. The timer queued exactly one check, and the next unload succeeded. |
| INF string substitutions | A TouchEnable deletion, an overwriting AddReg row and a forbidden PLATDEV SerialTouch row escaped detection. A valid installer using strings was rejected. | The three invalid fixtures matched their existing diagnostics. The valid installer passed, including case-insensitive names, quoted values, a literal percent and an unknown name. |
| Reload with TouchEnable set to 0 or SerialTouch naming no port | The port closed and subsequent reloads returned not ready. | The same checks passed. The usage guide now says to restart Windows after changing the setting while the port is closed. |

The baseline lifecycle run reported 13 failures in 950 checks. The three
standalone suspension fixtures failed their assertions. The reload without
a port passed 35 checks. Four of 43 installer fixtures failed on the
original checker.

| Host gate | Result |
|---|---|
| Unix VxD host suite | Exit 0. All 36 coexistence and 1642 serial checks passed. All 11 altered driver copies failed their intended assertions. |
| Windows VxD host suite | Exit 0. All 953 RDCHID lifecycle and 1642 serial checks passed. The 43 installer fixtures passed and caught all 44 altered checker copies. The move-check lifecycle, DOS and Windows 3.x fixtures also passed. The optional header comparison was skipped. |
| VxD build | Exit 0. The 73 pinned platform files and the RDCHID log, keyboard, link layout and DDB checks passed. |
| NT host suite | Exit 0. The full suite included the local clone and staged-input checks, the host fixtures and the build and import checks. |

## PLAT arrival and serial retry regressions

The host fixtures ran RDCHID with stubbed VMM, VCOMM and registry
services. The standalone serial fixtures used the shared touch engine
and advanced the clock without waiting for a guest.

| Case | Before | After |
|---|---|---|
| PLAT notifies before Get_DDB lists it, then unloads | After its DDB and table were poisoned, the deferred check treated PLAT as an unsplit platform and refused PS/2. The same happened when the pointer lock was busy, when a settings reload changed the sampled generation and when VMM first refused the event. | All four checks used the arrival facts and allowed PS/2, with no version call after poisoning. A still-unlisted PLAT gave the same decision as before unloading. A listed PLAT's fresh facts took precedence. |
| Poll suspension inside VCOMM setup | The first drain after resume turned the queued tap into pointer output. | The first drain discarded the tap. A later tap pressed the left button. |
| VMM refuses a PLAT event during a failed core allocation | Cancelling the poll timer left the arrival pending with no timer to retry it. Unload was refused. | Cancellation armed the 50 ms retry. It ran exactly one coexistence check and unload succeeded. |
| Auto MicroTouch with one down and one up per tap, a second apart | The decoder stayed in auto. It also stayed in auto with a broken packet between taps and a pause inside a later packet. | The third valid packet selected MicroTouch. After the broken packet the next three valid packets selected it again. The paused packet could complete and later taps produced pointer output. |
| COM1 refused for lack of memory, followed by unreadable PLAT options | The options timeout stayed in the refusal slot after the options became readable. | The slot held reason 63 at step 11 again and the port stayed closed. |
| COM1 VCOMM expiry followed by unreadable PLAT options | The options timeout replaced the VCOMM refusal. Readable options kept the port closed and left the timeout in the refusal slot. | The port stayed closed. The slot again held reason 55 with the original VCOMM error, COM1, 60500 ms waited and the 60000 ms limit, with RETRYING clear. |

The baseline lifecycle run had 7 failures in 1022 checks. The four
standalone fixtures stopped on their first failing assertions, as did
the memory refusal fixture. After the fix, the setup suspension, auto
taps, auto broken packet, VCOMM refusal and memory refusal fixtures
passed 34, 63, 85, 13 and 8 checks, respectively.

| Host gate | Result |
|---|---|
| Unix VxD host suite | Exit 0. All 36 coexistence checks and 1846 serial checks passed. All 11 altered driver copies failed their intended assertions. |
| Windows VxD host suite | Exit 0. All 1009 RDCHID lifecycle and 1846 serial checks passed. The move-check lifecycle passed 1041 checks and Windows 3.x poll recovery passed 16. The DOS ring and module-loader fixtures passed 244 and 69 checks. All 43 installer fixtures passed and caught all 44 altered checker copies. The optional header comparison was skipped. |
| VxD build | Exit 0. The 73 pinned platform files and the RDCHID log, keyboard, layout and DDB checks passed. |
| NT host suite | Exit 0. The full suite included the temporary platform clone, the staged-input check, the host fixtures and the build and import checks. |

## Serial key reservations and suspension during VCOMM

The RDCHID lifecycle fixtures ran the VMM and VCOMM mocks. The standalone
serial fixtures ran the shared touch engine against a stubbed port and
clock. The portable touch fixture reset the engine with a finger down.

| Case | Before | After |
|---|---|---|
| Full keyboard queue at shutdown, poll suspension and deferred close | Each path dropped the queued Ctrl break after delivering its make. | All three paths delivered the break. The suspension case drained through the key retry timer. |
| Keyboard admission and accounting | Plain and E0 Ctrl did not reserve their break bytes. The fixed-seed run lost owed breaks. | Each key of a call was accepted or refused whole, and a refused make left the break beside it in the queue. Refused makes, balanced calls, unmatched breaks, E1 Pause and queue reset left the expected space. The fixed-seed run covered 12000 iterations and ended with no bytes owed. |
| Suspend in acknowledge, read with bytes, empty read and clear error | The drain kept using results from before the suspension or cleared the stale mark. | The interrupted drain stopped. The first drain after resume discarded the queued tap, and a later tap worked. The four fixtures passed 27, 28, 28 and 29 checks. |
| Suspend in setup, deferred close and failed acknowledgement | Setup registered notification after suspension, a deferred close kept calling VCOMM, and the interrupted acknowledgement counted toward the failure limit. | Setup and close resumed at the next unfinished step. The ordinary acknowledgement failure was ignored and port loss still recorded reason 55. The three fixtures passed 34, 31 and 20 checks. |
| Delayed open, read and options wait | A failed open that took 60 s consumed the retry window. A slow read and the options wait used an earlier time. | The open succeeded on retry 2 s after the failure. Read and idle timing used the completed I/O, and the options wait started after close. The three fixtures passed 18, 20 and 16 checks. |
| Contact reporting after reset | The portable engine left the raw contact set. After suspension, 810h still showed a finger and 812h showed none. | Both control replies showed no contact, and the portable reset cleared the raw flag. The control fixture passed 24 checks and the portable gesture fixture passed 189. |
| Serial notification registration | The mock returned the same handle for two registrations and cancelling one erased both. | Registrations had distinct handles. Three notifications before dispatch registered exactly one event. |

The baseline lifecycle run failed 8 of 1033 checks, and the portable
gesture fixture failed 1 of 189. The standalone regression fixtures
stopped on their first failing assertions.

| Host gate | Result |
|---|---|
| Unix VxD host suite | Exit 0. The 36 coexistence checks and 2087 serial checks passed. All 11 altered driver copies failed their intended assertions. |
| Windows VxD host suite | Exit 0. The 1034 RDCHID lifecycle checks and 2087 serial checks passed. The move-check lifecycle passed 1041 checks, Windows 3.x poll recovery passed 16, and the DOS ring and module-loader fixtures passed 244 and 69. The optional header comparison was skipped. |
| VxD build | Exit 0. The 73 pinned files and the RDCHID log, keyboard, layout and DDB checks passed. |
| NT host suite | Exit 0. The local platform clone, altered-index check, host fixtures and build and import checks ran. |
| Portable touch suite | Exit 0. All 13 gesture scripts and the portable host fixtures passed, including the 441 touch host checks and 72 hybrid touch checks. |

## PS/2 replay and serial shutdown

The RDCHID lifecycle fixtures used stubbed VMM and VCOMM services. The
standalone serial fixtures used a stubbed port, clock and interrupt state.

| Case | Before | After |
|---|---|---|
| PS/2 makes for 127 keys with breaks delivered directly to VKD | The replayed makes left break bytes owed. | The queue drained with no reservations. |
| PS/2 break with the synthesized share full | The physical break was refused. | Replay used its own space and left all four synthesized break bytes owed. |
| PS/2 prefix, direct suffix and next handback | The sink held the prefix and joined it to the next replayed byte. | The two handbacks reached the queue separately, with command acknowledges filtered. |
| Synthesized key admission | The fixed-seed case failed the replay-space admission rule. | The 12000-iteration case matched the rule and admitted every owed break. |
| The first shutdown message in read, clear error or setup | Each interrupted path made another VCOMM call. | All three paths stopped making VCOMM calls. The owed stop closed the port in each case. |
| System_Exit inside a failing close | The stop queried VCOMM for the close error. | No further VCOMM call ran and the pending stop was retired. |
| Port lost at 0 ms and close returned at 60000 ms | The retry window began at close completion. | The window expired at 60000 ms. There was no second open. The fixture passed 26 checks. |
| Diagnostic packet log | The log stub ran with interrupts disabled. | The stub verified interrupts were enabled. The fixture passed 23 checks. |
| Cancellation of two separately registered events | The mock passed the stronger assertions. | Cancelling the first left exactly the second. Cancelling the second left no event. |

The baseline RDCHID lifecycle run failed 9 of 1103 checks. The two new
standalone serial fixtures stopped on their first failing assertions.
After the fixes the lifecycle run passed all 1098 checks. Each VxD host
suite passed 2266 serial checks. The acknowledgement fixture passed 21
checks. It interrupted the acknowledgement before error lookup, then
interrupted an error lookup that returned port loss. The Unix suite also
caught the intended assertions in all 11 altered driver copies. The Windows suite
passed the 1041 move-check lifecycle checks, the 16 Windows 3.x poll
recovery checks, the 244 DOS ring checks, the 69 DOS module-loader checks
and the 21 shared control-number checks. The optional header comparison
was skipped. Both VxD host suites, the VxD build and the full NT host
suite exited 0.

## Serial reload interruption and retry

The RDCHID lifecycle fixtures used stubbed VMM, VCOMM and registry
services. The standalone serial fixtures controlled the port and clock.
The INF fixtures supplied complete installer sections.

| Case | Before | After |
|---|---|---|
| First shutdown message during the registry read of a DIOC port change | The reload called VCOMM to close the old port. | The reload committed the new setting. The owed stop closed the old port. |
| System_Exit during the same registry read | The reload called VCOMM after System_Exit. | No further VCOMM call ran. System_Exit retained the old port and retired the stop. |
| Poll suspension during the same registry read | The reload called VCOMM while suspended. | The first event after resume closed the old port and opened the configured replacement. |
| Suspension during notification removal for a deferred close | The first event after resume waited for the 2 s retry. | The first event finished the close and opened the replacement. The standalone case passed 34 checks. |
| Accepted 36h reload, suspended polling, and a busy pointer lock at event time | The reload stayed pending without a timer or another notification. | The key timer queued the reload and it applied once. |
| Key timer armed before shutdown, with the initial event refused | The early timeout queued the owed stop. | The timeout rearms the timer. The later timeout queues the stop and the port closes. |
| Port lost during a suspended acknowledgement or read, then still lost at resume | The first resumed drain found the error, recorded reason 55 and started the 60 s window. | The same assertions passed, with 23 checks for acknowledgement and 26 for read. |
| SerialTouch name with a blank inside quotes, and a correctly quoted name with blanks around it | The checker accepted the different name and rejected the padded valid row. | The checker rejected the different name and accepted the valid row. A quoted blank as the value data was rejected in both runs. |

The baseline RDCHID lifecycle run failed 7 of 1179 checks. The deferred
close fixture failed on the first resumed event. Two of 46 installer
fixtures failed. The port-loss fixtures passed in both runs.

| Gate | Reading |
|---|---|
| Unix VxD host suite | Exit 0. All 36 coexistence and 2315 serial checks passed. All 11 altered driver copies failed their intended assertions. |
| Windows VxD host suite | Exit 0. All 1175 RDCHID lifecycle and 2315 serial checks passed. The move-check lifecycle passed 1041 checks, Windows 3.x poll recovery passed 16, and the DOS ring and module-loader fixtures passed 244 and 69. All 46 installer fixtures passed and caught all 44 altered checker copies. The optional header comparison was skipped. |
| VxD build | Exit 0. The 73 pinned platform files and RDCHID log, keyboard, link layout and DDB checks passed. |
| NT host suite | Exit 0. All 321 steps passed, including the temporary clone, clean-clone and staged-input checks. All 216 altered copies were caught. |

## Serial admission, suspension and close retries

The lifecycle readings use stubbed VMM, CONFIGMG and VCOMM services.
The standalone serial readings use a controlled clock and port.

| Case | Original driver | Updated driver |
|---|---|---|
| System_Exit at the interrupt restore after dynamic stop admission | Two VCOMM calls after the boundary. | Zero VCOMM calls. The handle stays with VCOMM. |
| System_Exit between serial event admission and the drain with a deferred close due | Two VCOMM calls after the boundary. | Zero VCOMM calls. The handle stays with VCOMM. |
| VCOMM read returns while the poll event validates owners | Polling was inactive while the read generation was still current. The drain called VCOMM again. | The published suspension already invalidated the read, marked the backlog and owed the release. The drain made no more VCOMM calls and paid the release before unlocking. |
| Suspension in the contact-up packet log | The packet produced a left-button make. | No left-button make. All 29 checks passed. The separate 17-check case still verifies that the packet log runs with interrupts enabled. |
| Suspension after the event takes an accepted reload, before the registry read | The reload did nothing and the request was lost. | The request stays pending. The next event applies it once. |
| PLAT arrival with the pointer lock held through repeated dispatch | Cumulative options reads at 49, 50 and 100 ms were 50, 51 and 52. | Cumulative reads were 1, 2 and 3. The check finished after unlock. An arrival with changed settings retains its facts through the same wait. |
| Reload to an empty setting or a replacement refused by the debug-port guard | The failing close ran twice during reload. | Each reload attempted one removal and one close. The deferred event closed the old port. The empty and refused cases passed 22 and 24 checks. The allowed replacement passed 35 checks and opened on the event that finished closing. |
| Port loss with notification removal refused | No close was attempted. | A close ran on the same attempt and the port reopened after the retry delay. With both calls failing, the handle, host and notification stayed owned and the next attempt retried both calls. These cases passed 36 and 27 checks. |
| Deferred close after loss, with 300 ms spent in the closing call | The port reopened on the event that finished closing. | Close finished at 2300 ms and the next open ran at 4300 ms. The window still started at the original loss. All 38 checks passed. The two expiry cases passed 33 and 23 checks. |

The original RDCHID lifecycle run failed 7 of 1230 checks, before the
reload case was added. The updated run passed all 1236 checks. Counts include the calls observed by the
VCOMM context checks.

| Gate | Reading |
|---|---|
| Unix VxD host suite | Exit 0. All 36 coexistence and 2472 serial checks passed. All 11 altered driver copies failed their intended assertions. |
| Windows VxD host suite | Exit 0. All 1236 RDCHID lifecycle and 2472 serial checks passed. The other lifecycle passed 1041 checks, Windows 3.x poll recovery passed 16, and the DOS ring and module-loader fixtures passed 244 and 69. All 46 installer fixtures passed and caught all 44 altered checker copies. |
| VxD build | Exit 0. The 73 pinned platform files and RDCHID log, keyboard, link layout and DDB checks passed. |
| NT host suite | Exit 0. All 321 steps passed, including the temporary clone, clean-clone and staged-input checks. All 216 altered copies were caught. |

## Poll recovery, options wait and shutdown

The lifecycle fixtures used stubbed VMM, VCOMM and VKD services. The
standalone calibration fixture controlled the port and its input.

| Case | Original driver | Updated driver |
|---|---|---|
| VMM refuses the poll timer and event with a serial contact held | Polling stayed deferred, no key timer was armed, and the contact stayed down on both retry paths. | The key timer was armed for 50 ms. A serial notification recovered polling and delivered the contact end. The key timer alone did the same in a separate case. |
| COM1 waits for PLAT options across a 70 s suspension | Resume made no immediate options check. With continued failure, reason 55 appeared before 60 s of resumed polling. | Resume checked immediately. Readable options opened COM1 or recorded reason 56. Unreadable options recorded reason 55 at 60 s after resume. |
| Serial event runs at the interrupt restore after shutdown admission | The event and the inline caller both attempted close. | The inline caller made the first attempt. A subsequent retry closed the port. |
| COM2 in calibration reloads to COM1 with unreadable options | After COM1 opened, 812h lost the calibration flag and a contact produced pointer output. | After COM1 opened, 812h reported the calibration flag and a contact produced no pointer output. The fixture passed all 39 checks. |
| HID log debug copy with caller interrupts enabled or disabled | The debug UART stub observed interrupts disabled in both cases. | The UART stub observed the caller's interrupt state in both cases. |
| Sys_Critical_Exit with a queued break, an owed break and a key timer | The timer was cancelled, the queue and the reservations were emptied, and VKD received no keys. | The same assertions passed. |

The original RDCHID lifecycle run failed 12 of 1304 checks. The standalone
calibration case stopped at its failing assertion. The updated lifecycle
passed all 1316 checks, including VCOMM context checks.

| Gate | Reading |
|---|---|
| Unix VxD host suite | Exit 0. All 36 coexistence and 2511 serial checks passed. All 11 altered driver copies failed their intended assertions. |
| Windows VxD host suite | Exit 0. All 1316 RDCHID lifecycle and 2511 serial checks passed. The move-check lifecycle passed 1041 checks and Windows 3.x poll recovery passed 16. All 46 installer cases passed, including 44 altered copies. |
| VxD build | Exit 0. The 73 pinned platform files and RDCHID log, keyboard, link layout and DDB checks passed. |
| NT host suite | Exit 0. All 321 steps passed, including the temporary platform clone, clean-clone and staged-input checks. All 216 altered copies were caught. |

## First poll, registry faults and pending PLAT checks

The RDCHID lifecycle fixtures used stubbed VMM, VCOMM and VKD services.
The INF fixtures exercised the installer checks with plain and continued
directives and values.

| Case | Original reading | Updated reading |
|---|---|---|
| First poll start 70 seconds after an unreadable PLAT options check | The wait expired before another read. | Starting polling restarted the window. The next check read the options and opened COM1. |
| DIOC reload with a registry I/O error at the WinHid key or the SerialTouch value | Each reload reported success and closed COM4. The next reload had no serving port. | Each returned `ERROR_READ_FAULT` (30) with COM4, calibration and both configurations intact. A later reload opened COM2 with calibration and the new configuration. |
| Missing key or SerialTouch value, empty or wrongly typed value, and value too long | Each selected no port and closed COM4. | Each still closed COM4 successfully. |
| A TouchHoldTime query fails after the key opens | The reload selected its default and opened COM2. | The reload used the 900 ms default and opened COM2. |
| Registry I/O error during a queued 36h reload or at load | The queued reload closed the port and neither case logged the fault. | The deferred reload kept the port and completed. Load configured no port. Each logged the draft level 1 line `sertouch: cannot read serial touch settings` once. |
| Normal shutdown closes the port with a Ctrl break queued, VKD full and the key event refused | The armed poll timer suppressed the key timer. The break remained queued when polling failed to rearm. | Shutdown armed the key timer while the poll timer was live. The key timer delivered the break after poll rearm failed. At critical exit there was no further key delivery or retry. |
| COM2 in calibration reloads to COM1 before the queued refresh after PLAT leaves | The reload recorded reason 56 from the old options. The refresh could open COM1 with calibration cleared. | Reload closed COM2 and waited without reason 56. The refresh opened COM1 with calibration still on. |
| Cancellation of retired or zero timer and event handles | The timeout mock accepted a retired handle. | The mocks flagged retired handles and accepted zero. Lifecycle fixtures retired their own handles and preserved the older batch timer until it was cancelled. |
| Continued AddReg and Strings, including inline comments and quoted fields | Four continuation fixtures failed. | Single-line and continued forms gave the same installer result. A backslash in a comment made no continuation. A quoted semicolon and trailing backslash stayed in the field. A comment-only line ended a continuation. |

Registry return codes came from the Windows 98 DDK registry reference
and headers. INF parsing follows the XP DDK topic "General Syntax Rules
for INF Files", under "Line Format, Continuation, and Comments". The
host SetupAPI ended the continued directive at the comment-only line.

The original RDCHID lifecycle failed 16 of 1500 checks and the original
INF checker failed four of 52 cases. The updated readings follow.

| Gate | Reading |
|---|---|
| Unix VxD host suite | Exit 0. All 36 coexistence checks and 2511 serial checks passed. All 11 altered driver copies failed their intended assertions. |
| Windows VxD host suite | Exit 0. All 1550 RDCHID lifecycle and 2511 serial checks passed. The move-check lifecycle passed 1041 checks and Windows 3.x poll recovery passed 16. All 52 installer cases and 44 altered-checker cases passed. |
| VxD build | Exit 0. The 73 pinned platform files and RDCHID log, keyboard, link layout and DDB checks passed. |
| NT host suite | Exit 0. All 321 steps passed, including the temporary platform clone, clean-clone and staged-input checks. All 216 altered copies were caught. The legacy and both WDM builds and import checks passed. |

## Held input on serial reload and move-check identity

The host fixtures used the real touch engine and serial output sink with
stubbed VCOMM and registry services. Pen and pinch input entered at the
decoded frame boundary. The serial protocols in this module supply
single-contact touchscreen frames. The close stub recorded which
releases had reached the sinks at each close attempt.

| Case | Original reading | Updated reading |
|---|---|---|
| Held pen, reload with TouchEnable 0 | VCOMM reached close without the left-button release. | Left-button release reached the sink before close. All 21 checks passed. |
| Held pen, same reload, first VCOMM close fails | The first close attempt saw no left-button release. | Left-button release reached the sink before the first attempt. The retry closed the port with no duplicate output. All 27 checks passed. |
| Running pinch, reload with TouchEnable 0 | VCOMM reached close after Ctrl make with no Ctrl break. | Ctrl break reached the sink before close. All 23 checks passed. |
| Running pinch, same reload, first VCOMM close fails | The first close attempt saw no Ctrl break. | Ctrl break reached the sink before the first attempt. The retry closed the port with no duplicate output. All 29 checks passed. |
| Calibrate over a held drag, then reload the same port in calibration | Calibration released the drag first. The drag and reload during calibration produced no further pointer output. All 18 checks passed. | The same 18 checks passed. |

Both move-check builds used the same platform checkout at
`0becd7e41400217e0e4e61c156bf3e90075240be`. The archived `7b7dd6c`
sources needed that revision in the archive's pin file to pass the
platform check. The original pin was
`f127118d705cd3cf02c7dbacec1299bba631f6ae`. Both DOS and Win16 builds
exited 0 with the common pin. The pre-fix branch differed from the
archive in both VxDs. With the fix, six of the seven outputs matched
byte for byte.

| Move-check output | SHA-256 at 7b7dd6c | SHA-256 with the fix |
|---|---|---|
| PLATCORE.BIN | `559beddfecc952299312d196f19d770f2b7483dd712ab9995148cfaee1213326` | `559beddfecc952299312d196f19d770f2b7483dd712ab9995148cfaee1213326` |
| PLATDRV.SYS | `d8981624ef94518c8e3ebecd990fb1b8885b96288039664dd612d260115af46f` | `d8981624ef94518c8e3ebecd990fb1b8885b96288039664dd612d260115af46f` |
| PLAT.386 | `2ecc35b45c66acf837c040bd7f805569ce46db03536b578d9e5e407f6de8c985` | `2ecc35b45c66acf837c040bd7f805569ce46db03536b578d9e5e407f6de8c985` |
| PLAT.VXD | `af1c6c1e419c07db572bdf90443d51674edb124685058aface11ffc2f0090a18` | `b99a723fa591a0dab287492001932ce6c659e623baff6d52ad87183cae7f18e6` |
| PLATMOU.DRV | `cdd0466c37504035b547d4644d45971a29270d7ba30d301ee199ba4aafc7396e` | `cdd0466c37504035b547d4644d45971a29270d7ba30d301ee199ba4aafc7396e` |
| PLATMO12.DRV | `19262edaf18721c08893bbed9cfd04d77dac4aabbe6705af194a27eefd5b08f8` | `19262edaf18721c08893bbed9cfd04d77dac4aabbe6705af194a27eefd5b08f8` |
| PLATWHL.EXE | `d9549078dd71634ee33196106954f93f448c7e08f3b3f57b11294972e7d9631d` | `d9549078dd71634ee33196106954f93f448c7e08f3b3f57b11294972e7d9631d` |

For record 0007, section 3, the shared VxD code again takes the original
paths without PKG_HID. The remaining PLAT.VXD difference comes from
the branch's existing frame input and shared initialization and report
paths in `src/core/touch/host/touchhost.c` and `touchhost.h`, and the
raw-contact reset in `src/core/touch/core/twgest.c`. Building the
archive with those three touch files from the branch reproduced the
updated PLAT.VXD byte for byte. No pin or version bytes differed between
the builds.

| Gate | Reading |
|---|---|
| Unix VxD host suite | Exit 0. All 36 coexistence and 2629 serial checks passed. All 11 altered driver copies failed their intended checks. |
| Windows VxD host suite | Exit 0. All 1550 RDCHID lifecycle and 2629 serial checks passed. The move-check lifecycle passed 1041 checks, Windows 3.x poll recovery passed 16, and the DOS ring and module-loader fixtures passed 244 and 69. All 52 installer cases passed, and all 44 altered copies were caught. The optional header comparison was skipped because no snapshot was supplied. |
| VxD build | Exit 0. The 73 pinned platform files and RDCHID log, keyboard, link layout and DDB checks passed. |
| NT host suite | Exit 0. All 321 steps passed, including the temporary platform clone and staged-input checks. All 216 altered copies were caught. The legacy and both WDM builds and import checks passed. |

## Interrupted serial settings, close after loss and priority events

The RDCHID lifecycle fixture used the serial module and touch engine
with VMM, registry, file and VCOMM stubs. Registry opens, queries,
closes and CONFIGMG registry reads were counted. The file and VCOMM
stubs counted calls even when they returned an error. The exit cases
held a left button and Ctrl across the interrupted read.

| Case | Original reading | Updated reading |
|---|---|---|
| COM2 to COM1, first close fails, and polling suspends while the options retry reads unreadable options | The check retried the pending close in the suspended interval. | Zero VCOMM calls during suspension. The resumed check closed COM2 once and waited for readable options, then COM1 opened. |
| Same change and failure, with the arrival check taking its lock after the reads | The check retried the pending close while suspended. | Zero VCOMM calls during suspension. The resumed check closed COM2 once and waited for readable options, then COM1 opened. |
| Polling suspends and resumes within the options retry's read | The retry used a fresh work sample and retried the close in the same check. | The interrupted check made zero VCOMM calls. The next event completed the pending close, then COM1 opened after a readable check. |
| System_Exit in the SerialTouch query or the first Touch value query | Each reload continued registry calls, committed the changed port setting and reset held input. | Each stopped further registry and file calls, left the setting and handle intact, and produced zero VCOMM calls and no module pointer or key output after exit. |
| System_Exit in the SYSTEM.INI options read | The check continued file I/O after exit. | Zero further registry, file or VCOMM calls. The options were abandoned with the handle and held input intact. |
| COM4 to COM2, notification removal reports IE_NOPEN or IE_HARDWARE | COM4 remained held without a close attempt. | Each case attempted one close and opened COM2. |
| Notification removal reports another error, or the strict stop sees IE_NOPEN | The port remained held. | The port remained held with zero close attempts. |
| Serial and PLAT priority events with interrupts disabled or a critical section active | The serial event waited for both restrictions. The PLAT event dispatched under either restriction. | Both events stayed queued in each condition and dispatched after it cleared. |

The original lifecycle run exited 1 with 14 failures in 1746 checks. The updated
lifecycle run passed all 1743 checks.

| Gate | Reading |
|---|---|
| Unix VxD host suite | Exit 0. All 36 coexistence and 2630 serial checks passed. All 11 altered driver copies failed their intended checks. |
| Windows VxD host suite | Exit 0. All 1743 RDCHID lifecycle and 2630 serial checks passed. The move-check lifecycle passed 1041 checks and Windows 3.x poll recovery passed 16 checks. All 52 installer cases passed and all 44 altered copies were caught. |
| VxD build | Exit 0. The 73 pinned platform files and RDCHID log, keyboard, link layout and DDB checks passed. |
| NT host suite | Exit 0. All 321 steps passed, including the temporary platform clone and staged-input checks. All 216 altered copies were caught. |
| DOS move-check build | Exit 0. PLAT.VXD and PLAT.386 matched the full SHA-256 values in the preceding table. |

## Serial loss, DevLoader exit and priority event completion

The host fixtures counted VCOMM and Configuration Manager calls and
checked the driver's event handles. The DevLoader interruption was
injected on the first query for cached PS/2 and on the second query
in the tree and PCI cases. The registry and tree counts below are
calls made after System_Exit returned to the interrupted query.

| Case | Original reading | Updated reading |
|---|---|---|
| Loss with failed notification removal and successful close, then two dynamic exit requests | The first request succeeded. The second was refused. | Both requests were refused, with serial admission still open. |
| Retry and normal shutdown after a successful close with failed notification removal | The replacement port opened and made further VCOMM calls, and shutdown closed it. | The replacement port opened and decoded a packet, and shutdown closed it without an owed stop. |
| Loss with confirmed notification removal | Dynamic exit succeeded. | Dynamic exit succeeded. |
| System_Exit in the first cached PS/2 DevLoader query | 2 queries total, with 1 registry call and 3 tree calls after exit. | 1 query total, with 0 registry and 0 tree calls after exit. |
| System_Exit in the second query of the PS/2 tree | 2 queries total, with 0 registry calls and 2 tree calls after exit. | 2 queries total, with 0 registry and 0 tree calls after exit. |
| System_Exit in the second PCI query | 3 queries total, with 1 registry call and 0 tree calls after exit. | 2 queries total, with 0 registry and 0 tree calls after exit. |
| Alternating failed acknowledgement and successful 512-byte drain | The port closed on the third failed acknowledgement. | The port stayed open through three pairs. Each drain took eight reads. Three consecutive failures then closed the port. |
| Two failed acknowledgements, a suspension, the discarded 512-byte backlog, then one failure | The earlier count stayed, and the failure closed the port. | Discarding the whole backlog without an error ended the run. The port stayed open. |
| Serial and PLAT events after interrupts are enabled or the critical section ends | All four cases dispatched and passed the added driver assertions. | All four passed. The driver cleared its event handle and ran the expected work once. |

The interrupted coexistence refresh returned without changing the
previous decision in all three cases. The original lifecycle run
exited 1 with 4 failures in 1814 checks. The original Unix suite
exited 1 at the alternating-drain assertion. The updated lost-port
fixture passed all 152 checks.

| Gate | Reading |
|---|---|
| Unix VxD host suite | Exit 0. All 36 coexistence and 2713 serial checks passed. All 11 altered driver copies failed their intended checks. The serial total was counted in a separate run of the fixture list. |
| Windows VxD host suite | Exit 0. All 1815 RDCHID lifecycle and 2713 serial checks passed. The move-check lifecycle passed 1041 checks and Windows 3.x poll recovery passed 16. All 52 installer cases passed and all 44 altered copies were caught. |
| VxD build | Exit 0. The 73 pinned platform files and RDCHID log, keyboard, link layout and DDB checks passed. |
| NT host suite | Exit 0. All 321 steps passed, including the temporary platform clone and staged-input checks, the legacy build and both WDM builds. |
| DOS move-check build | Exit 0. PLAT.386 and PLAT.VXD matched the full SHA-256 values in the preceding table. |

## The platform pin

`src/platform.commit` names a platform commit that serves keyboard and
pointer port requests only as internal device control, and connect,
disconnect, enable and disable only from kernel mode. The pin alone does
not bring that change into this repository's drivers. They are built from
the copies `src/nt/ntinput.c` and `src/nt/wdm/wdmps2.c`, which need the
same change of their own. This branch does not change them, so the results
above say nothing about port requests from user mode.

## Serial touch joined to 0.0.1.0

The lifecycle fixture used the shipping serial module and touch host with
mock VMM, VCOMM, VKD and Configuration Manager services. The I2C client
used its existing descriptor and bus fixtures. Arrival tests followed the
priority event and, on 98/Me, the Appy callback. A notification before PLAT
publication started bounded Get_DDB lookup rounds on the arrival retry
timer. COM1 waited for those rounds. Publishing PLAT with /COM1 refused
the open, and exhausting the rounds allowed it. A retired DDB and its service
table were overwritten in the fixture to check that neither was used.

The serial options checks kept their own back-off when the pointer lock
was busy, settings changed, or a read met poll suspension. Readiness
during a running check requested a fresh check. An arrival renewed an
expired options wait even when a direct refresh and a held pointer lock
came before the pageable serial check. The shutdown checks covered
VCOMM close and the Ctrl break before Sys_VM_Terminate closed input,
an owed stop retried through the key timer after input closed, and
the polling fallback during Kernel32_Shutdown. A failed dynamic stop
reopened admission and a later success committed the final exit. The
key flush cleared the break reservations, and System_Exit inside the
options read released the held I2C image reference.

| Host gate | Result |
|---|---|
| `src/vxd/test/test.cmd` | 5,659 RDCHID lifecycle and 2,713 standalone serial checks passed. The suite also passed 1,041 move-check lifecycle, 162 Have Disk, 21 control number, 16 Windows 3.x recovery, 101 HID and option, 244 DOS ring, 69 DOS module loader, 29 core I2C and 181 installer checks. The SerialTouch INF self-check passed 52 cases and caught 44 altered copies. The RDCHID INF check passed both bindings and 80 no-clobber defaults. No optional snapshot header was supplied. |
| `src/vxd/test/build.sh` | 42 coexistence and 2,713 standalone serial checks passed. Four unknown fixture names were rejected. All five altered serial modules and all six altered lifecycle copies failed at the expected checks. |
| `src/core/touch/test/host/build.sh` | 189 touch core, 1,505 descriptor and contact, 1,201 settings, 441 touch-host and 72 hybrid checks passed. The settings map matched 36 values, 17 parity fixtures agreed across three engines, and eight model descriptor and protocol fixtures passed. The touch-host, model and parser bounds checks caught the altered copies. |

## Serial button sources, mouse routing and the final key drain

The Windows RDCHID lifecycle fixtures ran the serial module and touch
host with stubbed VMM, VCOMM and VKD. The pointer tests used the I2C host
entry and inspected the combined button queue.

| Case | Observed |
|---|---|
| I2C holds left while serial reports motion with no button | The absolute position changes and no release is queued. |
| Serial holds left while I2C reports motion or reports no button again | I2C motion changes the position and the serial hold stays down without a release edge. |
| Both sources hold left and serial closes | The serial level clears. I2C keeps left held until it releases. Closing a serial-only hold queues one release. |
| Known foreign mouse selection, then RDC registration | The port stays closed and no key is delivered under the foreign selection. The capability bits are clear, reason 2 is recorded, and 810h through 813h return error 21. Registration refreshes admission and opens the port. |
| RDC unregisters with a serial button and Ctrl held | Service becomes unavailable at route loss. The check closes the port, with one button release and one Ctrl break. A subsequent check queues no further release. |
| VKD refuses the Ctrl break at Kernel32_Shutdown | The serial port closes and the break stays queued. Sys_VM_Terminate delivers it once before input closes. System_Exit delivers no additional break. |

| Host gate | Result |
|---|---|
| `src/vxd/test/test.cmd` | Exit 0. All 5,733 RDCHID lifecycle and 2,713 standalone serial checks passed. |
| `src/vxd/test/build.sh` | Exit 0. All 42 coexistence and 2,713 standalone serial checks passed. Four unknown fixture names were rejected. All five altered serial modules and all six altered lifecycle copies failed at the expected checks. |
| `src/core/touch/test/host/build.sh` | Exit 0. All 189 touch core, 1,505 descriptor and contact, 1,201 settings, 441 touch-host and 72 hybrid checks passed. The 17 parity fixtures and eight descriptor and protocol fixtures also passed. |

## Serial lifecycle and shutdown regressions

The lifecycle fixture ran the shipping serial module and touch host against
mock VMM, VCOMM, VKD and Configuration Manager. The test first linked and
ran against the original driver after removing the stale VKD mock call.
The original driver failed 14 of 5,895 checks. A repeat with the
updated fixture failed 14 of 5,896 checks.

| Case | Result with the fixes |
|---|---|
| Serial priority event after route loss, before the Appy check | The event at the 2 s health interval kept the VCOMM handle and host. A frame after the route returned used that host. |
| Key event interrupts the exit drain inside VKD, and the reverse order | Both interleavings delivered the complete byte stream once and left both ring indices at the expected wrapped index. |
| PLAT publishes after the last empty lookup | COM1 stayed closed after the 40 rounds. The later pageable check found PLAT and recorded reason 56. |
| Final Appy request is refused with PLAT visible and COM1 live | A later pageable check read the options and closed the conflicting port, with reason 56. |
| Serial refresh owed while polling is suspended | 1Ch tried the close and retired the dormant refresh on success. A refused close preserved the refresh. |
| 04h first with a delivered serial button-down and a temporarily refused key break | The fixture recorded the button-up and no extra button edges. After VKD recovered, the key event delivered the break once before 05h. VKD delivered no new makes. |
| A decoder returns a frame on the protocol transition byte | The packet summary named the protocol that served the frame. The fixture supplied the transition because the shipping decoder currently detects the protocol before emitting a frame. |

The split-unload altered copy restores interrupts before reserving unload.
The injected notification queues a serial event, so the late busy check
refuses unload. The queued event then blocks the two follow-on teardown
attempts before they reach VCOMM. The unchanged fixture checks all three
outcomes against the driver and catches the altered copy.

| Host gate | Result |
|---|---|
| `src/vxd/test/test.cmd` | Exit 0. All 5,879 RDCHID lifecycle, 2,713 standalone serial and 1,041 move-check lifecycle checks passed. |
| `src/vxd/test/build.sh` | Exit 0. All 42 coexistence and 2,713 standalone serial checks passed. Four unknown fixture names were rejected. The five altered serial modules and six altered lifecycle copies failed at their expected checks. |
| `src/core/touch/test/host/build.sh` | Exit 0. All 189 touch core, 1,505 descriptor and contact, 1,201 settings, 441 touch-host and 72 hybrid checks passed. The 17 parity fixtures and eight descriptor and protocol fixtures also passed. |

## The system VM release window

The Windows host fixture recorded these results with mock VMM, VKD and
VCOMM. The mouse boundary recorded both button levels, both motion axes,
both wheel fields and the absolute flag.

| Case | Observation |
|---|---|
| VKD accepts one byte of a wrapped E0 make or E1 Pause sequence before 04h | The bytes left in that sequence reached VKD in order before the next break. An unstarted synthetic make between them was skipped. |
| Raw 8042 prefix followed by a direct IRQ 1 suffix, and a physical break handed back after 04h | VKD received the prefix and direct suffix, then the queued synthetic break and physical break in order. Command replies in the handback were filtered. |
| PS/2 press already delivered when 04h starts | The held button was released before 05h. The later PS/2 packet produced no extra mouse callback. |
| Initially unreadable COM1 options after validated PLAT publication, then PLAT disappears | The options-only check settled COM1 and opened it after 2 s without a new refresh. The standalone serial fixture also opened COM1 when the pending decision became known. |
| 04h while the pointer lock is busy, with the serial event and key timeout refused | The retained timeout observed the 50 ms stop interval. It scheduled the break after key event scheduling recovered, while serial scheduling still failed. The next tick scheduled the pageable stop and the port closed. |
| 04h before mouse dispatch or between its snapshot and staged callback | The next callback reported left-down to all-up. X, Y, both wheel fields and the absolute flag were zero. No extra press reached the client. |

The fixture with the original driver failed 12 lifecycle checks and
detected all six cases. The Windows gate with the updated driver passed
6,239 RDCHID lifecycle checks and 1,084 move-check lifecycle checks.
All seven new altered copies failed at the expected checks. The image
build passed compilation, link and the snapshot stack check and stopped
at the log-key inventory gate.

The live touch host run stopped at the settings row for `SerialDevice`.
The same runner on the committed sources in scratch exited 0, including
all 1,201 settings, 447 touch-host and 98 hybrid checks.
