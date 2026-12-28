<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT Setup host checks

S4a covers record 0011 section 7.6 for the three legacy SYS images in
the nt3-4 folder. The host fixtures use synthetic inventories for
NT 3.1, 3.5, 3.51 and 4.0. They exercise the pure planner, authorization
gate, filtered plan projection and fake ports.

## S4a PLAN readings

| Command or reading | Result |
|---|---|
| Initial C fixtures against a scratch no-op planner | 55 checks, 37 failures before implementation |
| python -I src/nt/setup/test/run.py | 101 checks passed on the Windows host with the installed MSVC 6.0 kit |
| REGINI and REG parity in the same run | 125 Parameters defaults matched both manual routes |
| Single-edit mutation builds and runs | All 12 compiled and were rejected by fixture assertions |
| python -B scripts/check_names.py | Exit 0 |
| python -B scripts/check_settings.py | Exit 0 |
| python -B scripts/check_log_keys.py | Exit 0 |

The log check's general C and header scan includes setupcore.h and
setupplan.c. It excludes test directories. The new files do not enter
the input-path inventory. The planner generates typed events without
registry payloads, backup names, private identities, input bytes or OS
error text. The fixtures changed private fields and observed identical
shareable events.

| Mutation | Failing checks |
|---|---:|
| Reverse the stock switch write order | 2 |
| Discard the inverse | 8 |
| Skip the handback restart boundary | 5 |
| Authorize a preview | 1 |
| Admit the wrong architecture | 1 |
| Admit a stale decision | 1 |
| Skip separate takeover consent | 1 |
| Accept a record from another Windows root | 1 |
| Overwrite edited settings | 1 |
| Leave Diagnostics behind | 1 |
| Replace the first original with the pre-step state | 4 |
| Allow a held platform port switch | 1 |

The planner describes writes in preview and the authorization gate
refuses dispatch. Its sequential dependencies order SCM writes and
readback. Payload replacement keeps the per-run inverse distinct from
the first original. Shared or foreign data that would make service
retirement unsafe leaves a pending result and the removal entry. The
planner holds legacy platform-owned PS/2 ports and blocks unavailable
I2C work while allowing independent selected work when it qualifies.
Hosted USB and serial touch are outside this slice. Their selections
remain blocked by the legacy planner.

## S4b APPLY readings

The APPLY fixtures use PLAN for NT 3.51 stock PS/2 install, upgrade,
deselection, reinstall, and source-free removal. They exercise the same
port interface used by the transaction engine, against synthetic SCM,
registry, file, deferred-operation, shell and restart state. The PLAN
fixture matrix also covers NT 3.1, 3.5 and 4.0.

| Reading | Result |
|---|---|
| Initial APPLY fixtures against the scratch no-op | 36 checks, 27 failures before implementation |
| C89 host fixtures with the installed MSVC 6.0 kit | 101 PLAN and 4269 APPLY checks passed |
| Power loss at port boundaries | 2084 simulated power cuts |
| Single-edit mutation builds | All 12 PLAN and 16 APPLY mutants compiled and were rejected |
| python -B scripts/check_names.py | Exit 0 |
| python -B scripts/check_settings.py | Exit 0 |
| python -B scripts/check_log_keys.py | Exit 0 |

The sweep covered 618 cuts during install preparation and application,
57 during first publication and retirement, 55 during an immediate
upgrade, and 42 during deferred upgrade application. Removal covered
53 cuts before its restart and 680 after it. Recovery covered 66 cuts
before the reverse restart and 513 after it.

The fault sweep discards volatile state and the caller workspace before
inspection and recovery. It covers intent and checkpoint publication,
backup capture and flush, target write and readback, file data and
namespace flushes, generation data, both selectors and retirement.
Separate fixtures cover first-publication and upgrade tears, a corrupt
selector, damaged journal data, unavailable originals, failed target
readback and pending SCM deletion.

The install records are versioned, length-checked native x86 records.
CRC-32 detects damage. The committed generation has two independently
flushed selectors. Either valid selector can find the committed
generation after retirement. The journal holds immutable exact intents
and alternating progress records. Successful readback has the exact
intended image, with verified progress carried by the cursor. Local
port contracts cover custody and flushing of any out-of-line backup.
The initial identity is part of the journal before its registry write.

Interactive continuation is limited to the exact item recorded by the
port. The fixtures cover a foreign replacement of the item, an
unprivileged invocation and a mismatched operation or control set.
Unattended post-boot verification returns 4 when an input check is still
required. Failure can require a reverse restart, including a separately
queued inverse for a loaded image. Both backup tokens and test input
bytes stay outside the typed result projection.

## PLAN ownership and retirement

Run the standalone fixtures from the repository root with the local
MSVC 6.0 kit. Build products use the system temporary directory. Use
`--build-dir` to choose an existing parent directory without redirection.

    $env:MSVC6DIR = '<installed MSVC 6.0 kit>'
    python -IB src/nt/setup/test/run.py --plan-only

| Reading | Result |
|---|---|
| Initial regression fixtures against the previous PLAN | 115 checks, 13 failures |
| Standalone corrected PLAN on MSVC 6.0 | 231 checks passed |
| Full three-driver removal | 773 steps, including 375 exports and 375 Parameters removals |
| Reinstall of the retained three-driver settings | 375 restored Parameters values and 375 consumed exports |
| Manual route parity | 125 Parameters defaults and 12 compiled service and conditional class rows |
| Single-edit variants | 44 PLAN assertion variants and 9 compiled parity variants rejected |

The PLAN handoff initially exposed a verifier-signature mismatch in
the APPLY fake. The combined runner now builds both targets. The
standalone target still builds PLAN without the fake or any ports.

The capacity fixture starts with all 125 shipped defaults across the
three drivers. It edits them and adds owned calibration to reach 125
values for each driver. It uses the same 1024-step bound as the journal.
The parity fixtures compare Start, Type, ErrorControl, DisplayName,
Group, ImagePath and the complete dependency list. They check the
disabled staging payload against the enabled manual row with the
Start byte changed to 4, and compare the complete service inverses.
Both class keys use the manual values for the qualified OS rows. The
class fixtures compare exact inverses for an absent and a present
original and require the final class restore before handback boot.

| Initial failing cases | Failing checks |
|---|---:|
| NT 3.1 stock keyboard alongside I2C; generic I2C verification | 2 |
| Missing bus alone; active platform client admitted | 2 |
| Deferred image followed by premature ownership writes | 2 |
| Three-driver removal at the old capacity | 1 |
| Unsafe Diagnostics and handback on a known residual | 3 |
| Running Setup removed immediately | 1 |
| Shared retained setting consumed and used to seed | 1 |
| Unterminated value accepted | 1 |

The extended fixtures reject losing a user of an unchanged class
value, retaining a departed user, moving class restoration outside
the qualified boundary, and consuming an export without a readback
dependency. Mutants for those changes fail 4, 1 and 5 checks,
respectively. Shared retained use fails 7, unowned calibration
retirement fails 1 and unowned Diagnostics or foreign descendants
fail 3 and 1. Discarding verified handback fails 5 and admitting an
unverified handback fails 1. The fixture applies the explicit PLAN
inventory contract in memory to drive later plans. The APPLY fixture
publishes the shared membership changes across four transactions and
requires the last update to release the inventory entry.

The mixed transition fixtures check stock and I2C checks on the
same boot in both directions. Preview of pending work directs entry
to durable inspection. Standalone PLAN links without fake or system
ports. The privacy fixture renders the filtered step event before
and after injecting private data. Entry and worker output still
require their own end-to-end reading.

Group intents are qualified by exact per-operation declarations or
an explicitly qualified single-target route. A group outside the
bounded declaration or with unqualified partial effects is held.
The worker's final deferred intent needs an independently usable
continuation before retry-entry removal. The PLAN host run covers the
exact queued delete. The APPLY fixture flushes the queue, verifies
the independently registered continuation, restarts, and checks the
worker, queue, committed removal and backup reclamation.

## APPLY write sets and recovery

Run the combined suite with the installed local MSVC 6.0 kit.

    python -IB src/nt/setup/test/run.py

| Reading | Result |
|---|---|
| Previous APPLY with the verifier signature adapted to the shared header | 167 focused checks, 58 failures |
| Standalone PLAN | 231 checks passed |
| Combined PLAN and APPLY | 247 PLAN and 9024 APPLY checks passed |
| Interruption sweeps | 2167 cuts |
| Mutation runs | 53 PLAN and 20 APPLY variants rejected |
| Manual route parity | 125 Parameters defaults and 12 compiled service and conditional class rows |
| Repository checks | check_names.py, check_settings.py and check_log_keys.py exited 0 |

The baseline's signature adaptation made the old APPLY callable
through the new verifier shape. Its behavior was otherwise unchanged.
The initial baseline run reached 17 failures in 103 focused checks.
As the regression fixtures grew, rerunning them against that baseline
gave the following failures.

| Fixture | Baseline failures |
|---|---:|
| Admission and blocked-target projection | 1 |
| Install, upgrade and removal lifecycle | 4 |
| Reverse restart and per-step status | 2 |
| Bootstrap identity and missing namespace flush | 2 |
| Foreign trigger, retry and cancellation | 4 |
| Retained settings and Diagnostics | 4 |
| Partial and undeclared SCM effects | 5 |
| Boot after interrupted forward intent | 2 |
| Deferred worker retirement and queue flush | 7 |
| Saved-record and caller validation | 5 |
| Committed class membership | 7 |
| Boot after interrupted inverse scheduling | 2 |
| Deferred work split across boots | 3 |
| Torn first publication | 1 |
| Held SCM deletion and independent live state | 7 |
| Deferred replacement reversal | 2 |

The sweeps cover 635 first-install cuts, 55 upgrade cuts, 66 cuts
before the removal boot, 708 after it, 47 during deferred apply,
77 during reversal, 61 during publication and 518 after the reverse
boot. A cut discards volatile target and journal state. Each sweep
checks for a bootable input path at the interruption and checks the
durable target snapshots in both directions at the endpoint. The
committed inventory digest and each installed snapshot must match
that endpoint. A cut before the first intent can leave an unreferenced
prepared record. Inspection must give that record no recovery
authority.

Version 2 binds later checkpoints to the installation identity. An
identity already created during first-install bootstrap stays after
rollback so a subsequent transaction has a stable binding. An older
active record is held for recovery as an unknown format. Generation
and plan checksums cover their populated records, with fixed-size
storage and bounded counts checked before the checksums are used.

Reported pending SCM deletion and deferred worker removal retain
their forward direction. SCM configuration absence and SCM live
absence are verified independently. The worker's exact queue entry
uses the deferred backing-store flush, including the registry hive
when the queue is registry-backed. The fake can complete one queued
effect per boot, refuses immediate replacement of the loaded worker,
and reclaims the original backup when both durable selectors agree
and the committed inventory has released it.

The transaction records trigger creation and consumption separately.
A foreign continuation remains in place during manual retry or
recovery. Final worker removal requires an independent continuation
even when the caller will initiate the reboot. It reports pending
with the restart flag until the exact worker and queue entry are
verified after boot. When no qualified forward boot or input result can be
established for an interrupted boundary, recovery holds its journal
and originals. Reverse restart reports failure with the separate
restart flag. The target results carry the status of each reversed
step and project blocked reasons by target index.

Each APPLY mutation runs the full suite, including the interruption
sweeps, and must fail in its named fixture. The PLAN mutation and
compiled parity runs are separate parts of the same command.

| Additional APPLY mutation | Required fixture | Failing checks across the run |
|---|---|---:|
| Bypass every transaction barrier | durable_gates | 2 |
| Omit the immediate inverse owner guard | durable_gates | 1 |
| Use the forward check during reversal | early_boot | 766 |
| Ignore the selector's generation digest | record_validation | 1 |

## PLAN and APPLY owner transitions

MSVC 6.0 host fixtures cover record 0011 sections 7.1, 7.6 and 9.
The first PLAN run with the regression assertions against the prior
planner reported 243 checks and 10 failures. It reproduced the
competing-service and source holds, two edited-default assertions,
three Diagnostics assertions, and the missing I2C handoff record,
owner verification and stand-down ordering. Immediate retirement of
the loaded driver did not reproduce on the unmodified planner. That
behavior was a mutation the earlier tests admitted. A later regression
fixture isolated a service operation that erased already-restored
Diagnostics, with 1 failure in 256 checks before the collateral hold.

| Reintroduced behavior | Failing checks |
|---|---:|
| Skip independent effect handback | 2 |
| Trust the adapter's claimed first original for a related effect | 2 |
| Omit the I2C stand-down boundary | 1 |
| Claim I2C after stand-down without a durable platform original | 1 |
| Verify released I2C as RDC-owned | 1 |
| Delete the Diagnostics first original | 1 |
| Erase the restored Diagnostics through a later related write | 1 |
| Abort the plan for a component-specific install failure | 4 |
| Skip the shipped-default refresh for an edited setting | 5 |
| Collapse projected blocked reasons | 3 |
| Retire the loaded driver SYS immediately | 1 |

| APPLY regression in the focused run | Failing checks |
|---|---:|
| Skip the live agent inverse | 2 |
| Skip SMBus effective-owner readback | 4 |
| Skip I2C effective-owner readback | 8 |
| Reject the maximum-size plan at admission | 8 |

The combined group fixture commits a service side effect, updates that
effect on upgrade with a different adapter-supplied original and owner,
then restores it as a direct target during source-free uninstall. A
second case exercises an owned related effect that becomes a primary
setting write in the same transaction. The handback scan also covers
older inventory entries without the effect flag. Diagnostics retirement
compares the exact live subtree against the installed or original image.
It restores a saved subtree with a compatible service original and
holds the exact conflict otherwise.

A separately qualified I2C handoff supplies the saved platform Start and
the installed stand-down image. The inverse of a failed takeover returns
to that pre-run stand-down state. Uninstall disables RDCHIDI and boots
with both clients stood down before it restores plathidi. The inverse
boots through stand-down again before restoring RDCHIDI. SMBus and I2C
verify effective ownership or release by function. Timed confirmation
applies to I2C keyboard delivery. The host fake exercises successful
unattended non-keyboard verification and failed owner readback in the
handback direction, including both reverse I2C boundaries.

The edited-setting fixture publishes the refreshed shipped default
while retaining the previous verified installed snapshot. A second
upgrade preserves a later edit equal to the older shipped default.
The agent fixture cuts execution after the qualified running agent
stops and verifies that rollback restores its live state. The pending
plan encodes the qualified image and both process states. Active plans
use encoding version 3. The committed inventory, selector and progress
layouts remain at version 2. Earlier active plans require recovery
under their original encoding.

The capacity fixture dispatches a 1,024-step removal plan, reads the
durable plan after a simulated interruption, verifies its targets and
reloads the published removal generation. It retains 125 settings and
371 calibration values and then dispatches a 1,013-step reinstall
through the same journal. The reloaded reinstall generation owns all
three drivers and the restored calibration. The separate PLAN fixture
continues to exercise the three-driver 773-step removal.

The MSVC 6.0 host reading passed 272 PLAN and 9,081 APPLY checks and
rejected 64 PLAN and 24 APPLY mutations. The 125 Parameters defaults and 12 service and class rows matched
the manual routes. The names, settings and log-key checks passed.

## APPLY reboot and retirement

The permanent fault sweep reboots after each cut. The fake drops
volatile state, consumes durable deferred entries and selects the
effective input owner on boot. In skew states S1 and S3, stock input
serves. The sweep requires a closed journal and exact durable targets
and inventory at either endpoint. After verified handback it requires
the completed removal endpoint and checks that stock retains the ports.

With the new fixtures against the previous APPLY core, MSVC 6.0
reported 12,606 checks and 1,385 failures.

| Regression fixture | Failing checks on the previous core |
|---|---:|
| Unplanned boot after ownership intent, including failed input verification | 4 |
| First-install reboot-on-cut sweep | 28 |
| Reboot-on-cut sweep after verified handback | 1302 |
| Remaining reboot-on-cut sweeps | 38 |
| Forward-only cleanup through stale evidence and a refused write set | 3 |
| Pending SCM deletion requests restart and keeps a continuation | 1 |
| Consumed or failed append-only queue work with a foreign entry | 1 |
| Reboot after a half-written or missing FAT target | 2 |
| Torn first progress slot with and without a preexisting identity | 4 |
| Active journal and committed generation across Last Known Good | 2 |

