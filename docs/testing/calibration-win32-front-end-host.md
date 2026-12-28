<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Win32 calibration front end host checks

Record 0013, S6 and roadmap task 8.19.

The WSL GCC run of `src/win32/calcli/test/build.sh` returned 0.
The session and store fixtures passed. The UI logic fixtures passed for
96, 120 and 144 DPI, pixel-to-unit round trips, rotation comparison,
keyboard mapping and calibration command-line parsing.

The resource wording check and the release draft-file fixture returned 0.
Changed text was checked for ASCII and repository line endings. The release
layout was checked for duplicate destinations. The TOUCHWIN adaptation row
was checked against the upstream file's SHA-256.

The Open Watcom build returned 0. RDCHCF32 passed its application
manifest check and imported 121 symbols from five allowed DLLs. RDCHCFN
had no manifest and imported 113 symbols from four DLLs, all present
in the NT 3.1 export lists. The store adapter independently passed its
26-symbol import check.

The Win32 report and client fixture run returned 0, with 8620 core
checks and 48 output-cap checks passing. ZIP interoperability and
streaming checks also passed.

The DPI results are coordinate fixtures. The Windows display,
elevation, live driver and Setup paths still need guest readings.
The Windows 95 Status path uses the gateway. Calibration writes on
that route still need an authoritative hosted RegistryPath for the
selected device.

The updated Win32 client was checked with the GCC C89 host suite under
WSL. It returned 0. Identity fixtures covered present, absent and
malformed hosted paths. The hosted store fixture checked the selected
registry key. Session fixtures checked End after a malformed Save success
and after Apply returned 6 or 7. The store fixtures covered acquiring a
snapshot gate without authorizing a backup restore.

Both Open Watcom commands returned 0. The client build passed its
manifest, NT 3.1 export and independent store import checks. The Win32
tests passed 8620 core and 48 output-cap checks, ZIP interoperability
and streaming, and the wording checks. The hosted path fixtures use a
hosted reply supplied by the test. Live hosted calibration still needs
a producer that supplies the path and a reading on the installed floor.

The Win32 client with canonical rechecks passed the WSL GCC C89
session, UI logic and store fixtures (exit 0). The added cases
exercise the 485-byte Identity capacity, a literal HKLM component in
the hosted path, End after malformed Save replies with a token, Esc
before authorization, rejection of a backup-only Apply, and refusal
to authorize a complete serial fit with no verified baud. The client
session core also compiled with Open Watcom's 16-bit DOS C compiler
using strict ANSI mode (exit 0). That was a compile check.

The Open Watcom client build and Win32 test command returned 0. The
build checked the manifest, NT 3.1 exports and 26 store imports. The
test command passed 8620 core and 48 output-cap checks, plus the ZIP
and wording checks. The CP932-specific privacy fixture requires a
host with that ANSI code page and was skipped on this host. No
installed Windows reading was taken.

The calibration host suite returned 0 with fixtures for flag-4
authorization of an applicable sealed canonical, changed bytes at the
same revision, a changed COM port baseline, and credential mismatch.
Windows 95 and NT registry adapter fixtures both exercised a supplied
hosted path and refusal when the path was absent. Session fixtures
checked End with an oversized Save reply and a display change observed
during the last key poll before Save. The Open Watcom strict ANSI
16-bit DOS compile of the session core returned 0.

The Win32 build and Win32 test command returned 0. The build checked the
manifest, the NT 3.1 exports and the store adapter imports. The Win32
test command passed 8620 core and 48 output-cap checks and the wording
check. The CP932-specific fixture was skipped on this host. These are
host readings.

The Win32 serial stream check from section 5.4 and its call to
cal_store_verify belong to the K7 serial link work. Until then the
client tells the user when verification is unavailable. Store kind 5
also gives an explicit refusal until the modern serial link is wired.

The Win32 calibration host suite returned 0. Fixed Identity replies
resolved the installed root on hosted NT. Hosted 95 resolved its root
from the kind 4 Identity extension. The store fixtures returned the key-conflict outcome on
snapshot and repair before authorization. The publication fixtures
covered Apply 0, 9, 6 and 7, target-only readback, peer failures, exit
codes before and after an attempt, and refusal of store kind 5.

