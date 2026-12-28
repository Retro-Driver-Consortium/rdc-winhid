<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCTOUCH control device (T2) host checks

These checks cover record 0002, section 23.5, with the stubbed WDM harness.

- Before changing the driver, `python src/nt/test/hosttest.py` produced
  312 PASS lines and nine FAIL lines. Eight were control-case failures
  and the altered-copy step found no routing check. The lifetime case saw
  no device or link creation. Routing and missing-entry routing found
  no control object. Feature parity, refusals and rundown could not
  submit a request to a control object. The device- and link-failure
  cases saw no control-device creation attempt.
- After the change, the same command with MSVC 6.0, the NT 4.0 DDK,
  WinDDK 7.1 and the pinned platform checkout produced 321 PASS lines
  and zero failures. Both RDCTOUCH images passed their build, import
  and map checks.
- The control fixture checked first add and last remove, slot order
  and the ninth-device limit, distinct saved class entries and a
  missing class entry, F0h through F2h parity, the IOCTL literals
  including access bits, and the refusal statuses with unchanged
  settings and payload. It suspended surprise removal at the rundown
  wait, refused a lookup during removal and resumed removal after the
  held request released its reference. Forced device and link
  creation failures left the touch device started and logged once.
- The altered `rdctouch-no-routing.c` built with the control-device
  type check bypassed. The routing case caught it at the assertion
  that the class entry received only the original class device and IRP.
- `sh src/core/touch/test/host/build.sh` under WSL with GCC passed
  13 gesture scripts, 187 core checks, 1505 descriptor and contact
  interface checks, 1201 settings checks, 17 pad parity fixtures
  across three engines, 434 touch host checks, the parser bounds and
  T4 model fixtures, and 72 hybrid touch checks. The touch host caught
  27 altered copies, the T4 model caught 14 and the parser caught three.
- `src/wdm/test/guest/build.cmd` built the guest utilities with MSVC
  6.0. The new `rdcprobe ctl [seconds]` opens the device for reads and
  logs device info and changing contacts.

## Control-device fixes

The expanded control fixture built against the original driver and
produced 11 failing cases before the driver changes.

| Cases | First failed check |
|---|---|
| Routing and missing entry | A class entry received a control-device request |
| Device and link creation failures | The next add did not retry creation |
| Secure open | The creation flags lacked FILE_DEVICE_SECURE_OPEN |
| Open below the control device | CREATE did not return STATUS_ACCESS_DENIED |
| Get config | Function 813h did not succeed with a header-only input |
| SETCFG and LOG through 811h | The command did not return STATUS_ACCESS_DENIED |
| SETCFG and LOG through F1h | The feature write did not return STATUS_ACCESS_DENIED |

After the fixes, `python src/nt/test/hosttest.py` with the same kits
and pinned platform checkout produced 332 PASS lines and zero FAIL
lines, including all 16 control cases. Both RDCTOUCH images passed
the build, import and map checks. All 46 x86 imports were on the
WDM 1.0 allow list.

The amended fixture checks that the router forwards to both a class
device and an 8042 port device, and that the control device preserves
the status on PnP and power requests and starts the next power IRP
before completion. Get config matches feature F1h and the existing
811h GETCFG reading. The denied commands leave the config in use
unchanged. RELOAD reads the registry, calibration can still be
switched on and off, and MARK succeeds. After repeated creation
failures the next successful add creates the device and link, and a
later failure is logged again.

The four altered copies built and failed their intended assertions.
Bypassing the device-type check and routing only four majors each
sent a control request to a class entry. Allowing SETCFG through 811h
and allowing a non-empty CREATE name each failed the access-denied check.

The WSL touch host run passed 13 gesture scripts, 187 core checks,
1505 descriptor and contact interface checks, 1201 settings checks,
the 36-entry RDCTOUCH settings map, 17 pad parity fixtures across
three engines, 434 touch host checks, the parser bounds and T4 model
fixtures, and 72 hybrid touch checks. It caught 27 touch host, 14 T4
model and three parser altered copies.

