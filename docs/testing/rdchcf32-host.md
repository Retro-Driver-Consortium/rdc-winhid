# RDCHCF32 host checks

Run from the repository root on a Windows build host. Set WATCOM and
NASM to the Open Watcom 2 and NASM kits, PLATFORMDIR to the pinned
platform checkout, and MSVC6DIR, NTDDKDIR and WINDDK71DIR to the legacy
NT and WDM build kits.

    src\win32\test\test.cmd baseline
    src\win32\test\test.cmd
    src\win32\build.cmd
    src\vxd\test\test.cmd
    src\dos\build.cmd
    src\dos\build-win.cmd
    src\vxd\build.cmd
    src\vxd\build-win.cmd
    src\nt\build.cmd all
    python -B src\nt\build_wdm.py all both
    python -B src\nt\test\hosttest.py

The Open Watcom host target builds the same C89 report, privacy, and ZIP
sources as the Win32 image, with the repository's rdchdiag codec.
The initial baseline linked unimplemented client entry points before the
core was written. It ran 69 checks, with 41 expected failures and exit
1. The failing cases covered CRC, stored ZIP, registry-name and text
privacy, refusal and snapshot decoding, base reservation plus file
naming, report order, flushing, one-copy log output, and redirected
standard output. Checks that rejected malformed input could already
pass when the baseline refused all inputs. Two later privacy checks
also failed against the first filter, for paths containing spaces and
a timestamp mistaken for an address. A further check failed when a
timestamp preceded a labelled private field. Repeating the baseline
with the final fixture set produced 42 failures out of 73 checks; the
Python ZIP reader also rejected the baseline archive.

| Follow-up | Fail-before | Passing C checks |
|---|---|---|
| Four-byte REG_BINARY settings (c4642b2). | 1 of 79 failed when the reader only accepted REG_DWORD. | 79 |
| Snapshot settings names and report log routing. | 3 of 82 failed with the fixed settings name and no portable log route. After the fix, routing a second part to the log failed the log and footer checks. | 82 |
| Privacy filtering and live 9x hardware key matching. | The old filter failed 4 of 86 checks. A matcher with no live key lookup failed 2 of 89 checks. | 89 |

The follow-up passed 89 C checks, five ZIP checks, the static VxD
open check and three subsystem-version checks. The import check still
reported 78 imports from five modules. The staged rig passed all 13 dry
runs. The dry runs validated inputs and did not boot a guest.

The original run passed 73 C checks and five Python ZIP interoperability
checks. The latter independently read both members, verified method 0,
checked payload bytes including an empty member and checked CRCs.

The Win32 build produced out/win32/RDCHCF32.EXE. Its PE header identifies
an x86 GUI image with subsystem version 3.10. The import check listed
78 imports from five modules (KERNEL32, USER32, GDI32, COMDLG32 and
ADVAPI32). The image uses a raw Win32 entry point and no CRT.

The VxD host suite passed. Numeric results were 101 host, 244 DOS event
ring, 69 DOS loader, 1041 VxD lifecycle, 162 Have Disk, 21 control
numbers, 349 RDCHID lifecycle, 16 Windows 3.x poll recovery, 29 core
I2C and 28 installer checks. The Win16 wheel route, I2C module and INF
checks passed as well. The external snapshot header comparison was
skipped because no snapshot header was supplied.

The DOS move-check, Win16 helpers, RDCHID, RDCMOU and RDCWHL builds
passed. The eight move-check release-boundary files (DO-NOT-SHIP.TXT,
PLAT.386, PLAT.VXD, PLATCORE.BIN, PLATDRV.SYS, PLATMO12.DRV,
PLATMOU.DRV and PLATWHL.EXE) each matched the SHA-256 inventory recorded
before this slice. The legacy NT build passed for three images. The WDM
build passed for the same three images on x86 and amd64. The NT host
suite also completed with exit 0, including RDCTOUCH x86 and amd64
builds and the stubbed kernel lifecycle suite.