The Open Watcom build returned 0 for RDCHCF32 and RDCHCFN. The manifest
check passed. RDCHCF32 had 123 imports from five allowed DLLs. RDCHCFN
had 115 imports from four DLLs checked against the NT 3.1 export lists.
The store import check passed with 26 imports. The Win32 report suite
returned 0 with 8620 core and 48 output-cap checks passing. The CP932
privacy fixture was skipped on this host. All four repository Python
checks returned 0. No guest readings were taken.

The WSL calibration host suite returned 0. Its UI fixture checked that
Settings input is disabled before calibration starts and enabled after
success, cancellation and failure. It also checked that input stays
disabled at an elevated child handoff. The fixture uses callbacks for
window state and command outcomes.

The Open Watcom client build returned 0 for RDCHCF32 and RDCHCFN.
The manifest, NT 3.1 exports and store adapter imports passed. The
Win32 test command returned 0, with 8620 core checks and 48 output-cap
checks passing. ZIP interoperability, streaming and wording checks
passed. The CP932 privacy fixture was skipped on this host. The four
repository Python checks returned 0 after the log-key inventory was
resealed. No guest readings were taken for the Settings message pump.

## Win32 Setup handoff fixtures

The calibration host suite returned 0 on WSL with GCC in C89 mode.
The parser fixtures exercised the two Setup forms, incompatible
options, invalid absolute paths and attempt bounds. The portable
census fixture exercised incomplete census, out-of-scope rows,
finger and pen on one binding, native and optional exclusions,
unverified serial, usable fits and saved publication outcomes.
The finish fixtures exercised stale attempts, duplicate receipt claims,
a torn Result falling back to Claim, restart and outcome folding.
The existing shared receipt fixture also returned 0 on WSL.

The offline migration fixtures used the fake Win32 store adapters.
They observed legacy registry and INI records becoming sealed, revision
selection across the registry pair, unchanged sealed input, refusal
of damaged records and preservation of unrelated INI content.
The readings are from host fixtures with fake adapters.

The XP serial leg uses a scripted MicroTouch feed on COM2. This reading
did not use a serial device model.


## Setup calibration handoff host fixtures

The host Setup PLAN and APPLY fixtures reported 290 and 14392 checks
with zero failures. APPLY used the NT 3.1 to 4.0 plan, alternating
progress stores and simulated power loss. It recovered a
verified installation from either a version 6 checkpoint or a version 7
finish checkpoint. Cuts before write and flush selected the earlier
checkpoint. A cut after the flush selected the new checkpoint on reopen.

The calibration client host fixture exercised a read-only Query, a
stale permit, a single-use Claim, an interrupted Run, an unclaimed
permit replaced on retry, Later, and a restart receipt across a change
of boot boundary. Separate fixtures exercised legacy configuration
conversion, existing sealed and damaged inputs, revision selection
and serial name, native view and owned-key enumeration. Serial
provisioning, Retained export and purge used fixture callbacks.

The launcher, live observer and Win32 admission helper were built.
The NT Setup and client command entries still need their validated
record binding, and the upgrade and removal entries still need the
store lifecycle binding. These readings cover host fixtures and
builds. No guest handoff was run.


## Setup calibration command and disposition wiring

The calibration host suite read a Query result with writes disabled,
refused a competing admission and stale attempt, and consumed a Claim
once. It checked ordinary first-use eligibility across Pending and
Complete dispositions. Fake registry operations checked the native
view, Retained readback failure and retry, and that backup removal
failure leaves the canonical value in place. The Setup PLAN fixture
checked Retained export before backup and canonical removal. APPLY
checked installed, retired and mismatched-control-set progress.

The client and monitor builds checked their NT 3.1 imports. Setup built
both entries in all three families and checked their import, manifest
and stack contracts. These are host fixture and build readings. The
NT 3.x/4.0 production boot witness remains unavailable, and the modern
Setup lane still supplies the owning inventory and calls the serial
registry adapter. The per-binding RDCTOUCH mode 0 reader remains a
driver follow-up. No guest handoff was run.

## Mirrored permits and scoped choices

