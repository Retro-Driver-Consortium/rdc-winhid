<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Device report core host checks

Record 0016, slice R1a. The first host build passed the existing
diagnostics and collector tests, then stopped while compiling the new
report test because the decoder header and shared sources did not exist.

- The P14s fixture gave 116 bytes for input report 01h and ten Logical
  contacts. Contact Count Maximum was on feature report 0Ah. With a
  synthetic 64-byte interrupt IN endpoint and a 128-byte read buffer,
  the findings gave two transfers and two packets respectively.
- The CF-F3 fixture gave seven input bytes without a report ID. Its
  Stylus collection is Physical. The decoder counted one Physical
  Stylus and zero Logical contacts. With a synthetic eight-byte
  interrupt IN endpoint the report had no F1 finding.
- Both complete text outputs match their CRLF golden files byte for
  byte. Repeating the parse gives the same output. The item lists stayed
  byte-for-byte identical after the field table changes. The table shows
  ordered usages and ranges, delimiter alternatives, repeated variable
  usages, and logical bounds as the default physical bounds.
- The Win32 save fixture passes ordinary PS/2 and SMBus packets through
  both files and checks the keyboard-marked answer for the raw and hex
  forms of the packet canary. The shared filter checks report lengths,
  sensitive usages including later delimiter members, application
  ownership, descriptor completeness and descriptor-wide report IDs.
  Driver and device scope fixtures cover both directions, a mismatched
  header and duplicate blocks.
- The same USB framing rules apply to device and refused-start
  payloads. Fixtures cover forbidden string children and a descriptor
  that straddles the 1024-byte kept limit. The decoder leaves a genuine
  final fragment out of its descriptor list. Inconsistent counts and
  duplicates stay in the snapshot and appear as findings. Block 11
  is checked for length at both scopes. The I2C HID findings check the
  embedded length and version. Block 12 tests cover short reads, failed
  reads and cut/status combinations.
- USB selection checks the configuration, interface, alternate and IN
  endpoint, including an alternate missing the endpoint. F3 uses the
  selected HID declaration with and without a report block declaration.
  Findings tests cover unread Contact Count Maximum values, feature
  values from alternate usages, nested Pen ownership, a different
  Input report ID, an undecoded bound report and ignored counts without
  vendor collections. The test for a 4096-byte kept descriptor checks
  the full findings text after export, validation and decoding. A
  malformed prefix remains covered separately.
- The arithmetic fit test checks both drop steps and an answer that
  cannot fit. The device wire fixture uses maximum-sized original and
  presented descriptors, a complete USB configuration and a full
  block 25. The optional blocks fit at those sizes. Separate wire
  answers carry the flags for dropping block 25 alone and dropping
  blocks 25 and 13 together.
- Both C89 report-core runs passed, including the address and undefined
  behavior checks. The diagnostics suite passed all 696 checks and
  the collector suite passed. The Win32 client suite passed 848 core
  checks, five ZIP interoperability checks, two streaming ZIP members
  and the wording check. One ANSI code page 932 fixture was skipped.
  The Win32 executable passed the import check.
- The DOS, enhanced-mode and 9x compile-only checks passed with the
  pinned platform sources. All seven shared modules compiled in the
  16-bit large model. The export context occupies 9022 bytes in that
  model and belongs in far storage. The export function reserves 90
  stack bytes for locals, down from 4878, and the HID walker reserves
  1886. Budget at least 4096 bytes of available stack for export,
  including its callees, saved registers and arguments. This is based
  on the generated object code. No 16-bit client calls this export
  path in this slice, and no 16-bit runtime measurement was taken.
- The names, settings and log-key checks exited successfully.

The descriptors are fixture bytes from device reports. The endpoint
descriptors and binding blocks in these tests are synthetic. There
were no new hardware or guest readings.

## Snapshot regression checks

The host fixtures were added before the fixes and run individually
against the previous implementation. The Win32 fixtures were run with
the same implementation.