The fake has separate SCM configuration and live state. Boot completes
held deletion. Deferred writes append to a shared list and carry a
separately staged source. A boot can consume an entry without applying
its effect. The fake exercises per-target flush failures, volatile
writes, lazy registry persistence and hive-wide flushes. Independent
admission, ownership and exact write-set refusals exercise the
revalidation, guard and qualification ports. File recovery requires
the fake's recorded replacement evidence for a torn intermediate.

With the old fake and updated core, the focused run failed 12 of
277 checks. Six were in the fake platform fixture, five in SCM
deletion and one at the FAT interruption. A separate pre-fix reading
of forward-only deferred retirement failed 1 of 12,026 checks when
a boot consumed the replacement entry without applying it.

The corrected MSVC 6.0 reading passed 272 PLAN and 12,027 APPLY checks
across 2,167 reboot-on-cut cases. The 125 Parameters defaults and 12
compiled service and class rows matched the manual routes. The names,
settings and log-key checks exited 0. The suite rejected all 64 PLAN
and 27 APPLY mutants. Omitting the second intent checkpoint failed
one check, omitting selector readback failed one check and omitting
generation readback failed two checks.

The fixed x86 sizes are 3,640 bytes per step, 3,875,220 bytes for a
saved plan, 6,468 bytes per progress slot, 651,560 bytes per generation
and 5,241,104 bytes for the workspace. Setup already writes the exact
plan once per transaction and journals progress in two small slots.
The full fixed-size plan and generation writes remain a storage and
I/O cost. The on-disk layouts were unchanged for these readings.

## Owed in adapter, entry and guest qualification

- Implement the real legacy ports and bind them to the running root,
  native view, identity, boot and control set. Qualify the machine-wide
  lock and Settings callers, exact SCM, registry, subtree, shell and
  deferred write sets, file metadata and backup integrity. Qualify the
  backing hive, file and volume flushes, independently writable
  selectors and backup retirement on the supported filesystems.
  Verify administrators and SYSTEM access on NTFS. FAT and HPFS rely
  on physical access control of the system drive.
- Qualify entry admission, parser, exact plan and recovery decision
  handoff, continuation and restart request handling, and filtered UI,
  console, worker and diagnostic output. Qualify Program Manager and
  Explorer logon items, pending SCM deletion, safe self-removal and
  installed removal without source media using Windows APIs.
- Run the legacy guest plan in record 0011 section 7.6.5. Verify stock
  PS/2 and its inverse with both input streams, class attachment and
  independent recovery boot. Exercise held platform ownership and the
  qualified I2C keyboard route, boot evidence, timed input checks,
  failure, same-boot retry, trigger consumption and actual deferred
  file completion. Section 7.6.4 also specifies hosted, serial and
  modern INF and x64 fixtures for their respective adapters.
- On NT 3.1 and on NT 3.5 to 4.0, read the legacy RDCHIDI upgrade,
  uninstall and failed-first-install inverse on FAT and NTFS through the
  immediate file route: the checked-handle unlink and no-replace rename,
  the descriptor round trip, and that no stage, proof or temporary
  remains after the plan closes. The host fixture covers FAT semantics only.

Q101 through Q103 are standing decisions for encoding, interrupted
apply and unattended verification. Q86, Q89, Q90 and Q100 are decided.
The host fixtures follow the recorded decisions for Startup, separate
takeover consent, qualified handback and retention. Q87 and Q88 affect hosted Setup. Q91 affects entry grammar
and result handoff. No guest jobs ran.

## Ordered ownership, decisions and recovery

The fixture for an early stock-disable cut initially failed on an
inverse write after an operational verifier error. The split-deferred
fixture initially failed on the missing restart flag. This reading was
282 focused APPLY checks with two failures. The targeted mutations
exercise those regressions, collateral stock Start writes, premature
shared Parameters retirement, verification and flushing of write-set
members, malformed inverse queue intent, takeover without later
consent, SCM hive flush failure and the file flush before unlink.

SMBus fixtures boot the exact intermediate state in both directions and
verify that neither owner serves there. A competing service appears
after staging a disabled SMBus service, and the fixture observes that
the new competing owner remains in place. The stock cases use the
qualified skew predicate in section 7.1. The Last Known Good fixture
selects a different control set with a divergent stock Start and checks
that the selection is not overwritten by recovery. The fake agent
exits at restart and starts from its durable logon registration and
image. The fake distinguishes pending timed verification, operational
failure and a definitive owner mismatch.

PLAN and APPLY fixtures check a payload changed after display, staged
image removal without a service, source-free handback with a
preexisting image, the last owner's Parameters inverse, later purge of
retained calibration and driver-authored Diagnostics after an observed
absence. The Diagnostics fixture supplies attribution through the fake
adapter. Program Manager tests supply an additional shell group and
check that it cannot be changed through the single-item trigger route.
Deferred queue retries retain their restart status, and unattended
SCM retries leave the interactive trigger absent.

Manual parity checks compare type and bytes for each emitted
Parameters write and shipped default on all four legacy OS rows.
A mutation changes only the initial DebugPort value. Another changes
only the INI dependency type. The service and class comparisons cover
12 compiled rows.

A separate regression comparison compiled the original C core against
the expanded fixtures and the current header. Two display-only symbols
absent from the original core had inert fixture stubs. That comparison
reported 7 failures in 266 standalone PLAN checks and 34 failures in
328 focused APPLY checks. The malformed record case used inspection
only. The original core already flushed a file before unlinking it.
The regression for that finding rejects a mutation that removes the
existing flush.

The full MSVC 6.0 host run passed 282 PLAN checks and 12,221 APPLY
checks, including 2,194 reboot-on-cut cases. It rejected 68 PLAN and
compiled parity mutations, the INI dependency-type mutation, and 39
APPLY mutations. The names, settings and log-key checks passed. The
C89 objects built with /Za and /Zl. PLAN had no undefined symbols.
APPLY used the existing compiler stack probe and calls into PLAN.

These historical readings used progress version 3 for step observations.

This is a host reading. The Windows adapters still owe qualification
of Diagnostics attribution, exact shell write sets, SCM and backing
hive semantics, deferred file durability and live ownership. No guest
jobs ran.

## Takeover consent, absent I2C service and reverse restarts

PLAN refuses an unattended takeover even when the decision supplies
the complete consent mask. APPLY accepts an unattended forward
continuation after interactive admission. The absent plathidi fixture
completes uninstall, drops its ownership entry and verifies released
I2C without setting the missing service's Start value. A present
plathidi still requires a stand-down boot before re-enabling it.

The SMBus fixture interrupts APPLY after RDCSMB is enabled and flushed,
before its boundary is armed. Recovery needs one restart to restore the
platform owner. The earlier core requested an extra restart. Progress
version 4 records the forward boot identity by boundary and whether
each range booted. The saved plan remains at version 3. The committed
generation and selectors remain at version 2.

The full MSVC 6.0 host run passed 286 PLAN and 12,294 APPLY checks,
including 2,194 reboot-on-cut cases. It rejected 70 PLAN and compiled
parity mutations, the INI dependency-type mutation, and 41 APPLY
mutations. The names, settings, log-key and text checks passed.

## Reverse boot evidence and progress versions

The SMBus sweep cuts power after each slot flush that publishes
reverse intent, before the first inverse. The intervening boot
loads neither owner. Recovery requests a reverse restart and
verifies the platform owner after that boot. A third cut lands after
the inverse hive flush has made platsmb Start=1 durable. The
intervening boot loads the restored platform owner and leaves RDCSMB
inactive. Recovery verifies that owner and finishes with restart=0.
The later SMBus range that never booted still needs no reverse restart.

Older-format journals were never released. Inspection, apply and
continuation refuse progress with a nonzero, non-current version
and a valid length and checksum with REASON_RECORD before writing.
The fixtures use 1,348-byte version 3 slots for both a completed
install and an active uninstall. Each case covers two old slots and
a mixed pair with a valid current slot. A slot with a missing or
zeroed version, mismatched length or bad checksum falls back to its
valid companion. The first-install reboot sweep also exercises a
shortened slot with its version bytes zeroed.

The host run passed 286 PLAN and 12,317 APPLY checks, including
2,199 reboot-on-cut cases. With the earlier core, five assertions
failed on mixed versions and one on the extra restart after the
inverse hive flush. Keeping the cut-state reset in the deferred
queue hook failed the fixture initialization assertion.

## S4c NT Setup adapter readings

1. The focused host fixtures use synthetic inventory, mocked Win32
   registry, SCM, file, shell and input observations, and simulated
   boots. The four legacy OS rows are fixture inputs. The guest gates
   in record 0011 section 7.6.7 remain open.

| Fixture | Observed cases | Saved result |
|---|---|---|
| `tfacts` and `trealapply` | Typed facts, PS/2 install and handback across simulated boots, grouped SCM collateral state and inverse, refusal of foreign partial effects, and agent stop. README.TXT updates immediately on all rows. The driver upgrade is immediate on the NT 3.1 row and deferred on the 3.5, 3.51 and 4.0 rows. Installed Setup resumes through setup_inspect and setup_continue. A corrupt saved manifest digest blocks source revalidation and restoring it permits revalidation. Both modern families exercise refusal at port assembly and direct PLAN without lower mutation. | tfacts passed. trealapply reported four legacy OS rows and zero failures. The initial baseline had seven failures and the final fixture against the unchanged adapter had 17. Controls that disabled source recovery, disallowed grouped SCM effects, accepted foreign partial effects or marked every file loaded were rejected. |
| `treg.c`, `registry_values` and `service_paths` | Existing-parent value write and inverse, missing parent and access failures, exact SCM-reported image path spelling, dependency multi-string, lossy conversion rejection and classification of absent, pending, failed and conflicting SCM calls. | 15 baseline failures and zero after the fixes. |
| `tportfile.c`, `file_regressions` | Last-access token stability, NTFS record ACL and owner, reparse and hard-link rejection, creation-time temporary ACL, removal flush, queue precheck and delete attribution, fixed header slots, and staged metadata and volume flush before readback. | The baseline returned 255 with all eight original regression bits set. The completed fixture, including the added readback-order assertion, returned zero. |
| `tportfile.c`, `file_security_size` | NT 3.1 file inspection retries an undersized security descriptor read after error 122. An oversized probe yields the exact-size snapshot even when the successful read reports zero bytes. | The zero-length case failed on the baseline. The focused fixture passed after the fix and rejected both the exact-buffer-length mutant and the mutant that ignored the descriptor length. |
| `tportfile.c`, `file_security_size`, `package_and_stage_routes` | The security descriptor is validated against the buffer (header, offsets, SID and ACL extents, overlap) before any length is used. A reported length shorter than the validated extent or above the capacity holds the read. A file that appears during staging is preserved by the no-replace first placement. | Fixtures for short, out-of-range, overlapping and understated descriptors and for the appearing file. Mutants on the overlap check, the extent comparison and the no-replace rename were rejected. The short-header and offset-range guards are shadowed by the extent comparison on the host fake, so no separate mutant is kept for them. |
| `treg.c`, `trealapply.c`, same-root drift and first restart offer | The expected typed value on the tagged RDCHIDI handle is compared before a set or delete, and the activation evidence is re-read before the first forward and the first reverse restart offer. | Fixtures with a value changed on the same root and with evidence drift between the earlier check and the offer. Mutants on the value comparison and on each first-offer re-read were rejected. |
| `tfileswap.c`, legacy RDCHIDI file routes | The real file port over an in-memory FAT volume, on the NT 4.0 row (MoveFileEx) and the NT 3.1 row (MoveFileA), now through the merged immediate route: checked-handle unlink and no-replace rename with the native setter, the step named in the saved plan. Upgrade, uninstall and the inverse of a first placement of `RDCHIDI.SYS` succeed, and after the plan closes no stage, proof or temporary is left. A swap before the checked open is refused and kept, for replacement and removal. A file that appears in the empty name is kept and the stage stays. An interruption before publication is qualified by the plan-bound proof and stage and recovered forward and in reverse. A verified stage of the same plan is reused and a foreign file under the stage name holds the write. After a completed upgrade, the inverse and the retirement leave no copy. An image whose saved copy is missing is held for an upgrade and, apart, for a removal, unchanged; a planted fault that skips the check failed both cases on both rows in a later focused run. Without the native setter the route holds pending, whatever error an earlier call left. The NT 3.1 first placement keeps a file that appears. | Single host reading after the merge: zero. Five mutants were rejected: the earlier hold, a replacing publication, an unlink of a target that no longer matches, an unlink without the proof, and no removal at plan close. The rename-aside route and its asides are gone, and so are its mutants. |
| `tapply.c`, `held_file_write` | A file write held by the port (PORT_PENDING, nothing written) ends the run EXIT_PENDING with REASON_PENDING, for an upgrade, for the removal of a file Setup placed first and for the undo of that placement. The whole image is unchanged, also after a power loss, and the journal is read again: the next run undoes the upgrade, after which it can be made, and it finishes the removal and the undo. A flush failure after the hold is injected; the port is not asked for that flush at all. | Before the change the injected flush error stopped the run. The mutant that flushes before reporting the hold was rejected. |
| `treg.c`, typed value appears, vanishes or changes type | On the tagged RDCHIDI handle, a Start value added by another writer when the preimage is absent, a value removed before the write and a type-only change each hold the write. | The vanished value and the type-only change each kill their own mutant (presence and type comparison). The added value is held by both the presence and the type comparison, so no separate mutant is kept for it. |
| `tportfile.c`, `file_security_size`, padded descriptor | A valid descriptor with an aligned four-byte gap between the owner SID and the DACL (component sum 88, extent 92) read with the length left unset keeps all 92 bytes. | Against the earlier read the case failed. The mutant that takes the component sum was rejected. The earlier mutant on a reported length below the extent is dropped: the extent is computed within the reported length, so that comparison cannot fail. |
| `trealsys.c`, `shell_detection` | Program Manager and Explorer identification using the Winlogon Shell value and matching window evidence, with missing, inconsistent, custom and wrong-type evidence held. | Seven baseline failures and zero after the fixes. |
| `tshell.c`, `read_holds` | Existing shortcut and Program Manager rows read as unknown, absent item readback, the DDE buffer off the stack, and a missing reply after group enumeration classified as an operational failure. | Five baseline failures and zero after the fixes. |
| `trestart.c` and `trestartport.c` | Unrecorded PS/2 and fallback, recorded and empty Raw Input fixtures. CPU registry stamp and missing, current, stable and stale boot evidence. Path-only running agent, inspectable PSAPI agent, unrelated PSAPI process, and named-window and singleton holds. | Both fixtures passed. The focused baseline cases for unrecorded PS/2, CPU registry stamp, path-only running agent and unrelated PSAPI process each returned 1. |
| `targs.c` | Both orders of the silent aliases, /nopause console routing, and GUI /list. | 53 checks with three baseline failures. The updated fixture ran 61 checks with zero failures. |
| `tentry.c` | Default append and result logging, temp fallback and path filtering, explicit log destination, initial and final log failure, GUI preview and final display failure, final console output failure, and successful GUI /list dismissal. | Both entry variants reported zero failures. |
| `tentry_build.py` | GUI and console subsystem 3.10, manifests, NT 3.1 static imports, stack headers and stack probes in portshell and setupapply. | Six images passed in the stable source snapshot. The baseline lacked all three console images and failed the stack-probe setting. |

2. The saved focused entry host run reported 270 PLAN checks, 70
   rejected PLAN mutations and 61 argument checks. An earlier core
   suite reading reported 286 PLAN and 12,329 APPLY checks with zero
   failures, 70 rejected PLAN mutations and 41 rejected APPLY
   mutations. These are separate runs. The earlier six-image reading
   used the updated entry and build with baseline copies of the other
   ports.

