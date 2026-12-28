<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCTOUCH troubleshooting information (T2) host checks

These checks cover the USB touch part of roadmap task 5t.11 and record
0002, sections 23 and 24. The WDM fixture used the stubbed kernel and USB stack
in trdclife.c and the shared diagnostic record codec.

## Fail-before readings

The fixture built against the S1 driver reported nine failures and one
pass. These are the case names and first failing assertions from that
run.

| Case | Output |
|---|---|
| codes | `FAIL line 52: Control(control_device, RDCHCTL_GET_VERSION, diag_buf, 0, 8, &used) == STATUS_SUCCESS` |
| level, default | `FAIL line 14: Control(control_device, RDCHCTL_GET_LOG, diag_buf, 0, bytes, &used) == STATUS_SUCCESS` |
| wrap | `FAIL line 110: Control(control_device, RDCHCTL_GET_LOG, diag_buf, 0, RDCH_LG_SIZE - 1, &used) == STATUS_BUFFER_TOO_SMALL` |
| privacy | `FAIL line 209: SetLevel(2) == STATUS_SUCCESS` |
| bad-config, bad-mode | `FAIL line 233: refusal_writes == (reason != 0)` |
| clean-start | `RESULT trdcdiag clean-start PASS` |
| devices | `FAIL line 296: Control(control_device, RDCHCTL_LIST_DEVICES, diag_buf, 0, sizeof(diag_buf), &used) == STATUS_SUCCESS && used == RDCH_EV_SIZE` |
| reader | `FAIL line 629: event->Header.SignalState` |

With the troubleshooting driver before the Option B change, the
matching request applied level 2 but the diagnostics still reported
the load-time level read from the registry. The mismatched, missing
and out-of-range cases all returned success. The fixture reported the
following assertions.

| Case | Output |
|---|---|
| level-match | `FAIL line 112: GetWord(RDCH_LG_LEVEL_READ) == (expected == STATUS_SUCCESS ? requested : 1)` |
| level-mismatch, level-missing, level-out-of-range | `FAIL line 109: SetLevel(requested) == expected` |

The added cases ran against the unchanged troubleshooting driver and
reported 349 passing steps and 11 failing steps. The insufficient-resources
thread creation case passed and confirmed reason 63, detail 0.

| Case | Output |
|---|---|
| version-short, version-full | `FAIL line 72: GetWord(0) == 0x0100 && GetWord(4) == caps` |
| unplug-urb, unplug-disconnected, unplug-no-device, unplug-delete, unplug-cancelled | `FAIL line 344: !refusal_writes` |
| thread-failure, thread-no-memory | `FAIL line 368: record.step == RDCH_STEP_OTHER && record.reason == RDCH_REASON_OTHER && record.detail == 5` |
| refusal-gate | `FAIL line 233: refusal_gate && !refusal_gate->Header.SignalState` |
| refusal-buffer | `FAIL line 244: data == refusal_query` |

The cancellation and disconnect cases built against the driver before
the reader change reported these first failing assertions.

| Case | Output |
|---|---|
| unplug-urb, unplug-disconnected, unplug-no-device, unplug-delete | `FAIL line 344: GetWord(RDCH_LG_LEVEL) == 1 && strstr(ring_text, line)` |
| unplug-cancelled, cancel-retry | `FAIL line 334: timed && !queued && !interrupt_irp` |
| cancel-power | `FAIL line 381: extension.Powered && extension.ResetRequested && !extension.ReadFailures` |

The Stop and D0 regression cases built against the unchanged driver
reported these first failing assertions.

| Case | Output |
|---|---|
| cancel-stop | `FAIL line 401: deselects == 1` |
| reader-halt-d0 | `FAIL line 441: first.irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED` |

## Cancellation and disconnect readings

With the fixes, an orderly Stop after three foreign cancellations sent
one select-configuration URB with a NULL descriptor before freeing the
owned configuration. The case sent no D0 and checked that Remove sent
no second unconfigure. The definite disconnect cases also verified
that orderly Stop skipped the unconfigure URB.

The halt race case injected D0 at the first unlock after the halt and
queued a new HID read before the old reads completed. Both old reads
completed as disconnected. The new read stayed queued through those
completions and received the first input report after recovery.


The full NT host suite passed 376 steps and caught 225 altered copies.
The WDM fixture passed the lifetime run, 16 control cases and 30
diagnostic cases. The preceding runs passed 374 and 371 steps and
caught 225 and 224 altered copies, respectively.
The added copy that latched gone on the first foreign cancellation was
caught by cancel-retry with `FAIL line 334: timed && !queued && !interrupt_irp`.
The x86 and x64 RDCTOUCH build, import and map checks passed. The INF
policy checker passed 24 cases. It found one shipped ID in each of five
binding sections and two empty sections. The POSIX touch host suite
passed 13 gesture scripts, 187 core checks, 1505 descriptor and contact
interface checks, 1201 settings checks, 17 pad parity fixtures, 434
touch host checks, 11 parser bounds cases, eight T4 descriptors and
the stubbed I2C protocol, and 72 hybrid touch checks. All 36 RDCTOUCH
settings entries matched. The touch host caught 27 altered copies,
the T4 model caught 14 and the parser caught three. The guest build
produced rdcprobe and TDEVINST. The replug COM1 readings remain pending.

The fixture passed the seven unplug and cancellation cases. It observed
a 100 ms retry with no pipe reset after a foreign cancellation, a
successful HID read on retry, and continued reads. Three consecutive
cancellations completed both pending HID reads as disconnected and logged
the completion status at level 1. Both NT and USB cancellation statuses
were exercised. D0 re-armed the reader during retry and after three
cancellations. Each of the four definite disconnect statuses stopped the
reader immediately, logged its status at level 1 and kept the reader
stopped after D0. The disconnect cases observed zero refusal writes, zero
refusal slots and no reader halted line.

## Stop, replug, reader evidence and control replies

The WDM fixture reproduced the failures below against the unchanged
driver. The probe fixture built against the original rdcprobe source.
The TLEG check read the original phase script. Lines are from the
fail-before runs.

| Case | First failure |
|---|---|
| stop-power-fail | `FAIL line 418: deselects == (fail ? 1U : 0U)` |
| stop-gone | `FAIL line 431: !deselects && extension.ReadGone` |
| refusal-replug | `FAIL line 615: GetWord(RDCH_LG_REFUSALS) == 0 && used == RDCH_LG_SIZE` |
| TLEG control leg | `FAIL expected call :control after TouchNative 2 and the touch device refresh` |
| trdcprobe poll | `FAIL line 89: ProbeMain(3, argv) == 0 && samples != 0` |
| trdcprobe hold | `FAIL line 121: ProbeMain(4, argv) == (i < 2 ? 0 : 1)` |
| halt-evidence-cancel, halt-evidence-gone | `FAIL line 441: GetWord(RDCH_EV_STATE) == state && GetWord(RDCH_EV_REASON) == reason` |
| refusals | `FAIL line 1128: !memcmp(&buf, &before, sizeof(buf)) && used == 0` |
| deny-setcfg, deny-log | `FAIL line 1070: buf.hdr.result == 0` |

The successful power-down comparison case passed before the fix. The
lower power completion ran after worker exit, while Stop waited for
rundown. Failed power-down yielded one NULL select-configuration URB,
successful power-down yielded zero, and definite removal during Stop's
interrupt cancel yielded zero. The replug case kept the control device
alive with a second device. Removing the refused device dropped its
live refusal without a registry write. A successful start on a new
extension wrote the cleared registry record and returned no stale
refusal.

