<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Slice 6 collector host readings

These are single host readings for the first part of record 0010, slice 6.
Commands ran from the worktree root unless shown otherwise. In the PowerShell
examples, $scratch names the authorized scratch directory. In WSL the
equivalent directory is $scratch_wsl. PLATFORMDIR and WATCOM name the
supplied platform checkout and build kit in the active shell.

## Fail-before readings

- `TMPDIR="$scratch_wsl" gcc -std=c89 -pedantic -Wall -Wextra -Werror -Isrc/include -fsyntax-only src/core/diag/test/tearlydiag.c`
  exited 1 before the collector header existed. After the declarations and
  image entry points were added, the link below exited 1 on the missing
  collector functions, including the event, refusal, evidence and log paths.
- `python -I -B src/core/diag/test/tearlysinks.py` exited 1 before the
  new sink check was defined. The passing fixture covers renamed input,
  conditional emission, refusal and evidence writes, a sink alias, and
  C, assembly and assembly include references. The fixture sources are
  strings and are never executed.
- `python -I -B src/vxd/test/logcheck.py keyboard .` exited 1 after the
  DOS keyboard check was added and before the queue-full message was
  removed. It identified the conditional `kprintf` in `plat_key`.

The collector link that exposed the missing symbols used these inputs.
The completed suite adds `src/core/diag/earlydiag.c` to this link.

```sh
TMPDIR="$scratch_wsl" gcc -std=c89 -pedantic -Wall -Wextra -Werror     -Isrc/include -o "$scratch_wsl/s6-tearlydiag"     src/core/diag/test/tearlydiag.c src/core/diag/rdchdiag.c     src/core/diag/hidlog.c src/dos/dosdiag.c src/vxd/diag386.c
```

The strengthened collector fixture compiled and exited 1 against the
append-only collector. It observed the old served state after a stop,
an extra entry and premature exhaustion of the table. With the typed
reason field declared, it also observed missing decline and fallback
reasons and acceptance of invalid observations. The 9x fixture passed
696 checks during both failing runs.

## Passing readings

| Command | Result |
|---|---|
| `sh src/core/diag/test/build.sh` | 696 diagnostic checks and the Slice 6 collector fixture passed. See the target-specific compile readings below. |
| `python -I -B src/vxd/test/logcheck.py keyboard .` | Passed, including the DOS keyboard path. |
| `python -I -B scripts/check_log_keys.py` | Exit 0. |
| `python -I -B scripts/check_log_keys.py --platform-dir "$env:PLATFORMDIR"` | Exit 0 with the platform source list. |
| `python -I -B src/core/diag/test/tearlysinks.py` | The inert diagnostic sink fixtures passed. |
| `& "$scratch/s6-life.ps1"` | The RDCHID lifecycle fixture reported 3758 checks, 0 failed. The scratch script uses the RDCHID service and control fixture recipe from src/vxd/test/test.cmd. It builds thident.obj, thidlife.obj, hidi2c.obj and thavedisk.obj and runs the linked host executable. |
| `sh src/vxd/test/build.sh` | 42 coexistence checks passed. |
| DOS and 9x `ps2test` recipes from kbc-command-byte.md | Both exited 0 and reported `ps2: ok`. |
| Open Watcom 2 `wcc386` with the `CF` flags from src/vxd/build.cmd, for hidlog.c and diag386.c | Both compiled with exit 0. |
| `git --no-optional-locks diff --check` | Exit 0. |

The new collector fixture checks separate DOS and enhanced storage and tags,
levels 0 through 2, suppression of duplicate refusal lines, the closed
start head, the wrapped ring and its oldest byte, and bounded output.
It exercises refusal replacement, the overwrite count, attempt counts,
clear-on-start and both record stores at level 0. It republishes a device
before and after the evidence table fills and verifies stable detection
indices, rejection of a seventeenth distinct device, typed decline and
fallback reasons, and clearing the reason on full service.
The 9x fixture checks mixed framework and wrapper log order,
head retention, an append longer than the ring, partial reads and deferred
serial behavior.