3. The integrated MSVC 6.0 build produced SETUP.EXE and RDCHCMD.EXE
   for nt3-4, nt-x86 and nt-x64. All six images passed the NT 3.1
   static import, manifest, subsystem 3.10 and exact stack header
   checks (1 MiB reserve and 4 KiB commit). The integrated runtime-name
   check passed in both directions. The large-frame fixture compiled
   with the production compiler options and required __chkstk when
   linked without default libraries. It linked once the build's
   extracted helper was supplied. This integrated reading supersedes
   the earlier unresolved runtime-name and linker observations.

4. The fixtures cover call order, exact snapshots and refusal paths
   under controlled observations. Retail boot identity, physical
   input attribution, private-store durability, native shell behavior
   and console startup and wait still require guest evidence.

5. Both tentry variants check filtered version, system, owner and
   backup status fields and the directions to preserve the record
   and recover with saved hive data. The GUI checks the fallback
   notice and separately labeled local log path. Four consecutive
   runs on the modeled volume without persistent ACLs create four
   distinct files. The unavailable Temp case returns 2 before facts
   and names the explicit /log route. The original entry produced
   ten failing GUI assertions and eight failing console assertions.
   An effective-request gather that fails after a successful initial
   gather reports backup status unavailable. The initial diagnostic
   implementation reported the earlier record as validated and
   failed this check in both entry variants.

6. The modern entry fixture models a handle that follows the reparse
   point when opened without the no-follow flag, observes opens and
   closes for the root, Windows and Temp directories, and checks
   that all three are held through destination admission and its
   initial flush. Both entry variants passed. Removing the ancestor
   or destination no-follow flag or releasing ancestor handles
   before the destination opened failed in both variants. The
   fixture checks prefix order, lifetime and cleanup. It runs with fake
   Win32 calls. Retail device mapping, file opens, security readback,
   append and flush still require guest qualification.

7. Both entry variants passed the new log fixtures. The cases model
   stock NT 4 root and Windows directory ACLs together, a stock Windows
   directory ACL under an otherwise acceptable root, and a Windows 2000
   Temp fallback reaching numbered slot 5 after four collisions.
   Explicit /log creates a fresh file under the stock ACLs. A
   non-collision create error stops at the first numbered slot. The
   console fixture requires the Windows Temp directory notice and
   checks that console output omits the full fallback path. The
   unchanged entry failed 8 GUI and 12 console assertions with the
   final fixtures. The entry compiled for all three families in
   both variants.

8. The entry fixture selects descriptors by handle and opened path.
   It rejects foreign log ownership, separate Everyone and Users
   read ACEs on the log, Users DELETE or WRITE_DAC on the root and a
   destination volume serial mismatch. It accepts root FILE_ADD_FILE
   alone and an inherit-only CREATOR OWNER ACE, and checks the
   protected DACL on NT 5 creation. Diagnostic cases check manual
   recovery directions for REASON_RECOVERY, pending backup status 1,
   and separate missing control-set and incomplete-inventory cases.

9. The entry runner invokes tentry_mutations.py after the ordinary
   entry fixtures. Each of the 16 single-edit builds in temporary
   source produced its expected assertion failure in both variants.
   The edits skip ancestor ACL checks, accept a foreign owner, accept
   untrusted ACEs generally or on the log file alone, reject ancestor
   FILE_ADD_FILE, apply inherit-only ACEs, drop the protected DACL,
   skip the volume serial check, omit recovery directions, ignore
   pending status, ignore either fact prerequisite, cap numbered
   slots early, append to numbered slots, treat every create error
   as a collision or omit the fallback notice from the log.

10. The tportfile private-store fixtures use stand-ins for file and
    security calls. They refuse a parent with a Users DELETE ACE,
    foreign ownership, an unprotected NT 5 DACL or a reparse point.
    They check NT 5 creation with the explicit three-ACE DACL and
    require Setup to hold when SystemRoot is absent. The registry
    fact fixture refuses mixed-case Services\Fixture and the
    normalized native alias HKLM\System\ControlSet001\sErViCeS\Fixture
    and admits a mixed-case Services\Fixture\Parameters value step.
    The final fixture on the unchanged production logic reported
    0x03c00000, covering unsafe-parent admission, wrong creation
    security, attempted creation of a missing SystemRoot and direct
    service-root admission. All four bits cleared with the changes.
    tportfile passed, treg reported zero failures and trealapply
    reported zero failures across all four legacy OS rows.

## Tracked registry key creation

The MSVC 6.0 host fixtures model the registry, record writes and
reboots. The registry adapter fixture uses stand-ins for the Win32
registry calls and the handle-based deletion call.

| Fixture | Observed cases |
|---|---|
| tplan, created_key_plan | Two absent path components are declared shallowest first with absent first originals, tracking and the installing component's ownership. |
| tapply, key_path_commit and identity_key_path | A qualified first install reaches restart. Verified value-path creations enter the installed inventory with their original absence. Bootstrap creates the path needed for InstallationIdentity. |
| tapply, key_path_inverse, key_path_preexisting, key_path_foreign_value, key_path_subkey, key_path_replaced and key_path_other_creation | Recovery removes empty attributed keys deepest first, preserves a pre-existing or replaced key and preserves keys containing a foreign value or subkey. Retained created paths are reported while recovery restores the other effects. |
| tapply, key_creation_cuts | Each of 239 consecutive cuts through bootstrap and value-key creation reboots and rolls back to the original key paths and owner state. |
| treg, registry_key_paths | The fact probe discovers the missing suffix. An undeclared value write cannot create its parent. Creation is one component per call with a recorded class and an existing parent. Readback, refusal of an opened-existing key as a new key, and deletion checks for class, values and subkeys are exercised. |
| tportfile, exact_file_holds, and trealapply, legacy_install | The legacy fact route admits the missing InstallationIdentity path with an accessible ancestor and rejects a denied ancestor. All four modeled legacy OS rows discover the two bootstrap keys and apply the first install with a journaled bootstrap. |

The baseline PLAN and APPLY readings produced three and sixteen
failures. The original registry adapter failed four direct assertions,
and the original fact collector failed eight assertions across the
four modeled OS rows. The mutations for an omitted key declaration,
skipped key creation in the step or bootstrap, shallowest-first
inverse, reuse of a key creation identifier, pre-existing or replaced
key deletion, and deletion of a key holding a foreign value or subkey
each failed their named check.

The host run passed 290 PLAN and 12,596 APPLY checks with 2,438
reboot-on-cut cases. It rejected 71 PLAN and compiled parity mutations,
the INI dependency-type mutation, 45 APPLY mutations and four registry
adapter mutations. Registry and SCM checks and the four modeled facts
rows reported zero failures. All six Setup images passed the NT 3.1
import, manifest, subsystem and stack checks.

The record selector and generation format for those readings was 3.
The saved plan format was 4 and the progress format was 5. The saved plan adds a
bootstrap step and the progress slots carry residual key membership
and bootstrap undo intent. Older formats were never released.
Non-current records are refused. The old progress and torn-slot
fixtures still run.

The host readings cover foreign contents present at the inverse
check. Legacy registry APIs do not combine the empty-key query and
deletion into one operation. The opened handle binds deletion to
the verified key. Retail API behavior and the legacy guest gates
remain to be verified.

## NT provider route

The host fixtures model record stores, target ports and restart
readback. The real facts fixture runs the shared discovery adapter
with an enumeration double. The lock fixture substitutes Win32
mutex calls and reads a security descriptor returned for an existing
handle. The native preview fixture uses a callback double.

| Fixture | Failing reading before the change |
|---|---|
| trealsys, existing mutex | Four failures covered abandoned wait disposition, a null DACL, foreign owner and existing-object security readback. |
| tapply, provider_plan_only_bootstrap | Eight failures across WinHID and provider stores. Each owner lost pending classification and the recovery stamp after the first PLAN flush. |
| trealapply, plan_only_discovery | The WinHID record directory was skipped when the other entry enumerated records. |
| tapply, provider_reload_membership, provider_reload_held_row and provider_requires_peer_port | Failures covered an object outside the local row, undeclared common membership, an invalid peer row ID, an unoffered peer component, a newly held row, changed source and manifest tokens, and a missing peer callback. |
| tapply, provider_apply_membership and provider_conflicting_rules | Five failures covered an omitted effect or registration, zero install membership, and cross-rule primary and related collisions. |
| tapply, provider_registration_children and provider_registration_commit_order | Five failures covered command, label, security and foreign contents mismatches and retirement without a qualified continuation. The original APPLY ordering also failed both generation selector assertions when removing the worker. |
| tapply, provider_late_child_status | Three failures covered schema, prerequisite and owner results after denial at the command child and reversal of the worker write. |
| tapply, provider_package_association | Two failures covered admitting a publication without an association port and failing to retain the OEM name returned by a qualified fake. |
| tapply, provider_cleanup_final_reference and provider_shared_package | Two failures covered a new reference after restart and publication while that reference existed. A separate failure covered loss of the second cleanup owner's command. |
| tentry, provider_native_handoff | Six failures covered changed caller, session, operation, observation, generation and plan digest. |
| tapply, provider_zero_progress | Two failures. Both a complete slot and a length-conflicting slot exposing version zero fell back to the other checkpoint. No older format has shipped, so a shipped-format continuation fixture is inapplicable. |
| tapply, provider_path_aliases and tentry, provider_entry_switches | Five grammar failures covered the reserved WINHID ID, DOS device names and an extra instance component. Three entry failures covered unqualified resume guidance, the wrong WinHID path and unfiltered local guidance data. |

The following qualification work remains open.

| Work | Qualification owner |
|---|---|
| Settings-side caller of the shared lock and real cross-session access and abandonment with Settings | owed by 5.7 RDC WinHID Settings slice |
| Loaded image disable, reboot, effective unload, replacement and inverse, including Last Known Good | owed by WinHID S4c under 7.6.7 item 1 and by platform 0008 S3a for the provider |
| Durable returned OEM-name association, complete pre-publication binding inventory, unplanned-instance scans and exhaustive provider INF interruption cases | owed by S5 for nt-x86 and owed by S6 for nt-x64 |
| Production SP_VERSION 4 translation, closed-rule inventory, independent source-path and WDM selector evidence adapters and negative fixtures, and provider check table | owed by platform 0008 S3a |
| Signed native worker admission, native readback, end-to-end filtered per-target preview and result exchange, and full native APPLY exchange | owed by S6 |
| Production Add/Remove image and qualified independent continuation for deferred self-removal and first-install reversal | owed by platform 0008 S3a and WinHID S6 |
| Independent provider record ancestry and closed-row admission, real ownership and boot evidence, and installed entry qualification | owed by platform 0008 S3a, with WinHID S4c and S5/S6 qualifying their respective entry and port routes |
| Full independent provider and WinHID uninstall closure, consumer upgrade and cleanup, and full guard status and interruption matrices | SCM closure, consumer upgrade and guard/cut matrices owed by WinHID S4c and platform 0008 S3a; INF closure owed by WinHID S5/S6 |
| Retail provider/provider exclusion, abandoned-session revalidation and provider/WinHID owner escape through verified removal | cross-session and abandoned-lock revalidation and verified owner escape owed by WinHID S4c and platform 0008 S3a for SCM, and WinHID S5/S6 for native INF routes |
| Shared package collateral and inverse, partial INF and lost assigned names, repeated recovery cuts and inverse guards for every registration child | collateral and INF inverse/cut cases owed by WinHID S5/S6; full registration child inverse and repeat-cut qualification owed by platform 0008 S3a and WinHID S6 |
| Live, nonpresent, retained and restart-pending ownership and unattended consent across both entries | owed by WinHID S4c/S5/S6 for their entry routes and platform 0008 S3a for provider inventory and admission |

The returned OEM name fixture exercises the common committed record
field and the hold when the association port is absent. It supplies
the name through a fake port. The two-claim fixture reports both
owners after a consumer removes its membership. A separate fixture
adds a late reference and checks that the committed generation
does not advance. The full independent consumer-upgrade sequence
and the full guard-mapping matrix are owed by the routes in the
qualification table.

Production qualification still requires the other common cases in
section 7.6.6 item 14 and the family-specific guest gates.

#### Provider admission and recovery

The MSVC 6 host fixtures exercise source-token substitution for the
controller and worker, durable cancel of a pending SCM deletion,
uninstall membership and saved child originals, fresh and runtime
predicate loss, and refusal of independently mismatched peer rows.
The injected SCM prompt leaves a durable inverse after an attributable
write. The native preview fixture checks pending and invalid-record
guidance, and the entry fixture checks a printable private path.

The fake NT 4.0 registration retirement fixture cuts at 76 points.
It checks for the installed worker or an independent-continuation
marker at each cut and drives continuation through the core to idle.
The first-install reversal fixture applies the corresponding check
with media absent and accepts an idle journal after worker removal.
The marker simulates arming a continuation. Launch evidence is owed
by platform 0008 S3a and WinHID S6. The fake SCM
sharing fixture commits separate publisher and consumer generations,
removes the consumer, and uses the publisher's recorded closure for
cleanup after membership release. Separate host fixtures cover
per-target owner capacity and total cleanup notice capacity. The
per-target fixture collects claims from distinct owner IDs through the
common reference mapper and exercises refusal before target writes.

The host fixtures also apply these checks through the common core:

- A lost forward row predicate holds the later service write. The owner
  can reverse the earlier write while the forward prerequisite remains
  absent.
- Incomplete fresh inventory holds a later service write, a registration
  child write and post-boot Verify. A virgin staged PLAN admits forward
  continuation only after a fresh start check.
- The provider compares the separately observed source path and WDM
  identities against the manifest. The negative cases use a wrong
  payload path, section or catalog and an excluded HID instance.
- Owner refusals during Verify and inverse report recovery with the
  known owner. Two independent provider records also exercise preview,
  APPLY and continuation against the same fake exclusion and peer
  record lookup.
- Native preview frame 4 carries blocked targets with their individual
  reasons and pending dispositions. The entry fixture checks that the
  console omits the local command, record path and instance suffix.

## S5 x86 discovery above Windows 7

The focused host fixtures used x86 facts for 6.0, 6.1, 6.2, 6.3,
10.0 builds 19045 and 26100, and synthetic 11.0. The INF route
fixture failed on 6.2 with the old cap. The native SetupAPI doubles
failed to open discovery and select an admitted binding for the newer
versions. The planner preview fixture failed 25 checks on the five
newer rows before the fix.

With the shared route-row selection, the newer versions used the
Windows 7 withdrawal, store and NewDev settings. The native doubles
opened discovery with mutation qualification clear and exercised the
Windows 7 row through the prompt-admission gate. The 6.0 and 6.1
route checks preserved their distinct unattended flags. The planner
allowed preview, refused install, upgrade and uninstall with
REASON_UNQUALIFIED, and still required elevation. The INF route fixture
rejected a mutant restoring the Windows 7 cap. The windowed and console
entry fixtures passed with the restored NT 5 minimum-version check.

Retail qualification and the full NT build remain release gates.

## Record 0019 entry and ownership checks

The windowed and console host entry fixtures exercised the newer-system
plan page and log after port admission. The cases used reported 6.2 and
6.3 and native 10.0 builds 19045 and 26100. The x86 and x64 version-match
checks are separate from the INF route fixtures. The x64 launcher fixture
simulates preview forwarding. The shipping x64 entry remains unqualified.

The NT host ownership fixtures refused new I2C plans with an earlier
platform input driver installed, including a disabled service. An earlier
journal could still be resumed or recovered. The selected-plan fixture
rejected the default digest after a component change and admitted the
selected apply request after plan confirmation and separate consent to
replace a startup entry.

The catalog fixture refused source discovery when the tracked-file list
was unavailable or empty. Both Setup entries for each of the three NT
folders passed the import and manifest checks.

## S4c legacy I2C restart and Control Panel media

The NT restart port fixture failed at the live legacy I2C assertion
before the change. With the expected SCM configuration, a running
controller and RDC control endpoint, and running independent input
services, the untimed check passed. The fixture rejected the wrong
driver image and control endpoint. Missing independent keyboard
evidence and timed input without physical attribution stayed pending.
That reading preceded the legacy Setup boot token. Physical input
confirmation remains owed by S4c.