List devices reported STOPPED with reason 0 at both interrupt halts.
After D0, it reported SERVED for cancellation exhaustion and kept
STOPPED for definite removal. Neither halt wrote a refusal or added a
live refusal slot. The control refusal case checked every byte of the
system buffer and an output byte count of zero for argument errors,
missing devices and denied commands.

The phase check located the control leg after the translate setting and
touch refresh. The probe fixture simulated contact replies and clock
ticks. It accepted nonzero contact samples in translate mode, rejected
native mode and all-zero held polls, and accepted a regular all-zero
poll. Synthetic window logs passed for the expected left or right down
and up pair and failed for the opposite button, reversed order, missing
up and extra button events. Guest COM1 readings remain pending.

The full NT host suite passed 386 steps and caught 225 altered copies
with the pinned platform checkout. The WDM fixture passed the lifetime
run, all 16 control cases and all 36 diagnostic cases. The TLEG phase
check and both probe cases passed. The x86 and x64 RDCTOUCH build,
import and map checks passed. The INF checker passed 24 cases and found
one shipped ID in each of five binding sections and two empty sections.

The POSIX host suite passed 13 gesture scripts, 187 core checks, 1505
descriptor and contact interface checks, 1201 settings checks, 17 pad
parity fixtures, 434 touch host checks, 11 parser bounds cases, eight T4
descriptors and the stubbed I2C protocol, and 72 hybrid touch checks.
All 36 RDCTOUCH settings entries matched. The touch host caught 27
altered copies, the T4 model caught 14 and the parser caught three.
The guest build produced rdcprobe and TDEVINST.

## Recovery gate, registry clear retry and evidence capacity

The targeted WDM fixture built against the unchanged driver reported
these first failures. The section 23.3 check ran against the unchanged
design record.

| Case | First failure |
|---|---|
| reader-halt-d0 | `FAIL line 524: completed == done + 2 && after_d0_report[0] == 0` |
| reader-halt-features | `FAIL line 482: FeatureReport(TW_REPID_INFO, TRUE, feature, 1 + sizeof(struct tw_info)) == STATUS_DEVICE_NOT_READY` |
| reader-halt-release | `FAIL line 567: after_d0.irp.IoStatus.Information == 0` |
| refusal-clear-retry | `FAIL line 669: refusal_writes == 2` |
| refusal-replug | `FAIL line 723: listed` |
| Get info transport count | `RDCTOUCH Get info transport count FAIL  section 23.3 must state the F0h ndev exception` |

With recovery gated, the D0 race left its new read pending and the
distinct pre-halt native report never reached it. The four vendor
feature requests returned STATUS_DEVICE_NOT_READY until recovery.
The translated case dropped buffered motion and delivered the key and
button releases for state already delivered to HID class.

A failed clear write left the stored Device Mode refusal intact after
the live refusal disappeared. The next D0 recovery wrote the cleared
record. The following recovery made no write. With a second device
keeping the driver loaded, the replacement was listed after more than
16 cycles. In the two-device Get info comparison, 810h reported two
slots and F0h reported one. All other fields matched. This comparison
also passed on the unchanged driver.

Before the NT control-device access change, the x86 image decision
was pending. The Windows XP DDK, Kernel-Mode Driver Architecture,
"Controlling Device Access", describes INF security for the PnP device
stack. The standalone control object is outside that stack. The
"IoCreateDeviceSecure" entry describes the Wdmsec.lib path. The x86
library imports MmGetSystemRoutineAddress, ObOpenObjectByPointer and
ZwSetSecurityObject, which are absent from the Windows 98 first edition
WDM surface. A standalone host stub that requires the secure creation call
reproduced `FAIL line 1231: control_security_set` against the
unchanged driver. The regular control fixture checks
FILE_DEVICE_SECURE_OPEN.

## NT control-device access

The stubbed WDM fixture reported these first failures against the
unchanged driver. The relative-name test previously expected
STATUS_ACCESS_DENIED. Section 23.1 and the NT fixture now specify
STATUS_OBJECT_NAME_NOT_FOUND, matching record 0008, section 5.3.
The WDM 1.0 compatibility image keeps the original result.

| Case | First failure |
|---|---|
| descriptor | `FAIL line 1424: security_set && security_opens == 1 && security_closes == 1 && link_present` |
| no-security-open, no-security-set | `FAIL line 1394: device_creates == 1 && !control_device && !link_present` |
| open-subname | `FAIL line 1170: st == STATUS_OBJECT_NAME_NOT_FOUND` |
| deny-write, forced-write | `FAIL line 1452: OpenControl(&file, NULL, desired, mode, flags) == STATUS_ACCESS_DENIED` |
| kernel-write, kernel-max | `FAIL line 1459: file.FsContext && !access_checks` |
| forced-max | `FAIL line 1457: !file.FsContext && access_checks == 1` |
| read-set-level | `FAIL line 783: ControlOnFile(control_device, &file, RDCHCTL_SET_LEVEL, diag_buf, 4, 0, &used) == STATUS_ACCESS_DENIED` |
| read-command | `FAIL line 779: ControlOnFile(control_device, &file, IOCTL_RDCTCTL_COMMAND, &buf, sizeof(buf.hdr) + sizeof(buf.data.cmd), sizeof(buf), &used) == STATUS_ACCESS_DENIED` |
| admin-write, system-write | `FAIL line 805: file.FsContext && access_checks == 1` |

The NT fixture checked the owner, group, three allow ACEs and DACL
installation before the link. Failure to open the object for WRITE_DAC
or to set its DACL deleted it before publication. The input device
still started, and a subsequent add retried creation. The open check
used the locked subject, the file generic mapping and the granted
write bit. A read-only open could read the four diagnostic replies and
810h, 812h and 813h. Set level and 811h returned STATUS_ACCESS_DENIED
with zero output bytes and left the live level, calibration state and
811h buffer unchanged. Administrator and System write opens ran the
same commands successfully.

The full NT host suite passed 406 steps and caught 228 altered copies.
The WDM fixture passed the lifetime run, 24 control cases and 43
diagnostic cases. Both probe cases passed. The three added altered
copies failed at these assertions.

| Altered copy | First failure |
|---|---|
| Kernel bypass ignored the forced check | `FAIL line 1452: OpenControl(&file, NULL, desired, mode, flags) == STATUS_ACCESS_DENIED` |
| MAXIMUM_ALLOWED widened the forced grant | `FAIL line 1457: !file.FsContext && access_checks == 1` |
| Read permission marked the file object | `FAIL line 770: !file.FsContext` |

The NT x86 and x64 builds passed their import and map checks with 57
and 54 imports, respectively. The compatibility x86 image passed the
WDM 1.0 allow list with 48 imports and passed its map checks. The PE
import checker passed three cases. The INF checker passed 24 cases and
found one shipped ID in each of five binding sections and two empty
sections. The guest utilities built.

The POSIX touch host suite passed 13 gesture scripts, 187 core checks,
1505 descriptor and contact interface checks, 1201 settings checks,
17 pad parity fixtures, 434 touch host checks, 11 parser cases, eight
T4 descriptors and the stubbed I2C protocol, and 72 hybrid touch
checks. All 36 RDCTOUCH settings entries matched. The touch host caught
27 altered copies, the T4 model caught 14 and the parser caught three.

The standard-user guest reading is owed. TLEG uses the existing logon
and has no standard-user logon. The owed reading is a GENERIC_READ
open on an NT guest followed by Set level returning access denied.