This was a host-only reading. The Windows window, device transport,
registry reads on the supported Windows versions and guest output
have no runtime reading here. The 9x Win32 Setup adapter and the
per-system menu or Program Manager registration are pending with Setup.
The report reads RDCHSETUP.LOG beside the program if present. Setup's
choice of log filename, saved NT Start values, and detection of the
resident DOS USB driver still need an integration reading or an
interface from their owners. The snapshot decoder covers the existing
PS/2 and SMBus typed blocks. The current driver provides no I2C HID
descriptor, feature report or controller snapshot blocks to decode.

## Live 9x inventory, settings and stored ZIP members

| Check | Fail-before | Passing run |
|---|---|---|
| Mocked 9x registry | 4 of 99 C checks failed. DevLoader came from the Enum instance, and three live registry failures appeared as absence. | 99 C checks passed. DevLoader came from the class software key. An absent live node and failures opening HKEY_DYN_DATA, enumerating it or opening a child were distinguished. |
| Settings name allowlist | 2 of 108 C checks failed. ApiTokenBackup and TouchRotationBackup passed the old filter. | 108 C checks passed. Both values were withheld and known names still passed. |
| Streaming ZIP local headers | zipfile passed all five checks, but the sequential parser rejected bit 3 on the first stored member. | 109 C checks, five zipfile checks and two streaming members passed, including an empty member. The writer also rejected data changed between passes. |

The final Win32 build passed the subsystem and imports checks. RDCHCF32
is an x86 GUI image with subsystem version 3.10 and 78 imports from five
modules. The registry and archive results are host readings.

## Unreadable live hardware key and settings export names

The new Windows registry and settings fixtures ran against the previous
client code. In 110 C checks, 107 passed and three failed. A failed
HardWareKey read yielded status and problem fields of none. Both
ApiTokenBackup and TouchRotationBackup were printed with withheld
values.

The final host run passed 111 C checks. A failed hardware key read
reported status and problem as unavailable, and the allowlist suppressed
both unapproved names and still printed the approved names. An empty
start head and ring produced explicit results. Five ZIP interoperability
checks, two streaming members, the static VxD open check and three
subsystem checks passed. The Win32 build passed its import check with
78 imports from five modules.

## Report wording, log privacy and optional readings

| Item | Fail-before | Passing run |
|---|---|---|
| RDCHCF32 wording | The checker found 263 unlisted strings out of 309 in the original sources. | All 312 strings in the final sources were listed in record 0007, section 12, or covered by record 0006, section 12. The title, Devices and menu wording are marked approved. |
| Log privacy | A PLATPS line exposed the Windows folder in both the start head and ring. | Both buffers used the report privacy filter. The sample kept its ACPI path, hexadecimal bytes and four-part version. |
| Drive-root launches | The program-folder replacement exposed the remainder of a quoted path starting at a drive root. | Both quoted and unquoted drive-root paths produced the generic path marker. |
| Optional setup log and 9x coexistence | Five C checks failed. An absent setup log and successful profile reads were marked incomplete, and profile read errors and truncation had no explicit result. The two focused judge tests produced three assertion failures with the previous judge. | A missing setup log reported `No setup log.`. Successful profile reads completed the section, including when the entries were absent. Access denial and truncation still made their sections incomplete. The DOS USB presence line reported the client's read limitation. |

The fail-before C run used the original rendering and readers with
the final fixtures in a scratch tree. The older log renderer accepted
the new privacy argument without using it, so the same fixtures linked
for both runs. The original renderer and readers passed 113 of 120 C checks.

The final `src/win32/test/test.cmd` run passed all 120 C checks,
five ZIP interoperability checks, two streaming ZIP member checks, the
static VxD open check, three subsystem checks and the wording check.
`src/win32/build.cmd` built the x86 GUI image with subsystem version
3.10 and passed its import check with 79 imports from five modules.
`python -B tests/guests/rdchid-readings/test_judge.py` passed all 31
tests. These are host and mocked Win32 readings.