The Win32 client build linked the x86 RDCHID.CPL with the CPlApplet
export and checked its imports. The release layout fixture checked
that omitting the built applet blocks release staging. Loading the
applet and launching the installed client under the NT 3.51 and 4.0
shells remain owed by S4c.

The legacy I2C APPLY host fixture supplied qualified file and service
effects. It checked that the committed inventory owns both the service
and the driver file, with absent first originals, and observed both
absent after inverse. The fixture rejected a mutation that dropped
driver file ownership. This reading uses simulated lower ports. Exact
SCM collateral and partial inverse, applicable filesystem metadata
and security, and loaded-file recovery remain S4c gates. The platform
capability reading remains owed by platform record 0008 S3a.


## S4c exact legacy RDCHIDI registration and driver image

The focused host fixture used a simulated NT 4.0 service, registry,
file namespace and restart. PLAN held when the runtime gate or the
file inverse was unavailable, and when an unexpected value existed
under the service root. An evidence change after PLAN refused APPLY
before a target write. The admitted plan staged the disabled service
and image, then activated the service. APPLY checked that it owned
all seven registration values and the driver file with absent first
originals. Removal returned the registration values and driver image
to absence and retained the attributed service root with its receipt.
The fixture held shared monitor cleanup because it still observed the
monitor image loaded.

The fixture interrupted progress publication after the driver file,
tagged service key and Group value had reached durable storage. It
discarded volatile target changes before continuing recovery and
observed the registration values and driver image return to absence
after rollback. Rollback retained the attributed service root and its
receipt. The registry port fixture used substituted operating-system
calls to check the allowlist, tagged key creation, typed Start writes
and exact deletion. It preserved the service key while a foreign
value occupied it. The existing file-port fixture also passed.

On NT 3.x/4.0, deleting `%windir%\RDCHID\Record\HIDIROOT.BIN`
leaves the tagged RDCHIDI root in place. A later install refuses it as
an ownership conflict (`REASON_OWNER`). After completed removal or
rollback, follow record 0011 section 7.2.4 to verify and manually remove
the leftover `HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\RDCHIDI`
key before retrying installation.

The exact-route fixture rejected four changes to the adapter and
planner. Holding the file route, ignoring inverse qualification,
ignoring foreign values and mistyping the dependency each failed the
corresponding PLAN assertion. The focused I2C facts fixture passed
all its cases.

With the shared key tag width, the focused I2C facts fixture passed all
23 cases and the legacy exact APPLY fixture reported zero failures.
All six Setup images passed the NT 3.1 import and manifest checks.

Retail filesystem, SCM visibility, boot and Last Known Good, timed
input and platform runtime readings remain owed under record 0011
sections 7.6.7 and 7.6.8. The completed installs of the legacy exact
APPLY fixture use a simulated timed input confirmation: the real
restart port reports `PORT_PENDING` for every timed legacy activation,
which the restart port fixture checks directly. The RDCHIDI route is host
code only, with no production readers.

### Takeover admission and recovery

The simulated NT 4.0 exact-route fixture held an enabled plathidi
owner before writing any target. Qualifying only the forward timed
RDC input check or only the platform handback check also held PLAN.
With both checks qualified by the fixture, PLAN put the stand-down
restart before the tagged root and disabled Start, then the image.

A recovery cut after the durable Group write added a foreign root
value before continuation. The inverse removed the owned Group,
Start and image, retained the foreign value and reported the tagged
root as a residual. The journal closed after recovery. A separate
fixture denied the unrelated applet when its own file route was
unqualified and checked that the RDCHIDI image callback was never
asked to qualify it.

The simulated NT 4.0 upgrade starts from a committed installation with
Start enabled and the old image loaded. The journal disables Start
and leaves the old image in place until a new boot verifies release.
The next stage replaces the image and enables Start. A second boot
verifies activation. Cancellation after the disable boot restores
Start and requests a reboot. Cancellation after the activation boot
disables Start, verifies release after a reboot, restores the previous
image and re-enables Start for the final reboot. First originals and
the recorded plathidi handback survive the upgrade.


### Handback, legacy release and live attribution

The NT 4.0 host fixture completed a simulated takeover and committed
its ownership record. With either timed decision withdrawn, uninstall
held with RDCHIDI Start at 1 and plathidi Start at 4. Withdrawal at
the first owner write blocked the write. Withdrawal after the
stand-down restart held continuation with both Start values at 4.
Restoring qualification allowed plathidi to start and removal to
complete after the next restart.

For removal with plathidi disabled before installation, the legacy
restart port accepted the recorded function with both services
stopped. It rejected either live owner and a different function.
When plathidi was independently re-enabled after installation, PLAN
held the removal before disabling RDCHIDI.

The image fixture withdrew forward qualification after staging Start
and withdrew inverse qualification after a durable image write. The
general route and unload readings still passed. The guard prevented
the respective placement and deletion. A separate interruption
replaced the service key with an identically populated key carrying
a different tag. The forward guard and rollback preserved its
registration values. The original tagged-root fixture still restored
its owned values and preserved the foreign addition.

The simulated takeover withdrew the forward runtime decision during
common writes after APPLY revalidation. Both timed decisions stayed
positive, and APPLY left plathidi enabled without requesting a restart.
Ordinary removal withheld the RDCHIDI disable when plathidi was still
stopped and either the SCM configuration or the typed registry Start
changed to demand start after revalidation.

The restart port fixture exercised the legacy release dispatch with
substituted APIs. It accepted a disabled and stopped or absent plathidi,
and refused release with demand start in either SCM or the registry,
or with an invalid registry type. The registry port fixture substituted a
new service-root handle at the write open after observing the owned tag.
It preserved the replacement's Start during initial staging, activation
and value deletion. The original tagged key accepted each operation.

These are host readings from simulated restarts and substituted SCM
and registry calls. Retail timed input qualification is still open.

The late takeover fixture creates a registry-only RDCHIDI root with
system Start during common writes. SCM still reports absence and the
runtime and both timed decisions stay positive. APPLY leaves
plathidi enabled without requesting a restart. The registry fixture
adds a value at the native delete call in the control case. The
retention path leaves the tagged root intact without invoking deletion.

On legacy handback, the fixture changed RDCHIDI's typed Start after the
stand-down verifier accepted the boot, while the simulated SCM still
reported stopped and disabled and both timed decisions stayed positive.
APPLY preserved the disabled plathidi Start. The same handback refused a
replacement service-root class tag. Cancellation before fresh RDCHIDI
registration restored plathidi with the RDCHIDI root still absent.

The activation fixture changed the staged image before reboot. The simulated
RDCHIDI service and endpoint verification passed, and APPLY did not publish
the installation. The upgrade fixture still verifies the installed and
restored images across its simulated restart boundaries.

The APPLY registry fixture models retention of the RDCHIDI root. A foreign
value added during final cleanup remained intact and the journal closed
with a root residual. Reinstall after ordinary removal refused a replacement
tag and reused the original tagged root, restored the typed registration,
and reapplied an edited TouchpadSpeed setting. A cancelled first install
also left an attributed root that a later install reused.

The legacy restart port fixture held plathidi stopped and independently
set SCM Start and typed registry Start to demand start. Both cases
refused RDCHIDI activation with the positive service and endpoint
inputs in place. Consistent absence still passed. The control that
used only live state for plathidi during activation failed.

The legacy exact APPLY fixture admitted a retained RDCHIDI root and
then independently reported a disabled configuration with absent live
state and stopped live state with absent configuration. Each observation
blocked the first disabled Start write with the typed Start still absent.
Both cases ran during ordinary installation and after a simulated takeover
stand-down. Removing either SCM observation alone failed the guard check in
both paths. Replaying each mutant's output with either path's guard failures
omitted was accepted by the shared assertion check. With separate required
assertions, all four omissions were rejected. The unmodified APPLY fixture
reported zero failures.

The upgrade rollback fixture changed the restored driver image after the
simulated inverse activation boot. RDCHIDI verification passed and the
recovery journal stayed open. Skipping the image check only on inverse
activation closed the journal and failed the fixture. The legacy exact
APPLY fixture reported zero failures with the checks enabled.

A separate rollback fixture interrupted progress after the inverse Start
flush and before arming its restart. It rebooted, replaced the restored
image, and observed successful simulated RDCHIDI verification. The journal
closed before the recovery image check was added. With the check, recovery
stayed open, and restoring the exact image let recovery finish without
another restart. Skipping the new check reproduced the premature closure.

The forward-only removal fixture added and flushed a foreign RDCHIDI
root value during the image flush, then interrupted progress before the
image retirement checkpoint. After discarding volatile state, the image
and typed Start were absent and the journal still recorded the image
step in flight. Before the fix, continuation left the journal open.
With the fix, APPLY reconciled the durable deletion, reported the
retained root, preserved the foreign value's type and bytes, and closed
the journal. With an interrupted image flush, the image survived and
APPLY held its removal until the foreign value was cleared. The
fixtures rejected restoring the plan-wide cleanliness gate, skipping
the guard for a pending image retirement, skipping the PLAN
cleanliness check, and requiring a clean root for final retention.

The host PLAN run reported 287 checks with zero failures and rejected
72 mutations. The focused facts run passed 23 cases, and the legacy
exact APPLY run reported zero failures. Retail legacy NT persistence,
exact registry and file effects, platform runtime, and timed physical
input verification remain owed.

### Registration and image checks before mutation

The legacy exact host fixture interrupted an image retirement with the
image step still in flight. After discarding volatile state, one case
found a recreated typed Start and ImagePath and another found a root
with a replacement class tag. The original guard deleted the image in
both cases. The new guard kept the image, registration values and root
with the recorded removal still pending. The separate case with a
durably absent image still closed the journal and retained the foreign
root value.

Before forward activation, the fixture independently changed the staged
image and the typed ImagePath. During upgrade recovery it changed the
committed image before inverse activation. Before upgrade replacement
it changed ImagePath while Start was disabled. The original checks
allowed all four mutations. APPLY held Start disabled in the activation
cases and preserved the old image in the replacement case. The legacy
exact APPLY suite passed and rejected independent omissions of the
retirement registration, replacement registration, forward activation
and inverse activation checks.

### First image placement and same-boot inverse recovery

The legacy exact host APPLY fixtures independently changed the service
root tag and typed ImagePath just before first placement and before
inverse removal after an interrupted placement. All four cases observed
an image write with the original guard. With the new guard, the fixtures
observed zero image writes and preserved the prior image state and the
foreign root or value.

The upgrade recovery fixture cut the reverse restart checkpoint after
the inverse Start flush. On the same simulated boot, it changed either
the restored image or the typed ImagePath. The original recovery armed
a restart in both cases. The updated recovery kept the journal pending
with no restart boundary or restart request.

The focused legacy exact APPLY suite passed and rejected separate
omissions of the placement root check, the placement registration
check and the same-boot inverse restart check. The host PLAN run passed
287 checks and rejected 72 mutations. The focused facts run passed
23 cases. Retail persistence and release verification remain owed,
including effective unload, Last Known Good and timed physical input.

### Same-boot restart after an activation checkpoint

The legacy exact host APPLY fixtures persisted forward and inverse
RDCHIDI activation checkpoints and verified that each unchanged
checkpoint offered restart again on the same simulated boot. They then
changed either the image or the typed ImagePath before any activation
reboot. The original code offered restart in all four cases. With the
check in place, all four withheld restart, left the checkpoint pending
and preserved the changed target. The focused legacy exact APPLY suite
passed with zero failures. Separate omissions of the checkpointed and
uncheckpointed activation checks reproduced their respective failures.

With the MSVC 6.0 kit, PLAN passed 287 checks and rejected 72 mutations.
The host facts run passed 23 cases. Retail activation and restart
qualification remain owed.

### Service-root cleanliness during inverse activation

On the simulated stand-down boot in the legacy exact APPLY fixture, adding
a service load-order Tag before inverse activation originally allowed the
enabling Start write. With the guard, Start stayed disabled, Tag was
preserved, and the journal stayed pending. In a separate case, adding Tag
after a durable reverse activation checkpoint originally allowed Setup to
offer restart again on the same boot. The guard withheld restart and kept
both Tag and the recorded checkpoint.

The focused APPLY run passed with zero failures. Omitting the inverse
activation cleanliness check reproduced both failures. The fixtures also
rejected omitting the checkpoint guard, applying cleanliness to inverse
cleanup or final key retention, and dropping the cleanliness check for
pending image retirement. PLAN passed 287 checks and rejected 72 mutations.
The focused facts run passed 23 cases. Retail legacy NT exact-write,
filesystem, boot and platform qualification remain owed.

### SCM load-order tag after a reverse activation restart

The restart-port host fixture reported a running RDCHIDI with a nonzero
SCM load-order tag and otherwise valid activation evidence. The original
verifier accepted it. The corrected verifier reported a configuration
conflict, and omitting the tag check reproduced the failure.

The legacy exact host APPLY fixture added Tag after Setup offered the
reverse restart for an image upgrade. On the newer simulated boot,
RDCHIDI was running with the restored image and enabled Start. The
original verifier let Setup close the journal. With the SCM tag check,
Setup preserved Tag and kept the reverse boot checkpoint pending. The
focused legacy exact APPLY run passed with zero failures. Retail legacy
NT exact-write, boot, platform and timed input qualification remain owed.

The focused host run with MSVC 6.0 passed the unchanged restart-port
and legacy exact APPLY fixtures. Both used the same SCM tag omission
for their mutation builds. The restart-port mutation exited 1 with
the nonzero SCM Tag assertion. The APPLY mutation exited 1 with
only the assertion that foreign Tag holds recovery after the reverse
activation boot. The legacy exact runner now requires both failures.

### Older platform input on the legacy exact route

The focused Windows host run passed with zero legacy exact APPLY
failures. The earlier takeover facts let the existing exact-route
fixtures exercise their install, upgrade, removal and restart cases.
With normal discovery, the seeded older platform input service blocked
an otherwise qualified exact takeover with REASON_OLD_PLATFORM_INPUT
and produced no steps or consent. Removing that refusal reproduced the
fixture failure.

The six Setup images for nt3-4, nt-x86 and nt-x64 passed the NT 3.1
import and manifest checks. The repository checks for Setup sources,
names, log keys and settings passed.

## A1 legacy Setup boot token

The restart-port fixture failed before the change when preview tried
to read an existing legacy token and when it tried to read the next
boot token. With the production port wired in, it read the same
token throughout a boot and saw a different token after the fake
hardware hive was rebuilt. Deleting the key kept preview pending
without writes. APPLY established a replacement under the Setup lock.
Separate service-state checks held stand-down, activation, release
and hand-back when the applicable service state disagreed.

The registry fixture accepted only the volatile hardware key with the
expected access and descriptor. It counted zero preview creations
and writes. The facts fixture checked that preparation ran under the
Setup lock before APPLY facts and that preview read without preparing.
Ten mutations were rejected, covering token selection, creation and
preview rules, the facts entry, and service-state checks.

The focused follow-up file-port fixture established and reread a
nonzero token with UUID creation returning RPC_S_UUID_NO_ADDRESS
and with the UUID entry point missing. In each case changing the
local clock across a simulated hardware-hive rebuild changed the
token. The file-port fixture rejected the additional mutation that
used the calibration witness key for Setup.

The focused APPLY fixture changed only the token presented by the
facts port, as when APPLY recreates a deleted key. Deferred
replacement, deferred inverse, and self-removal held their restart
boundaries with their queue entries still present and the target
images unmoved. Simulated restarts then consumed the queued file
operations and allowed normal completion or recovery.

A provider route boundary has no I2C or SMBus check beside the boot
check. Before the hold, the APPLY fixture failed two checks at it. A
changed token from a port that prepares its token completed the
boundary and published the generation without a boot. With the hold,
the boundary stayed pending on the token change and again after a
simulated boot. Boot evidence from a port that cannot replace its
token then completed the route.