The guest utilities built with MSVC 6.0. `rdcprobe ctlset <name> <value>
[98 Parameters key path relative to HKLM]` writes a REG_DWORD, sends
RELOAD through 811h, reads the config through 813h and checks the setting
on index 0. It uses the RDCTOUCH service Parameters key on NT and accepts
the full `<RegistryPath>\Parameters` key path relative to HKLM on Windows
98. `rdcprobe ctlget` reads and prints the config through 813h.
`rdcprobe ctldeny` passes only if 811h SETCFG returns ERROR_ACCESS_DENIED.

These fixes added no imports. T2 added four x86 imports
(`IoCreateDevice`, `IoCreateSymbolicLink`, `IoDeleteDevice` and
`IoDeleteSymbolicLink`). Each is registered by
`ntkern.vxd` on Windows 98 first edition in the WDM 1.0 surface table.

The XP and Windows 7 x86 guest readings of live touch, setting effects
and removal and re-add with the probe open and closed remain pending.

## Command opcode and decoded frame regressions

The NT host run exercised 26 control cases. The unknown-command and
unknown-feature cases previously returned success on opcode FFh. Both now
return STATUS_NOT_SUPPORTED with no settings change or log entry. A MARK
on each transport still succeeds and writes its diagnostic line.

The lifecycle fixture delivered a numbered report and checked that the
engine counted one frame and tracked contact zero at (514, 771). The
earlier assertion also passed when an invalid report ID left the engine
at zero frames. The frame-missing case now fails at the frame count as
expected. The valid frame passes both the count and contact checks.

## Control object retirement

| Case | Before | After |
|---|---|---|
| level-replug | Set level applied the registry reading after the issuing object retired. | Set level returned STATUS_NO_SUCH_DEVICE and left the active level unchanged. |
| replug-port-delayed-retire | The probe signaled the plug when the contacts request first failed, while Get version could still succeed. | Get version succeeded between unlisting and retirement. The probe sent the plug signal after Get version failed, then polled the replacement while holding the old handle. |
| replug-port-no-retire | The probe tried to send the plug signal before retirement. | The bounded wait expired with the retirement timeout message and no plug signal. |

The NT host suite passed all 26 control cases and all 23 probe cases. The guest
utilities built. Retirement and replug timing were read in the host
fixtures.

## Reload readiness and HID read cancellation

| Case | Before | After |
|---|---|---|
| reload-halt-control | A stall that halted the reader during the registry read still let Command apply the new settings. | Command returned STATUS_DEVICE_NOT_READY, kept TouchEnable and the scroll setting, and released both synchronization events. |
| reload-halt-feature | The same halt still let the F1h feature request apply the new settings. | F1h returned STATUS_DEVICE_NOT_READY with both settings unchanged and released both synchronization events. |
| cancel-drain, cancel-take | The original driver let ReadCancel complete a queued read whose cancellation was claimed just before Drain or TakeReads detached it. Both cases passed. | Both cases still completed the read once with STATUS_CANCELLED and zero bytes, emptied the queue and balanced rundown. The four altered copies, with a double completion or an omitted completion for each path, failed the completion-count check. |
| TLEG control order | The order check accepted a commented-out control call. | The active control call followed the setting and refresh in the translate phase. The negative fixture with the commented-out call was rejected. |

The NT host suite passed all 28 control cases and all 23 probe cases.
The native x86 and amd64 builds passed with 60 and 57 imports,
respectively. The compatibility x86 build passed with 48 imports.
Only the native builds imported the three processor affinity routines.
The guest utilities built. These were host readings.

## Unreadable settings and the diagnostic gesture window

| Case | Before | After |
|---|---|---|
| reload-open-fail, reload-query-fail | RELOAD returned success and applied settings after an access denial. | RELOAD returned STATUS_ACCESS_DENIED. The reply buffer, settings, queued reports, evidence and refusal kept their values. The gates were released. |
| TLEG diagnostic order | The leg requested gestures without opening and marking a window and used the unqualified diagnostic dump. | The leg set level 2, opened and marked the window, requested gestures, checked the touch device and restored level 1. |
| diag-served, diag-fallback | The probe accepted only the unqualified dump. | The checked reply reported live level 2, a tap after the marker and the requested touch device in SERVED or FALLBACK. |
| diag-wrong-level, diag-no-gesture, diag-stopped, diag-wrong-device | The probe did not open the device when supplied a VID and PID. | Each case opened the device and failed its validation. |
| diag-stale-gesture | The checked probe accepted a tap before the window marker. | The probe rejected the stale tap. |
| diag-mark, diag-mark-wrong-device | The probe had no marker command. | It marked the matching device and rejected a different VID and PID. |
| unknown selector, hold | An unknown selector silently ran the hold cases. | The unknown selector exited 1. The named hold case passed. |