## Power, stop and removal order

The stubbed lower driver recorded power requests, Device Mode writes,
interrupt reads, NULL select-configuration URBs and PnP requests. The
fixture checked that feature access stayed closed while recovery was
owed, that Device Mode was written before the first recovered read,
and that device evidence returned to SERVED after recovery from a
cancellation halt. It counted one PoStartNextPowerIrp per request and
poisoned the extension in the lower driver after Remove.

| Case | Before | After |
|---|---|---|
| power-d0-d3-fail | Read resumed without a Device Mode write | Pass |
| power-d0-d3-ok | Successful D3 cleared owed recovery | Pass |
| power-halt-d3-fail | Read resumed without a Device Mode write | Pass |
| power-halt-d3-ok | Successful D3 cleared owed recovery after halt | Pass |
| power-during-recovery | Pass. The recovery pass finished before D3 went down | Pass |
| power-d3-d0 | D0 bypassed a queued D3 | Pass |
| power-d3-d3 | Second D3 bypassed the queue | Pass |
| power-below-d0 | D3 reached the lower driver before D0 completed | Pass |
| power-stop-before-null | D3 went down during interrupt cancellation in Stop | Pass |
| power-stop-during-null | D3 went down during the NULL select request | Pass |
| power-after-stop | The next power IRP was started before lower completion | Pass |
| power-below-stop | Pass. Stop waited for lower completion before unconfiguring | Pass |
| power-below-start | Start went down before a stopped-device power request completed | Pass |
| power-below-remove | Remove went down before a stopped-device power request completed | Pass |
| power-during-start-ok | D3 went down during lower Start | Pass |
| power-during-start-fail | D3 went down during the Device Mode write | Pass |
| power-surprise-queued | Pass. Queued D3 went down and surprise removal skipped unconfigure | Pass |
| power-after-remove | Pass. Power passed through with no completion and the extension stayed poisoned | Pass |

The lifetime run also checked a stopped-device power completion with
the rundown count at zero. The lower power count reached zero and
signalled under the device lock. The fixture poisoned the extension on
unlock. In the removal wait case, a queued request kept its pending
mark and went down without a completion routine.

The four added altered copies were caught. Clearing owed recovery
while admission was closed skipped the Device Mode write. Leaving
Stop's gate open sent D3 during unconfigure. Allowing D0 to bypass the
queue sent it before D3. Reopening admission with a request still queued
allowed a vendor feature request.

The NT host run passed 430 steps and caught 232 altered copies. It
passed the lifetime run, 24 control cases, 61 diagnostic cases and three
probe cases. The platform pin, the temporary platform clone and the
staged inputs were checked. The native x86 and amd64 images passed their
import and map checks with 57 and 54 imports. The compatibility x86
image passed with 48 imports. The three PE parser and two native import
checks passed. The INF checker passed 24 cases. The POSIX touch host
suite passed 13 gesture scripts, 187 core checks, 1505 descriptor and
contact interface checks, 1201 settings checks, 17 pad parity fixtures,
434 touch host checks, 11 parser cases, eight T4 descriptors and the
stubbed I2C protocol, and 72 hybrid touch checks. Both guest utilities
built.

## Closed admission, control replug and hold duration

The stubbed WDM and probe fixtures exercised these cases against the
original driver and probe, then against the fixes.

| Case | Original result | Result with fixes |
|---|---|---|
| closed-stall, closed-stall-cancel | A read resumed after failed D3 without a pipe reset or a Device Mode write | Before and after the worker marks the read for cancellation, a stall owes recovery. Features waited through the reset and Device Mode write, and the next interrupt read followed both. The failure count stayed zero. |
| closed-stall-d0 | A stall during read cancellation went straight to Device Mode | D0 recovery reset the pipe before Device Mode and the next read. |
| gate-fifo-stop, gate-fifo-start, gate-fifo-remove | A reentrant D0 reached the lower driver ahead of queued D3 | The lower driver saw D3 then D0 during Stop, failed Start and Remove. |
| release-overflow, release-overflow-twice | The FIFO dropped the owed release | After 65 queued outputs, the releases for delivered key and button state came first. A second halt after the key release preserved the pending pointer release. |
| repeated-start, first-start-fails | A failed repeat overwrote the refusal. A failed first start recorded the lower-start reason. | A failed repeat preserved the registry record, live refusal and evidence bytes, and the reader continued. A failed first start still recorded the lower-start reason. |
| sync-delay | Passed. Omitting the final wait freed a lower-owned allocation. | Passed. The timed wait expired and cancel returned FALSE. The lower completion found the URB and buffer intact, then supplied the bytes returned to the caller. |
| power-pending | Passed. Omitting the pending mark lost the lower stack's pending state. | Passed. A caller-context D0 pended below and the completion propagated the mark to this driver's stack location. |
| control-replug | The retained name collided on replug, leaving no new control device | The old handle retained `\Device\RdcTouch0`. The DOS link led to `\Device\RdcTouch1`, where Get info worked. The old handle still received STATUS_NO_SUCH_DEVICE for Get info and closed successfully. |
| reload-order | The older 811h read overwrote a newer F1h RELOAD | F1h waited for 811h to apply its reading, then applied the newer value. Both paths rejected RELOAD at DISPATCH_LEVEL. |
| sparse-poll | The first index's ERROR_NOT_READY ended the poll | Both poll modes skipped index 0, sampled index 1 and stopped enumeration at the missing index. |
| hint | The hint omitted the Parameters key | The Windows 98 hint named `<RegistryPath>\Parameters` and asked for the path relative to HKLM. |
| hold | A 30 ms left click passed | The probe required a matching contact-duration record for the left click, accepted a 900 ms contact at a 900 ms threshold, rejected short and stale records, and required the right-button pair with hold enabled. |

The disabled-hold guest trial samples the contact in the event window.
It records duration against the live threshold when the stationary
contact's engine event matches the left click. The enabled-hold trial
checks the right-button events. A host probe simulation of the sampling
path accepted a 1100 ms stationary contact and rejected a 30 ms tap.
Live guest readings of these trials remain pending.

The NT host suite passed 448 steps, including the lifetime run, 24
control cases, 75 diagnostic cases and five probe cases. It caught 234
altered copies, including the missing final wait and missing pending
mark. The native x86 and amd64 images passed the import and map checks
with 57 and 54 imports. The compatibility x86 image passed with 48.
No kernel imports were added. The INF checker passed 24 cases. The
POSIX touch host suite passed 13 gesture scripts, 187 core checks,
1505 descriptor and contact interface checks, 1201 settings checks,
17 pad parity fixtures, 434 touch host checks, 11 parser cases, eight T4
descriptors with the stubbed I2C protocol, and 72 hybrid touch checks.
All 36 RDCTOUCH settings entries matched. The suite caught 27 touch
host, 14 T4 and three parser altered copies. Both guest utilities built.

## Earlier passing readings

- The full NT host suite passed 362 steps, including the platform pin
  clone and staged-addition checks. The troubleshooting baseline was 348
  steps and the S1 baseline was 332 steps.
  hosttest.py uses `git update-index --add` in the temporary platform
  clone. It stages the same file as `git add` and the check still
  requires the pin validator to reject the staged addition.