## Coexistence on 95, 98 and Me

RDCHCF32 does not yet read whether rdc-usb-dos's driver is present,
which record 0006, 6.3 puts in the coexistence state. The 9x section
therefore stays incomplete, and a report from 95, 98 or Me ends with
`Incomplete: Coexistence` and exit code 3. A SYSTEM.INI section or key
that does not exist is read as absent, not as a failed read. With the
tightened mocked-profile checks and the earlier code, 3 of 121 C checks
failed: the section counted as complete, and a missing entry read as a
failed read. With the fix all 121 passed, along with the ZIP, open,
subsystem and wording checks. The judge requires the incomplete
section on 9x. Its new check fails against the earlier judge, and all
32 judge tests pass.

## Network field privacy and guest evidence

| Host check | Fail-before | Passing run |
|---|---|---|
| Copied diagnostics in `test_copied_diagnostics` | The original filter kept the proxy endpoint and exposed proxy, account and machine fields. There were 707 passing and 53 failing C checks. | The expanded filter withheld the proxy, DNS and other private fields, including public URLs in URL fields. All 760 C checks passed. |
| Saved configuration window in `test_rejudge_requires_guest_window_title_with_original_png` and `test_rejudge_requires_a_readable_window_png` | A runner-written title passed without a guest reading. Undersized, single-colour and undecodable pictures passed with matching digests. | The judge compared the title and window state from COM1. A validated picture without the guest line gave NEEDS-PERSON for the window check. Missing, altered, undersized, single-colour and undecodable pictures failed. |
| Mouse binding in `test_mouse_bindings_match_stager_inf_and_driver` | BIOS and ISAPNP were rejected, and unlisted PNP0F IDs passed under ROOT and ACPI. | The judge accepted the seven PS/2 mouse IDs under ROOT, ACPI, BIOS and ISAPNP. The fixture compared the judge, stager, INF and VxD ID lists. |

Open Watcom 2 built the Win32 GUI image and its import check reported
87 imports from five modules. The ZIP checks passed with five
interoperability checks and two streaming members. All 196 judge tests
passed. The window and bindings results are host fixture readings.

## Device report and snapshot export

The Win32 host suite passed 6027 checks. The full report matched
`src/win32/test/golden/report-full.txt` byte for byte. The fixture read
the P14s and CF-F3 USB touch devices, an I2C screen, an RMI4 SMBus pad
with F03 TrackPoint, an ALPS v2 PS/2 pad, and the LEN2068, SMBus
controller and 2Ch probe entries. The P14s findings gave 116 bytes over
a 64-byte endpoint and a 128-byte, two-packet read. A header-only
snapshot was retried once and kept as incomplete. Shuffled enumeration
preserved every byte. Renumbering changed only the printed indexes.

The sidecar check compared decoded device text with its report
section and checked that the raw export cleared calibration metadata
and excluded keyboard activity. The refusal fixtures read the device
driver key after a simulated unload, read the I2C diagnostics key,
and preferred the matching live capture. Calibration reads detected
a second concurrent change. File fixtures checked the ImagePath forms,
their hashes, the build mismatch note, native open with redirection
disabled, the read after redirection was restored, and the unreadable
result when Disable failed.

The earlier host run recorded the report part-order failure. The
resumed run reproduced failures in the stale golden comparison and
showed that status rows had no decoded labels, that changed device
indexes reordered evidence, and that the NT source log was rejected.
The earlier client image failed the manifest check. The rebuilt image
passed the manifest and Build resource checks and kept 88 imports
from five modules. The ZIP checks passed with five interoperability
checks and two streaming members. The diagnostic host suite passed
696 checks, the report core passed, and the DOS, enhanced-mode, 9x
and 16-bit compile checks passed. The provider-name, settings and
log privacy checks passed.

These are host fixture and build readings. The HID class and other
USB sections show their headings and unavailability pending their
readers.