The C89 calibration host fixtures rejected replay of an invalidated
attempt and selected one ready row for each offered finger/pen binding.
A live fit on either row suppressed the offer. The NT planner refused
to replace a conflicting Retained backup. The APPLY fixture checked
the two installed progress slots before permitting Run and refused an
out-of-generation disposition. The version 6 and power-cut fixtures
continued to exercise the existing record compatibility path.

The NT Setup compiler and image checks passed for all three families.
The RDCHMON image passed the NT 3.1 import check. No guest handoff was
run. Console admission, restart, and registry behavior on the legacy
operating systems remain unverified by these host readings.

## Setup finish checkpoint and Retained collision fixtures

The C89 calibration host suites passed. The store fixture interrupted
a mirrored fold after its first checkpoint and refused retirement
while the second write remained unavailable. On retry it retired both
receipts without launching another session. The census fixture returned
7 for known damage and 3 for unknown evidence. The conversion fixture
checked high-bit rotation and the missing DWORD sentinel alongside
signed clamping and reversed endpoints.

All three NT Setup builds passed the import and manifest checks for
both images. The Win32 clients and RDCHMON passed their import checks.
The Win32 test command passed the report, ZIP, wording, pipe and tray
fixtures. A separate wording check included Setup finish messages and
listed 382 strings. These readings are from host builds and fixtures.

The NT Setup host fixtures passed 297 PLAN and 14410 APPLY checks.
PLAN refused a conflicting Retained value at the Parameters root and
left its source intact, then verified removal on explicit purge.
APPLY rejected mismatched published selectors and a mismatched permit
boot witness. It also read the version 6 checkpoint and exercised cuts
around the version 7 progress writes.


## NT disposition and durable binding fixtures

The calibration session, UI logic and store suites passed under WSL GCC
in C89 mode. The hosted publication fixture checked a missing tuple, a
missing boot nonce, stale boot and saved revision fields, and both
deferred flag values. The finish fixture left an unwitnessed restart
pending, then checkpointed a witnessed restart and completed on a new
boot witness. The fake serial registry provisioned two bindings,
exported both, exercised cuts around the inventory and store writes,
purged one binding while retaining the other, and refused a foreign
destination.

The MSVC 6 host file fixture checked the public disposition ACL and
the denial of Interactive access to the private record. The APPLY
fixture checked exact version 7 decoding, full-list refusal before a
private write and two-producer promotion cuts. The separate version 6
fixture also passed. The primary PLAN and APPLY fixtures passed 297
and 14425 checks respectively. Both images for NT 3.x/4.0, NT x86 and
NT x64 passed the import and manifest checks. The Win32 client build
passed its import checks, and RDCHMON passed its NT 3.1 import check.
The Win32 tests passed 8621 report core checks, 48 output-cap checks,
and the ZIP, wording, restricted-token pipe and tray fixtures. All
four source check scripts passed.

These readings cover host fixtures and builds. No guest ran. Legacy
boot, console, registry behavior and the public first-use ACL on the
installed systems still require guest qualification. RDCTOUCH supplies
the producer signal and mode 0 reader. Modern Setup S5 supplies the
native registry lifecycle and installed image qualification.

## Setup hand-off on the 0.0.1.0 core

The MSVC 6 Setup host fixtures passed 64 argument, 298 PLAN, 15889 APPLY
and 26 calibration finish adapter checks.
The Setup runner exited 0 and rejected 71 PLAN, 79 provider and 50
APPLY mutations, plus three Apply lock composition mutations. The
provider reversal fixture checks independent continuation directly and
at the existing power cuts. The progress fixtures read the exact core-only version 8 layout and
the shorter historical version 6 and single-finish version 7 layouts.
They cover installed disposition and pending continuation, and reject
a current-size prefix stamped as a historical version and a damaged
historical CRC. Both slots with a valid CRC and the pre-merge version 8
length give REASON_RECORD. The version 8 finish-list fixtures exercise reservation,
checkpoint readback and head promotion after interrupted writes.
Separate fixtures reject fallback on foreign and zero versions.

The NT 4.0 HIDI path uses the
registry-backed Setup nonce without an event-log witness even when a
hosted driver nonce is present. It refused Run after the witness changed
or disappeared between the preliminary Load and admission, then completed
Run with the issuing nonce. The NT 5.x adapter deferred the head when
the witness could not be created, advanced to the queued serial
obligation and published serial first use. The adapter fixture rejected
four mutations covering witness selection, the admitted Run recheck,
queue advancement and publication.