Deferred file retirement after a verified hand-back also has only the
boot check. Before the retirement exception, the legacy variant of the
retirement retry fixture failed one check. The hold returned pending
after a boot consumed the queue entry and left the image unchanged, so
the guarded retry never ran. With the exception, a token change alone
left the queue entry and the image unchanged. Setup reported pending
with REASON_PENDING and kept the restart request.
A consumed entry with an unchanged image queued the retry, and the
next boot completed retirement. A staged install with a loaded file
has a boot-only boundary before any hand-back. It stayed pending after
a boot that applied its files. It completed once boot evidence came
from a port that cannot replace its token. The focused APPLY run had
56 checks and zero failures.

Before the calibration change, the file-port fixture exited 0x48000000.
Calibration wrote a witness from the local inputs when UUID creation
returned RPC_S_UUID_NO_ADDRESS. After the change, calibration created
no value and returned no witness in that case or with the UUID entry
point missing. It established a witness again once UUID creation
succeeded. The Setup boot nonce still fell back to the local inputs.

The Setup lock fixture injects release and close failures for the
mutex handle apart. Before the change, a timed-out wait whose handle
close failed still returned PORT_CONFLICT, and the fixture failed that
check. Now that case returns PORT_FAILURE. The checked unlock reports
failure for a failed release, a failed close and both, and it attempts
the close after a failed release. It reports success only when both
succeed.

The probe cleanup fixture builds the guest probe source on the host
with fake lock, handle and thread calls. Worker threads run
synchronously. A failed release when the keeper handle is opened sets
the teardown error. So does a failed close of the owner handle in the
control round when the recovery release then succeeds. The ordinary
control round still reports PORT_CONFLICT while owned and PORT_OK after
release, with no teardown error.

`run.py --boot-token` runs the file-port, facts, restart-port, Setup
lock and probe cleanup fixtures with the focused APPLY fixture. It also
runs 22 rejected mutations. Two cover the facts entry. Three cover the witness key
and the UUID fallback in each direction. Six cover token reading,
creation and preparation, and two cover service-state checks. One
removes the APPLY hold. One removes the retirement exception, and one
extends it to boundaries before a hand-back. The exception also
requires a deferred file in the range. Every planned forward-only
boundary has one, so no fixture can reach that condition and it has
no mutation. Four lock mutations accept a timeout with a failed close,
ignore the release result, ignore the close result, and skip the
close after a failed release. Two probe mutations drop the teardown
error of the keeper release and of the control close.

The NT 3.1 import and manifest checks passed for SETUP.EXE and
RDCHCMD.EXE in nt3-4, nt-x86 and nt-x64.

The [A1 boot probe](../../tests/guests/a1-boot-readings/README.md)
linked the production restart and registry ports. The readings below
came from probe revision 1, which printed no revision. On each boot it
observed pending on two preview reads before APPLY. It established the
token under the Setup lock, then read it twice in preview while
still holding the lock. It did not check that the lock was released.
Each guest had one emulated reading through a warm restart on a disk
overlay.

| Guest | First boot, both reads | After warm restart, both reads | Active control set |
|---|---|---|---|
| NT 4.0 | `82DC4C3A` | `A4C57882` | 1 on both boots |
| XP | `6DAFF4C9` | `04198C1C` | 1 on both boots |

Both guest readings returned success. An earlier NT 4.0 run recorded
its first token, but the observer missed it because the boot output
preceded it on the same serial line. The table records the complete run.

The guest table predates the local nonce fallback and probe revision 8.
Revisions 2 to 7 were never run on a guest. Revision 8 prints
`A1 probe 8` and covers three acquisitions. In the first, preview
preparation fails and writes nothing. In the second, ownership of an
abandoned lock passes with PORT_PENDING and establishes the token. In
the third, a normal acquisition reuses it. Each acquisition is released
once on one path. A second thread must then acquire the lock, and each
round reports that result. A keeper handle holds the same mutex object
across all rounds, and a failed release when it is opened counts as a
teardown error. A control round closes the owner handle without
ReleaseMutex, keeping that handle until the close succeeds. A failed
close there counts as a teardown error even when recovery succeeds. The second
thread must then get PORT_CONFLICT, and PORT_OK after the keeper handle
releases the mutex. The control releases ownership on every exit after
its acquisition. Every worker thread error gives PORT_FAILURE, is
reported apart and stops the rounds. A second thread whose release or
close fails reports PORT_FAILURE. Ordinary rounds release through the
production unlock, and the suppression rounds share their single
second-thread verdict. The probe applies to NT 3.1 through
5.x and reports status 13 on NT 6.x, which reads the event log. After a failed join the worker
handles are left to process teardown. The two preview reads of the
token run after release. Three suppression builds each close the owner
handle without ReleaseMutex in one acquisition round and keep the rest
of the round. The probe README gives the procedure and the expected
lines. Revision 8 and the three suppression builds compiled
warning-free on the host and have not run on a guest.

Revision 8 readings on NT 4.0 and XP are owed. Each guest needs the
full serial line from before and after a warm restart, with the three
acquisition, preparation and second-thread results, the control
result and `threads 0 join 0 teardown 0`. Each guest also needs one
separate clean boot per suppression build, with PORT_CONFLICT from the
second thread in the selected round and `threads 0 join 0 teardown 0`. Readings of the updated nonce
on NT 3.x without a network adapter and of the nt-x64 token leg on XP x64 and Server 2003
x64 are also owed.

The probe cleanup fixture runs the whole probe and reads its line for
each injected failure: a keeper handle that does not release gives status
8 with `teardown 1`, a control handle that does not close gives status 7
with `teardown 1`, and a run without a failure gives status 0 with
`teardown 0`. The probe README has the cleanup table.

## A5 Setup monitor stop and leftover executable

With the original restart port, the fake desktop fixtures failed the
foreign-image, graceful-stop, forced-stop and refusal cases. The
leftover fixture also failed before Setup reported the retained file.
The completed restart fixture leaves a foreign RDCHMON alone, accepts
an absent monitor, closes an owned monitor, waits before force, and
keeps the transition pending if the handle stays live or a replacement
monitor appears on readback.

The focused APPLY fixture passed 13 checks. Upgrade stops the monitor
before the replacement write. Removal from the installed Setup image
reports RDCHID\\SETUP.EXE and retires ownership with no file delete or
remaining continuation. Ten mutations were rejected, covering these
process, ordering, retirement and reporting rules. The focused planning
run passed 292 checks and rejected 72 mutations. The focused facts run
passed 23 cases.

SETUP.EXE and RDCHCMD.EXE in each of nt3-4, nt-x86 and nt-x64 passed
the NT 3.1 import and manifest checks. Each image adds TerminateProcess,
VirtualQueryEx and PostMessageA, which are in the NT 3.1 export lists.
NtQueryInformationProcess is resolved at run time. The NT 3.1 retail
kernel accepts only the basic virtual memory query class. Its retail
loader uses the x86 list and full-name offsets used by the fallback.

The follow-up host fixtures rejected foreign window owners on both
desktop image readers and held a window match pending when PSAPI was
missing on NT 3.51 or the architecture was unknown. The installed-image
launch fact was set only for Setup running from its installed path.
A separately loaded SETUP.EXE could not take the leftover path. The
foreign-window, missing-PSAPI and separately loaded Setup cases failed
before the changes. The focused restart and Apply run
then passed, with 15 Apply checks and 14 mutations rejected. The
production facts and Apply fixtures also passed.

All six Setup images passed the NT 3.1 import and manifest checks.
Their static imports matched the preceding A5 build.

The [A5 process probe](../../tests/guests/a5-agent-readings/README.md)
is for the production path reader, graceful stop and exit readback.
The initial NT 4.0 and XP runs each reached stage zero and exit 17 in
one emulated guest. The initial NT 3.1 run stopped at the stage shared
by the installed child launch and the file inspection. The diagnostic
rerun separated those steps in one emulated NT 3.1 guest:

```text
A5 stage 4 foreign 2 owned -1 stop -1 readback -1 exit 0 NT 3.10 launch 0 inspect 4
```

The installed child appeared on the desktop. Its file inspection
returned PORT_FAILURE before the owned-process read.

The cause was in the file port: on NT 3.10 the descriptor read succeeds
with a reported length of zero. After the file port reads the length from
the descriptor, the NT 3.1 reading reaches the stop and the exit code:

```text
A5 stage 0 foreign 2 owned 0 stop 0 readback 0 exit 17 NT 3.10 launch 0 inspect 0
```

The A1 baseline that the A5 branch starts from already carries the
zero-length descriptor handling. The host record above is reproduced
against that file port.

### Image binding, input release, sessions and continuation

These readings postdate the guest runs above. The restart port now
binds a candidate to the installed file through the kernel's name for
its image mapping and the guarded headers before WM_CLOSE or an end.
It waits the status program's close window and release allowance, ten
seconds in all. It holds a stop pending when the program exits with
input owed or keeps its window, and ends the program only after its
window is gone. A process of another session that maps the installed
file, or that cannot be qualified, holds observation and Apply. The
process mocks bind each handle to one process and its requested rights.
APPLY reruns a pending stop on continuation, and cancellation reverses
it.

Against the earlier restart port, the fake fixtures failed the mapped
image, header, input-owed, kept-window, forced-end, other-session,
windowless-monitor and NT 3.1 binding cases. With the change, the
restart port fixtures passed. Twenty restart port mutations were
rejected. They cover the binding, the headers, observation, other
sessions, the window and exit code, the end without a window, and
termination without the right or through another process handle. The
focused monitor APPLY run passed 24 checks and rejected six mutations.
Two of them remove the continuation and the cancellation guard; the
new continuation and cancellation fixtures caught both. The default
APPLY fixture passed 16028 checks. In it, the interrupted-stop recovery
case now cancels to reach the inverse.

The status program's teardown fixture passed 12 checks. Its earlier
build failed the case where the break is still owed. Four mutations of
the window and exit-code contract were rejected.

All six Setup images and RDCHMON.EXE passed the NT 3.1 import and
manifest checks. Their static imports matched the preceding A5 build.
GetMappedFileNameA is resolved at run time from PSAPI.

On NT 3.1 and 3.5, which lack the image name query, the loader-record
fallback still finds a running monitor. Its stop is now pending, so the
earlier NT 3.1 stop reading no longer describes the production result.
Owed: the revised probe on NT 3.1, NT 4.0 and XP, covering the foreign
stop, the owed, kept and lingering children and the NT 3.1 pending stop;
a two-session reading on a terminal server or with fast user switching;
a close of the real status program while it holds a synthetic Ctrl; and
full update and removal readings with the installed monitor.

### Primary image, release acknowledgement, restart hold and Terminal Server

The restart port now requires the kernel's name for the primary
executable as well as for the base mapping, so a foreign process with a
secondary mapping of the installed file stays pending; before XP no stop
is offered. The status program stores a release mark in its window and
exits with a release code only when no injected input is owed. Setup
ends a still-running program only after reading that mark, and holds any
other exit for a restart of Windows. APPLY journals that hold apart from
a stop in progress and keeps it until the boot changes. On NT 4.0
Terminal Server, absence also needs a successful write open of the
installed file. The summary asks the user to close the status program
or to restart Windows; the wording is a draft.

The new fixtures failed on the earlier port, APPLY and summary. The
restart port fixtures passed, with 27 restart port mutations rejected.
The focused monitor APPLY run passed 27 checks and rejected ten
mutations, three of them on the restart hold. The status program
teardown fixture passed 12 checks and rejected five mutations. The
entry fixtures passed in both builds, and the five new summary
mutations were detected. The focused facts run passed 23 cases.

All six Setup images and RDCHMON.EXE passed the NT 3.1 import and
manifest checks. Each Setup image adds GetWindowLongA, which is in the
NT 3.1 export list. QueryFullProcessImageNameA and
GetProcessImageFileNameA are resolved at run time.

Owed: the revised probe on NT 3.1, NT 4.0, 2000 and XP, an NT 4.0
Terminal Server reading with the monitor in another session, a
two-session reading on XP or later, and a close of the real status
program while it holds a synthetic Ctrl.

### Close attempts across runs

APPLY now journals a stop as started, with its boot, before the close
can be posted. A stop that posted nothing returns to untouched and is
retried as usual. In the same boot a started or unconfirmed stop is
resumed: a monitor already gone gives no release evidence and stays
held until a restart, and each unconfirmed attempt records its own boot.
The restart port reports every posted close without release evidence
as unconfirmed.

The new fixtures cover a timed-out close followed by an exit between
runs, a run that ended after posting, and two unconfirmed exits across a
restart. Each was caught by a mutant of the change it tests. The
focused monitor APPLY run passed 38 checks and rejected 14 mutations,
and the restart port fixtures rejected 29. The default APPLY fixture
passed 16033 checks. The facts and entry runs passed. The six Setup
images passed the NT 3.1 import and manifest checks with the imports of
the preceding A5 build.

A stop journaled as started or unconfirmed in the current boot now
holds the transaction until Windows restarts. No later run in that boot
calls the port, so a retry without the window, an exit between runs or a
new instance of the same image cannot clear it, and cancellation and
recovery wait for the restart before they reverse the step. The fixtures
for a retry without the window followed by an exit, a new instance, and
cancellation before and after the restart each failed under a mutant of
the hold. The focused monitor APPLY run passed 46 checks and the default
APPLY fixture 16034 checks, with the interrupted-stop recovery case
cancelling after a restart. The restart port reports a close that timed
out as unconfirmed, and the probe expects that for its kept child. The
restart wording now covers a program that is still closing; it is a
draft.

A reversal asked for during the hold is now journaled with it, and the
first run after the restart reverses without the request being passed
again; the fixture failed with that journal entry removed. The
replacement fixture ends the closed instance unconfirmed and starts a
distinct one, which the held run leaves running without calling the
stop port. The summary fixture asserts the full draft sentences, and a
mutation that restores the earlier exit wording is detected. At this
tip the six Setup images again passed the NT 3.1 import and manifest
checks with unchanged imports.

Owed, on emulated or real guests:

- the revised A5 probe on NT 3.1, NT 4.0, 2000 and XP;
- NT 4.0 Terminal Server with the monitor running in another session,
  for the write-open refusal;
- two sessions on XP or later;
- a close of the real status program while it holds a synthetic Ctrl;
- full update and full removal with the installed monitor running,
  including a held stop, a restart and the following run.

Open Lows for a follow-up branch:

- The restart guidance does not name the command for the recorded
  operation, and the confirmation does not show the journaled reversal
  (`src/nt/setup/setupmain.c`).
- The two status program messages are drafts awaiting approval
  (`src/nt/setup/strings-draft.txt`).
- The guest readings listed above are owed.

Closed since: the step index of a held reversal is bounded before it is
used, with a fixture whose journal carries an index out of range, and the
reversal fixture loses power after the held cancellation and after the
restart and requires a closed journal.

## A2 Setup recovery after Last Known Good

The focused fixtures (`run.py --last-known-good`) exercise the Setup
facts and APPLY paths with simulated SYSTEM\Select, boot and
registration data. The SCM install route through RDCPS2 and the stock
Start runs once under each of the NT 3.1, 3.5, 3.51 and 4.0 facts
rows. The RDCHIDI install, takeover and upgrade fixtures run under NT
4.0 facts only. The Select and journal rules have no version-specific
branch, so the RDCHIDI routes on NT 3.1, 3.5 and 3.51 rest on that
shared code and on the owed guest readings.

Setup accepts Failed as the previous set only when it is a DWORD from
1 to 999, differs from Current, matches the journal plan's control
set, Select Current agrees with the boot reader, and the boot token
differs from the plan token. The fixture helper writes the full
four-byte DWORD. The format fixture covers a missing Failed, a REG_SZ
value, two-byte and eight-byte data, 0, 999, 1000 and 0x10001, and a
Current that is missing or of the wrong type.

The positive selection is Current 2, Default 2, Failed 1 and
LastKnownGood 3. Refusals cover Failed from an unrelated set, Failed
equal to Current, a Current that disagrees with the boot reader, and
the same boot token. The Failed==Current check is defence in depth.
The plan-set mismatch already refuses that recovery. In the ordinary
reboot fixture, a third party deletes the service key. The inverse
image guard refuses that deletion as recovery evidence, and Setup
leaves the recovery journal pending.