## R1b report and snapshot follow-up

The initial regression fixtures ran against e3c4e87f before the fixes.
The run produced 6272 passes and 23 failures. A scratch copy of that
head with the expanded fixtures produced 6443 passes and 36 failures.
The expanded run also includes the changed golden and revised wording
checks. The following readings identify the failed cases by finding.

| Finding | Reading on e3c4e87f | Passing reading |
|---|---|---|
| 1 | Level-2 SMBus report bytes entered the decoded report and raw sidecar, and packet lines entered the ordinary log output. | Ordinary exports withheld packet blocks and lines and retained the warning. Explicit-mode fixtures still accepted qualified PS/2, SMBus and HID data. |
| 2 | A typed identity and a nested refusal let a Windows instance suffix through. A model ID accepted bytes after its terminator. | The typed and nested validation rejected those bytes before output. The golden uses four-character namespace segments. |
| 3 | The inventory rendered an interrupted Read ID exchange as 1C F0. | The report gave the keyboard identity as not read. |
| 4 | A sole store record was compared with the sole live fit. A valid backup could also be compared after canonical damage. | Both fixtures showed Comparison not available. The report snapshot carries no binding identity. |
| 5 | The calibration part omitted the hosted store's read limit on 95 and NT 4.0. | That run reported not read on this system for hosted RDCTOUCH. Later readings below cover the hosted store census. |
| 6 | An older I2C refusal could claim the later capture. A persisted record suppressed live diagnostics for the source. Same-model USB captures could be paired with the wrong registry key, and an orphan lacked a label. | Successive attempts kept their own event data. The two USB captures stayed with their owning keys, and the ambiguous live capture was labeled. |
| 7 | Reserved evidence index FFFFFFFFh reached Get snapshot on a bit-11-only endpoint. | The evidence reader and request guard blocked the call. |
| 8 | Empty, wholly rejected and level-3 extended answers reached the raw sidecar visitor. | All three left the detail incomplete and produced no raw answer for export. |
| 9 | The Devices list ordered same-VID/PID USB fixtures by index before reading their interface. | The report and sidecars used the interface order. The shuffled same-address I2C tie used controller PCI location. USB port paths are assigned to R4. |
| 10 | A failed redirection restore let image processing continue. The XP x64 fixture lacked the native version and Build. | Failed restoration stopped the report path, and successful restoration let the same open image supply the hash and metadata. |
| 11 | The path fixtures failed for windir expansion, another Windows-relative path, an embedded NUL, a remote drive and a private basename. | Valid local files were read, and the other values gave the unreadable marker without printing the path or private name. |
| 12 | The helper listing omitted file version and Build, and the 9x driver path accepted a hash with a failed version read. | The image listing rendered both fields when readable and marked unreadable metadata incomplete. |
| 13 | The status reader accepted reason bit 8. | It rejected the row and kept caller activity masking. |
| 14 | A part that exhausted the full report budget left too little space for the next part's fixture text. The reduced descriptor and device cap fixtures already passed on the earlier head. | The full-budget fixture kept the next part and named the incomplete part. The sidecar run reduced the descriptor and device limits to 3072 and 4096 bytes to force both boundaries through the Win32 writers. It verified cut markers, an incomplete result and the sections that follow. |

The final Win32 run passed 6540 checks and the reduced-limit run passed
47 checks. Five ZIP interoperability checks and both streaming members
passed. The CP932 private-name fixture was skipped because this host
used another ANSI code page. The Win32 build checked the manifest and
Build resource and kept 88 imports across five modules. The diagnostic
suite passed 696 checks, both report core runs, and the DOS,
enhanced-mode, 9x and 16-bit compile checks. The provider-name, settings
and log privacy checks passed. These are host readings. No guest job
was submitted.

## USB configuration flags