- The WDM fixture passed the lifetime run, all 16 control cases and all
  26 diagnostic cases. The level case checked levels 0, 1 and 2. The
  four registry-gated cases checked matching, mismatched, missing and
  out-of-range values.
  It checked the applied and registry levels, debugger
  copies, head retention, ring wrapping, log answer sizes and offsets,
  write-access bits, evidence and the refusal clear rule. A three-finger
  Alt+Tab swipe and a pinch that held Ctrl both emitted keyboard output
  in the fixture. The head and ring kept the count and passed the
  keyboard-data checks. The reader fixture forced three interrupt read
  failures and checked the detail 4 refusal write when the worker ran at
  PASSIVE_LEVEL. The five unplug cases checked pending HID read completion
  and zero registry writes and refusal slots. The version cases checked
  the short and full lengths, every capability bit and the driver code.
  The thread cases checked reason 99, detail 5 and the reason 63 allocation
  failure. The refusal cases checked that the event was held during
  registry access and that the write reused the query buffer.
- The NT host suite caught all 218 altered copies. The earlier six
  RDCTOUCH cases caught faulty routing, access checks, level filtering
  and keyboard logging. Two RDCTOUCH altered copies were added.

  | Altered copy | Output |
  |---|---|
  | Device gone recorded as a reader halt | `FAIL line 344: !refusal_writes` |
  | Get version omitted DWORD 2 | `FAIL line 74: GetWord(8) == (full ? RDCH_DRV_TOUCH : 0xA5A5A5A5UL)` |
- The INF binding and policy checker passed 24 cases. The shipped ID
  check found one ID in each of five binding sections and two empty
  sections. The PE import checker passed three cases.
- The x86 and x64 RDCTOUCH images passed their build, import and map
  checks. The x86 image had 48 imports. Troubleshooting added
  IoOpenDeviceRegistryKey and ZwSetValueKey, both present in the WDM
  1.0 allow list. Set level reused existing imports. The driver
  formats diagnostic lines with the touch core's tw_fmt formatter.
- The POSIX touch host suite under WSL and GCC passed 13 gesture
  scripts, 187 core checks, 1505 descriptor and contact interface
  checks, 1201 settings checks, 17 pad parity fixtures, 434 touch
  host checks, the parser bounds cases, eight T4 descriptors and the
  stubbed I2C protocol, and 72 hybrid touch checks. The RDCTOUCH
  settings map matched all 36 entries. The touch host caught 27
  altered copies, the T4 model caught 14 and the parser caught three.
- The guest utilities built with MSVC 6.0. The diagnostic probe built
  with the shared refusal reader. It writes DebugLevel as a REG_DWORD
  before sending Set level. On the build machine the command parser
  returned exit code 1 for level 3, DWORD overflow and an extra key
  argument.

The XP and Windows 98 SE guest readings remain pending.

## Replug and native import checks

The old-handle fixture gives two valid contact polls, then 18 disconnect
errors while the same handle stays open. The ordinary poll returned
`RESULT rdcprobe ctl FAIL poll` for that sequence. Each native import
test adds PsGetVersion to the imports read from its current image.
Both export checks accepted it before the native allow lists were added.

| Check | Fail-before output |
|---|---|
| Old handle replug | `FAIL line 119: ProbeMain(3, argv) == 0 && samples == 2 && failures == 18` |
| Extra native import | `AssertionError: accepted extra import ntoskrnl.exe!PsGetVersion on x86, amd64` |
| Platform pin worktree bytes | `AssertionError: platform.commit must end in CRLF` |

The host probe passed poll, hold and replug. The replug case required a
valid contacts result before a disconnect, kept one handle for the whole
poll window and rejected a missed unplug, disconnection from the first
poll, access denied, a not-ready response alone and renewed contact
success after a disconnect. The native checks rejected the planted import
on both images. The three PE parser cases also passed. The native x86 and
amd64 images passed with 57 and 54 imports, respectively. The compatibility
x86 image passed with 48 imports. The platform pin matched its expected
bytes including CRLF. Its normalized content matched the tracked pin.

The NT host suite, 24 INF cases and POSIX touch host suite passed.
Both guest utilities built. The replug leg has a host fixture reading
only. Guest replug readings remain pending.

## Recovery, delivery and diagnostics regressions

The NT host run exercised 89 diagnostics cases and 21 probe cases.
The stubbed USB and control fixtures gave the following readings.

| Case | Before | After |
|---|---|---|
| stop-recovery-stop-wait, stop-recovery-surprise-wait, stop-recovery-stop-between, stop-recovery-surprise-between | The worker sent more URBs after admission closed | No later recovery URB, refusal or running evidence. Recovery remained owed. |
| delayed-post | The delayed DPC posted a new read after the second DPC's stall | The delayed post left the retry scheduled. The reset ran before the next interrupt submission. |
| release-collections, release-overflow, release-overflow-twice | The absolute release was missing | The keyboard, absolute pointer and relative pointer each got a release ahead of queued reports. A second halt after partial delivery kept the unpaid release. |
| list-replug | The old request copied the replacement's evidence | The in-flight request copied the old evidence while it still owned the slot lock. The retired object then failed and the replacement listed its own entry. |
| pnp-stop, pnp-surprise, pnp-remove | The lower stub saw STATUS_NOT_SUPPORTED | It saw STATUS_SUCCESS for all three minors. |
| setting-start, setting-reload, setting-recovery | The disabled device listed as SERVED | The disabled device listed as DECLINED with reason SETTING. Re-enabling restored SERVED with reason zero. |
| refusal-attempts | A failed second write made the third refusal repeat attempt 2 | The live second refusal reported 2 and the third persisted as 3. Clearing restarted at 1. |
| replug, replug-no-fresh, replug-fresh-error, replug-fresh-invalid, replug-revived-after-fresh | The probe never opened or polled a replacement | The positive path polled both handles while open. Missing or invalid fresh evidence and an old handle that revived after the fresh poll failed. |
| replug-no-unplug, replug-no-old-poll, replug-wrong-error, replug-not-ready, replug-revived-old | All five rejected the trial | All five still rejected the trial. |
| replug-port, replug-port-open-error, replug-port-unplug-error, replug-port-plug-error | The probe accepted no coordination port. | The probe opened the serial port exclusively and signaled in poll order. Failures to open the port or write either signal failed the trial. |
| hold, hold-sampled-left, hold-sampled-right, hold-sampled-short | A right-button pair at 10 and 40 ms passed. Slow left sampling lost the trial, and the sampler refused a device with hold enabled. | Both button checks required the same trial's sampled contact and corresponding engine event. The 950 ms trials at a 900 ms threshold passed, and the short, stale and incomplete trials failed. |

The guest script requests the first unplug after the old handle's first
poll. The probe requests the replug after the old handle reports a
disconnect and Get version on that handle fails. The later
leg still opens a separate handle after the second replug. The guest
utilities built. These readings use host fixtures only.

## Completion accounting and refusal records

