<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Panasonic CF-F3 USB touch host checks

The fixture uses the maintainers' 105-byte report descriptor. The
reports and calibration targets below are synthetic. No raw device
reports, real-device corner readings or Windows 98 SE guest readings
were taken in this run.

- The WSL GCC host suite passed. The CF-F3 fixture identified one
  Touch Screen application and one contact slot with Tip Switch and
  no In Range. It read 16-bit X/Y with logical limits 0 and 16383 and
  accounted for the 16-bit Scan Time and the 256-byte vendor feature.
  The feature did not supply Contact Count Maximum, Input Mode or
  selective reporting. Seven-byte input at simulated 10 ms intervals
  exercised the four corners, an edge, drag and lift while Scan Time
  wrapped. Translated output used one pointer and left-button gestures.
- The target sampler tested four taps with every combination of swap
  and inversion, with both default and inset screen limits. It read
  fresh tip-down samples in target order and checked the oriented raw
  and scaled values returned by tw_info_fill. Tip clear left the
  last raw position available and stopped advancing the sample count.
  The sampler models the interface for the calibration program. This
  checkout has no Win32 target picker to exercise.
- The altered tracker without the sample counter failed the target
  sample assertion. Returning the mapped pointer X as raw X failed the
  raw target assertion. The altered parser without Tip Switch as the
  In Range fallback failed the contact flags assertion. A separate
  absolute mouse frame covered the calibration sample fields used by
  mouse collections alongside digitizers.
- The stubbed-kernel tcff3drv fixture passed with both NT control and
  legacy builds of the driver. The boot subclass and mouse protocol
  fields were present in its USB configuration. Startup sent one
  SET_IDLE and started input with an eight-byte transfer for a
  seven-byte report. The lower-stack stub rejects SET_PROTOCOL and
  feature requests during startup. The fixture also checked that
  calibration mode published down and lift samples without queuing
  pointer output.
- The x86 and amd64 NT images and the Windows 98 SE test package built.
  The native import suite and INF binding checks passed. The names and
  settings checks passed.
- The strict log-key check passed. The CF-F3 change to Start removed the
  special case for this ID and left log calls, names and arguments unchanged.

To run the driver fixture on a Windows host, set WINDDK71DIR to the
WinDDK 7.1 kit directory and run this command from the repository root.

```text
python -B src/wdm/test/tcff3drv.py
```

The runner builds the native (NT control) and legacy variants with the
kit's x86 compiler. It uses a temporary build directory under
out/host/wdm. Both builds and both fixture runs returned exit code 0.

## ThinkPad P14s USB touch host checks

The stubbed-kernel fixtures in src/wdm/test/tp14sdrv.c and
src/wdm/test/tp14sdrv.py use the 945-byte ELAN 04F3:2D4A descriptor and
synthetic USB completions. Both the NT control and legacy builds
submitted 128 bytes per interrupt IN transfer on a 64-byte pipe.
Start sent SET_IDLE(0) and read Contact Count Maximum with
GET_REPORT(Feature 0Ah), which the stub answered with 10.

Both builds accepted reports with one, two and ten contacts followed
by lift-off, checked the scaled positions through the engine and
calibration info, and discarded short and oversized completions.
The vendor input reports produced no touch frames in translate mode.

Run the P14s fixture with the same kit from the repository root.

```text
python -B src/wdm/test/tp14sdrv.py
```

Both builds passed in native report mode and in translate mode. The
dropped short report logs one line in native report mode and none in
translate mode. A driver whose read length is not rounded up to whole
packets, one without the short-report check and one without the
upper length check each failed the fixture in both builds. Before the
device report slice, a completion of 117 to 128 bytes was taken as a
116-byte report. A completion longer than the 128-byte read was dropped.
In native report mode an ordinary report outside calibration reaches a
pending HID read whole. The fixture injects each
transfer as one completion; it does not show how a real USB stack joins
the packets.

## RDCTOUCH device snapshot host checks

With the original driver, the P14s and CF-F3 fixtures failed their
per-device snapshot requests in both builds. Driver-scope, refusal
capture, keyboard and replug cases also failed. On the first snapshot
implementation, the refusal case failed to recover the configuration
header after a failed full configuration read.