The Open Watcom Win32 build passed the manifest and Build resource
checks and reported 88 imports across five modules. The Win32 host
suite passed 6540 checks, including a byte-for-byte match with the
full-report golden. The reduced-limit run passed 47 checks. The
provider-name, settings and log privacy checks passed.


## Device report follow-up at 8797d62c

The unchanged 8797d62c implementation with the new Win32 fixtures
produced 6846 passes and 23 failures. The diagnostic fixture also
failed because the reader discarded the 92-byte calibration block.
The readings below identify the baseline cases and the corrected
behavior. The USB comparison fixture provides no instance evidence
in the live ABI. The I2C same-owner and different-controller record
fixtures already passed on the baseline.

| Finding | Baseline reading | Passing reading |
|---|---|---|
| 1 | Live and saved refusals rendered wire bytes, including private text, unused evidence slots and a saved extension. | The report renders allowed decoded fields and approved reason text. The full-report golden omits the wire dumps. |
| 2 | The calibration section gave no device-specific comparison for matching or differing revisions, a missing binding or two matches. The diagnostic reader discarded the extended block. | A single matching binding compares against the canonical revision. Missing, ambiguous and older records give Comparison not available. The extended raw block survives with its private check, revision and CRC cleared. |
| 3 | The baseline report did not locate hosted calibration stores on 95 or NT 4.0. | This follow-up reproduced the baseline reading. Later readings below cover the hosted store census. The calibration client resolves the installed root from the kind 4 Identity extension on both hosted routes (see [Win32 calibration host readings](calibration-win32-front-end-host.md)). |
| 4 | A valid canonical hid a denied backup read, a bad seal and a valid seal with invalid fit data. | The independent backup outcomes mark the part incomplete and distinguish the seal CRC failure, invalid calibration and unreadable data. |
| 5 | A lone stale same-model USB key could claim the live capture. A matching public USB identity let the live capture replace the persisted one. | Registry captures stay with their owning keys. A live USB capture without an instance discriminator stays independent. A live I2C refusal can coalesce with a unique identical event for the same path and controller. An I2C capture without controller evidence stays independent. |
| 6 | A denied class-driver key was silently skipped. | The refusal section is incomplete and keeps the key name private. |
| 7 | Standalone 9x Save Snapshot omitted the touch endpoint beside a legacy VxD. | The common collector includes both sources and keeps a text sidecar for an incomplete device. |
| 8 | A USB reply containing PS/2 state could be serialized and both save routes wrote a raw sidecar. | The shared export boundary rejects the mixed reply. Save Snapshot and Quick save retain its text sidecar and still save the valid neighboring device. |
| 9 | The renamed local service image was skipped. | The configured file supplies the hash. The report uses the fixed public label and withholds the configured basename and path. |
| 10 | Class enumeration hashed the stale image when its class entry came first. | The live hardware node supplies the associated class driver key in both class enumeration orders. |
| 11 | The 32-bit fixture used pathname metadata for a different image. | The hashed PE handle supplies version and Build on 32-bit and WOW64. Legacy version lookup runs while the hashed handle still denies writes and deletes. |
| 12 | Equal hardware IDs and location descriptions ignored the ACPI path. The cap discarded a row that should have sorted first. | Both shuffled runs use the public ACPI path. A late earlier row survives the cap, and truncation marks the sorted prefix. |

The Win32 build passed the manifest, Build resource and import checks.
The client has 88 imports across five modules. The Win32 host suite
passed 6849 checks and the reduced-limit suite passed 47. ZIP
interoperability passed five checks and streaming passed two members.
The CP932 fixture skipped on this host. The diagnostic suite passed 696
checks, both report core runs, and the DOS, enhanced-mode, 9x and 16-bit
compile checks. The provider-name, settings and log privacy checks
passed. No guest job was submitted.

## Device report follow-up at f8a33a63

The unchanged f8a33a63 implementation ran with the new Win32 regression
fixtures before the fixes. It recorded 6914 passes and 23 failures.
The table gives the failing readings and the corrected outcomes.