The probe and leg use these draft strings. The diagnostic marker and
tap line in the driver log use the existing wording.

| Place | Draft wording |
|---|---|
| Usage | rdcprobe diag [[mark] vid pid] |
| Mark failure | could not mark the touch gesture window |
| Level failure | live diagnostic level is not 2 |
| List failure | invalid List devices reply |
| Gesture failure | touch device has no tap after the gesture window marker |
| Device failure | touch device is missing or stopped in List devices |
| Device reply | touch device index=%lu vid=%04lX pid=%04lX state=%lu |
| Leg marker exit | E0 EXIT diag-mark %diag_rc% |
| Leg failure exit | E0 EXIT diag 1 |

The NT host suite passed all 28 control cases and 32 named probe cases,
and rejected the unknown selector. The native x86 and amd64 images used
61 and 58 imports, respectively. The compatibility x86 image used 48
imports. These are host readings. The guest window, COM1 and live
gesture readings remain pending.

## Original access and window readiness

The original-* cases and the access matrix hand the driver a create whose
DesiredAccess is already reduced. ReactOS 0.4.16 does that. Readings of
the earlier rule on Windows NT 4.0 SP1 and Windows XP SP3 refused no
administrator write. They used this repository's NT control driver, and
RDCTOUCH has not been read in a guest for this. The "Before" column states
what the fixture read, not a fault seen on Windows. The change is hardening.

| Case | Before | After |
|---|---|---|
| original-admin, original-admin-rest | An administrator's create succeeded without the write-open mark when the remaining access was zero or read-only. | Both creates succeeded with the write-open mark. |
| original-user, original-user-rest | A standard user's create with the same original write request succeeded. | Both were refused. |
| original-max-admin, original-max-user | With no remaining bits, neither create was marked. | Maximum access marked the administrator's open. The standard user's read open stayed unmarked. |
| original-generic-admin, original-generic-user | With no remaining bits, generic read and write opened without a mark for both callers. | The mapped generic bits marked the administrator's open and caused the standard user's open to be refused. |
| original-kernel | A kernel create with original write access and no remaining bits succeeded without the write-open mark. | The kernel create was marked. |
| access-matrix | With the remaining access in charge, an administrator's write open lost its mark and a standard user's was accepted. | 96 opens: eight callers by twelve access shapes, with a mark left in the file object beforehand. Set level and Command (811h) were served exactly on the marked opens. An administrator got the mark for every write, GENERIC_ALL and MAXIMUM_ALLOWED shape, and never for a read. A standard user never got it, also when a kernel-mode caller forced the check. Without an access state, user-mode and forced opens were refused, and a kernel open was decided by DesiredAccess. |
| TLEG diagnostic readiness | The leg waited a fixed interval and then marked the window log and requested gestures. | The leg waited for the window's flushed first line before marking and requesting gestures. Timeout took the diagnostic failure path. The host order check rejected commented-out wait, timeout, marker, tap and loop commands. |
| Selector rejection | Extra characters after a valid probe selector could run a case. | Each of four prefix cases and the unknown selector exited 1 without running a case. |

The event log's new first line is the draft string "ready". The guest leg
clears the previous log before launching the window that writes it. The existing diagnostic failure exit reports a
readiness timeout. The wait command also ran on the host with the delay
bypassed. It accepted the ready log and rejected an incorrect line and
a missing log.

The NT host suite passed 38 control cases and 32 named probe cases.
Five altered copies of the driver failed the access matrix.
The native x86 and amd64 images used 61 and 58 imports, respectively.
The compatibility x86 image used 48 imports. The guest utilities built.
These were host readings. Live guest window and gesture readings remain
pending.