The P14s and CF-F3 snapshots passed validation and decoded in both
builds. P14s gave a 116-byte report, a 64-byte interrupt endpoint, two
packets and a 128-byte read. Its counters showed four correctly sized
completions during calibration, no reports delivered, one short
completion and one long completion. Transfers of 117 through
128 bytes were also dropped. The fixture checked the Contact Count
Maximum feature and the last 16 reports in arrival order. CF-F3 gave a
seven-byte input report and an eight-byte read.

The lifecycle and diagnostic cases checked a header-only answer
followed by a full answer, the driver-scope index, and level 2 report
capture with a 137-byte report cut to 128 bytes. They checked that a
keyboard-bearing device omits transfer counters, that Stop suppresses
snapshots, and that snapshot reads leave the slot generation unchanged
across replug. Refusal captures retained the
configuration header after a full read failed and survived simulated
image unload. A subsequent successful start deleted the value on
native NT. On the compatibility image it replaced the capture with
an empty value. The Windows 98 kernel exports do not include value
deletion.

The NT host suite passed with a verified export of the pinned platform
inputs because the supplied checkout was at a different commit. The
native x86, native x64 and compatibility images passed their import
checks with 62, 59 and 44 imports respectively. The name, settings and
keyboard-data emission checks passed. These are host results. No guest
or hardware reading was made.

### RDCTOUCH snapshot follow-up

The fixture changes were run against the original R2 driver. The P14s
calibration canary entered the ring in both builds, including when the
driver was configured for native reports. The other failing baseline
cases were the same-ID vendor Feature payload, malformed configuration
body, refused-start cleanup after open or write failure (and the legacy
query failure), reloaded rotation, suppressed and overflowed native
reports, admission after surprise removal, a separate touch ID beside a
keyboard, the speed byte, and the clipped declared contact count.
The malformed device descriptor, mixed input ID, failed-start registry
ordering and 4096-byte fallback cases already passed on that baseline.
Moving the registry write after START_DEVICE completion in a scratch
build made the completion case fail in both variants.

Both driver builds checked level 2 calibration exclusion during and
after the session, and then captured ordinary P14s input in order. The
composite fixture found the separate touch report in the ring, kept the
keyboard and shared IDs out, and omitted the transfer block. The same-ID
vendor Feature test retained its usage and status with zero stored bytes.
The P14s Feature with only the approved usage still returned two bytes.

The PnP fixtures read refused starts at driver scope and in the saved
value. A malformed device descriptor was omitted and a malformed
configuration body left the separately read valid header. The
completion stub saw the saved value during failed START_DEVICE
completion. Capture cleanup retried at passive level after injected
failures. The native path deleted directly without querying, and the
compatibility path queried and wrote an empty value. A snapshot copied
before Stop took the control gate survived the removal interleaving,
and a snapshot arriving after surprise removal was published was
refused. The old 4096-byte buffer got an incomplete answer for a large
device snapshot, and a full retry decoded the original descriptor.

The reloaded fit matched Get config in translate mode. Native
suppression and a protected full FIFO left the delivery count unchanged.
The 12-Finger descriptor left the declared count unknown in the binding
and the served count at 10. The shared findings decoded 12 declared
contacts from the descriptor and reported the shortfall. Block 10 used
0xFF when the USB stack did not provide a verified speed. The native
fixture returned high speed
through the WDK USBDI V1 interface and checked reference release. Its
negative result cannot identify low or full speed, and the Windows 2000
V0 interface has no speed callback. The compatibility build leaves
the speed unknown. Block 21's build ID is deferred to the build-ID work.

The WSL diagnostic suite passed its executable host tests with the
supplied platform tree, then stopped at the Watcom DOS compile because
that tree lacked plat_smb_bus.h. With the same verified pinned export
used for the NT suite, the diagnostic suite also passed the DOS,
enhanced-mode, 9x and 16-bit Watcom compile checks.

### RDCTOUCH snapshot response and lifecycle checks