The file port fixtures recover an interrupted initial nonce write and
refuse to replace a malformed value. A simulated reboot removes the
hardware-hive key while a trusted-looking copy at the old path remains.
The fixtures independently verify the creation owner, all three trustees,
masks and ACE flags, and exercise native-view access and the NT 5.x
protected DACL. They also refuse an absent witness, foreign owner,
writable Interactive ACE and inherited ACE. The fixtures rejected
mutations that omitted value initialization, fell back to the persistent
copy, or gave Interactive full control in construction and validation.
The family port fixtures include hosted scope only on NT 3.x/4.0.
The real Apply lock fixtures cover core refusal,
abandoned core ownership, admission refusal, store contention and
reverse release order. A power-cut fixture checks both calibration
values before source removal and after resumed Retained publication,
then restores both values on reinstall.

The client and finish fixtures distinguish failed process creation
from delayed Claim, preserve both Claimed and Result receipts during
unattended continuation, and defer a fresh Pending step to first use.
With no witness the interactive fixtures defer unclaimed Accepted heads
both before and after permit invalidation, and fold matching Claimed and
Result receipts. An exit 5 from Query leaves the head pending while the
witness is live and defers it if the witness disappears during Query.
Setup progress fixtures cover queue promotion and the serial first-use
publication decision with no core restart witness. The WSL store suite
rejects a mutant that drops the Pending-to-deferral step.
Run gives the Apply or repair instruction when the post-Claim census
finds an unpublished fit or damaged journal. Hosted publication
requires a sealed saved revision. Serial export after a provisioning
cut leaves an exactly absent source without a Retained reservation and
refuses conflicting source evidence.

Both Setup images for NT 3.x/4.0, NT x86 and NT x64 passed the NT 3.1
import and manifest checks. The calibration session, UI logic and store
suites passed under WSL GCC in C89 mode. The Win32 client and RDCHMON
builds passed their import checks. The Win32 suite passed 8621 report
core checks, 48 output-cap checks, and the ZIP, wording, serial mutex,
pipe security and tray fixtures. The log-key, name, settings, Setup
source and Win32 wording checks each exited 0. These were host readings
and builds.

## Hosted Windows 95 store gate

The WSL calcli host command exited 0. It printed "PASS calibration
client session tests", "calibration UI logic passed", "Calibration
store checks passed", "Rejected omitted Pending-to-deferral
transition" and "Rejected hosted 95 canonical publication without
flush".

The hosted 95 store fixture used a kind 4 path and the 9x mutex.
The attempted canonical write appeared in the fake registry cache.
The flush failed, commit returned unconfirmed and released the token
and gate, and Apply confirmation failed. Restarting the fake registry
recovered the empty durable store. A subsequent commit passed the
flush and exact readback checks. A Reset against that existing
binding also returned unconfirmed when the canonical publication flush
failed. The registry restart retained the earlier revision. The build
without the publication flush failed at the unconfirmed-commit and
unconfirmed-Reset assertions in separate runs.

First Save and first Reset each started without a binding child.
Reset used a live revision so it had a fit to clear. The entry flush
on the new canonical value failed before the first recovery query.
Each operation returned unconfirmed, made no token ready for Apply
and left no durable canonical value after a simulated registry
restart. The build without the recovery entry flush failed each
operation's unconfirmed-result assertion. The WSL suite exited 0.
These are host readings using a simulated registry.

The first Save and first Reset fixture substitutes its own key-creation
callback (`create_first_key` in `src/win32/calcli/test/tcalstore.c`) for
the client's `create_binding` in `src/win32/calcli/calmain.c`. The
production creation of the first binding key under the `Parameters`
parent is therefore not read by these host fixtures. The hosted 95
guest runs start with seeded records, so they do not read it either.

## Windows 95 calibration window class reuse

The Win32 host fixture supplied a fake RegisterClassA that returns
zero with GetLastError equal to zero on duplicate registration. It
checked refusal on initial registration failure, then opened and
closed the chooser and opened the capture window with the same class.
It also checked refusal on window creation failure and successful
retry. The altered build that registered on every open failed at the
capture-open assertion.