| Case | Before | After |
|---|---|---|
| d3-read-cancel | The third foreign cancellation left the reader running. | With D3 queued, the third cancellation halted the reader and completed the pending HID read as disconnected. The failed D3 left it halted. D0 restarted it. |
| d3-read-stall, closed-stall | With D3 queued, a stall was left out of the failure count. | The third stall halted the reader and disconnected the pending HID read. Failed D3 left it halted and D0 reset the pipe and resumed reads. A single stall counted once. A cancellation owned by the driver still left the count alone. |
| d3-read-success | The successful completion left two prior cancellations counted. | Success cleared both counts. Failed D3 reopened admission and the reader posted again. |
| stop-after-recovery | The completed pass wrote its refusal while Stop was joining the worker. | The refusal was present at unconfigure, after the worker joined. Stop left the evidence STOPPED. The interrupted-pass cases still published no refusal. |
| refusal-seed | The first query failure let the live count of 1 replace the saved count of 5. | The first refusal was live as attempt 1 and left the saved record alone. The next query read 5 and both records then reported 7. |
| setting-start, setting-reload, setting-recovery | The device listed as DECLINED without a setting refusal. | The live and saved records held step and reason SETTING, DETAIL 29, DETAIL2 0 and VALUES (29, 0). Reload of the same value and recovery while disabled kept one write. Re-enabling restored SERVED and cleared the refusal. |
| gesture-timer | The retry-only timer fixture failed to track the gesture timer. | With the interrupt read still posted, the gesture timer rearmed while busy, delivered the pending button release, and stayed idle after the gesture ended. An altered copy that omitted rearming failed the busy-timer check. |

The NT host suite passed all 96 diagnostics cases and 491 steps in
total. It caught 235 altered copies, with the gesture timer rearm copy
failing at the first busy tick. The x86 compatibility image still used
48 imports. The native x86 and amd64 images still used 57 and 54
imports, respectively. These were host readings.

## Removal, power and refusal retries

| Case | Before | After |
|---|---|---|
| remove-affinity | Remove forwarded without visiting any processor. | At PASSIVE_LEVEL, after the worker joined and Idle and PowerClear signalled, Remove visited processors 0, 2 and 7 from mask 85h, reverting after each visit before forwarding. |
| power-contact-ok | A stationary touch carried its hold across successful D3 and D0. | The old touch and partial frame were gone after D0, the unread reports were dropped, the delivered button was released first, and lifting the old contact produced no right click. |
| power-contact-fail | A failed D3 kept the stationary touch and its hold. | The hold still completed and produced a right click when the contact lifted. |
| closed-retry | A foreign cancellation during closed admission reposted immediately after D3 failed. | No retry ran while admission was closed. The failed D3 rearmed the read with a 100 ms timer. |
| setting-halt | A third stall replaced the setting refusal with reason 99. | The halt was logged and evidence showed STOPPED with reason 99. The live and saved setting records survived the halt, D0 recovery and unchanged reload. Enabling cleared the refusal. |
| setting-retry-open | A failed device key open left the setting refusal live and unsaved after restart. | Restart saved the pending refusal at attempt 1. A later reload needed no write. |
| setting-retry-query | A failed query left the setting refusal live and unsaved after D0 recovery. | Recovery saved the pending refusal at attempt 1. A later reload needed no write. |
| setting-retry-write | A failed value write left the setting refusal live and unsaved after reload. | Reload saved the pending refusal at attempt 1. A later reload needed no write. |
| setting-fallback | Enabling after a failed Device Mode write restored fallback evidence and cleared the refusal. | The live and saved records again showed Device Mode fallback with the original failure status and wait details. The attempt count held at the setting record's count. |

The NT host suite passed 509 steps, including the lifetime run, 107
diagnostic cases, 28 control cases and 23 probe cases. It caught 239
altered copies. The native x86 image went from 57 to 60 imports and the
amd64 image from 54 to 57. The three additions were
KeQueryActiveProcessors, KeSetSystemAffinityThread and
KeRevertToUserAffinityThread on each native image. The compatibility x86
image still used 48 imports and had none of the three. The three PE parser
cases and the two native allow-list cases passed. The INF suite passed
24 cases. The POSIX touch host suite passed and the guest utilities built.
These were host readings.

## Passive completions, retry order and recovery accounting

| Case | Before | After |
|---|---|---|
| completion-present, completion-missing, completion-failed | The loader made no lookup and the kernel fixture saw no extended registrations. | One lookup per load. The available routine received the class device object for ReadDone, PowerDone and both synchronous paths. A missing routine and failed registrations used plain completion and drained normally. |
| completion-passive | The read completion suspended after its last extension access with no object reference. | The class object reference remained held across Remove while the passive completion was suspended. The fixture released it after the callback returned. |
| delayed-post-cancel | The delayed DPC posted immediately after the second DPC's foreign cancellation. | The delayed post left the 100 ms retry armed. The timer posted the next read without a pipe reset. |
| reset-d3-fail | The failed reset left the count below three when queued D3 reached the lower stack. | It counted as the third failure before D3 went down. Failed D3 left the reader halted and the pending read disconnected. |
| program-d3-fallback | Passed. | Passed. With two failures counted, a recovery ending in Device Mode fallback left the reader running with D3 queued, and the next successful read cleared the count. |
| mixed-last-cancel | Stall, stall, cancel left the pending read queued. | The reader halted, disconnected the read and recorded reason 99. |
| mixed-all-cancel, mixed-last-stall | Both passed. | Three cancellations still disconnected without a refusal. Cancel, cancel, stall still recorded the reader halt with reason 99. |
| refusal-after-clear | The next refusal added five saved attempts after the clear query failed. | The saved refusal survived the failed query and the next refusal started at attempt 1. |

The host fixture models the object reference around the callback and
suspends the callback inside the signal of its final rundown event.
The native x86 and amd64 images used 61 and 58 imports, respectively,
with MmGetSystemRoutineAddress added to both. The compatibility x86
image used 48 imports. The extended completion routine is resolved at
load and does not appear in the import table.

The NT host suite passed 533 steps and caught 239 altered copies. It
passed the lifetime run, 120 diagnostic cases, 28 control cases and
32 named probe cases, and rejected the unknown probe selector.

## Closed admission, native releases and rundown

| Case | Before | After |
|---|---|---|
| power-lift-fail | The interrupt completion during the D3 wait discarded the lift. | The decoder and engine consumed the lift while admission was closed. The HID read stayed pending, failed D3 reopened admission, and the contact produced no hold or right click. |
| power-lift-ok | The lift never reached the engine. | The engine consumed the lift during the wait. Successful D3 dropped its queued output, and the next D0 delivered only the owed button release. |
| completion-failed | The interrupt submission went down with a plain completion routine. | Registration failure freed the read IRP, counted one failed allocation and armed the 100 ms retry. The retry used extended completion. Power, PnP and synchronous USB requests still completed with the plain routine when registration failed. |
| unlist-remove, unlist-surprise | A lookup after the device lock was released saw the slot and returned STATUS_DEVICE_NOT_READY. | The first lookup after releasing the locks saw an empty slot and returned STATUS_NO_SUCH_DEVICE. |
| native-disable, native-calibrate | The first move after the command was suppressed, so HID class could miss the lift. | The command applied immediately. The move and lift were delivered and the next report was suppressed. |
| native-hybrid | Disabling suppressed the continuation of a partly forwarded hybrid frame and the lift. | HID class received the continuation and the complete empty frame. Later reports were suppressed. |
| native-idle | Disabling with no contact down suppressed the next report. | The same case passed. |
| refusal-level | A refusal at level 0 consumed its allowance and produced no line at level 1. | At level 0 the refusal produced no line. At level 1 the same refusal produced one line across two attempts. |
| Lifetime, completion-passive, power-after-remove | Filling the extension with a byte pattern left it readable and writable. | The extension occupied its own pages. ReadDone, TimerDpc and ReadDpc returned after Idle with access disabled. The stopped PowerDone and the pass-through after Remove also ran with protection at the end of their extension access. The suspended passive completion ran its tail with protection after Remove finished using the extension. |

A read that Drain has filled counts as delivered when accounting for
translated button and key releases, even if its completion follows
power-down. The table in the design record describes the full scope of
reason 99 detail 1, including failures reading or validating the
configuration-stage descriptors or selecting the configuration.