A separate defect-injection reading used
`python3 -I -B "$scratch_wsl/s6-mutants.py"` in WSL. It compiled the same
collector fixture against twelve temporary variants, one at a time. Every
variant exited 1 at the expected assertion. The variants gave the enhanced
image the DOS tag, admitted retries at level 1, skipped the start head,
reversed the ring, lost the overwrite count, disabled evidence at level 0,
disabled refusals at level 0, allowed a partial log payload, appended
when state changed, replaced the original detection index, reported
success for a seventeenth device, or zeroed the disposition reason.

## Fallback, hand-off and privacy readings

These are single host readings. Before the changes, the new collector
fixture exited 1 on the missing level-2 detection lines, the failed
handoff with a full table, the retained PS/2 disposition, and the SMBus
step and text. The typed fallback fixture failed compilation because the
fallback entry point was missing. The inert privacy fixture exited 1
because the keyboard audit accepted a fixed message gated on the queue
inside kq_move, and the assembly include scan accepted references to
existing diagnostic sinks.

After the changes, the collector and inert privacy fixtures exited 0.
At level 0 the enhanced collector wrote the PS/2 protocol-loss refusal
with its protocol step, short text and FALLBACK flag. A full start cleared
that slot and its flag and text. The unavailable SMBus host decoded as
step 9, reason 40, with its short text. At level 2 the collector emitted
one line per detection, identified by its wire index. The full-table
PS/2 to SMBus hand-off kept index zero, replaced the active bus and
disposition, and added no line. A detection at level 1 stayed quiet
when it was updated after raising the level. The privacy fixtures
rejected both the queue-dependent message and the assembly include
references, and both log-key scans passed on the real inputs.

The full diagnostic host suite reported 696 checks and zero failures.
See the target-specific compile readings below. Both 9x CF objects
compiled. The lifecycle fixture reported 3762 checks and zero failures.
Coexistence reported 42 checks and zero failures. Both PS/2 variants
reported `8042 command byte: ok` and `ps2: ok`. The baseline 9x fixture
also reported 696 checks and zero failures. All 19 defect injections
were rejected, including the previous 12 and changes that dropped the
fallback flag, skipped clearing, mislabelled the step, erased the reason
text, keyed evidence by bus, repeated a detection line or logged it at
level 1. The strict platform pin
check still exited 1 on checkout HEAD, and the read-only comparison
of every referenced platform file with the pin still exited 0.
No guest readings were made.

## Refusal wire fields, device lines and sink coverage

Before the changes, the collector fixture compiled and exited 1. The
setting, protocol probe and protocol recovery records each yielded zero
for both detail fields. The serial record yielded zero for its port.
Two I2C devices produced detection indices 00 and 01, but the refusal
and lifecycle lines omitted the indices. The inert fixture also exited
1 against the original checks. All three low-level writers were accepted
inside a DOS key-queue predicate, in an unapproved C source and in an
assembly include.

The previous compile command trace showed the DOS sources receiving the
locked VxD segment and package flags and the 9x wrapper missing WIN9X.
The script exited 0 with those arguments. With the corrected argument
lists, Open Watcom 2 compiled the following objects in separate output
directories using the referenced platform headers.

| Target | Flags | Sources |
|---|---|---|
| DOS | CF from src/dos/build.cmd | rdchdiag.c, core hidlog.c, earlydiag.c, dosdiag.c, platdos.c |
| Windows 3.x enhanced mode | VCF from src/dos/build.cmd | rdchdiag.c, core hidlog.c, earlydiag.c, diag386.c |
| 9x | CF from src/vxd/build.cmd, including WIN9X and PKG_HID | rdchdiag.c, core hidlog.c, VxD hidlog.c |