The WSL calibration client suite and the Win32 test command exited 0.
The Win32 suite passed 8621 report core and 48 output-cap checks. The
privacy fixture that requires ANSI code page 932 was skipped on this
host. The name, log-key and settings checks exited 0 after the
calibration window source seal was refreshed.

The Win32 build passed its manifest and import checks, and the RDCHMON
build passed its NT 3.1 import check. The base and fixed builds had
identical import lists, with 174 imports for RDCHCF32, 168 for RDCHCFN,
26 for the store adapter and 185 for RDCHMON. These are host build and
fixture readings.

## Win32 capture display geometry

The Win32 window fixture sent WM_DISPLAYCHANGE with a different colour
depth and the same width, height and rotation. The capture window left
its change flag clear and the session's UI check allowed capture to
continue. Separate width, height and rotation changes each set the
flag. Each was still reported after restoring the opening geometry
and sending another notification. Four separate altered builds
failed at the corresponding assertions for unconditional abort,
ignored width, ignored height and ignored rotation.

The WSL calibration client session, UI logic and store suites exited
zero. The Win32 test command exited zero with 8621 report core and
48 output-cap checks passed. The DBCS private name fixture was skipped
because the host ANSI code page was 1252. The name, log-key and
settings checks exited zero after refreshing the calibration window
source seal.

The Win32 client and RDCHMON builds passed their image checks. The
before and after static import lists matched exactly for RDCHCF32
(174), RDCHCFN (168), the store adapter (26) and RDCHMON (185).
These readings are from host builds and fixtures. No guest ran.

## Stale retry and display change during Save

The Win32 host retry fixture ran generation matching over a mocked
census of two rows, with a dummy handle. It accepted the original
device generation. It then simulated slot reuse: the census returned
the peer row and a new generation in the selected row's slot. The
retry reported disconnection and kept the original selection. No
control device was opened, so its lifetime was not exercised. The
altered build accepted the new generation and exited 1 at the selection
assertion.

The Win32 host Save fixture passed the display-change result from denied
authorization into transaction cleanup, with the store reporting
unavailable. Both store and session cleanup ran, and the transaction
returned CAL_FAIL with CAL_DISPLAY_CHANGED still available to the
caller. The altered build that reported store unavailable exited 1 at
the propagation assertion. The WSL client session fixture exercised
the notification at the Save authorization poll.

The Win32 build and test command and RDCHMON build exited 0. The Win32
test passed 8621 report core and 48 output-cap checks. The DBCS
private-name fixture requires ANSI code page 932 and was skipped.
Static import counts were 174 for RDCHCF32, 168 for RDCHCFN, 26 for the
store adapter and 185 for RDCHMON. No guest ran for these changes.

## Windows 95 display enumeration skip

The Win32 window fixture supplied a fake EnumDisplaySettingsA that
returns success with the width and height bits set and a size of 204
by 16033, with system metrics of 640 by 480. With Windows 95 version
information the capture window opened at 640 by 480 with rotation
unbound, made no enumeration call, stayed open after a WM_DISPLAYCHANGE
with the same size, and latched a change to 800 by 480. With Windows 98
version information the capture window took the enumerated 204 by
16033 size. The altered build that enumerates on Windows 95 failed at
the 640 by 480 assertion. The earlier class reuse and geometry change
fixtures and their altered builds gave the same results as before.

The WSL calibration client session, UI logic and store suites exited
0. The Win32 build and test command and the RDCHMON build exited 0. The
Win32 test passed 8621 report core and 48 output-cap checks. The DBCS
private-name fixture requires ANSI code page 932 and was skipped. The
name, log-key and settings checks exited 0 after the calibration window
source seal was refreshed. Static import counts were 174 for RDCHCF32,
168 for RDCHCFN, 26 for the store adapter and 185 for RDCHMON, the same
as before the change. These are host readings. No guest ran.

## Notified display size, prompt latch and DC size