The NT host suite passed 566 steps, including the lifetime run, 129
diagnostic cases, 38 control cases and 32 named probe cases. It rejected
five invalid probe selectors and caught 244 altered copies. The native
x86 and amd64 images used 61 and 58 imports, respectively. The
compatibility x86 image used 48 imports. The INF suite passed 24 cases,
the POSIX touch host suite passed, and the guest utilities built. These
were host readings.

## Repeat D0 and native collections

| Case | Before | After |
|---|---|---|
| power-d0-running | Lower dispatch saw the interrupt read still in flight. | The worker cancelled and idled it before lower dispatch. No URB was sent during a deferred completion, even on a worker wake. Completion led to one Device Mode, selective reporting and SET_IDLE sequence and one new interrupt read. |
| power-d0-d3-ok, power-d0-d3-fail and halt variants | The first D0 went down in the caller's context. | The worker sent the queued D0. A D3 that arrived before the worker resumed ran before recovery. A D0 after successful D3 still reached the lower driver directly. |
| native-interleaved | The pen's out-of-range input displaced the partly delivered touch frame. The next zero-count packet ended suppression early and the real lift was lost. | The pen and touch frames assembled independently. The continuation and the later touch lift both reached HID class before suppression. |
| native-keyboard, native-keyboard-queued | Disabling touch suppressed later keyboard reports and flushed queued ones. | A numbered key-up reached HID class after disable, including a key-up already queued at the transition. The altered copy that flushed the queue failed the latter case. |
| native-idle-pen, native-both-down | A down collection kept other collections forwarding. | An idle pen stopped immediately. With both down, touch stopped at its own lift while the pen kept forwarding through its out-of-range report. |

The already-D0 fixtures now run the worker before inspecting completion
state. The below-Stop case runs the worker before Stop to place the queued
request below. The pending-mark case starts from D3 to exercise pending
propagation on direct D0. The passive callback fixture keeps the interrupt
read alive until the simulated completion suspension. The power-contact cases
feed a partial report and check its continuation across a successful or
failed D3.

The NT host run covered 135 diagnostic cases and 38 control cases.
The portable touch host run covered 434 touch host checks and 98 hybrid
checks. VxD build and host tests passed, and the DOS build passed.
Comparing the RDCTOUCH images with the baseline found identical import
sets for native x86 (61), native amd64 (58) and WDM 1.0 x86 (48).
Live guest readings remain pending.

## Completion registration, recovery disconnect and native FIFO overflow

| Case | Before | After |
|---|---|---|
| completion-start, completion-sync-start | Start succeeded after the failed registration. | Start returns STATUS_INSUFFICIENT_RESOURCES, records reason 63 and releases the gate. For completion-start the lower driver sees no START_DEVICE. For completion-sync-start it sees START_DEVICE but no descriptor URB. A later start works. |
| completion-sync-recovery, completion-sync-stop | The reset and the unconfigure request reached the lower stack with a plain completion. | The reset attempt counts as a failure and a later recovery works. Stop frees its resources and logs the skipped unconfigure once. A later start and unconfigure work. |
| completion-power-direct, completion-power-queued, completion-power-repeat, completion-power-stopped, completion-power-stopping, completion-power-start-owner, completion-power-stop-owner | The lower stack received the request or the caller received the lower status. | The IRP completes locally once with STATUS_INSUFFICIENT_RESOURCES, no plain routine, one PoStartNextPowerIrp and the original pending disposition. Confirmed state and admission follow the failed-request rules. PowerBelow returns to zero, PowerClear is signalled, and a later power request goes down. |
| completion-failed | The interrupt read retried, but the power request went down with a plain completion. | The read still retries after its delay. The power request fails locally and a later read registers a protected completion. |
| d3-claimed-success | The successful read left two foreign cancellations counted. The next foreign cancellation stopped the reader. | The successful read clears both counts while the worker owns the IRP. D3 fails, and the next foreign cancellation schedules another read. |
| native-overflow-disabled, native-overflow-hybrid, native-overflow-enabled | Numbered keyboard reports evicted the first lift packet. | The lift reaches HID class, including both packets of the hybrid lift. When disabled, the next contact is suppressed. |
| native-full-frame | A 64-packet hybrid frame filled the queue and lost its oldest packet. | With every queued packet protected, the fallback drops the oldest packet and delivers the remaining 63 in order. |
| power-lift-fail | The fixture advanced the clock without running the gesture callback. | The fixture runs the callback beyond the hold limit after admission reopens. It observes no hold and no right button in the delivered reports on both driver versions. |
| recovery-gone-reset-nt, recovery-gone-reset-usb, recovery-gone-mode-nt, recovery-gone-mode-usb | A reset failure counted toward the halt refusal, or the mode write led to fallback. | The worker latches gone and halts with STOPPED and reason 0 after the two earlier failures. It completes the waiting read, logs the disconnect, and leaves the failure count and refusal record alone. Stop skips unconfigure. |
| start-gone | The descriptor URB's removal status reached Start as STATUS_DEVICE_DATA_ERROR. | Start returns STATUS_DEVICE_NOT_CONNECTED and records reason 99 for the failed descriptor read. A later start replaces the refusal evidence. |
| found, devices | The list omitted a device until its first start result. | AddDevice publishes STOPPED with reason 0 and unknown firmware fields. Start replaces that entry in place. Removal before any start drops it. |

The NT host run covered 157 diagnostic cases and 38 control cases.
The portable touch suite passed 434 touch host checks and 98 hybrid
checks. USB identifier checks passed, and the guest utilities built.
The import sets match the pre-change images for native x86 (61), native
amd64 (58) and WDM 1.0 x86 (48).

## Delivered native frames, synchronous removal and read retry

| Case | Before | After |
|---|---|---|
| native-delivered-frame | Overflow evicted the second packet of a two-packet contact frame whose first packet had reached HID class. | The continuation and the separately queued zero-count lift reached HID class in order. The collection ended lifted. |
| sync-gone-string, sync-gone-output | Stop waited for the admitted request, then sent the unconfigure URB. | The lower request returned STATUS_NO_SUCH_DEVICE as Stop waited with D0 confirmed and no interrupt read outstanding. Both callers received STATUS_DEVICE_NOT_CONNECTED. Stop skipped unconfigure, the log gave the original status, and evidence was STOPPED with reason 0. |
| d3-read-allocation | A D3 request that closed admission during a failed allocation lost the failure count and retry delay. | The failure counted while admission was closed. Failed D3 left D0 confirmed and armed the 100 ms timer before posting a new read. |
| gate-fifo-stop, gate-fifo-start, gate-fifo-remove | The first power request completed inline, so the fixture could pass even if the gate owner waited. | The second power request went down and PnP finished with the first completion still deferred. An altered copy that waited failed the Stop and failed-Start cases. |
| refusal-full-text | Printing a 64-byte field used an unbounded string conversion that the fixture intercepted. | The probe printed all 64 bytes within the field. |

The NT host run covered 161 diagnostic cases, 38 control cases and
46 named probe cases. The USB identifier checks, portable touch suite
and guest utility builds passed. The import sets were unchanged for
native x86 (61), native amd64 (58) and WDM 1.0 x86 (48).

## Disconnect evidence, registry level and log order