| Finding | Failing reading on f8a33a63 | Passing reading |
|---|---|---|
| 1 | Three failures. Redirected stdout, a named /log file and the log viewer's Save included packet lines when the driver was already at level 2. | All three use ordinary export filtering and omit the seeded packet line. |
| 2 | Five failures. The exporter cleared three nonzero store states. The client added a line for state 1 and missed the difference for state 2. | The 92-byte block preserves states 0 through 3 and clears revision and record CRC in the save. The 88-byte block reads as unknown. The report adds no line for state 1 and uses the producer's result for the other states. The typed reader rejects an out-of-range state. |
| 3 | Two failures. The current VxD I2C capture was unmatched, and the RDCHIDI saved and live captures stayed separate for the same event. | The VxD capture follows its refusal. The RDCHIDI fixture renders the live capture once under the shared refusal, with the live capture's distinct ACPI state. The golden shows a saved RDCHIDI capture under its owning refusal. Ambiguous USB captures stay independent. |
| 4 | Two failures. The readable RDCTSER census had no owner scope beside hosted RDCTOUCH, and an unreadable same-kind service had no separate outcome. | Each owner and store kind reports its own health. Hosted RDCTOUCH stays unavailable beside the readable RDCTSER census. A denied RDCHIDI census identifies that owner and the RDCTSER census still renders its valid canonical record. |
| 5 | Three failures. Both class enumeration orders could select the wrong VxD image, and a stale class key masked SYSTEM.INI. | The live hardware-to-class association identifies the active DevLoader image in both orders. The SYSTEM.INI fixture uses its registered image. |
| 6 | Two failures. System omitted the touch level on 98 and used the configured NT level in place of the running touch level. | System uses header-only live reads and identifies configured and unreadable levels. The 98 fixture shows RDCHID at 1 and RDCTOUCH at 2. The NT touch fixture shows live level 2 despite configured level 1. |
| 7 | Two failures. A valid seal with invalid fit terms and a denied canonical read both rendered CRC not valid. | The seal outcome is independent of fit validity and local to canonical or backup. The report showed a valid canonical CRC for the invalid fit and an unreadable CRC for the denied read, with no numeric CRC. |
| 8 | Four failures. The raw header retained level 2, the text gave no ordinary export policy, and the producer's drop-25 indication disappeared. | Ordinary raw saves advertise level 1 and omit eligible level-2 reports. Text identifies the ordinary policy, and both sidecars retain the producer's drop-25 indication when present. |

The Open Watcom Win32 host run passed 6965 checks and the reduced-limit
run passed 48. ZIP interoperability passed five checks and ZIP streaming
passed two members. The CP932 private-name fixture skipped on this
host's ANSI code page. The Win32 build passed the manifest and Build
resource checks and retained 88 imports across five modules. The
diagnostic suite passed 696 checks, both report core runs (including the
sanitizer build), and the DOS, enhanced-mode, 9x and 16-bit compile
checks using the pinned platform checkout. The store suite passed CRC,
fake store, INI format and writer gate, receipt, recovery with durable
cuts, store I/O, and registry recovery, gating and publication.
Provider-name, settings and log privacy checks passed. No guest jobs ran.

## Hosted touch stores and native image metadata

Tests added before the implementation ran against d4714f5b. Five
Win32 assertions failed: the Windows 98 bare INF image name, the
XP x64 platform version with hashing disabled, the NT and Windows 95
hosted store locations, and the zero-byte refusal capture. The diagnostic
host suite also failed when the 92-byte calibration block accepted a
nonzero revision. The store seal outcome fixtures passed on that head.

