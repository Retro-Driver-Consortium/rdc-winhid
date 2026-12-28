<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Binding identity host checks

Record 0013, section 7.4, and record 0016, sections 4.5 and 5.3.
The readings here are from host fixtures.

- The first store build stopped at the missing rdchbind.h. The first
  native and legacy RDCTOUCH fixtures expected state 1 and read state 0.
  The delayed URB fixture failed on both builds when the cancelled
  request returned success to the caller. The Win32 fixture failed on
  the missing I2C identity lines and on the shared-store census for
  both 98 and Me.
- Replaying the binding matrix against the original driver showed
  missing store states, missing string retries and no registry
  observation. The original driver already returned state 0 in the
  changed-snapshot, late-string and native-digitizer cases. The
  completed fixtures also count the attempted reads in those cases.
  With those checks, all 26 snapshot cases and the cancelled URB case
  failed on each original build and passed on each updated build.
- The core fixtures round-trip the three ID families, check exact
  spelling, serial Unicode and escaping, and cover the 191, 192 and
  193 byte cases, address and COM bounds, all 16 value pairs and the
  open, conflict and snapshot outcomes. The full host store suite
  passed, including the recovery table and durable cuts. The 16-bit Watcom pass
  compiles and links the store sources with the binding fixture.
- Both RDCTOUCH host builds check the USB retry sizes and deadlines,
  the language choice, IAD selection, the store paths and block 22.
  States 0 through 3 were read, with zero revision and CRC fields.
  The unbound screen delivered the same translated coordinates as
  the ordinary mapping with the same XMin, XMax and InvertX.
- RDCTOUCH observes the store on Get snapshot at passive level before
  taking the control gate. It rechecks the lifetime and fit publication
  counters under the slot and device locks when it copies block 22.
- Win32 fixtures check a single machine-store census on 98 and Me,
  ordinal-only output for case variants and long names, and the I2C
  identity lines in the golden report. The 95 and NT hosted census
  fixtures also passed.
- The NT host suite and the WDM builds passed, including the native
  and legacy import checks. The diagnostic suite and the names,
  settings and log-key checks passed. Registry and USB behavior on
  guest systems awaits guest readings.

## Binding identity follow-up

The added fixtures were run against 6731842d before the fixes. On both
RDCTOUCH host builds, the late class and select requests failed to
return their successful completions. Binding cases 32, 33 and 44 read
the wrong store state on key substitution, an unsupported name query
and a name query that never settled. Case 45 reproduced substitution
through the hosted 95 shim on the legacy build. Cases 46 and 47 exposed
a stall paired with access denied and a pending URB presented with a
successful IRP. The Win32 fixture exposed the missing open-failure
outcome and the spelling changes before and during value reads, including
a case-only variant alongside the exact name. The diagnostic and Win32
export fixtures retained nonzero I2C identity padding on that baseline.

The status cases for valid-looking and short URB errors, removal and
delete-pending stalls, and cancellation (27-31 and 42) already passed
on the baseline. So did the non-0409 and zero LANGID cases (34-35), the
binding-string cancel-and-drain path (36), first/second/second and the
unreadable backup (37-38), the hosted NT service route (39), the
allocation and enumeration failures (40-41 and 43), and the hosted
I/O-error stall (48). The new core exact-fit and one-byte-short guards,
192-byte I2C boundary, and repeated BMP and supplementary scalar cases
also passed on the baseline. The new fixtures rejected deliberately
altered builds that chose the last language, compared only the first
pair, treated an unreadable backup as a deleted key, sent hosted NT
to the machine store, skipped the opened-name comparison, accepted
repeated non-ASCII scalars, ignored the escaped I2C length limit, or
left a partial name in a short buffer.