| Case | Before | After |
|---|---|---|
| halt-gone-before-refusal, halt-gone-during-refusal | Get String reported definite removal before the worker pass or inside the registry write. List devices showed STOPPED with reason 0 at removal, then reason 99 after the worker pass. | The third failure publishes STOPPED with reason 99 immediately. Removal replaces it with reason 0 and the worker leaves that evidence in place. The registry records reason 99 and reader-halted detail. Both the disconnect and the halt are logged. |
| reload-gone | A reload with TouchEnable set to zero raced with definite removal during the settings read. It returned STATUS_DEVICE_NOT_READY and kept STOPPED with reason 0. | The same result passed, with no settings refusal written. |
| level-mismatch, level-out-of-range | The request was refused and LEVEL_READ still reported 1. | The request is refused and LEVEL stays at 1. LEVEL_READ reports the actual DWORD, 2 or 3. |
| level-missing, level-unreadable | The request was refused and LEVEL_READ still reported 1. | The request is refused and LEVEL stays at 1. LEVEL_READ reports FFFFFFFFh. |
| level-match | The matching request applied and reported level 2. | The same result passed. |
| wrap | The driver passed. The old fixture used repeated lines without checking the order of all the bytes. | The exact 16 KB tail of the numbered lines matches in order. A copy that starts the returned ring at the buffer base fails the byte comparison. |
| Import inventory | The build with an explicit output root left the generated inventory in the source tree. The host comparison failed because the output copy was missing. | The copy in the output root matches the tracked inventory byte for byte. An altered output inventory fails the comparison. |

The NT host suite ran 166 diagnostic cases, 38 control cases and 46
named probe cases. The run with an altered output inventory exited 1
at the inventory comparison. The plain x86-legacy build refreshed
the tracked inventory with identical bytes. The native x86, native
amd64 and WDM 1.0 x86 images kept their import sets of 61, 58 and 48
names, respectively. The USB identifier check passed 24 cases, the
portable suite passed 434 touch host checks and 98 hybrid checks, and
the guest utilities built.

## URB status, native frame overflow and start removal

| Case | Before | After |
|---|---|---|
| urb-cancel-read, urb-canceling-read | Three STATUS_SUCCESS reads with URB status 00010000h or 00020000h were accepted. | Each sequence halts on the third cancellation, without decoding a frame or scheduling a pipe reset. |
| urb-cancel-sync, urb-canceling-sync | The synchronous request returned success with either legacy status. | Both return STATUS_DEVICE_DATA_ERROR. Reads and synchronous requests with C0010000h continue to pass their cancellation cases. |
| native-frame-overflow, native-random | The keyboard flood left a continuation without its first packet. The fixed-seed stream exposed the same split. | Complete frames or their absence were observed in delivery order. The keyboard reports in the focused case kept their order. The two collections in the fixed-seed stream both went down and ended lifted. |
| native-pending-down, native-suppressed-continuation | Overflow lost packets when a begun frame had yet to show its down contact. Suppression left the first packet queued after discarding its continuation. | The begun frame and following release both arrive complete. Suppression removes the entire frame. |
| native-overflow-enabled, native-overflow-disabled, native-overflow-hybrid, native-delivered-frame, native-full-frame | All passed, including the 64-packet release beyond the FIFO capacity. | All passed. The oldest-packet fallback served the oversized release. |
| start-request-gone, Start ordinals 1 to 5 | Removal on the device descriptor, either configuration descriptor read, Select Configuration or the report descriptor failed Start. | All five still fail Start with STATUS_DEVICE_NOT_CONNECTED, free the driver allocations and skip unconfigure. |
| start-request-gone, Start ordinals 6 to 9, and start-request-retry-7 | Removal on Device Mode, its retry, selective reporting, SET_IDLE or Contact Count Maximum was tolerated. | Each fails through the failed-start path with STATUS_DEVICE_NOT_CONNECTED and skips unconfigure. |
| start-request-recovery-gone, including the retry | Recovery already ended on removal from the first or repeated Device Mode write, selective reporting or SET_IDLE. | All four paths still return STATUS_DEVICE_NOT_CONNECTED and latch removal. |
| start-request-stall and start-request-recovery-stall | Stalls in the optional requests were tolerated. | Selective reporting and SET_IDLE stalls remain tolerated at Start and recovery, and a stalled Contact Count Maximum leaves zero at Start. |
| boot-level-missing, boot-level-denied | The first log header reported LEVEL_READ 1. | Before any Set level, LEVEL_READ is FFFFFFFFh and the live level is 1. |

The NT host run covered 197 diagnostic cases, 38 control cases and 51
named probe cases. The native x86, native amd64 and WDM 1.0 x86 import
sets kept 61, 58 and 48 names, respectively. The USB identifier check
passed 24 cases, the portable suite passed 434 touch host checks and 98
hybrid checks, and the guest utilities built.

## Read cancellation, synchronous storage and exact selectors

| Case | Before | After |
|---|---|---|
| cancel-stall-foreign, closed-stall-cancel | STATUS_CANCELLED with STALL_PID latched a reset whether the worker owned the read or the cancellation came from elsewhere. | The foreign cancellation schedules the plain delayed retry and delivers the next report. With the same status pair on a worker-claimed read, the worker resets the pipe and resumes polling. |
| sync-storage, sync-descriptor-buffer, sync-length | The lower stack received a caller URB and the short configuration descriptor buffer was on the stack. The descriptor length was already returned. | The lower stack receives a separate nonpaged URB. The descriptor buffers are resident, the returned transfer length reaches the caller, and the configuration, interface and pipe handles survive the copy back. |
| start-alloc-1 through start-alloc-9, start-alloc-retry | There was no URB-copy allocation to fail. | At each Start request, including the Device Mode retry, failing the URB allocation follows the same outcome as failing the IRP allocation. Required requests fail Start and optional requests keep their retry or fallback behavior. Cleanup matches. |
| boot-level-unknown and unrecognized selectors in the other groups | Unknown names could run a case and report success, or fail a check inside an unrelated case. | All 16 unrecognized names exit 1 without running a case. |
| start-request-recovery-stall-2 and start-request-recovery-stall-3 | The case called the programming routine directly and checked only its return status. | The worker recovers from a stalled read. The lower stack records the injected stall on selective reporting or SET_IDLE, and another interrupt read reaches it. The Start stall cases also check the failed request. Copies that skip either optional request or the reader restart fail. |

The NT host run covered 211 diagnostic cases, 16 selector rejections,
38 control cases and 57 named probe cases. The native x86, native amd64
and WDM 1.0 x86 import sets kept 61, 58 and 48 names, respectively. The
USB identifier check passed 24 cases, the portable suite passed 434
touch host checks and 98 hybrid checks, and the guest utilities built.

## Queued native suppression, delayed retry and boot level

| Case | Before | After |
|---|---|---|
| native-queued-disable, native-queued-calibrate | With no pending HID read, a queued down survived suppression while its lift was dropped. The first read on resume returned the down ahead of the keyboard report. | The first read on resume returned the keyboard report and the next read stayed pending. |
| native-queued-release | With a down already delivered, the queued lift and keyboard report arrived, but a later down also arrived after reenabling touch. | The lift was delivered during suppression. The keyboard report between the lift and the later down was retained, and the next read stayed pending on resume. |
| native-suppressed-continuation | A reload and reenabling touch left only the queued keyboard report after a suppressed continuation. | Only the keyboard report remained after the reload sequence. |
| d3-read-allocation-reopen | The failed D3 reopened admission while the first read DPC was still allocating. The already queued DPC posted before the retry timer. | That DPC armed the 100 ms timer and posted nothing. The timer produced one post. The timer and the submitted read each held one rundown reference in addition to the Start reference. |
| d3-read-allocation | Reopening admission after accounting for the failure already armed the timed retry. | The comparison case still produced one post on the 100 ms timer. |
| boot-level-missing, boot-level-denied | Both log headers gave the default live level and FFFFFFFFh for LEVEL_READ. No assertion proved that the query ran. | A single DebugLevel query returned STATUS_OBJECT_NAME_NOT_FOUND or STATUS_ACCESS_DENIED, respectively. Both headers still matched. The altered copy skipping the query failed both cases. |