Install, takeover and upgrade cover Continue and Cancel, an absent
service key, a changed foreign Start, and a missing Start under a
retained foreign key. The RDCHIDI takeover fixture restores the
platform pointer and verifies it after the inverse boot. Upgrade
rollback restores the preceding image and keeps the committed
inventory. Once the journal closes, Failed alone cannot qualify an
inventory from a different control set, and Setup refuses it with
REASON_RECORD. The APPLY suite's own Last Known Good fixture still
expected the replaced policy and failed twice at the previous branch
head (4ac46595). It now expects REASON_EVIDENCE with no writes when
the selected set holds a stock Start on neither recorded side, and
REASON_RECORD with no writes for an uninstall after a later set switch
with no open journal.

Only the component's own RDC registration counts as undone when its
whole key is absent. In the SCM fixture the selected set already
holds the stock i8042prt Start, and Setup still restarts and verifies
stock input before it closes the journal. With the i8042prt key also
missing from the selected set, Setup holds the journal and leaves the
stock key absent. The same holds after a takeover when the selected
set lacks the plathidi key. A power cut after the RDCHIDI activation
Start reaches the hive, before the journal records the step, takes
the interrupted forward path. Setup then rolls back with the timed
input still pending. If another RDCHIDI value read fails while the
rest confirm the absence, Setup refuses with REASON_EVIDENCE. If that
read is pending, Setup reports pending. Neither case writes the
journal, and the same journal recovers once the value is readable.
At the inverse boot of the SCM fixture, on every facts row, a pending
read of the RDCPS2 service key reports pending and a failed read
ends with EXIT_FAILED and REASON_RECOVERY. In both cases the key read
decides before stock input is verified, neither writes the journal,
and the next run recovers. With the APPLY source before that change,
the pending case failed on all four rows: Setup counted the unread key
as a mismatch and failed the inverse boot. The failed read reached the
same result on both sources, but the earlier source verified stock
input first; the fixture checks that no input verification precedes
the key decision, which the earlier source fails for both reads.

With the APPLY source of the previous branch head (4ac46595), the new
fixtures reported 8 failures: the stock handback boot, the two
previous owner cases, the forward cut, and the failed and pending
reads. The Select format cases pass on both sources. The two Select
mutations show that these cases test the format and range rules. The
focused run on the current sources had zero failures and rejected all
21 mutations. All six Setup images passed the NT 3.1 import and
manifest checks. Each has 164 static imports, the same list as the
build from the previous branch head.

The [NT 4.0 Select probe](../../tests/guests/lkg-readings/README.md)
marks the default set, tags each COM1 reading, and records a selection
it cannot attribute as inconclusive. Success requires the booted set
to be the saved Last Known Good set, and every set number to lie in
1 to 999. `test_guest.py` covers a new set
number without the marker, which the earlier predicate accepted. Its loader selection reading on
NT 4.0 is owed: no run has completed yet. Guest readings after service
activation are owed on NT 4.0 and 3.51, and refusal or recovery
readings are owed on NT 3.1 and 3.5.
The end-to-end guest path requires the legacy file, image load and timed
input readers. The host fixtures simulate the timed confirmation.

## A4 shell items

Record 0011 section 7.6 applies these rules to NT 3.1 through 7.

| Host fixture | Observed result |
|---|---|
| Shortcut creation fails | Setup attempts the remaining items, completes the driver transition and reports the failing item in the final result. The failed item has no ownership record, only an unresolved write entry. |
| Shell write returns pending | Setup reports the pending item with the completed driver result. The warning survives the simulated restart and the unverified item has no ownership record, only an unresolved write entry. |
| Port publishes the item, then returns pending | The result names the item. The unresolved write entry survives a simulated power loss. A later uninstall reads the intended image and removes the item. A later install claims it after exact readback. A never-published write is cleared silently on removal. A replacement made after the pending write is kept and reported as an ownership conflict, and the entry is dropped. |
| Exact NT 4.0 facts with the other routes present | The plan has steps, including all four shell items, with the shell route bit cleared. Setup no longer refuses with reason 17 for that bit. |
| Missing item during removal | The Startup item disappears after planning. Setup completes removal without a warning for it and removes the remaining owned items. Shell port fixtures also read a missing Program Manager group and a missing Explorer path as absent. |
| Foreign shortcut | Setup completes install and removal with the pre-existing item in place, including when the fixture marks it replaceable. The planner also keeps the saved original for a previously owned item. |
| Owned shortcut replaced before removal | Setup keeps the replacement and reports an ownership conflict. Removal of the other owned shortcuts completes. |
| Shortcut retirement remains pending, then fails on retry | After each outcome, the shortcut and its ownership entry survive a simulated restart. Purge retains the installation identity and its keys, the installed SETUP.EXE and the Uninstall RDC WinHID item with their entries while the entry needs a retry. On NT 4.0 the Add/Remove entry is also retained. A later successful uninstall removes the shortcut, drops the entry and completes the remaining cleanup. |
| Uninstall RDC WinHID item retirement pending on NT 4.0 | The item retires before the Add/Remove values, so both retry routes and SETUP.EXE stay until a later uninstall removes them. |
| Shell route refuses qualification during removal | The item and its ownership entry are kept and reported as a failure, not an ownership conflict. A later uninstall with a qualified route removes the item and drops the entry. |
| Unqualified route reads the item absent during removal | The absent read is not taken as removal. The item, its entry, SETUP.EXE and the Uninstall RDC WinHID item stay. A later uninstall with a qualified route removes the original item. |
| Owned item update pending, then unreadable at apply while the NT 3.51 command is asked for again | Three attempts. The pending update records the first and the pending image. The second attempt cannot read the item, so no write is made and both recorded images stay, whether planning could not read the item or saw the first image. A later uninstall finds the first image and removes it. When the user deleted the item instead, an install that cannot see it reports a failure, not an ownership conflict, and the uninstall clears the entry with a removal write. When the plan saw the first image and the read works, the install completes the pending command, not the requested one. After that image is published late, the uninstall removes it. |
| Pending creation published after the first removal attempt | The first removal write stays pending and the unresolved entry is kept. An install that cannot see the item and reads it absent keeps the entry. After the late publication a second uninstall removes the item and drops the entry. |
| Completed removal write or foreign item while the port cannot settle the pending creation | The item is reported pending and the unresolved entry, SETUP.EXE and the record stay. In one case the creation is published after the completed removal write; in the other a foreign item stays visible. Once the port settles the write, the next uninstall removes the late item, or keeps the foreign item, reports an ownership conflict and drops the entry. |
| Retry through the installed Setup | The entry fixture runs a supplied command, SETUP.EXE /uninstall, with a supplied module path in %SystemRoot%\RDCHID. The entry derives from that path that the installed image is running, and parses the operation as uninstall. The APPLY fixture injects the same launch facts; it does not consume the stored item. The Uninstall RDC WinHID item holds that command. With the item held, the uninstall queues no self-removal, leaves no continuation, and the leftover branch releases nothing. The next uninstall removes the item, and SETUP.EXE removes itself at restart or is reported as retained. |
| Unresolved creation: the earlier write publishes while the port settles a removal | The creation publishes inside the first settlement, before the port has answered it and before a removal write. Settlement comes before every read, so the published item is seen. Setup keeps it and the unresolved entry, and a later uninstall removes it. |
| Unresolved creation replayed while the first request is outstanding | The install reports the item pending without writing and keeps the entry. Once the port settles, the next install claims the item. |
| Power cut while the removal request of a published, unresolved creation is outstanding | The resumed run asks the port to settle again before any readback. While it cannot, the item is reported pending and the entry, SETUP.EXE and the record stay. The removal then takes effect late, and the next uninstall ends the entry. |
| Power cut while an install shortcut request is outstanding, then cancel | The rollback restores the drivers and reports the item pending with the journal open while the port cannot settle. After the request publishes and the port settles, the next run removes the item and closes the journal. When that run cannot read the item, or its removal stays pending, the rollback stays pending with the journal open, and a later run removes the item and closes it. When the item reads absent but its removal is not yet on disk, the cleanup flushes it before the checkpoint, so a power cut at the closing barrier leaves it absent. When the route refuses qualification and reads the item absent, the rollback stays pending, and a later qualified run removes it. |
| Power cut during the first removal of an owned item | The resumed run asks the port to settle before any readback. While it cannot, the item stays owned and reported, with SETUP.EXE kept. A later uninstall removes it. |
| Retail shell adapter settle | The port fixture reports item writes settled, because they make no shell request, and refuses a group. |
| Resumed Setup summary | The console and dialog entry fixtures name an unresolved shell item on its own line and omit verified items. |

The focused apply fixtures passed 493 checks. The exact facts and shell
port fixtures reported zero failures. Twenty-nine shell item mutations were
rejected. They required the shell route, stopped on failure, held on
pending, treated an absent item as a failure, accepted a foreign item,
accepted a replacement as the retirement image, dropped an entry
after pending or failed retirement, treated a qualification refusal as
a replacement, removed the retry record while an item was held, retired
the Add/Remove entry before the Program Manager item, left an
unresolved write unrecorded, claimed it without readback, left the
item out of the result, accepted an absent read before the route
qualified, let an absent read clear an unresolved write, retired an
absent item without a removal write, took an absent read as a
replacement, overwrote the recorded images on a retry, wrote a new
command over a recorded one, ended an unresolved write without the
port settling it, verified an interrupted item from readback on resume, skipped settlement for a first removal on resume or before a rollback readback, closed a rollback before an outstanding item settled or after a failed readback or an incomplete removal, accepted a rollback readback before the cleanup pass, checkpointed a restored image before it was on disk, or kept the self-removal or the leftover
release of a held retry. The entry fixture mutations also rejected an
unnamed and an over-reporting summary.
The planner checks passed 293 checks and rejected 72 mutations. The
I2C facts regression checks passed 23 cases.

All six Setup images passed the NT 3.1 static import and manifest
checks. Their imported names and export lists did not change. These
are host results. Program Manager and Explorer still need exact item
write, readback and inverse routes on retail systems. Group creation
needs its own qualified transition. No guest run was made for A4.

The NT 4.0 uninstall leg of the real fact fixture (`trealapply.c`) starts from
the stored uninstall command: its text gives the request, the folder of
the program it names gives the launch facts through the production
adapter, and APPLY removes the installation and leaves the running
Setup to the user.

## A4b early NT shell items

The NT 3.1 Program Manager Groups capture includes a nonzero byte
after the first NUL. The focused fixture first failed on that reply.
The fixture also rejects a reply without a NUL and uses the NT 3.1
item bytes and NT 3.51 Startup bytes, including the bytes past NUL.
The injected DDE and COM ports exercise the production shell adapter.

| Command or check | Host result |
|---|---|
| Setup fixtures with `--shell-writer` | 69 argument checks, zero failures. Shell adapter passed and all 23 adapter mutants failed their named assertions. |
| Setup fixtures with `--shell-items` | 258 apply checks, zero failures. Shell adapter, lock and real facts fixtures passed. All 23 adapter, 10 planner and apply, and five lock mutants were rejected. |
| Setup fixtures with `--entry-only` | GUI and console entry fixtures passed, including dispatch to the helper before driver apply. |
| `build.py --out` for all Setup families | `SETUP.EXE` and `RDCHCMD.EXE` built for nt3-4, nt-x86 and nt-x64. All six passed the NT 3.1 import and manifest checks. |
| Static import comparison with A4 | Each image has 155 named imports, down from 164. The nine static USER32 DDE imports moved to runtime resolution. No static imports were added and the NT 3.1 export lists stayed the same. |
| `check_setup.py`, `check_names.py`, `check_log_keys.py` | All exited zero. The log inventory was refreshed for the two changed Setup header seals. |

The adapter fixtures cover personal group and item creation, colliding
names, scoped commands, partial failure, the delete-only 4009h
exception with absence readback, recorded-only removal, nonempty
group retention, different-account handling, cancellation, and saving,
loading and deleting links in both common destinations. The apply
fixtures check that shell failure leaves the drivers installed, shell
success adds no ownership entry, and pending shell cleanup retains
Setup and permits a later uninstall.

The Setup result reports shell work 1 for install, 2 for the helper,
and 3 for removal. Shell item indices 0 through 5 refer to the product
container, Settings, Read Me, Uninstall, RDCHMON and the temporary
Startup helper. Status numbers follow the Setup port status enum.

The existing NT 3.1 and 3.51 readings cover Program Manager primitives.
The NT 4.0 reading covers saving, loading and deleting probe links in
Common Programs and Common Startup. The installed flow still needs
guest runs on NT 3.1 and 3.51, and on NT 3.5 where practical. Those
runs cover extended AddItem quoting and DefDir, personal Startup,
another account logging on first, helper self-removal, RDCHMON on the
next logon, Startup disabled, cancellation before first logon,
wrong-account uninstall and retry, name collisions, failed add and
delete, and preserving Startup and a nonempty product group.

NT 4.0 still needs an installed-flow run in both common destinations
with quoted paths, working directories, uninstall arguments, name
collisions and an unlisted item in the product folder. All supported
shells still owe a Read Me launch check.


## A4b shell list removal, reverse and census

The default suite first failed four real facts checks on the A4b head.
The NT 3.1, 3.5 and 3.51 rows installed with an apply port that had no
simple shell hook, so the shell items entered the inventory and the
later uninstall refused its generation. The fixture now fills the hook
as the NT 3.1 to 4.0 adapter does. The NT 4.0 row with a Program
Manager shell failed because the facts named the shell items by the
detected shell while the planner names them under Start Menu on NT 4.0.
The facts now use the planner's rule. Each changed rule has a fixture
that a mutant restoring the earlier behaviour fails.

| Command or check | Host result |
|---|---|
| Setup fixtures with `--shell-writer` | 69 argument checks, zero failures. Shell adapter passed and all 30 adapter mutants failed their named assertions. |
| Setup fixtures with `--shell-items` | 291 apply checks, zero failures. Shell adapter, lock and real facts fixtures passed. All 30 adapter, 14 planner and apply, and five lock mutants were rejected. |
| Setup fixtures with `--entry-only` | GUI and console entry fixtures passed. |
| Real facts in the default suite | The legacy rows install, upgrade and uninstall with one simple shell call each way. Four new real facts mutants were rejected: the shell list counted as journal content, the shell list refused by the census, and the facts' shell names and set check by the detected shell. |
| Full default suite | On this branch alone the APPLY fixture fails two `last_known_good` checks, which have failed since the earlier Last Known Good change on this lineage; the stock Start on neither recorded side is now refused as evidence and the later set switch as a record. The fixture update for that behaviour is on another branch and not yet here. With that fixture update applied to the working tree only, the full default suite exited zero, with all 57 APPLY mutants rejected. The backup validation APPLY mutant had lost its anchor when the revalidation loop gained the shell-step guard and was re-anchored. |
| `build.py --out` for all Setup families | `SETUP.EXE` and `RDCHCMD.EXE` built for nt3-4, nt-x86 and nt-x64 and passed the NT 3.1 import and manifest checks. The import lists of all six images are unchanged from the A4b head. |
| `check_setup.py`, `check_names.py`, `check_settings.py`, `check_log_keys.py`, `test_package.py`, `git diff --check` | All exited zero. The log inventory was refreshed for the changed Setup header seal. |

The new adapter fixtures cover uninstall from another account with an
empty list, a damaged list on install and uninstall, a same-name
Program Manager item and an Explorer link with other values kept on
removal, removal readback that cannot be established, a create whose
execute timed out, and the helper on an abandoned lock. The group
reply fixtures carry the command field as sent, quoted, and quoted
with doubled quotes. The apply fixtures cover the reverse of an install
past the shell step with removal done and pending, a cancelled install
whose shell list is reported pending until the reverse reaches it, a
kept user item that does not hold uninstall, and an upgrade retiring
every component that removes the list. The census fixture lists
SHELL0.BIN and SHELL1.BIN alone, with a journal file and with an unknown
file. It also accepts the temporaries that a cut record write leaves,
which are no journal content.

Guest readings still owed, in addition to those of the A4b section
above: on NT 3.1 and 3.51 (and NT 3.5 where practical), the exact
DDE commands listed in record 0011 section 7.2.4.1, how the group
reply returns the command field of those items, removal of a
same-name item created by the user, and the reverse of an install
past the shell step, including the helper's removal from personal
Startup. On NT 4.0, the reverse past the shell step and a replaced
link kept on uninstall.