## Guest control flow and old-handle retirement

The control fragment ran under cmd.exe with console probes, a file in
place of COM1, and the delays bypassed. A single trace recorded both the
probe calls and the E0 requests and exits. The all-success case reported
zero for every exit. The level 2, readiness, marker and diagnostic
failures reported E0 EXIT diag 1 and restored level 1. An undeletable
events log stopped the leg before the launch, and a deletable old ready
log could not stand in for a fresh window.

The executable check rejected an early jump to restore, omitted failure
checks for level 2, log deletion, readiness and marking, an ignored
diagnostic result and a missing jump over the failure label. It also
rejected commented-out readiness, tap, mark and start commands and a
retained stale log.

| Case | Before | After |
|---|---|---|
| hold-no-start | The leg requested a gesture and let checkhold read an old ready log. | The leg deleted the old log and reported holdoff-buttons 1 without a gesture or checkhold call. |
| hold-no-done | The leg called checkhold without evidence the current window had closed. | The probe's final done line was required before checkhold. The unfinished window reported holdon-buttons 1 and the leg continued. |
| Missing gesture and pen windows | The leg still requested gestures after its delay. | Both paths emitted LOG-MISSING and an exit value of 1 without requesting gestures. |
| replug-version-initial, replug-version-short, replug-version-driver | The probe requested unplug without a valid version reply from the old handle. | All three probes failed before requesting unplug. |
| replug-version-error | Access denied while checking retirement counted as a disconnect and the probe requested the plug. | The probe reported the Get version error and failed before requesting the plug. |

The host suite ran 11 batch scenarios, 12 altered batch copies and
36 named probe cases. The replug port fixtures supply a valid version
reply before unplug and a disconnected error at retirement. The delayed
case also supplies a live version while contacts already report a
disconnect. The hold check accepts the ready and done lines around a
valid sampled hold. Guest utilities built. Live guest readings remain pending.

## Replug version and capability validation

| Case | Before | After |
|---|---|---|
| replug-version-number | The probe accepted version 0101h from the old handle. | It requires 0100h and stops before requesting unplug. |
| replug-version-caps | The probe accepted a capability word missing List devices. | It requires the capability word in record 0002, section 24, and stops before requesting unplug. |
| replug-version-no-valid | The probe accepted a capability word with RDCHCAP_VALID clear. | It rejects the word before requesting unplug. |

The NT host suite covered 39 named probe cases and 38 control cases.
The guest utilities built.

## Marker proof, closed-handle replug and control replies

| Case | Before | After |
|---|---|---|
| diag-mark, diag-mark-suppressed | A successful Command passed even with an old marker and tap in the log and the new marker suppressed. | The probe checked both log readings and required the matching device's new marker after the old contents. The suppressed case failed the probe. |
| closed-unplug, closed-unplug-ignored, closed-unplug-denied | There was no open-based removal wait. | The probe observed the missing device, timed out when the device stayed openable, and refused to treat access denied as removal. |
| closed-replug | The control poll could only attempt its initial open once. | The bounded poll retried opening the device and succeeded with a fresh handle after the plug. |
| TLEG ignored second unplug | The batch requested the plug anyway and emitted E0 EXIT ctl-after-replug 0. | The batch skipped the plug and emitted E0 EXIT ctl-after-replug 1. The normal sequence returned 0. The altered copy with the wait removed was caught. |
| control-result, parity | A zero input result let the probe accept a successful reply that left the field alone. | The probe rejects an uncleared result. The driver fixture seeds each request and requires zero on success. The altered driver that left the field alone failed parity. |

The host suite ran 38 control cases, 46 named probe cases, 12 batch
scenarios and 13 altered batch copies. These are host readings.

The probe uses the following draft strings.

| Place | Draft wording |
|---|---|
| Usage for control poll | rdcprobe ctl [seconds [ready-wait-seconds]] |
| Usage for held control poll | rdcprobe ctlheld [seconds] |
| Usage for removal wait | rdcprobe ctlwaitgone <seconds> |
| Removal timeout | control device removal timed out |

## Native feature status and refusal text