The collector fixture passed with assertions on the version 1 wire
offsets for reasons 1, 32, 33 and 55 at level 0. It rejected missing
and mismatched detail metadata. The two I2C devices shared a controller
and used distinct addresses and refusal reasons. The fixture checked the
individual records and exact indexed ring lines, issuing the refusals in
reverse detection order. The DOS and assembly guards rejected all three
codec sinks, and the repository scan also rejected direct calls from an
unapproved C source.

The diagnostic fixture and its 9x baseline each reported 696 checks and
zero failures. The lifecycle fixture reported 3762 checks and zero
failures, coexistence reported 42 checks and zero failures, and both PS/2
variants reported `8042 command byte: ok` and `ps2: ok`. The keyboard
check and both log-key scans exited 0. All 28 defect injections were
rejected, including the previous 19, two wrong-index variants and one
variant for each of the seven required detail values. Diff whitespace,
ASCII and working-tree line ending checks passed. The strict platform
HEAD check exited 1. The referenced-file comparison exited 0. No guest
readings were made.

## Stable refusal identity and startup decisions

Before the collector change, the expanded fixture compiled and exited 1.
Two I2C devices with unknown PCI location and address 15h shared a refusal
slot. Their lifecycle line and both pending Normal refusal lines were
missing, and the platform-absent record had flags zero. The selected-cause
fixture then failed to compile because the API lacked an explicit
disposition and wait values. The inert fixture exited 1 after both scans
accepted fixed output gated on pending input in an unrelated C helper.
The repository scan also accepted direct debug-port output in an assembly
include.

The collector fixture now passes with distinct stable detection IDs and
identical wire identities, including the same ACPI path and PnP ID.
It checks separate slots and attempts, clearing only the selected device,
and indexed lifecycle lines. It decodes the ACPI path and PnP ID from the
refusal and evidence answers. Before publication it records two reasons
for one device, with one repeated reason, then records the same reason
for the other device. The exact Normal log contains one indexed line for
each distinct decision and the indexed stop. Republishing emits no extra
line. A successful start before publication also preserves the pending line.

The selected-cause fixture decodes an I2C reset failure as both a hard
decline and a fallback, with the same cause. It checks the separate
SMBus no-answer reason and its bus address, the platform-absent flag,
and both wait fields. Unavailable platform and unavailable SMBus host
remain distinct from those device failures. Refusal slots use the wire
identity plus the image-local detection ID. The detection ID stays in
collector storage, and the version 1 record keeps its existing offsets.

Both source scans reject the inert refusal writer, evidence writer,
log capture, registry write and debug-port calls outside the named
keyboard routines. The fixtures cover calls in new C files and
key-predicate calls in files that already use the sinks. Both scans
reject immediate debug-port output in an assembly include and accept
ordinary controller output. The inert sources are never executed.

The host and 9x baseline diagnostics each reported 696 checks and zero
failures. Coexistence reported 42 checks and zero failures. The lifecycle
fixture reported 3762 checks and zero failures on Windows and WSL.
Both PS/2 variants, the touch host suite, the keyboard and repository
log-key scans, package names, settings, and DOS, enhanced-mode and 9x
compile-only checks passed. The collector rejected all 35 injected
defects, including the previous 28 and new variants for slot lookup,
clearing, deduplication, deferred emission, the platform flag, timing
and the ACPI identity. The strict platform check and NT host suite
stopped at the platform HEAD mismatch. All referenced platform files
compared equal to the pin. No guest readings were made.

## Refusal association, cause text and indirect input predicates

These are single host readings. Before the changes, the inert fixtures
exited 1 because both source scans accepted a registry write after a
key-dependent return or behind a local assigned from pending input.
Both accepted a key-gated level change and register-loaded debug-port
output. The NT keyboard fixture also accepted a key-dependent return
before a fixed log message. The fixtures are inert source strings.

The collector fixture compiled and exited 1 on exact cause text, duplicate
logging across a PS/2 to SMBus hand-off without a start, and acceptance
of a reason 23 decline. After the snapshot accessor was declared, the
association fixture failed to link until the collector supplied it.