## A4b over the later-NT shortcut retry route

The A4b shell list now sits over the later-NT retry route. The early-NT
route keeps the installed Setup, its Add/Remove values and the identity
through the shared retry record rule while a shell list removal is
held, and its saved list, not an ownership entry, records an unresolved
write. Later NT records that write as before. The planner's Uninstall
step is retained the same way; the Program Manager item or link itself
is kept by the shell list until every other listed entry is gone and
the product container holds nothing else (next section).

The `--last-known-good` run first failed three real facts checks on this
base: the NT 3.1 row that withholds the exact shell route left it off
for the NT 3.5, 3.51 and 4.0 rows. Each row now restores the route.

| Command or check | Host result |
|---|---|
| `--shell-items`, `--shell-writer`, `--entry-only`, `--plan-only`, `--last-known-good` | All exited zero. The unresolved shell write mutant was re-anchored on the later-NT intent call. A new mutant that records an early-NT write as an ownership intent fails the simple shell failure fixture. |
| Full default suite | Exited zero, with all 58 APPLY mutants rejected. |
| `build.py --out` for all Setup families | All six images built and passed the NT 3.1 import and manifest checks. Against the base, each image drops its nine static DDEML imports, now resolved at run time, and adds none. |
| `check_setup.py`, `check_names.py`, `check_settings.py`, `check_log_keys.py`, `test_package.py`, `git diff --check` | All exited zero. |

The guest readings owed are those of the A4b sections above.


## A4b shell list: reverse, slots, containers and staged links

Each finding below has a fixture that a mutant restoring the earlier
behaviour fails.

- A plan reverses only the list entries it added. The list records the
  transaction that last worked it, its added entries and the helper
  state before it. A failed upgrade over an installed list removes
  nothing; a reverse of the plan that created the list removes its
  helper and erases the list; a reverse for another transaction
  changes nothing. The list work marks its step started, so an
  interruption during it is still reversed. Fixtures: the shell port
  reverse cases and the APPLY upgrade cut inside the list work, with
  mutants for whole-list removal, the transaction, the started mark
  and the reverse condition.
- The list is kept in two slots, SHELL0.BIN and SHELL1.BIN, each with a
  sequence and a checksum, written in place to the older slot. The
  in-memory volume fixture cuts an NT 3.1 write halfway: the earlier
  list stays readable with no staged file, the next write recovers,
  a damaged newer slot falls back to the earlier list and erasure
  removes both. The census fixture lists both slots. A linked Last
  Known Good row reverses an install whose shell reverse stays
  pending, then the census of the record directory with only the list
  passes.
- Program Manager group deletion compares the reply's backing field
  with the one saved at creation; another field keeps the group and
  reports it. The readings returned the group name in that field, so
  a same-name group the user recreated is told apart only where the
  field differs; the guest legs owe that reading.
- NT 4.0 links are saved under a staged name, read back and published
  with MoveFileA, which does not replace. A link that appears before
  publication is kept, and a stage an interrupted run left is replaced
  only when it is Setup's.
- The Uninstall item stays until every other listed entry is gone and
  the product group or folder holds nothing else, then goes before the
  container. Fixtures: a failed deletion and a user item in the group
  each keep it, and the final removal deletes it and then the group.
- An I/O or access failure reading the list holds uninstall as a failed
  shell step and keeps the list (record 0011 section 7.2.4.1), apart
  from format errors, which report a conflict and erase the list.
- Coverage added: an NT 3.x install whose scheduling returns pending
  completes with the item pending and a later uninstall removes the
  list; a /shellitems run that cannot open DDE keeps the work pending.
- The two diagnostic result templates "Shell work %u, status %u" and
  "Shell item %u, status %u" remain drafts in strings-draft.txt.

| Command or check | Host result |
|---|---|
| `--shell-writer` | 69 argument checks and the shell adapter with zero failures; all 42 adapter mutants failed their named checks. |
| `--shell-items` | 414 apply checks, zero failures; all planner and apply mutants rejected, including four new ones. |
| `--file-port` | Exited zero, with the three new shell list slot mutants rejected. |
| `--last-known-good`, `--entry-only`, `--plan-only`, `--facts-only` | All exited zero. |
| `build.py --out` for all Setup families | All six images built and passed the NT 3.1 import and manifest checks, with import lists unchanged. |
| `check_setup.py`, `check_names.py`, `check_settings.py`, `check_log_keys.py`, `test_package.py`, `git diff --check` | All exited zero. The full default suite was not run for this change. |

Guest readings owed, in addition to those above: on NT 3.1 and 3.51 the
group backing field after the user deletes and recreates the product
group, and the Uninstall item kept beside a user item; on NT 4.0 the
staged link published by MoveFileA in both common folders.


## Shell items per device type

Setup's facts know the components, not the device behind them. The
SMBus touch pad component gets "Touchpad settings" (the client with
/touchpad), and the serial and USB touch screen components get
"Calibrate touch screen" (/calibrate); both are refused on NT 3.1 to
4.0 in this release, so the second item does not appear there yet.
A touch pad, pointing stick or touch screen behind PS/2 or I2C HID is
known only to the running driver, and the driver's status rows have no
pointing stick kind, so "TrackPoint settings" is not created. The names
are Draft.

Fixtures, each failing under a mutant that restores the earlier
behaviour: the planner adds the touch pad item only for the SMBus
component and retires the item Setup created when an upgrade drops it;
the NT 3.x list takes the device items from the planner's items, sends
the exact AddItem command, schedules the helper again when the device
types change and removes an item whose type is gone; the later-NT
shortcut route names both items by their commands.

| Command or check | Host result |
|---|---|
| `--shell-items` with `build.py --out`, `--shell-writer`, `--plan-only`, `--entry-only`, `--facts-only`, `--last-known-good`, `--file-port` | All exited zero, run on the second build machine. 74 PLAN mutations rejected, two of them new; the shell writer list rejected its five new mutants. All six images passed the NT 3.1 import and manifest checks; the change adds no new system call, so the import lists are unchanged. |
| `check_setup.py`, `check_names.py`, `check_settings.py`, `check_log_keys.py`, `test_package.py`, `git diff --check` | All exited zero, run locally. |

Guest readings owed: on NT 3.1 and 3.51 the two AddItem commands of
record 0011 section 7.2.4.1 and the helper's removal of an item whose
type is gone; on NT 4.0 both links. The client switches are owed by
the client.


## A4b shell list settlement over the shell port settle answer

The shell list follows the port's settle rule on NT 3.1 to 4.0. A
Program Manager create that was not acknowledged stays unsettled in
the session that sent it: an absent readback there keeps the entry and
the product group, and removal is pending. The next session reads it
back first and settles it as created or takes it off the list. An NT
4.0 item is settled once no staged link of it remains and its
published name reads, and removal deletes a staged link that loads as
the item. The port's settle answer on these versions comes from the
list. Fixtures: an unacknowledged create, its pending removal in the
same session, a later session settling it absent and another finding
it landed, the settle answer for both, a removal that drops a staged
link and the settle answer while a staged link remains. Each has a
mutant.

| Command or check | Host result |
|---|---|
| `--shell-writer` | Exited zero on the second build machine; 55 shell writer mutants rejected, eight of them new. |
| `--shell-items` with `build.py --out` | Exited zero; all six images passed the NT 3.1 import and manifest checks. |
| `--plan-only`, `--entry-only`, `--facts-only`, `--last-known-good`, `--file-port` | All exited zero. |
| `check_setup.py`, `check_names.py`, `check_settings.py`, `check_log_keys.py`, `test_package.py`, `git diff --check` | All exited zero, run locally. |

Guest readings owed: on NT 3.1 and 3.51 an AddItem that times out and
lands after the conversation ends, read back by the next helper run.


### Open Lows for a follow-up branch

These fall below the Setup recovery requirement (drivers and input after
any interruption); each is reported by Setup and keeps the drivers.

- portshell.c change_item: ownership is recorded after the external
  create, so a power cut right after it can leave an item off the list.
  An intent before the create changes the saved list format.
- The settings client does not yet handle /touchpad or /calibrate.
- A same-name group the user recreated is still deleted when empty on
  NT 3.x, where the backing field holds the group name. To keep every
  group with such a field would leave an empty group behind each
  ordinary uninstall.
- The retail NT 3.x readings of record 0011 section 7.2.4.1 are owed.
- The result templates and device labels await wording approval.
- setupplan.c device_entries: an item retired by an upgrade that is then
  reversed is not made again.
- setupapply.c: the rollback guard that leaves the early-NT list out of
  the shell port settlement on an untouched step has no fixture. By
  reading, no journal reaches it.
- setupplan.c: a bus file replaced offline between a removal and its
  restart stays while the disabled service goes. Only the forward
  direction is left then, so keeping the service needs a kept-object
  outcome in the record.
- portreg.c remove_key: a value another program adds to the hosted entry
  between the count and the deletion goes with the entry. Keeping the
  entry instead would leave it behind every uninstall.

Fixtures and planted faults since then: a readable foreign file at a
staged name, one that appears before the reservation, a blank stage, a
stage on a replaced drive; quoted boot.ini titles, a third fixed drive
and an empty C:; the item of a driver whose removal is held; a driver
file missing from the package or changed there, which leaves out that
driver alone; the class value and the image of the hosted entry at the
check boot of an upgrade; a claim of the panel and a platform record
that come after the plan; a platform input driver that needs the bus
driver; the longest serial choice; the folder of a leftover temporary
held while the file goes; a package that cannot be withdrawn; an x64
upgrade cut at every call, after which one inventory is the worker's;
a filter value SetupAPI cannot give; rows of wide letters in the
window. Each planted touch fault must fail a named check of its
fixture, not any one.

Closed since, each with a fixture and a planted fault: the first-logon
helper keeps its work pending until every item had its attempt; a staged
Uninstall link no longer holds its folder; an unreadable published link
keeps the settlement pending; an NT 4.0 link whose final readback fails
is not marked as a create that can still land; a driver held in an
upgrade keeps its item; a forward-only resume repeats the early-NT list
work; and record 0011 describes the later-NT device items as planned
only.

## Immediate file route

These are host readings on the MSVC 6.0 fixtures (`run.py --file-route`
and the default suite). No guest has run this route.

The file port fixture runs on a modeled volume. Each handle names one
open object with its access and sharing. A file with a delete
disposition keeps its name until its last handle closes. A rename
honours the replace flag against an occupied destination. Only a volume
flush makes data and names durable. It exercises absent create, owned
update and removal on FAT and NTFS, and rejects a changed live token,
alternate stream, second link, reparse point, junction and short
alias. FAT performs no security query. On NTFS the upgrade fixture seeds
the installed descriptor with a distinct group and an audit entry. The
staged image must carry both. Every descriptor read requests the SACL.

Each cut runs from before the image saves through publication. It
covers file creation, writes, metadata and descriptor updates,
closing a writer or deleter, flushes, renames and the disposition. Each
cut is checked both as observed and as at the last volume flush. The
saved intent must account for the live before or after token, or for
an absent slot with the proof and stage of the same plan, step and
direction. Recovery alternates between completing the step and
restoring the before token. The saved original is then verified. After
the plan closes, no proof, stage or temporary may remain. Every unlink
and rename must happen with all ancestors held open without delete
sharing.

The rule fixtures cover the following:

- Evidence from another plan with the same token pair does not qualify
  an absent slot.
- Closing the plan leaves a stage that is not its exact image.
- The route is advertised on NT 3.1 FAT, NT 4.0 NTFS, XP and 7. It is
  not advertised on NT 6.2, HPFS, an unknown filesystem, without the
  native setter, or on NTFS without SeSecurityPrivilege.
- Observation holds on HPFS, and on NTFS without the privilege.
- On NT 6.1 the label is read and the stage descriptor is written with
  the SACL, the label and the protection requests.
- A stage that cannot be held for delete leaves the target unchanged.
- A reader sharing delete keeps the name pending. After it closes, the
  absent slot is qualified and the step completes.
- A destination that appears after the last check stays and the stage
  remains.
- Immediate stream EOF on a nonempty file and a stream size that
  differs from the file size hold the read pending.
- An ancestor that reports a reparse point only through its handle is
  refused.
- A stage is flushed and read back before publication and reused only
  while it is its exact image.
- One link-tracking object ID stream after the data stream leaves the
  token unchanged, and the upgrade completes. A second object ID, a
  named one and an extended-attribute stream are each a conflict.
- A read-only present image holds the file effect before planning and
  holds upgrade and removal with no change. Restoring a read-only image
  over a plain one is held the same way.
- An unlink refused after the proof is written keeps the original and
  a proof bound to the step, on FAT and NTFS. A retry completes the
  step, and a rollback closes the plan with nothing left.
- A stage that cannot be removed at plan close fails the plan erase and
  keeps the plan. The next close removes the stage and the plan.
- A foreign file under a stage temporary name, larger than the image,
  holds the staging and survives retirement. A stage temporary cut at
  each point of its write and given stale data is removed on the retry,
  and the step completes, on FAT and NTFS. At least three cut points
  leave a temporary, with the private and with the image descriptor.
- On NT 3.1 to 4.0, as on XP, the legacy RDCHIDI.SYS is placed,
  replaced and removed through the common route, leaving nothing behind.
  This lifts the earlier hold on a present legacy preimage. The facts
  fixture (`trealapply.c`, `--legacy-exact`) checks that the image step
  is refused where the file route is not advertised, and that an
  unrelated file still takes the common file effects.

The APPLY fixture (`real_file_route` in `tapply.c` with
`tfileapply.c`) routes the displaced driver image of the PS/2 install
through the real file port. The private stores run on the modeled
volume on FAT and NTFS. Each modeled effect is cut from the step's
first image save through its last write, both as observed and as at the
last flush. Recovery goes through APPLY until the journal closes. The
image must then be the original or the intended image, with no proof,
stage or temporary left. The single reading reported 995 checks with
no failures.

The focused run rejected 40 port mutations and 2 APPLY mutations. The
port mutations cover creation, unlink in replacement and removal,
foreign images, streams, links, reparse points and aliases, the proof,
the stage volume flush, FAT and NTFS descriptor handling, publication
with replacement, the plan binding, retirement, route qualification,
HPFS, the SACL and label, ordering of the stage hold before the unlink,
stream evidence, handle-checked ancestors, the legacy RDCHIDI.SYS route
and the ancestor hold. Ten more cover the object ID (refused, extended
attributes admitted, a second one admitted), read-only images (unlinked,
staged, planned), a plan closed with its retirement incomplete, a foreign
temporary counted as a retirement failure, and temporaries deleted by
name at staging and at retirement. Three more compare the data of a cut
stage temporary, accept one larger than the image, and refuse one with
the image descriptor; the first and the last fail the cut model. The
APPLY mutations omit the interruption proof and skip retirement. The
tapply fixture with the fake port reported 14 checks with no failures.
The legacy exact run rejects a mutant that describes the legacy image
without the file route, and one that skips the common file facts for
it, which hold a read-only legacy image before planning.

All six entry images passed the NT 3.1 import and manifest checks.
Their import lists are unchanged from the earlier A3 branch head.
GetKernelObjectSecurity, SetKernelObjectSecurity and
NtSetInformationFile are resolved at run time. OpenProcessToken,
LookupPrivilegeValueA and AdjustTokenPrivileges were already imported
and are in the NT 3.1 export lists.

Retail guest readings are owed on FAT NT 3.x and NTFS NT 4.0 and XP.
For each, observe install, update, rollback and removal and inspect the
primary and refused names after each operation. Verify that
SeSecurityPrivilege is enabled. Check the descriptor round trip with
the SACL, including an audit entry on the installed image and an
auditing parent for a new file. Verify that a held ancestor cannot be
renamed during the operation. Verify checked-handle rename into the
held parent and unlink, the delete-pending name while another reader
shares delete, and a collision at rename. Also verify backup stream
enumeration and its size evidence, loaded-image sharing, removal of
proofs, stages and temporaries at plan close, and the effect of
interruption on data and namespace durability. A Vista or 7 reading
of the label round trip is also owed.