The post-fix RDCTOUCH fixtures check string request counts, the open
paths and access masks, registry handle closure and balanced allocations.
The W4 fixture uses the absolute WDMHOST service path and its Parameters
child. A stable unsupported name query yields state 3. A name query whose
observations differ yields state 0. The 98 and Me Win32 mock reads a USB
record with valid canonical and backup values and checks closure of its
handle. The raw export preserves the first four I2C identity bytes and
zeros the last four. The native completion-registration fixtures target
the ordinary callback and distinguish USB from PnP requests when injecting
a registration failure.

The added driver import is ZwQueryKey. Both Windows 98 export inventories
in rdc-usb-function-drivers list it, and rdc-winwdm exports it in
src/host/hreg.c and src/kernel/vxd_reg.c. The latter can report the path
spelling supplied to open. The hosted 95 fixtures model that echo and
exercise the parent enumeration before open and again after both value
reads with the binding handle open. They cover exact spelling with
matching and different canonical revisions, a case-only match on either
lookup, and removal or an enumeration error after the reads. They check
that the producer skips the opened-name query and closes each handle.
These are source and host checks of the registry routes.

## Hosted USB status, census, and evidence follow-up

The new fixtures were replayed against f27fe37f before the fixes. The
hosted whole-device status pair selected a serial-less binding for the
bridge-translated transport error and for a real STALL translated to
the same pair. The 95 driver reported store evidence even though the
shim could only echo the requested spelling. Both driver builds
submitted after the allocation delay expired, chose an IAD by order
for overlapping membership, and accepted an invalid association range.
The Win32 tests exposed the missing pre-open enumeration, including
the separate opened object with the exact spelling visible in both
enumerations. The diagnostic and Win32 raw fixtures kept reserved bits
and an out-of-range controller-path result.

Positive and failure-path controls that already passed on f27fe37f
include the native STALL, inline late completion, unique and unrelated
IADs, copied-URB allocation failure, and denials at the service root,
Parameters and binding key. The inline test makes the descriptor buffer
inaccessible before completing and checks for a transient result. The
late-completion fixture rejected a build that accepted the late result.
The allocation fixture rejected a build that leaked the IRP on copied-URB
allocation failure. The pending case still checks cancellation and
drain, and the IAD cases check delivered coordinates on both builds.

The updated Win32 tests check that a visible spelling change reports
an incomplete census, and that the accepted substitute-object race
produces no in-use comparison. The 98 and Me shared-store fixtures
check that controller-derived I2C, serial and over-length name canaries
stay out of text and raw sidecars. Invalid block 24 evidence renders as
the normalized path result and known source flags, and the raw export
keeps those values with zero padding.

The host store suite and the 16-bit Watcom store builds passed. The
full NT host suite, WDM both build and import checks, Win32 build and
test.cmd, and diagnostic suite passed. The diagnostic run included
sanitizers and the Watcom compile-only targets. The names, settings
and log-key checks passed. Neither staging layout contains a row for
the changed files. The log-key seal for rdctouch.c was refreshed after
checking the diff for log emission changes. Hosted and native USB
behavior on guests still awaits guest readings.

## LANGID framing, association membership, census, and lifetimes

The native and legacy RDCTOUCH host fixtures ran against fa604c3e
before the changes. Cases 35 and 64 read state 2 on an all-zero
LANGID table, supplied on the first full read and on the full retry,
respectively. Case 65 made a third request after a retry header
declared a two-byte LANGID table. Case 22 read state 2 from interface
3 even though the only interface descriptor named interface 4.
The Win32 fixture inserted a malformed key during value reads and
observed an incomplete census even though the key was absent from
the enumeration that assigned the ordinals.

On both updated driver builds, the four-byte all-zero LANGID tables
left the ID empty and returned state 0 with no serial requests and
no calibration registry opens. The two-byte table was rejected as
malformed, and the deterministic retry stopped at the invalid header.
On both builds the incomplete IAD left the ID empty with state 0
and ordinary delivery. The single-member IAD and the no-association
control used interface 4. Both overlapping orders and the invalid
range returned state 0. The IAD cases checked delivered coordinates.