The collector fixture now passes. Refusals with identical version 1
identities map to distinct evidence indices when written in reverse
detection order. Reusing a slot replaces its association. An unpublished
device yields RDCH_UNKNOWN until it has an evidence index. The indexed
log lines include the typed cause, and the same reason stays quiet across
the bus hand-off until a successful start. Reason 23 is accepted only
as a fallback. HID reset failure remains valid as a decline or fallback.

The inert fixture, the DOS and NT keyboard checks, and both repository
log-key scans passed. The ordinary controller output cases and the
protected-mode exception reporter remain accepted. The diagnostic suite
and 9x baseline each reported 696 checks. DOS, enhanced-mode and 9x
compile-only checks passed. The lifecycle fixture reported 3762 checks
on Windows and WSL, and coexistence reported 42 checks. Both PS/2
variants and the touch host suite passed. Package names, settings,
ASCII, working-tree line endings and diff whitespace passed. The
collector rejected 40 injected defects, including wrong association
after reverse-order writes, stale association on slot reuse, missing
cause text, bus-keyed deduplication and a reason 23 decline.

The strict platform check and NT host suite exited 1 at the platform
checkout HEAD mismatch. All referenced platform files compared equal
to the pin. No guest runs were submitted.

## Pending refusal capacity and keyboard privacy

These are single host readings. The collector fixture compiled and
exited 1 before the change. Filling the evidence table with other
devices left the first indexed refusal absent from the Normal ring.
A sequence of successful starts before publication also dropped a
rearmed refusal. Both source scans accepted eight inert cases before
the change, covering key data in a record member, emission dependent
on a member or a loop continue, and direct or register-loaded debug
port output through C and assembly aliases.

The collector fixture now passes. Filling the evidence table releases
pending lines for unindexed IDs, and further refusals for those IDs
keep their records without occupying line slots. The fixture publishes
a device after more than 16 starts and checks that the oldest pending
history is dropped, the current refusal still emits, and a repeat
stays quiet. The existing 40 collector defect cases and three new
variants were rejected. The new variants kept impossible pending
lines, admitted new ones after the table filled, or counted cleared
history against the active-pair limit.

Both source scans reject the eight inert cases. The fixture also
accepts ordinary controller output, fixed output through an approved
debug-port alias, and a fixed writer call after the loop has ended.
The DOS and NT keyboard scans and the repository scans with and
without the platform source list passed. The diagnostic suite and 9x
baseline each reported 696 checks, the lifecycle fixture reported
3762, and coexistence reported 42, all with zero failures. Both PS/2
variants, the touch host suite, the DOS, enhanced and 9x compile-only
checks, package names, settings, ASCII, line endings, new-file SPDX
and diff whitespace checks passed.

The strict platform pin check and NT host suite stopped at the
platform checkout HEAD mismatch. All referenced files compared
equal to the pin. No guest jobs were submitted.

## Sink arguments and plain-mouse fallback

Single host readings. Before the fixes, both source scans accepted
inert copies of a key byte passed to a log or by address to a file
writer. Both also accepted a key-dependent loop break and a helper
return that gated a refusal writer. The collector fixture rejected the
build's behavior because reason 32 was accepted as a decline in both
paths and absent companion locations were zero. The NT input fixture
observed an extra log when removing a port with a rejected Ctrl break.

Both scans now check taint in sink data arguments and analyze helpers
that return key-dependent values within the same source file. The audit
conservatively rejects recognized key predicates and tainted references
in a function containing an emission call unless the reference is
allowlisted. This covers the loop cases even when lexical guards cannot
account for the eventual emission. Allowlisted co-occurrence still
requires independent sink arguments and guards. The NT removal path
clears the rejected break while emitting only the port lifecycle log.

The inert fixtures and the DOS and NT keyboard scans passed. All 26
NT host privacy fixtures passed. The NT input fixtures reported 243
WDM and 208 legacy checks with zero failures, using staged headers
whose hashes were checked against the fixture layout.