| Finding | Check and result before the fix |
|---|---|
| 1 | A mouse and keyboard on different report IDs leaked the transfer counter with an unmarked binding. The fixture also checks page 07h independently, an absent binding, a short original and the keyboard-free control. |
| 2 | The HID/DFU composite failed decoding on a valid type 21h DFU functional descriptor. The decoder, raw export and nested block validation now accept it and retain the HID input route. |
| 3 | A short reply accepted a closed setting with a missing endpoint. The duplicate endpoint and duplicate interface/alternate fixtures also failed. The checks exercise top-level and refused-start data. |
| 4 | A two-byte Collection qualified for capture. The fixture also checks a data-bearing End Collection, a bad Push width, reserved types and tags, and reserved Input bits. The reserved item remains visible in the listing. |
| 5 | The delimiter fixture did not read the second element's value of 10 with a distinct first value of 4. The sensitive usage in the later alternative also remains covered. |
| 6 | The mixed-ID fixture lacked the unknown-length note for report 00h. It checks that F1 and F2 omit conclusions for 00h and that F1 still reports the known length for 02h. Short and cut P14s reads also suppress length conclusions. |
| 7 | Export retained a drop flag alongside the presented descriptor and in a driver-scope answer. Fitting also retained stale flags in a reused header. Valid drop flag round trips still pass. |
| 8 | A persistent short reply left no device text sidecar. The two-device fixture confirms that the successful retry produces both files and that the persistent short reply contributes incomplete evidence with the enumerated identity and needed size. |
| 9 | The 129-byte report produced a CUT record that preparation discarded. The 128-byte uncut control passed before the fix. Both records now survive preparation and export. A wrong ID or wrong CUT state causes export to omit the record block. |
| 10 | At the Win32 save boundary the unmarked composite leaked the counter canary. A run with the sensitive-ID veto deliberately disabled also leaked the report canary and failed its independent assertion. Removing the keyboard usages from the otherwise identical fixture lets both canaries through. |

The zero ignored-count fixture printed the aggregate before the fix.
The regenerated CF-F3 golden output was inspected. Its only change
was removal of the zero-count line. The P14s golden output is
unchanged and still prints the positive count.

The WSL build passed 696 diagnostics checks, the collector suite,
the C89 report suite and the address and undefined behavior runs.
The DOS, enhanced-mode, 9x and 16-bit large-model compile checks
passed. The Win32 suite passed 858 checks, five ZIP interoperability
checks, two streaming ZIP member checks and the string check. The
ANSI code page 932 fixture was skipped. The Win32 build and import
check passed, as did the names, settings and log-key checks. No
guest runs or 16-bit runtime checks were performed.

## R1a review checks

The new host fixtures ran individually against the previous
implementation. The table records the initial results. The regressions
for behavior that already passed are exercised by deliberately changing
the covered code.

| Finding | Fixture | Baseline reading |
|---|---|---|
| H1 | A panel with mismatched interface and endpoint counts has its USB configuration and report descriptor checked byte for byte at device scope and inside a refused start. Additional configurations carry duplicate endpoint addresses, duplicate interface settings, a mismatched HID subordinate count, a SuperSpeed endpoint companion or an OTG descriptor. A fixed-size I2C HID block has an incorrect embedded length and version. | The seven configuration and I2C retention cases failed. The USB setting is now unknown for the semantic faults, and each fault is printed. |
| M1 | Nonzero calibration CRC and revision at device scope, and a nonempty DOS path at driver scope. | Passed. Each value is zeroed in the output block. |
| M2 | A wire answer carrying blocks 5, 9 and 25 is checked at levels 0, 1 and 2. The packet cases cover both routes and a keyboard-marked binding. | Passed. Below-level packets are injected by changing the header after the producer writes the level 2 answer. |
| M3 | Generic Desktop system fields, a cross-page usage range, a Keyboard application with Consumer usages, and a Game Pad application. A mouse report is the positive control. | Passed. The cross-page fixture also checks exclusion policy independently of the descriptor fault. The Game Pad fixture checks the policy independently of the bound application gate. |
| M4 | Serial counters and reports with valid serial identity and support data. Also checks that a missing serial block and a keyboard binding veto reports while retaining counters, plus level 1, a malformed report and mismatched function or route. Both preparation and re-serialization are checked. | Failed. The counter-only control with no block 19 also failed. |
| L1 | A long item ending at the last byte and one running past it, a one-byte-short export buffer, and a USB endpoint with wMaxPacketSize 1400h. | Passed. The selected endpoint payload is 1024 bytes. |
| L2 | Duplicate blocks in a refused capture and an inventory entry with a path index outside the path table. | Passed. |
| L3 | 16-bit large-model compilation. | The HID walker's stack is about 1.9 KB in the 16-bit large model. R7 owns the DGROUP budget check. |
| L4 | No kept blocks, an empty input list, an over-budget required block, and arithmetic overflow. | Failed. A successful empty answer returns zero. A fit error returns the error sentinel. |
| L5 | P14s reports 02h and 04h, and the same fields under a Touch Screen application. Replacing each field usage with Generic Desktop X is the positive control. | Failed once the fields were under the eligible application. Report 02h uses unrecognized page 01FFh and report 04h uses vendor page FF01h. |