| Case | Before | After |
|---|---|---|
| completion-native-feature | The native Set Feature request returned STATUS_DEVICE_DATA_ERROR after completion registration failed. A successful short transfer also returned STATUS_DEVICE_DATA_ERROR. | Failed registration returns STATUS_INSUFFICIENT_RESOURCES without sending a class request down. A successful short transfer still returns STATUS_DEVICE_DATA_ERROR. |
| refusal-full-text | The probe passed. The fixture did not measure the printed text. | The captured line matches all 64 bytes and the line end. Copies that omit the last byte, replace it, or omit the line end fail. |

The NT host suite ran 166 diagnostic cases, 38 control cases and 46
named probe cases. The guest utilities built.

## Held contacts and level restoration

| Case | Before | After |
|---|---|---|
| held-early, held-already-down | A single baseline sample or an already-down contact passed. | Both are rejected. The readiness line follows the baseline sample. |
| held-no-gesture, held-momentary, held-changing-id | With no gesture the probe failed without a readiness line. A brief contact or changing IDs passed. | Each is rejected and ends with a result. A new ID sampled down across at least 500 ms passes. |
| TLEG held-early, held-no-gesture, held-momentary | The leg asked for the gesture after a fixed delay and gave no held exit status. | After readiness it asks for the gesture and reports exit 1 for each failed probe. |
| TLEG held-not-ready, held-no-result | The leg requested the gesture regardless of readiness and did not check the result. | It skips the prompt without readiness and reports exit 1 for either missing line after a bounded wait. |
| TLEG level1 | A failed level restore had no separate exit status. | The leg reports exit 1 for the failed restore. The normal restore reports exit 0. |

The host run covered 51 named probe cases, 38 control cases, 18 batch
scenarios and 13 altered batch copies. In a host command session, the
ready line redirected from a background process was readable before
its result. The guest utilities built.

| Place | Draft wording |
|---|---|
| Held probe readiness | `ready` |
| Held control exit | `E0 EXIT ctlheld n` |
| Level restoration exit | `E0 EXIT level1 n` |

## Closed-handle presence and level readback

| Case | Before | After |
|---|---|---|
| Closed-handle presence reply | The probe had no presence check before the second unplug. | A valid version reply passes and the handle is closed. A short reply fails and the handle is closed. An absent device fails the open. |
| Second unplug with the device already absent | The leg requested an unplug, interpreted absence as removal and requested a plug. | The presence check fails, the leg requests neither unplug nor plug and reports exit 1. The normal run checks presence, waits for removal, then requests the plug. The altered leg that skips the presence exit is rejected. |
| Level readback | Successful Set level passed without reading the header, including when the live level was stale. | Matching LEVEL and LEVEL_READ pass. Either stale field makes the level command exit 1 and the probe closes its handle. |

The host run covered 57 named probe cases, 38 control cases, 19 batch
scenarios and 14 altered batch copies. The guest utilities built.

| Place | Draft wording |
|---|---|
| Presence command usage | `usage: rdcprobe ctlpresent` |
| Presence command in the general usage | `       rdcprobe ctlpresent` |
| Invalid presence reply or failed close | `control presence check failed, error=%lu` |
| Level readback mismatch | `diagnostic levels do not match the requested level` |

## Level readback with a populated log

| Case | Before | After |
|---|---|---|
| level-verified | A 64-byte Get log reply from the shared encoder gave the full size in BYTES. The probe rejected it before reading either level. | The probe accepted the header and verified both level fields. |
| level-stale-live, level-stale-read | The short reply was rejected before comparing either level. | Each header passed validation and the stale field made the probe exit 1. |
| level-bad-size, diag-bad-size | A short Get log reply declaring fewer than 64 bytes and a full Get log reply with mismatched BYTES were rejected. | Both malformed replies were still rejected. |

Get log and Get diagnostics now use the driver's answer functions in
the fixture. The former fixture declared only the returned size and
erased the log for the level readback. Its hand-built headers also
omitted the driver and ring metadata. Get diagnostics now takes its
refusal records from the shared slot encoder.