The collector passes with reason 32 rejected as a decline and accepted
as a fallback in both wire paths. Both absent companion fields decode
as RDCH_UNKNOWN. All 47 collector defect variants were rejected,
including separate variants for decline in each path and a zero in
each companion field. The diagnostic suite and the original 9x baseline
each reported 696 checks, coexistence reported 42, and the lifecycle
fixture reported 3762, all with zero failures. Both PS/2 variants, the
touch host suite, DOS, enhanced and 9x compile-only checks, both
repository scans, package names, settings and text checks passed.

The strict platform pin check, full NT host suite and native 9x test
batch stopped because the available platform checkout has a different
HEAD from the pin. Every referenced platform file compared equal to
the pin. No guest jobs were submitted.

## Emission control flow and typed collector decisions

Single host readings. With the previous audit, the inert fixture
exited 1. Both scan entry points accepted full-source copies with a
report byte selecting the log level, a fixed port-removal log guarded
by a pending break, serial output gated by the DOS queue, and a
key-dependent call through two helpers to the start writer. The NT
keyboard entry point also accepted the pending-break case. The copies
were scanned as text. The collector fixture compiled and exited 1
because reason 32 accepted incompatible identities and evidence, and
an orderly stop emitted at Normal.

The audit checks every sink argument, including the level and
destination, and tracks local assignments, buffer copies, guarded
jumps, loop exits and key-dependent helper returns. The same-file
call graph applies those checks to direct and transitive callers of an emitting
helper. Reviewed keyboard report and lifecycle paths still require
key-independent emission arguments and control. The inert fixture
also covers a copied report byte selecting the level, a registry
write, an arbitrary output port variable, and loop control that
affects an earlier or later writer.

The collector accepts reason 32 as a PS/2 fallback and publishes it
only as a plain PS/2 mouse on the PS/2 route. The fixture compares
the collector storage before and after each rejected call. An
orderly stop is quiet at Normal and emits at Diagnostic. Typed
refusals still emit at Normal. The collector fixture rejected 45
injected variants at the expected assertions, including separate
variants for each new fallback check and for Normal-level stops.

The inert fixtures, both repository source scans, the DOS and NT
keyboard checks, and the NT privacy fixtures passed. The collector
fixture passed. The current and baseline 9x diagnostics each reported
696 checks, coexistence reported 42, and the native lifecycle fixture
reported 3762, all with zero failures. The legacy and WDM NT input
fixtures reported 208 and 243 checks using the staged, hash-checked
inputs. Both PS/2 variants, the touch host suite, the DOS, enhanced
and 9x compile-only checks, package names, settings, ASCII, line
endings and diff whitespace passed. The strict platform pin, full NT
host suite and native 9x batch stopped at the platform checkout HEAD
mismatch. All referenced files compared equal to the pin.

## Structural privacy rule and cause checks

The sections above record the pattern audit, which looked for the forms
a key value could take on its way to a sink. Each review found a new
form. Record 0010, section 6, now states a structural rule, and the
pattern audit was removed. scripts/check_log_keys.py checks the
collector schema in src/include/rdchearlydiag.h, the call graph of the
collector and shared writer symbols, and the seals and input-path
references in scripts/log-keys-inventory.txt. The DOS and enhanced
compile-only check in src/core/diag/test/build.sh reads the OMF objects:
the collector objects import only each other and compiler helpers, and
platdos.obj and kbc.obj import no collector symbol. Single host
readings on the rebased tree follow.

Before the changes:

- The cause fixture `test_cause_function` compiled and exited 1. The
  collector stored and published an I2C device with the SMBus no-answer
  cause, wrote the I2C address as the SMBus address, and accepted the
  served-by-another-driver state with reason zero or reason 1.
- The schema fixture `test_identity_schema` did not compile: the header
  took the ACPI path and device id as text pointers, the probe answer
  as a byte and the COM port as `unsigned`.