The XP leg also owes these readings. Create a Start item that tracks
RDCHCF32.EXE, confirm that the file then has an object ID, and run an
upgrade and an uninstall: neither may hold, and the object ID is gone
after the replacement. Mark an installed file read-only and check that
the upgrade and the removal hold before any change. Leave a foreign file
under a stage temporary name and check that it holds the staging and
survives the plan close. Hold a stage open without delete sharing at
plan close and check that the close fails, the plan stays and the next
run completes the close.

## PS/2, SMBus and I2C HID drivers on whole recorded machines

test/trecorded.inc sends whole PCs with NT 3.1, 3.5, 3.51 and 4.0 through
the product's own fact adapter and ports. No owner, guard or effect hook
is set, so a machine is admitted only by what its registry and services
say. Fifteen machine states run on each version, from the first reading
to the finished uninstall, or to the refusal with its reason. Further
cases cover an install whose driver does not serve its ports, a touch pad
with an SMBus side that is found on the second run, a PC with the
platform's I2C bus driver that has gone by the uninstall, and each owner
write with the other owner in each state. The planted faults in
RECORDED_MUTATIONS remove or fix one reader, guard or route each; the
check fails on every one.

### What the systems report before the install

Retail guests, a PS/2 keyboard and mouse, nothing of WinHID installed.

| | NT 3.10.528, NTFS | NT 3.50.807, FAT | NT 3.51.1057, FAT | NT 4.0.1381 SP1, FAT |
|---|---|---|---|---|
| KeyboardPort and PointerPort | Port 0 of each, i8042prt | The same | The same | The same |
| Length of the port map text | 57 with its final NUL | 57 | 57 | 57 |
| i8042prt | Running, Start 1, Tag 1, Keyboard Port | Running, Start 1, Tag 1, Pointer Port | Running, Start 1, Tag 1, Pointer Port | Running, Start 1, Tag 2, Keyboard Port |
| ImagePath of i8042prt, Kbdclass and Mouclass | None | None | None | System32\DRIVERS\ and the file |
| ConnectMultiplePorts, Kbdclass and Mouclass | 0 and 1 | 0 and 1 | 0 and 1 | 0 and 1 |

### Guest readings

The keyboard, a mouse button and the pointer are driven from outside the
guest and counted inside it.

| Reading | NTFS: NT 3.1, 3.51 and 4.0. FAT: NT 3.5, 3.51 and 4.0 |
|---|---|
| Install, restart, check, uninstall, restart, finish | Setup returns 3, 0, 3 and 0. RDCPS2 serves after the first restart and i8042prt after the second. Keys, button and pointer work before the install, under RDCPS2 and after the uninstall. The driver and its service are gone. |

| Reading | NTFS: NT 3.51 and 4.0. FAT: NT 4.0 |
|---|---|
| RDCPS2.SYS deleted after the install | No keyboard at the next start. Last Known Good from the boot loader brings i8042prt and the input back. On NT 3.51 the next run closes the undone install and says so. On NT 4.0 that takes one more restart. |
| Power cut right after the install | RDCPS2 serves at the next start, the next run completes the install, and input works. |

These runs showed what no host fixture had: NT 3.1 and 3.5 end a program
that asks a registry key for its details and leaves out one of the
results, file times on FAT change with a restart on NT 3.51, and on
NT 4.0 Setup could not name the file of its running status program, so the
uninstall there did not finish until the loader's record was accepted.
On NTFS, NT 3.1 and 4.0 give a file's security descriptor back with its
parts in another order and mark a SACL that is not there, so Setup took
its own staged file for a foreign one and undid the install.

Owed: a touch pad with an SMBus side and an I2C HID device through Setup,
the failed start and the power cut on NT 3.1 and 3.5, and any install
on HPFS, which record 0011 holds.

## A6 serial and hosted touch on NT 3.1 to 4.0

Record 0011 section 7.6.9. The focused run (`run.py --legacy-touch`,
also in the default suite) builds `tapply.c` with `ttouch.inc` and
reads, on the fake ports:

- the serial install order (image, service key with Start 4, Parameters
  with DisableKeyboard 1 and SerialDevice, SerialTouch, the Mouclass row,
  Start 1 as the commit, then a check boot with the serial check on the
  effective port and the released check as its inverse);
- DisableKeyboard per version from the qualification table (all zero),
  a flipped entry on 3.5, 3.51 and 4.0 and never on 3.1, and an existing
  keyboard stream held;
- the port checks: a boot entry's debugger on the effective port (also
  through SerialDevice), a Sermouse pointer on the controller, Sermouse
  with an unknown controller, an unmappable SerialDevice, two SERIALCOMM
  entries with one target, a missing link, missing evidence and an idle
  service that names no port;
- a foreign Services\RDCTSER, Services\RDCTOUCH and Drivers\RDCTOUCH,
  and another host entry that claims a shipped ID;
- a Services\RDCTSER key SCM does not list, held and not adopted, and an
  unread one held;
- foreign content under Services\RDCTSER: the removal held before any
  change, and the service deletion of a removal and of a rollback held
  with the service disabled, each completing once the content is gone;
- a host that starts too late: the hosted component held with its own
  reason while serial touch installs, the notice for a request and for a
  found panel, none without either and none with an early host, and the
  device record name of the shipped panel; an apply beside it installs
  serial touch and the SMBus driver and writes nothing for the hosted one,
  and an upgrade beside it leaves a bound hosted driver as it was;
- the hosted prerequisites, the per-version activation hold (pending,
  no write), the entry order with the hosted IDs only, and no
  Services\RDCTOUCH;
- the serial lifecycle: repair without change, the generation flip, the
  old generation kept while any set names it and when the reading is
  unknown, a held second upgrade into a referenced slot, the cleanup
  once unreferenced, and removal whose deletion waits while Last Known
  Good still names the image;
- an install rollback and an upgrade rollback that restores the old
  selector before removing the staged generation;
- the hosted lifecycle (flip, held binding change, removal);
- a registration lost with a failed control set for each component;
- the pure all-set reference rule and the shipped ID claim test;
- a power cut at each edge of every port call during serial install
  (914 cuts), hosted install (812) and a combined generation flip (91),
  each followed by a restart: every durable state boots an enabled
  registration whose selector names a present image, and the rerun
  completes or reverses.

`touch_parity` compares the hosted HardwareIds with the ids that
src/include/touch-ids.txt tags hosted, read by touch_ids.py, and the hosted Parameters with rdctouch.inf
RDC_Params and RDC_TranslateDefault; `default_parity` now includes
RDCTSER against RDCTSER.INI and RDCTSER.REG. `serial_parity` compares the
compiled RDCTSER service row with the same two files and the controller
words of `/serial=` with the driver's list (twser.c); wrong Type,
ErrorControl and Group values are each rejected. Thirty-one planted faults
(commit ordering for each component, generation retention, the
referenced staging slot, the debug port check, the Sermouse pointer
check, a late host accepted, a late host refused at apply, a found panel not reported, a notice without
a panel or with an early host, a device record matched by its prefix, the
foreign-entry holds, an adopted unlisted key, removed foreign
content, a restart asked for foreign content, a held inverse service deletion
that stops, the test-only ID filter, a shipped id bound without its
hosted tag, the all-set
reference rule, the other-entry claim check, the claim test, the
hosted activation hold, the DisableKeyboard rule and its retained
value, a held inverse deletion that stops the rollback, a deletion the
inverse could select, the serial check boot and the LKG rows) each
build and fail their named fixture (test machine B, single reading). The input
port fixture (`tinputops`) shows a mouse-only RDCTSER leaves Kbdclass
untouched, with its mutant. `targs.c` covers `/serial=` and
`/noserial`, with the words the driver would idle on refused. The facts
fixture (`tfacts.c`) reads the names under Services\RDCTSER through the
real adapter code and its deletion guard, and maps the SERIALCOMM value
names read on NT 3.1, 3.5, 3.51 and 4.0 (Serial0, with COM1 linked to
\Device\Serial0) to the link form. Planted faults restore the whole-name comparison and prefix a full
name. The same fixture reads the host's own service: an early group,
a boot start (Start 0, SCSI miniport), Start 3, a late group, no group and an unread group list, and a panel's
device record after an unreadable one. The registry port fixture
(`tportfile.c`) compares a host's group with both input class groups,
including a group listed twice. The restart port fixture reads
the driver's refusal of its port in the running boot, names the port and
keeps the component, and takes an incomplete answer for no refusal; the
entry fixture shows the notice.

All Setup images build and pass the NT 3.1 import check; the new
QueryDosDeviceA use is resolved at run time (runtime-names.txt).

### Guest readings of serial and hosted touch

Emulated devices in QEMU; no real touch screen has read this route.

Hosted USB touch: RDCTOUCH under a WDMHOST test build over
rdc-usb-windows 0.2.0.0, with a Setup built to list the test ID of the
QEMU usb-mtouch device. One run installs, restarts, reads a tap and a
drag, unplugs and replugs the device, runs the check, removes, installs
again and takes it back with `/recover`, reading the PS/2 mouse on the
way. Each row passed its 39 checks.

| System | NTFS | FAT |
|---|---|---|
| Windows NT 3.1 | Passed | Not read |
| Windows NT 3.5 | Passed | Passed |
| Windows NT 3.51 | Passed | Passed |
| Windows NT 4.0 | Passed | Passed |

Serial touch through Setup was read on Windows NT 4.0 with NTFS, with
the QEMU serial touch model: install, restart, a tap and a drag that
reach the pointer class driver, check, removal and its finishing run.
No keyboard port was made.

Not read: serial touch through Setup on NT 3.1, 3.5 and 3.51 (the
driver itself was read on all four, `rdctser-guest.md`), the physical
keyboard beside hosted USB touch, and the keyboard stream that would
change a version's table entry.

The real adapter's touch facts (SERIALCOMM, links, boot.ini, the
hardware description, host claims and the per-set references) have no
host fixture of their own yet.

## Undo of an install whose drivers do not serve

SCM only marks the service of a running driver for deletion and deletes it
at the next restart. The service port of `trecorded.inc` now does the
same. With that, the undo stopped at the first deletion. RDCPS2 alone gave
the ports back but Setup did not ask for the restart; beside RDCHIDI
(`trecorded.inc`) or RDCTSER (`ttouch.inc`) the undo stopped before
i8042prt was enabled again. An install now registers every service
disabled before the class rows and the first owner write. The undo
switches the ports back, asks for the restart and deletes the services
after it. All three cases pass, and two planted faults that register a
service late are rejected.

A file or service that cannot be deleted still stops an undo where it
stands, for example while another program holds a driver image open. On
NT 3.1 to 4.0 the undo therefore gives the ports back before its ordered
reversal: it disables the port drivers the plan enabled and enables again
what Setup disabled, flushed, so the next start has a keyboard and a
pointer whatever fails afterwards. The rest of the undo stays in the
journal for a later run. `ttouch.inc` fails each file and service
deletion of one undo in turn, as a held object and as a failed write,
and finds the ports back every time.

### Guest readings of the undo

Windows NT 3.51 and 4.0 with NTFS, in QEMU. Setup installs RDCPS2 and
serial touch; before the restart the image of RDCPS2 is replaced by one
whose DriverEntry fails, so the next start has no keyboard. The next run
of Setup undoes the install, and the keyboard and pointer are read again
after each later restart.

| System | Result |
|---|---|
| Windows NT 3.51 | Passed. The undo run gives the ports back and asks for a restart. After it the keys and the pointer work, the run after it says that the change is undone, and both still work after one more restart. |
| Windows NT 4.0 | Passed for the keyboard and pointer only: they work after the restart that follows the undo and after two more. The rest of the undo was not seen to finish. The unattended run after it ends with work pending and asks to be run again interactively, and a later unattended uninstall is refused. The interactive run was not read. |

An earlier form of this leg damaged the image where the loader
relocates it, so that Windows stopped, and read the input after the
reading window had closed. Both were faults of the test rig. An NT 4.0
that never had Setup installed gave the same empty readings.

## I2C bus driver on NT 3.1 to 4.0

`trecorded.inc` runs whole PCs through the product's own fact adapter
(record 0019, section 4), on the NT 3.1, 3.5, 3.51 and 4.0 rows: a PC without
a bus driver (file, disabled service, bus driver on, RDCHIDI on, one
restart, a second run without bus steps, the removal in reverse order),
a bus file equal to the package's (used, and left by the removal),
another bus file, another registration that does not run, a record of the
platform's Setup or one that cannot be read, that record appearing after
the install, and a bus file changed after the install (used, and left by
the removal), an upgrade with another bus file (refused), and a first
start that fails (undone, neither driver left). On the NT 3.1 row RDCHIDI
gets no keyboard port. Planted faults each build and fail their named
check (`run.py --recorded NAME` selects them). `targs.c` covers `/i2c`
and `/noi2c`, `tentry.c` the check box, and `trestartport.c` a bus driver
that is registered and did not start.

A status program that did not run when an uninstall was planned can start
from its Startup entry after the restart. Setup stops that one too, after
the same checks of its image. `trestartport.c` reads the stop with a plan
that expected no program, and `late_agent` in `tapply.c` an upgrade; the
planted fault that calls it a conflict is rejected.

### Guest readings of the I2C drivers

Retail guests in QEMU with an emulated DesignWare I2C controller and an
I2C HID touch screen beside the PS/2 keyboard and mouse. Setup ran as
`RDCHCMD /i2c /unattended`; no real device has read this route.

| Leg | Build | Result |
|---|---|---|
| NT 3.1 and 3.51 NTFS, 3.5 FAT: install, restart, check, repeat, uninstall, restart, finish | 0bd98cbb | Pass. RDCHIDI and plati2c are listed and running after the restart. The touch screen moves the pointer, and PS/2 keys, button and pointer work beside it. After the uninstall and its restart both services and files are gone and PS/2 input works. |
| NT 4.0 NTFS: power cut 10 s into the install | 0bd98cbb | Pass. Windows starts with PS/2 input, the next run goes on, and both drivers run after the restart. |
| NT 4.0 NTFS: the full round | 0bd98cbb | Fail. The drivers were installed and removed as above, but the last uninstall run ended in recovery at the stop of the status program. |
| NT 4.0 NTFS: the full round, with the status program closed before the uninstall and started again by the next logon | 39ba8060 | Pass. Setup stops it and the uninstall finishes. |

Builds are named by their commits before the merge. The checker of the
legs on 0bd98cbb took the marker of a later reading for the one on the
running drivers and reported that line as failed. The verdicts above come
from the same saved logs with that comparison corrected; the first form
of the check gave its old lines again.

These legs also showed that SCM refuses DependOnService on a driver that
starts with Windows, and drops a service from its list at the next start
when the value is there. An earlier build had the value: the drivers ran,
but Setup could no longer find or remove RDCHIDI.

Not read: a real I2C device on these systems, NT 3.1 and NT 4.0
on FAT with the I2C drivers, an upgrade over an installed bus driver, a
failed first start of the bus driver, a power cut on NT 3.x, and the
check box itself with a click. Pictures of the window were taken on
NT 3.51 and 4.0.

The last review of this work did not end in agreement. It held one point
as Medium: removing the I2C drivers does not look for a running plathidi,
an input driver of rdc-platform-drivers, installed by hand after this
Setup, whose pointer would lose its bus. That driver was never released,
so the maintainers accepted the point as Low.

`plain_texts` in `tentry.c` reads the plan and result texts of the window
and the console: the list for an install, an update that drops a driver, a
removal with and without `/purge` and nothing to do, a part left out,
and each result. The numbered
steps must stay in the log and in the console's preview. `list_rows_fold`
reads how long lines continue. Planted faults for both.

In `tinf_engine.c`, `setup_missing` installs from a package without one INF.
`setup_maker_later` puts a maker's driver on a device after WinHID, and
after an interrupted run. `setup_worker_pair` also holds the installed
64-bit part, or its inventory, open during an upgrade. `setup_upgrade`
also lets Windows refuse the withdrawal of the older package. `tshell.c`
puts a torn link, a blank file and a text file at the staged names of a
Start menu item. Each has planted faults.