The Win32 window fixture delivered WM_DISPLAYCHANGE carrying 800 by 480
and, separately, 640 by 600 while the fake display already showed the
recorded 640 by 480. Each latched the change. A notification carrying
640 by 480, and one carrying no size, left the flag clear. The sampled
width, height and rotation fixtures now send a notification carrying
the recorded size, so only the sampled value differs; each still
latched. Altered builds that ignore the notified width or the notified
height failed at the matching assertion, and the sampled-value altered
builds failed at theirs as before.

The same fixture held the start prompt and the retry prompt with no key
and queued a WM_DISPLAYCHANGE with a new size. Each prompt returned
cancel with the change latched, without reaching the fake wait limit.
The altered build without the prompt check reached the wait limit and
failed at the start prompt assertion. The calmain host fixture ran the
capture function with prompts that close on the latch, at the start
prompt and at the retry prompt. Capture returned CAL_FAIL with
CAL_DISPLAY_CHANGED, made no commit and closed the window once; the
message path for that result was not part of this fixture. A cancel
without the latch still returned CAL_CANCEL. The altered build that maps every cancel to
CAL_CANCELLED failed at the prompt assertion.

With Windows 98 version information the fake EnumDisplaySettingsA
returned success with the size bits, 204 by 16033 and an orientation of
1. The capture window opened at the 640 by 480 metric size with
rotation 90 and one enumeration call. The altered build that lets the
enumerated size override failed at that assertion. The Windows 95
fixture and its altered build gave the same results as before. The
fake screen DC returns none, so these fixtures read the system metrics
path.

The WSL calibration client session, UI logic and store suites exited
0. The Win32 build and test command and the RDCHMON build exited 0. The
Win32 test passed 8621 report core and 48 output-cap checks. The DBCS
private-name fixture requires ANSI code page 932 and was skipped. The
name, log-key and settings checks exited 0 after the calibration window
and calmain source seals were refreshed. Static import counts were 174
for RDCHCF32, 168 for RDCHCFN, 26 for the store adapter and 185 for
RDCHMON, the same as before the change. These are host readings. No
guest ran.

## Prompt display sampling, DC size and prompt modes

The Win32 window fixture held the start prompt and the retry prompt
with no key, changed the fake display width from 640 to 800 after the
window opened and delivered no WM_DISPLAYCHANGE. Each prompt returned
cancel with the change latched, without reaching the fake wait limit;
the capture function maps that latch to the display-changed result.
The altered build in which the prompts read only the latch failed at
the start prompt sampling assertion. The altered build that ignores
both the latch and the sample failed at the start prompt notification
assertion.

The same fixture answered the prompts with no display change: the start
prompt returned accept for Enter and cancel for Esc, and the retry
prompt returned retry for R and cancel for Esc, each with the flag
clear. Enter at the retry prompt was ignored, and the prompt stayed open
until the fake wait limit.

A WM_DISPLAYCHANGE carrying 0 by 600, and one carrying 800 by 0, each
latched the change on the nonzero dimension. The altered build that
ignores the notification when either dimension is zero failed at the 0
by 600 assertion.

A fake screen DC returned 1024 by 768, with system metrics of 640 by
480 and, under Windows 98 version information, an enumerated size of
204 by 16033. The capture window opened at 1024 by 768 after an
enumeration call, and a notification carrying 1024 by 768 left the flag
clear. The altered build that does not take the DC size failed at the
1024 by 768 assertion. The earlier window fixtures and their altered
builds gave the same results as before.

The calmain host fixture now checks the mode of each prompt the capture
function opens: the start prompt first, then the retry prompt. A cancel
at the start prompt, and the latch at the start prompt and at the retry
prompt, each opened the expected prompts. The altered build that opens
a start prompt for the retry failed at the prompt mode assertion. The
earlier calmain fixtures and their altered builds gave the same results
as before.

The WSL calibration client session, UI logic and store suites exited
0. The Win32 build and test command and the RDCHMON build exited 0. The
Win32 test passed 8621 report core and 48 output-cap checks. The DBCS
private-name fixture requires ANSI code page 932 and was skipped. The
name, log-key and settings checks exited 0 after the calibration window
source seal was refreshed. Static import counts were 174 for RDCHCF32,
168 for RDCHCFN, 26 for the store adapter and 185 for RDCHMON, the same
as before the change. These are host readings. No guest ran.