- The four probes of the previous review passed the pattern audit: a
  write through a pointer into an NT log level, a file static gating a
  refusal store, a COM1 port in DX with `out dx, al`, and the E9h port
  in DX with `rep outsb`.

After the changes:

| Command | Result |
|---|---|
| `sh src/core/diag/test/build.sh` (WSL, WATCOM and PLATFORMDIR set) | tdiag 696 checks, the collector fixture, the DOS, enhanced and 9x compile-only checks and both object checks passed. |
| `python -I -B src/core/diag/test/tearlysinks.py` | The structural fixtures passed. Each changes the tree in memory and expects the named rule to reject it. |
| `python -I -B scripts/check_log_keys.py` | Exit 0, with and without `--platform-dir`. |
| `python -I -B src/vxd/test/logcheck.py keyboard .` and `nt-keyboard src/nt/ntinput.c` | Both passed. |
| `sh src/vxd/test/build.sh` | 42 coexistence checks passed. |
| `src\vxd\test\test.cmd` with a clone of the platform at the pin | RDCHID life 3762, tvxdlife 1047, t_host 101, Have Disk 162, control numbers 21 and the other suites passed. The run stopped at `modtest.py --owners`: the layout hash of src/core/smbus/dos9x/smbtp.c in src/vxd/test/layout.txt differs from the file on the base commit, which this slice does not change. On the later base with the layout fix the suite passed in full (see the second pass). |
| `python -B src/nt/test/hosttest.py` with the same clone | Exit 0: 1558 steps passed, including the NT keyboard data check and the keyboard log check. |

The collector now rejects a cause outside the device's function and a
served-by-another-driver state without reason 2, on both the record and
the evidence path, and leaves both stores unchanged. It takes the ACPI
path as name segments and the id as id words, rejects characters
outside the ACPI name set, and writes `\_SB_.I2C0.TPD0` and the id
text into the version 1 fields. It rejects a probe answer above FFh,
an unknown protocol, a setting code outside section 4.6 and a COM port
outside 1 to 4.

All four earlier probes are now rejected: the NT probe by the seal of
src/nt/ntinput.c, by the constant-level rule and by the NT keyboard
check; the two assembly probes as an unsealed assembly source; the
file-static probe by the seal of src/vxd/vxddiag.c.

### Second pass: edges out of the sealed units, system key sources

A later review rebuilt nine bypasses on the tree above, and all nine
passed the audit:
- logging in hidparse.c, an unsealed callee of the NT I2C keyboard path;
- logging in the DOS and 9x report engine;
- a deleted collector header, after which the check skipped;
- a kbdclass callback, a low-level hook, a BIOS key buffer read and an
  INT 16h call in new units;
- a raw report written into the ring of the USB touch minidriver.
Against the previous checker the new fixtures in tearlysinks.py exit 1
with 14 failures. The PS/2 aux polled fallback (reason 23) and the
missing aux interrupt (reason 34) were rejected for the PS/2 function,
and the touch pad function took the PS/2 hardware causes. The extended
`test_cause_function` did not compile, because reason 34 had no
enumerator.

The fixes:
- hidparse.c, touchhost.c, twhid.c, the DOS and 9x ptp.c, hidmouse.c and
  rdctouch.c are input-path units.
- Every reference out of a sealed unit into an unsealed one is an
  inventory line.
- Units using the system key sources are sealed.
- The check never skips. The planted trees in src/nt/test/hosttest.py
  pass `--no-structure`.
- Listed units must exist.
- The writer calls of rdctouch.c and report.c are listed with their
  arguments.
- Input-path units take a constant level and a literal or reviewed
  format.
- The object check also reads hidmouse.obj and ptp.obj (DOS) and
  rdch386host.obj (enhanced). It does not read i2c.c, platvxd.c or
  dosent.asm, which this script does not compile.
- The collector accepts reason 23 for PS/2 as a fallback, and reason 34
  for PS/2 as a decline.
- The touch pad function takes reasons 1, 2 and 3 only.