The NT host suite passed 215 diagnostic cases, rejected 16 unknown
diagnostic selectors and caught 33 altered driver copies. The native
x86, native amd64 and WDM 1.0 x86 images used the same 61, 58 and 48
import names as before, respectively.

## Completion fallback, interrupt allocation and disabled restart

| Case | Before | After |
|---|---|---|
| completion-failed | The refused interrupt registration discarded the read and charged a failure. | The read reached the lower driver. Further refusals used the same driver reference. The first refusal logged one level 1 line. |
| completion-start, completion-sync-start, completion-sync-stop, completion-sync-recovery, completion-native-feature | A refusal blocked the Start IRP or synchronous URB. | Every request reached the lower driver and ran its completion once. Start, unconfigure, recovery and native feature transfer used the lower result. |
| completion-power-direct, completion-power-queued, completion-power-repeat, completion-power-stopped, completion-power-stopping, completion-power-start-owner, completion-power-stop-owner | No refused set-power IRP reached the bus. | All seven reached the bus and ran their completion once, including direct D0 at DISPATCH_LEVEL. D0 after D3 woke recovery and posted another interrupt read. |
| allocation-competitor | A second DPC posted while the first allocation was failing. | The failure armed one 100 ms timer before the competing DPC could post. The timer posted once. |
| d3-read-allocation, d3-read-allocation-reopen | The power dispatch could close or reopen admission before the allocation failure was counted. | Both orderings see the failure already counted and a delayed retry armed. One read posts after the timer. |
| delayed-post, delayed-post-cancel, recovery-owes-delay | All three passed. D0 recovery could owe a delay while an immediate DPC was already queued. | All three still pass. The queued immediate DPC arms the owed delay without posting. |
| native-random, native-random-pending | The fixed-seed run passed, but when admission closed with a report queued the helper examined an incomplete read. | The 300 trials check completion count, status and length before inspecting each report. The forced pending read is cancelled and completed while its storage is still live. |
| setting-restart, setting-retry-open, setting-recovery | Restart left the saved disabled refusal at attempt 1. Retry of an unsaved refusal and unchanged recovery already passed. | Restart writes attempt 2 with fresh uptime. Reload and D0 recovery retain that record. An unsaved refusal still retries its existing attempt. |
| NT and compatibility INF output | All three targets emitted the NT INF. | The x86 and amd64 builds emit the INF. The x86-legacy build emits the image and its checked import inventory. |

The completion tests count one permanent driver reference across repeated
refusals and verify it remains held through Remove and Unload. Successful
extended registrations and the test where the function is missing still
pass. The NT host suite passed 219 diagnostic cases and rejected 16
unknown diagnostic selectors. The x86, amd64 and x86-legacy import sets
match the baseline at 61, 58 and 48 names respectively.

## Power retry, refusal logging and legacy output

| Case | Before | After |
|---|---|---|
| reset-d3-retry | Failed D3 reopened admission and requested a reset immediately. | Failed D3 armed the 100 ms timer. The timer DPC requested the next reset, then the worker reset the pipe and the next read posted. |
| reset-d3-resume | The failed reset left no delay owed after successful D3. | The delay stayed owed in D3. Successful D0 discarded it, restored immediately and posted the read without a retry timer. |
| closed-stall, closed-stall-cancel | Failed D3 requested an immediate reset in both cases. | A counted stall waits for the owed timer. A worker-claimed read that stalls still resets immediately. Both cases restore input before posting a read. |
| halt-log-restart | A halt, stop and start into fallback on the same object produced only one reader-halt line across two halts. | The two starts produce one reader-halt line each. |
| halt-log-same-start | D0 recovery cleared the refusal and the second halt logged again. | Two halts within one start produce one reader-halt line. |
| Legacy INF output | The seeded rdctouch.inf survived a successful legacy build. | The legacy build removes the seeded INF. Both native builds still produce their INF. |
| cancel-last-release, cancel-drain, cancel-take | The cancel lock was released with DISPATCH_LEVEL for a cancellation entered from PASSIVE_LEVEL. The diagnostics lock release used the cancel lock's saved IRQL. | Each release uses the IRQL from its acquisition. The device lock is released before completion, and the final reference in cancel-last-release goes at DISPATCH_LEVEL under the diagnostics lock. The altered copy that releases the reference after unlocking fails the last-release check. |
| level | The fixture issued markers before Start. | The device starts before the level and marker checks. The expected log filtering still passes. |
| native-random-pending | The case passed, but the shared helper also accepted successful completion. | The case observes no completion after dispatch, then cancellation completes once with STATUS_CANCELLED and zero bytes. |

The NT host run passed 225 diagnostic cases and rejected 16 unknown
diagnostic selectors. The cancel-last-release case runs with the control cases. The native x86, native amd64 and WDM 1.0 x86
images kept the same 61, 58 and 48 import names, respectively.

## Retry deadlines and Start refusal details

| Case | Before | After |
|---|---|---|
| retry-deadline-d3 | A failed D3 at 40 ms triggered the stalled pipe reset while its timer was still armed. | The pipe resets once at 100 ms after the stall and the next read posts. |
| retry-deadline-d0 | A failed restoration after repeated D0 used the stall timer's old deadline. | The older DPC arms the remaining 40 ms. One retry runs 100 ms after restoration failed and the next read posts. Both deadline cases cross the wrap of the millisecond count and check rundown. |
| closed-stall-late | A power-down that failed 25 days after the stall found the deadline far in the future. | The deadline has passed. The reader DPC runs at once and requests the reset. |
| start-request-gone-1 through -5 | The refusals used detail 1 for configuration and detail 2 for the report descriptor. | The cases still pass and check the corresponding text and STATUS_DEVICE_NOT_CONNECTED. |
| start-request-gone-6 through -9, start-request-retry-7 | Removal during input programming or the Contact Count Maximum request used detail 2, "report descriptor unreadable or invalid". | Each removal keeps STATUS_DEVICE_NOT_CONNECTED and uses detail 6, "device disconnected during input setup" (draft). The optional-stall cases still pass. |
| Native import checks | The injected check skipped the baseline and accepted a message that listed the injected import alongside another violation. | The native baseline passes on x86 and amd64. The injected check requires exactly ntoskrnl.exe!PsGetVersion and rejects a contaminated baseline or an extra violation. |

The NT host run passed 228 diagnostic cases, rejected 16 unknown
diagnostic selectors and caught 34 altered driver copies. The native x86,
native amd64 and WDM 1.0 x86 images kept their 61, 58 and 48 imports,
respectively.

## The platform pin

`src/platform.commit` names a platform commit that serves keyboard and
pointer port requests only as internal device control, and connect,
disconnect, enable and disable only from kernel mode. The pin alone does
not bring that change into this repository's drivers. They are built from
the copies `src/nt/ntinput.c` and `src/nt/wdm/wdmps2.c`, which need the
same change of their own. This branch does not change them, so the results
above say nothing about port requests from user mode.