The diagnostics suite passed 696 checks. The collector, C89 report core,
address and undefined behavior checks passed. The DOS, enhanced-mode,
9x and 16-bit large-model compile-only checks passed with the pinned
platform files. The Win32 suite passed 858 core checks, five ZIP
interoperability checks, two streaming member checks and the wording
check. The code page 932 fixture was skipped. The names, settings and
log-key checks passed. Randomized HID, USB and snapshot inputs completed
250000 sanitizer-checked iterations across three seeds. There were no
guest runs.

The mutation suite rejected 40 changes. Its one equivalent change
relaxes the block 25 count in the HID capture calculation. The
independent duplicate-block rule already omits every repeated block
25. The length counter carry test starts just below the low word's
wrap point and verifies that the next byte carries into the high word.

## Short USB configuration reads

Two snapshot round trips first ran against a8e26dce. The device-scope
answer dropped block 15, and the driver-scope answer dropped block 23
with its USB configuration and report descriptor.

Both round trips now preserve the configuration byte for byte with
flags zero. The fixtures keep 34 and 38 bytes of a configuration that
declares 41 bytes. The 38-byte case ends inside a child descriptor.
The decoder lists the complete endpoint, omits the partial child from
the descriptor list, prints both lengths and leaves the USB setting
unknown. The nested round trip also retains the report descriptor
byte for byte. The 1024-byte cut fixture and the endpoint-count finding
for an already closed setting still pass.

The diagnostics suite passed 696 checks. The collector and C89 report
core passed, including the address and undefined behavior checks.
The DOS, enhanced-mode, 9x and 16-bit large-model compile-only checks
passed with the pinned platform files. The Win32 suite passed 858 core
checks, five ZIP interoperability checks, two streaming member checks
and the wording check. The ANSI code page 932 fixture was skipped.
The names, settings and log-key checks passed.

## Producer-cut USB configurations

On 8f68366e, the 1024-byte block 15 fixture with the cut flag failed
the new cut-finding assertion. The unflagged short-read fixtures
passed at device scope and inside a refused start.

The cut fixture now prints "The configuration was cut at 1024 bytes."
without the short-read finding. It omits the partial child from the
descriptor list, leaves endpoint selection disabled and reports F1
as not judged because the active setting is unknown. Unflagged
short reads still print the captured and declared lengths.

The diagnostics suite passed 696 checks, the collector host tests,
the C89 report core tests and the address and undefined behavior
checks. DOS, enhanced-mode, 9x and 16-bit large-model compile-only
checks passed. The Win32 suite passed 858 core checks, five ZIP
interoperability checks, two streaming member checks and the wording
check. The ANSI code page 932 privacy fixture was skipped. The names,
settings and log-key checks passed. There were no guest runs.

## Cut and failed HID report descriptor

The block 12 fixture ran first against edf49b65 and failed when the
validator rejected the combined CUT and FAILED flags. The findings
fixture also failed because it printed no read failure. The validator
now accepts
the 4096-byte prefix of a larger declared descriptor at device scope
and nested in block 23. Both paths reject the combination when the
prefix is one byte short of the limit. A declared length equal to the
kept limit is also rejected for a cut. The findings report the failed
read and the cut, judge F3, and leave findings that depend on the
missing descriptor data unjudged.

The WSL diagnostics build passed 696 collector checks, the C89
report-core tests and the address and undefined behavior sanitizer run.
The pinned platform build inputs and Open Watcom kit passed the DOS,
enhanced-mode, 9x and 16-bit compile-only checks.

## Quick save staging cleanup

The Open Watcom Win32 host suite ran the cleanup fixture on the build
host filesystem in both Reports locations. It removed a stale folder
containing two files and stale staged ZIPs. The final folder and ZIP,
the unrelated file, the impossible timestamp, the directory with a
ZIP staging suffix, the open ZIP and the other save's staging items
survived. A new staging folder was allocated beside the final folder.
The suite built the altered source with cleanup disabled and verified
that it failed the stale-item assertions.

The regular and early-client runs each passed 9437 checks. The output
cap run passed 48 checks. The RDCHMON WSL host suite passed, including
its six quick-save alterations. The NT and 9x RDCHMON and both settings
clients built and passed their import checks. There were no guest runs.