After the fixes:
- All nine bypasses and both controls fail the checker.
- The structural fixtures pass.
- `build.sh` passes: tdiag 696, the collector fixture, the
  compile-only checks and both object checks.
- `check_log_keys.py` passes with and without the platform, and so do
  both logcheck modes, names, settings and coexistence (42).

On the base with slice 2, src/dos/core/rdchdos.c, which keeps the DOS
key queue, is an input-path unit. The assembly units rdchdrv.asm and
rdchentry.asm are sealed. The seals of kbc.c, kbcoutcome.h and hidtrace.h
were renewed after reading their slice 2 changes: a DOS resident
variant of the controller hand-over, and no-op logging macros in the
resident build. `src\vxd\test\test.cmd` then passed in full, including
RDCHID life 3762 and the installer and INF checks. The NT host suite
passed 1558 steps on the preceding base.

### Third pass: data edges, key helpers and operation tables

A delta review found three more bypasses, all accepted by the audit:
- a corent.c log of the control block key queue `cb->kq`;
- a log in the touch key helper `tw_key_scan`;
- an NT image operation table entry replaced by a logging wrapper.
The fixes:
- corent.c, hostopt.c, pnp.c, pnpin.c, twcfg.c and descbuild.c are
  sealed as input-path units, and so are the NT image units.
- Any unit using the key queue members, or registering a sink or an
  operations table with an input path, is sealed.
- Edges include names reached through macros of sealed headers.
- Record 0010 now separates the collector rule, which is the guarantee,
  from the tree-wide tripwire, and lists the tripwire's limits.

All three bypasses, the earlier nine and both controls fail the
checker. The fixtures, `build.sh`, both logcheck modes, coexistence
(42) and the remaining script checks pass.

The shared and arrived-file changes are separate commits: the shared
codecs, ring and 9x wrapper; the arrived src/nt/ntinput.c change, which
removes a line whose emission depended on a pending Ctrl break; the
collector; the shared checkers. The arrived src/dos/platdos.c change
is no longer needed because task 5.11 removed the key-queue line.

## 9x comparison

The same tdiag fixture reported 696 passed and 0 failed both with the
original 9x wrapper and codecs from 2c31486d and with the extracted ring
and updated codecs. Run the host suite first to generate the stand-in
core.h under build/host-diag. The baseline link uses the working fixture
and declarations with only the two original sources.

```powershell
$out = Join-Path $scratch 's6-baseline'
New-Item -ItemType Directory -Force $out | Out-Null
git show 2c31486d:src/core/diag/rdchdiag.c | Set-Content -Encoding ASCII "$out/rdchdiag.c"
git show 2c31486d:src/vxd/hidlog.c | Set-Content -Encoding ASCII "$out/hidlog.c"
```

```sh
out=$scratch_wsl/s6-baseline
TMPDIR=$out gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding     -DPKG_HID -Ibuild/host-diag -Isrc/include -Isrc/vxd -o "$out/tdiag"     src/core/diag/test/tdiag.c "$out/rdchdiag.c" "$out/hidlog.c"
"$out/tdiag"
```

The strict platform pin check, `& scripts/check-platform-pin.ps1`, exited 1
because the supplied platform checkout's HEAD differs from the pin. The
following read-only comparison exited 0 for all referenced platform files.
The DOS and VxD objects and the lifecycle fixture used that checkout.

```powershell
$pin = (Get-Content src/platform.commit -TotalCount 1).Trim()
$refs = Get-Content src/include/platform-files.txt |
    ForEach-Object { ($_ -split '#', 2)[0].Trim() } | Where-Object { $_ }
git --no-optional-locks -C "$env:PLATFORMDIR" diff --exit-code $pin -- @refs
```

The early collectors have no live producer. Each producer is added to the
reviewed producer list of scripts/check_log_keys.py with its review.

The DOS and enhanced entries have a caller-owned storage contract. Image
startup, placement verification, live producer wiring, INT 2Fh and the
module refusal bridge await the corresponding image and transport work.