The other reply comparisons covered Get version, Set level, List
devices, Get info, Command, Get config and Get contacts. The fixture
used to require a 12-byte version buffer and write the driver id even
when reporting eight bytes. It now supports the eight-byte answer.
Set level now compares the requested level with the stored value.
List devices already used the shared evidence encoder. Unavailable
hardware fields now use the same unknown values as the driver. Get
info uses the shared initializer for magic and version fields, and
Get contacts supplies the touch flags and sample time. The fixture
checks the shared header size and version for the touch control
requests. Command and Get config still model the marker and hold
scenarios with synthetic device state. The malformed replies and
the simulated handle and sampling schedules remain deliberate inputs.

The NT host suite passed 59 named probe cases, 38 control cases and
19 batch scenarios, and caught 14 altered batch copies. The guest
utilities built.

## Asynchronous gesture windows and the hold setting

| Case | Before | After |
|---|---|---|
| Synchronous ctlheld, diagnostic, hold, gesture and pen launches | The host forced a wait on Start and accepted all five direct-call copies. | The host runs the actual Start forms without opening windows. The stub flushes ready, waits for the gesture request or its deadline and writes the result. Each direct-call copy times out waiting for the request. |
| hold-setting-zero, hold-setting-nonzero | Enabling TouchHold with TouchHoldTime set to zero wrote the setting and reloaded it, then reported failure. The nonzero case passed. | Both writes and reloads pass. With zero hold time the probe explains why the observed setting is zero. The nonzero reading retains the enabled value. |

The NT host suite passed 38 named control cases and 61 named probe
cases. The 40 TLEG checks passed, including all 17 control-leg
scenarios and both missing-window scenarios. The checks caught five
synchronous launch copies and the existing altered batch copies.

## Reader halt after lookup and reload query failures

| Case | Before | After |
|---|---|---|
| contacts-after-halt | Get contacts succeeded after the reader halted between lookup and snapshot. | Get contacts returns STATUS_DEVICE_NOT_READY with zero bytes and leaves the buffer intact. |
| calibration-after-halt | Calibration on succeeded after the reader halted between lookup and command. | Calibration on returns STATUS_DEVICE_NOT_READY with zero bytes and leaves calibration and the buffer intact. |
| rundown | Get info succeeded after removal closed admission during the request. | Get info returns STATUS_DEVICE_NOT_READY with zero bytes while its reference still holds removal open. |
| reload-query-first, reload-query-middle | Access denied at TouchHoldTime or TouchHold was preserved across three or two later successful queries, respectively. | Both still return STATUS_ACCESS_DENIED and preserve the reply buffer, settings, queued reports, evidence and refusal. Both release the reload and refusal gates. |

The NT host run passed 41 control cases, cancel-last-release included
(`touch-t2-diag-host.md`), and 61 named probe cases.

## Replug version checks with both handles open

| Case | Before | After |
|---|---|---|
| replug | The fixture saw the contacts checks, with no Get version calls while both handles were open. | The fresh handle returns a valid Get version reply and the old handle still returns a disconnect error. The contacts checks still pass. |
| replug-version-revived | The probe passed when the old handle answered Get version again after the fresh handle opened. | The probe rejects the revived handle and closes both handles. |
| replug-fresh-version-invalid | The probe passed with an invalid Get version reply available on the fresh handle. | The probe rejects the reply and closes both handles. |

The NT host run passed 63 named probe cases and 41 control cases.
The guest utilities built.

| Place | Draft wording |
|---|---|
| Fresh version query or validation failure | `fresh handle Get version error=%lu` |
| Old version query unexpectedly answers or fails with a different error | `old handle Get version after replug error=%lu` |

## End of control enumeration

The probe fixture returns ERROR_FILE_NOT_FOUND (2) for an index past the
last present device, matching the XP, Windows 7 and XP x64 readings.
With the original probe, poll stopped with error 2 at index 1 and
sparse-poll stopped with error 2 at index 2 after skipping the not-ready
slot at index 0. Five held-contact cases and closed-replug also failed.

The corrected probe ends enumeration at error 2 and samples the ready
devices. All 63 named probe cases and 41 driver control cases passed.
The driver fixture checks STATUS_NO_SUCH_DEVICE for an out-of-range
810h request.