| Area | Host observations |
|---|---|
| Images | The 98 fixture resolves the bare name into SYSTEM32\DRIVERS. The 95 fixture exercises both that path and the SYSTEM fallback. StaticVxD wins over the other registrations. Ambiguous paths and unrelated devnodes cannot select a touch image. XP x64 reads version metadata through the native handle when hashing is disabled. Malformed image paths, malformed PE version resources and an unknown drive type are rejected. The legacy VxD resource fixture also reads its version from the opened handle. |
| Hosted calibration | The NT 4.0 fixture reads the WDMHOST store. The 95 fixture reads both live candidates. Neither exposes its private binding name. The modern serial store and its binding use the native view. |
| Calibration format and presentation | The 92-byte layout rejects either nonzero private word. The 88-byte fixture keeps its first term separate from its unknown store state. The fixtures distinguish frame damage, checksum damage, record damage, wrong registry type and read denial. They accept an unsealed canonical record, reject an unsealed backup and label a fit shown from a valid backup. The comparison uses the same device number as the heading. |
| Refused starts | The client treats an empty capture as absent. Fixtures cover ambiguous owners, stale records, mismatched detail or uptime, unknown controller location, mismatched saved USB captures and unassociated live USB captures. |
| Export | The diagnostic and Win32 fixtures cover scrubbing non-ID keyboard bytes, clearing stale ordinary flags, and rejecting identity flags, short ACPI ids, malformed path segments and invalid inventory paths. The ordinary save identifies its packet policy. |
| Failure handling | Failed WOW64 restoration deletes a partial CREATE_NEW report before exit. An oversized NT inventory row emits the cut marker and leaves later rows available. Seal outcome tests distinguish the core classifier results and compilation checks its client constants. |

The mutation rerun used scratch copies. All 71 distinct mutations were
killed. M40/M71 is one mutation. For M16 the negative case bypasses the
hosted route that superseded the earlier store limit.

| Suites that killed the mutation | IDs |
|---|---|
| Win32 | M01-M30, M32-M33, M35, M43-M70, M72 |
| Win32 and diagnostic | M31, M34, M37-M39, M40/M71 |
| Diagnostic | M36 |
| Win32 and store | M41-M42 |

The Win32 build passed its import check (88 imports across five modules).
The Win32 host suite passed 8305 checks and the reduced-limit run passed
48 checks. The diagnostic host suite passed 696 checks, both report
core runs and the DOS, enhanced-mode, 9x and 16-bit compile checks with
the pinned platform checkout. The store host suite passed CRC, fake
store, INI, receipts, recovery, store I/O and registry store checks.
The name, settings and log-key checks passed. These are host readings
and compile checks.

## Device report confirm follow-up at aee86041

The new Win32 fixtures ran against the unchanged aee86041 client.
The core run recorded 8438 passes and one failure. The NT inventory
cut note appeared before the sorted rows, so the new position assertion
failed. The other new cases passed on that head.

| Item | Host observation |
|---|---|
| L-a | The version reader rejects an LE resource that extends beyond its declared resource extent, an empty extent, and a missing ordinal marker in either the type or the name. The valid resource still supplies the file version. |
| L-b | The shared diagnostic and Win32 export fixture rejects the five-character ACPI ID A1234. |
| L-c | A 92-byte mode 4 block 22 reports eight distinct 16-bit bounds in order and the 32-bit fit flags under Calibration in force. |
| L-d | Two live Windows 95 devnodes can name the same hosted calibration class key. The client opens that store once and prints one census. The separate-class fixture still prints two censuses. |
| L-e | The NT inventory keeps the later rows and writes Cut at the size limit. after the sorted rows. The inventory still reports the part as incomplete. |
| Wording | The Win32 golden records the named descriptor block, Report ID labels and plural calibration comparison. The diagnostic report tests check the shared cut note and both named blocks. The Win32 string check passed. |

The Win32 build passed its manifest, Build resource and import checks
with 88 imports across five modules. The Win32 host suite passed 8439
core checks, 48 reduced-limit checks, five ZIP interoperability checks
and two ZIP streaming member checks. The diagnostic suite passed 696
checks, both report core runs, and the DOS, enhanced-mode, 9x and
16-bit compile checks with the pinned platform checkout. The name,
settings and log-key checks passed. These are host and compile readings.