The Win32 census classifies and assigns ordinals from the initial
enumeration. The late malformed key did not affect that census.
The spelling checks before open and after the value reads still
ran, and the handle closed. Existing fixtures cover unrecognized
ordinals, overlength names and changes to the selected spelling.

In case 67 a stop and start during the first registry value read
replaced the running lifetime. The fixture kept the device index,
binding ID and fit sequence equal across the restart. Both builds
returned state 0 after two agreeing store observations, closed the
registry handles, balanced allocations and delivered the expected
coordinates on the restarted device. The fixture passed on fa604c3e.
Removing only the FillGeneration comparison from either that baseline
or the updated driver made both builds fail the state assertion.

The host store suite, including the durable cut cases, and the 16-bit
Watcom store builds passed. The full NT host suite passed. The WDM
both build passed its native and legacy import and map checks. The
Win32 build and test.cmd passed. The diagnostic suite passed with
address and undefined behavior sanitizers and the Watcom compile-only
targets. The names, settings and log-key checks passed. Neither
staging layout has a hash row for any changed file. The RDCTOUCH
log-key seal was refreshed after checking the driver diff for log
changes. These are host and build readings.

## USB binding boundaries and hosted 95 spelling

The focused binding fixture encoded a high surrogate followed by 0xE000
as the serial-less ID USB_0430_056A_I00. The 17-byte bare name parsed as USB.
The 18- and 19-byte names and the corresponding prefixes of a longer
name were rejected. The 16-bit binding fixture compiled and linked.

Hosted 95 block 22 reported state 2 for exact spelling and a different
canonical revision. A case-only name on either lookup, a missing key
after the reads, and an error on the second enumeration each reported
state 3. The matching-revision fixture supplied the revision in force
to the captured snapshot because saved-fit publication is deferred.
The comparison classified the canonical as valid and returned state 1.
The binding matrix passed all 71 legacy cases and all 62 native cases.

## Calibration spelling conflicts

With the original lookup, cases 73 and 79 failed the block 22 state
assertion on both host builds. The exact entry preceded its case-only
twin on the regular and hosted NT routes. Cases 76 and 77 failed the
same assertion on hosted 95 when the exact entry came first before
open and after the value reads, respectively. Cases 72 and 74 on both
builds and case 78 on hosted 95 reported state 3 but failed the
enumeration count. The first case-only entry ended the lookup before
the remaining entry and the end of the list. Each failing case exited
1. The unrelated-name control, case 75, reported state 1 (absent, C
and B both A) and exited 0 on both builds.

With the complete lookup, every conflict reported state 3 and each
observation reached the end of the enumeration. The pre-open
conflicts left the binding name and values unread. The hosted 95
post-read conflicts completed both value reads before refusing the
observation. The absent control still reported state 1. Both fixture
builds, both default life tests, all 67 native and 79 legacy binding
cases, and the log-key check exited 0.

## Windows 98 SE and Me calibration spelling

The legacy fixture enters the NTKERN route with g_DeviceParameters set.
The name query echoes the requested spelling. In case 80 the first
enumeration finds the exact name and the second finds both that name
and a case-only twin. Case 81 loses the key between the two lookups
in each observation. Both cases read the two values and return block
22 state 3. Case 82 finds the exact spelling in both lookups and
returns state 2 because the stored canonical revision differs from
the revision in force.

With the post-read lookup disabled on this route, the build exited 0
and cases 80 and 81 exited 1 at the block 22 state assertion. Case 82
exited 1 at the assertion that the values had been read without a name
query. With the lookup enabled, both fixture builds, both default
life tests, all 67 native and 82 legacy binding cases, and the log-key
check exited 0. The RDCTOUCH host life, class, control, diagnostic
and mutation checks also exited 0 as a group. The opened-key name
failure and churn cases run on native and hosted NT.