The new fixtures were written before changing the driver and the guest
probe, then run against 5c08dc22. Both native NT and the WDM 1.0 variant
gave the following results.

| Fixture | Baseline observation | Corrected observation |
| --- | --- | --- |
| Feature response | The same-length response for another numbered ID retained the canary bytes. The same-ID vendor-field case already withheld its data. | The wrong-ID entry has device-data-error status and zero data. The same-ID vendor-field exclusion still passes. |
| Failed Start completion | A transient driver-key open failure or capture write failure left no persisted snapshot at IRP completion. | The retry saves block 23 before failed START_DEVICE completion in both cases. |
| Clear with idle reader and immediate Stop | With two successive failures, the worker had no timed wakeup after the first worker attempt. Immediate Stop left the saved value intact. | The passive timeout clears the stale capture while an interrupt read is pending without another work signal. Immediate Stop performs the final clear before joining the worker. |
| Native delivery | The queued report and the reports admitted to a full queue were counted before any HID read completed. | Queued, evicted and overflow-rejected reports do not count. A short read leaves the report pending without incrementing the counter. A full read returns its bytes and increments the counter once. |
| Contact binding | A hybrid frame actually completed after five reports despite the stalled Feature, but the binding reported one declared and one served. Both 12-Finger fixtures left the declared count unknown. | The hybrid declaration remains unknown and the translator reports its ten-contact capacity. The parallel layout reports 12 declared with ten served in translate mode and 12 served in native mode. |
| Reloaded fit | The live fit inverted X but the snapshot cleared the valid flag. | Block 22 keeps the reloaded endpoints and rotation and marks the active inverted fit valid. |

The producer fixture observed a header-only reply to a 4096-byte
request, then retrieved the original descriptor with a full-size request.
A separate complete reply fit in 4096 bytes. These replies are the inputs
to the archived client fixtures below.

The host replug model failed on 5c08dc22 because the probe made no
snapshot requests. The updated probe uses the named control device to
list a device and checks header-only and complete replies for both that
device and driver scope. The host model saw all four requests before
unplug and again on the fresh handle after replug. The guest probe built
with MSVC 6.0. The Windows 98 SE guest run remains a release-gate check.

The full NT host suite exited zero with the MSVC 6.0, NT 4.0 DDK and
WDK 7.1 kits and the platform clone at pin
32c99db7d242adcbc9c42b1f91e3d640fb16e13d. The x86, amd64 and WDM 1.0
RDCTOUCH import counts were 62, 59 and 44. The native checks used the
Windows 2000 export tables for x86 and the XP x64 export tables and
Windows 7 x64 WDK import libraries for amd64. The WDM 1.0 checks used
both Windows 98 export inventories. The three allow lists and the tracked
import inventory matched. The name, settings and log-key checks passed.
The WSL diagnostic build passed its host tests and the DOS, enhanced-mode,
9x and 16-bit Watcom compile checks. No guest or hardware run was made.

### RDCTOUCH snapshot counters, binding and descriptor evidence

The new fixtures ran first with the driver and shared core at
edf49b65. The corrected readings cover native NT and WDM 1.0.

| Fixture | Baseline observation | Corrected observation |
| --- | --- | --- |
| Translate delivery | Five reports completed a hybrid frame but block 18 counted one delivery. | Block 18 counts five deliveries for the frame. A short transfer, a partial frame replaced by a new count, and a suppressed frame each leave the delivery count unchanged. |
| Contact binding | An unsigned one-bit count on a one-Finger layout advertised ten served contacts. | Block 17 reports one for that layout. The stalled-Feature hybrid still reports ten served and an unknown declaration. The 12-Finger parallel layout still reports ten served in translate mode and twelve in native mode. |
| Cut and failed report descriptor | A successful USB transfer returned 4500 of 5000 declared bytes. Start returned device data error and persisted block 12 with FAILED alone. | Both live and persisted block 23 carry the same nested evidence. Block 12 has CUT and FAILED, the data-error status and 4096 kept bytes. Capture and transfer counters are unavailable for the refused start. |
| Two configuration reads | The select request used configuration 2 from the validated body, while block 10 reported configuration 1 from the first header. | Block 10 reports configuration 2. The invalid-body fixture still retains the first header as evidence. |

The client fixture builds the original save.c and report.c from
01aceced and 052fbaf6 in the host build directory. The first run against
01aceced failed the assumed 4096-byte request check. That revision uses
RDCH_SN_MAX (16384 bytes). The CF_SNAPSHOT_MAX (4096 bytes) path is in
052fbaf6. The fake transport serves RDCTOUCH fixture replies with the
VxD driver code and the enumerated device indexes expected by these
clients. For 01aceced it declares 16385 bytes in the oversized header to
exercise that revision's limit. Each client makes one request per device
for these replies. Both return an incomplete save and omit the oversized
raw file. The 4096-byte client emits no snapshot pair for the oversized
device. The 16384-byte client keeps an incomplete text record with that
device's index and the required size. Both save the complete reply as
a text and raw pair, and their actual decoder reports the unfamiliar
block. A changed decoder that rejects unknown blocks failed the fixture
for both clients. A changed 01aceced save that skips the incomplete text
record also failed.

The full NT host suite exited zero with MSVC 6.0, the NT 4.0 DDK,
WDK 7.1 and the pinned platform checkout. The three RDCTOUCH import
checks passed with 62 x86, 59 amd64 and 44 WDM 1.0 imports. The
diagnostic and touch host builds and the names,
settings and log-key checks passed. No guest or hardware run was
made.

### RDCTOUCH refused-start ownership and snapshot checks

At 0e87270f, the P14s fixture failed to compile in native NT and WDM 1.0
because the USB decoder call omitted the configuration flags argument.
With the argument restored, the fixture passed in translate and native
report modes in both builds. Its three reader mutations failed the
expected assertions in each build. The CF-F3 driver fixture passed in
both builds. The NT host suite runs both fixture scripts.

The new lifetime cases ran against 0e87270f before the driver changes.
Both builds failed the refusal uptime comparison, the unknown USB
interface assertion on refused device and configuration reads, and
the assertion that a successful start removes its live refusal capture.
The counter, equal-length excluded report ID, level change, Stop after
clear retries, empty or absent value, and Digitizer pen cases passed
on the baseline. The diagnostic feature gate also passed there.

Both builds passed the corrected lifetime cases. Block 23 and
RdcHidRefusal held the same system timestamp even when the fixture
advanced the clock during the registry write. Block 21 reported system
uptime. A good start removed the owning device's live capture. An
unvalidated configuration left the four USB interface fields unknown.

The same-length keyboard report left the ring empty. A level 2 to 1
to 2 transition hid old reports and the next capture held only the new
report. A pen bound under the Digitizer application exported its own
report. The transfer tests observed distinct failure counts and
statuses for the failed read, foreign cancellation and disconnected
read. An undeclared ID incremented only the unknown-ID drop count.
The worker's three failed clear retries left the value present until
Stop cleared it. The WDM 1.0 value was left alone when empty or absent.

The feature gate accepted padding and Contact Count Maximum, and
rejected a shared vendor field, Buffered Bytes, the wrong length and
descriptors with faults or unsupported items. The report core passed
with and without sanitizers. The DOS, enhanced-mode, 9x and 16-bit
diagnostic compile checks and the touch host build passed with the
pinned platform export. The name, settings and log-key checks passed.

The NT host suite exited zero with MSVC 6.0, the NT 4.0 DDK, WDK 7.1
and platform pin 8718e66 after refreshing the log-key inventory seal.
RDCTOUCH passed the x86, amd64 and WDM 1.0 import checks with 62, 59
and 44 imports. The mutation runs caught 36 changes. Three equivalent
changes survived: the two transfer-block changes for keyboard
composites and removal of the redundant invalid-descriptor capture
length reset. No guest or hardware run was made.

L11 passed in both stubbed-kernel builds. At driver scope 0xFFFFFFFF,
block 23 retained device A's refused-start capture byte for byte after
device B started successfully. The block remained after B stopped and
disappeared when A started successfully. Removing the owner check in a
scratch build caused the assertion after B's start to fail in both builds.
