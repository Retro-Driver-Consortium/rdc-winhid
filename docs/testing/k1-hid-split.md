# K1 HID split

Single host readings for record 0012, section 3, and record 0017,
section 3.4. The trace replay ran with GCC x86 multilib under WSL.
Windows Python drove the NT host fixtures and the image builds. The
platform checkout matched src/platform.commit. No guests ran.

## Trace replay

Set PLATFORMDIR to the WSL path for the pinned platform checkout.
Run from the repository root. The trace runner verified the frozen
inventory and compared the observation bodies byte for byte. Source
identity headers record the inputs to each build. The ledger had
zero entries.

| Build group | Matching scenarios |
| --- | ---: |
| nt-legacy | 16 |
| nt-wdm | 16 |
| dos9x-plain | 6 |
| dos-redirect | 6 |
| dos9x-pkg-hid | 6 |
| Total | 50 |

| Command | Exit | Observation |
| --- | ---: | --- |
| `sh src/core/hid/test/trace/run-trace.sh` | 0 | All 50 observations matched. |
| `sh src/core/hid/test/trace/run-trace.sh --mutations` | 1 | Expected mismatch in both NT keyboard-consumer traces after changing usage 85h in a temporary copy of hidkeyboard.c. |
| `gcc -std=c89 -pedantic -Wall -Wextra -Werror -fsyntax-only -I src/include src/core/hid/hidwalk.c src/core/hid/hidkeyboard.c` | 0 | Both shared units compiled with the portable types and without NT headers. |

## NT fixtures and images

Use Windows paths for PLATFORMDIR, MSVC6DIR, NTDDKDIR and WINDDK71DIR.
The host suite and legacy build used MSVC 6.0, with the NT 4.0 DDK for
the images. The WDM build used WDK 7.1. See the follow-up results
for the complete NT host suite.

| Command | Exit | Observation |
| --- | ---: | --- |
| `python -B src/nt/build.py all -PlatformDir "$env:PLATFORMDIR"` | 0 | RDCHMON passed its NT 3.1 import check. RDCPS2, RDCSMB and RDCHIDI passed the NT 3.1 to 4.0 import and map checks. |
| `python -B src/nt/build_wdm.py all both -PlatformDir "$env:PLATFORMDIR"` | 0 | All three images passed their import and map checks on x86 and AMD64. |

## Repository checks

| Command | Exit | Observation |
| --- | ---: | --- |
| `python -B scripts/check_names.py` | 0 | Passed. |
| `python -B scripts/check_settings.py` | 0 | Passed. |
| `python -B scripts/check_log_keys.py` | 1 | The initial run found stale seals and new call edges from the split. |
| `python -B scripts/check_log_keys.py --update-inventory` | 0 | Refreshed the input inventory. |
| `python -B scripts/check_log_keys.py` | 0 | Passed with the refreshed inventory. |
| `git --no-optional-locks diff --check` | 0 | Passed. |
| `python -B src/core/diag/test/tearlysinks.py` | 0 | Structural privacy fixtures passed. |

## Step 3 - DOS and 9x pointer wrapper

Single host readings for record 0017, sections 3.4 and 3.5. The DOS
and 9x pointer wrapper uses HidWalk for descriptor traversal and
GetBits for field reads. The four images that link hidmouse.c each
map one hidwalk.obj and one HidWalk symbol. The PS/2-only RDCHCORE.BIN
and RDCHID.386 builds have no pointer HID dependency.

The replay used GCC x86 multilib under WSL and the pinned platform
checkout. All 50 observation bodies matched byte for byte with zero
ledger entries. This includes six cases each in dos9x-plain,
dos-redirect and dos9x-pkg-hid. The frozen manifest and captures were
verified. Report walks now use HidWalk's four global saves, sixteen
report slots including ID zero, and one- through thirty-two-bit field
callbacks. The replay covers the frozen descriptors. No guest ran.

| Command | Exit | Observation |
| --- | ---: | --- |
| `sh src/core/hid/test/trace/run-trace.sh` | 0 | 50 matching observation bodies. |
| `cmd.exe /d /c src\dos\build.cmd` | 0 | DOS and both move-check VxDs linked. |
| `cmd.exe /d /c src\dos\build-hid.cmd` | 0 | DOS PS/2 core and loader built. |
| `cmd.exe /d /c src\vxd\build.cmd` | 0 | 9x image linked and passed the DDB and logging checks. |
| `cmd.exe /d /c src\vxd\build-386.cmd` | 0 | 3.x enhanced PS/2 image built. |
| `cmd.exe /d /c src\dos\check-movecheck.cmd` | 0 | Move-check output passed its packaging check. |
| `cmd.exe /d /c src\vxd\test\test.cmd` | 0 | Pointer/option, lifecycle, staging and ownership tests passed. |
| `cmd.exe /d /c src\vxd\test\run.cmd` | 0 | WinFix helper tests passed. |
| `sh src/vxd/test/build.sh` | 0 | GCC coexistence and enhanced host fixtures passed. |
| `python -B src/vxd/test/modtest.py --i2c` | 0 | I2C host fixture passed 101 checks. |
| `sh src/core/i2chid/dos9x/test/i2ctouch-mutants.sh` | 0 | I2C baseline passed and every mutation was caught. |
| `python -B src/dos/test/hid_map.py` | 0 | DOS PS/2 map gate fixtures passed. |
| `gcc -m32 ... src/dos/test/rdchdos.c` | 0 | Built the PS/2 resident ownership fixture with the flags in s2-dos-ps2.md. |
| Resident ownership fixture and its named cases | 0 | Ownership, handoff and recovery fixtures passed. |
| `python3 -B src/dos/test/rdch_loader.py "$out" --images` | 0 | Resident admission and linked headers passed. |
| `python3 -B src/dos/test/rdch_routes.py "$out"` | 0 | DOS BIOS and Windows routes passed. |
| `python3 -B src/dos/test/rdch_rollback.py "$out"` | 0 | DOS loader rollback passed. |
| `python3 -B src/dos/test/rdch_entry.py "$out"` | 0 | DOS real and VCPI call dispatch passed. |
| `python -B scripts/check_names.py` | 0 | Passed. |
| `python -B scripts/check_settings.py` | 0 | Passed. |
| `python -B scripts/check_log_keys.py --update-inventory` | 0 | Refreshed three seals. |
| `python -B scripts/check_log_keys.py` | 0 | Passed after the inventory update. |
| `python -B src/core/diag/test/tearlysinks.py` | 0 | Structural privacy fixtures passed after the inventory update. |
| `sh src/core/diag/test/build.sh` | 0 | Host diagnostics, compile-only and object audit checks passed. |

The baseline is the K1 split before this step. The table totals Watcom
map segments in bytes before and after. Code includes entry headers.
Initialized data includes the VxD _LDATA segment. BSS and stack are
listed separately from initialized data. File bytes are measured after
the build completes, including VxD page layout.

| Map (image) | Code | Initialized data | BSS | Stack | File bytes |
| --- | ---: | ---: | ---: | ---: | ---: |
| core.map (PLATCORE.BIN) | 95640 to 96436 | 9319 to 9319 | 69798 to 69798 | 24576 to 24576 | 104962 to 105758 |
| vxd.map (PLAT.386) | 107624 to 108420 | 10977 to 10977 | 73418 to 73418 | 0 to 0 | 140496 to 140496 |
| vxd9x.map (PLAT.VXD) | 154718 to 155514 | 17491 to 17491 | 119454 to 119454 | 0 to 0 | 200755 to 200755 |
| rdchcore.map (RDCHCORE.BIN) | 29492 to 29492 | 736 to 736 | 25430 to 25430 | 24576 to 24576 | 30229 to 30229 |
| rdchid.map (RDCHID.VXD) | 147137 to 147933 | 13628 to 13628 | 153280 to 153280 | 0 to 0 | 184052 to 188148 |
| rdchid386.map (RDCHID.386) | 48612 to 48612 | 896 to 896 | 28595 to 28595 | 0 to 0 | 58201 to 58201 |

PLATDRV.SYS remained 18624 bytes and RDCHDRV.SYS remained 18064 bytes.
The DOS flat-image resident end moved from 80034AC0h to 80034DD0h,
a 784-byte increase after segment alignment.

## Step 4 - Keyboard ring output

Single host readings for record 0017, section 3.4. The ring uses
caller-owned state and accepts the eight-byte boot-format key set.
A refused group leaves its transition pending. A report or poll
then reconciles the latest set with the accepted set, processing
key breaks, modifier breaks, modifier makes, then key makes. Reset sets the
desired state to empty and uses the same replay. If an untimed retry
accepts a new repeat key, its initial delay starts at the next
millisecond reading. Timed polling suppresses repeats on calls that
begin dirty.

The GCC fixture passed 157 rows, including 17 comparisons against
the NT event stream. It checked the set 1 group boundaries and bytes,
PrintScreen with changing modifiers, both Pause sequences, mapped
usage keys, report conversion and rollover, two-source isolation,
writer refusal at each position in the change and reset streams,
typematic timing, and millisecond clock wraparound. The WSL trace
replay matched all 50 frozen bodies byte for byte with an empty
ledger (16 each for NT legacy and NT WDM and 6 each for DOS/9x
plain, DOS redirect and DOS/9x packaged HID).

Use the platform checkout pinned by src/platform.commit. The WSL replay
used MSYS_NO_PATHCONV=1 and PLATFORMDIR pointing to that checkout.
For the GCC command, H is src/core/hid and K1_RING_OUT is writable
scratch. For the Watcom check, WATCOM points to the Open Watcom kit.

| Command | Exit | Observation |
| --- | ---: | --- |
| `gcc -std=c89 -pedantic -Wall -Wextra -Werror -I src/include -I "$H" "$H/test/tkbd_ring.c" "$H/hidkeyboard.c" "$H/hidwalk.c" -o "$K1_RING_OUT/tkbd_ring"` | 0 | C89 build under WSL. |
| `"$K1_RING_OUT/tkbd_ring"` | 0 | 157 rows, 0 failures. |
| `cmd.exe /d /c src\core\hid\test\build-ring.cmd` | 0 | wcc386 flat and wcc -ml DOS objects compiled. No DOS, 3.x enhanced or 9x build links hidkeyboard.c yet. |
| `sh src/core/hid/test/trace/run-trace.sh` | 0 | 50 byte-identical observation bodies and 0 ledger rows. |
| `python -B src/nt/build.py all -PlatformDir "$env:PLATFORMDIR"` | 0 | RDCHMON and all three legacy images passed the applicable import and map checks. |
| `python -B src/nt/build_wdm.py all both -PlatformDir "$env:PLATFORMDIR"` | 0 | All three WDM input images passed the checks on x86 and AMD64. |
| `python -B src/wdm/build.py both --output-root "$K1_RING_OUT/rdctouch"` | 0 | RDCTOUCH built and passed the checks for x86, AMD64 and legacy x86. |
| `python -B scripts/check_names.py` | 0 | Passed. |
| `python -B scripts/check_settings.py` | 0 | Passed. |
| `python -B scripts/check_log_keys.py --update-inventory` | 0 | Refreshed the two keyboard source seals. |
| `python -B scripts/check_log_keys.py` | 0 | Passed after the inventory update. |
| `python -B src/core/diag/test/tearlysinks.py` | 0 | Structural privacy fixtures passed after the inventory update. |

## Step 5 - Shared modifier and lock-key hold-back

Single host readings for record 0017, section 3.4. The TSV covers
11 keys and 28 transitions per key. The three relative holder bits
identify the physical keyboard, other I2C sources, and the event's
I2C source. The C reference keeps the individual holders in caller-owned
state for one physical keyboard and up to 31 I2C sources. It delivers
or suppresses a complete I2C group, and reset returns the break groups
for the shared keys held by the source. The receiver is responsible for
queuing the returned groups and releasing keys outside the shared table.

The GCC fixture exercised all 308 TSV rows through the C entry points.
Its 32 sequence checks covered overlapping Shift holds in both orders,
two I2C sources, Caps Lock and repeated makes, reset with and without
a remaining holder, extended breaks, and whole-group passthrough for
PrintScreen and Pause. The flat NASM assembly and the C fixture emitted
identical 330-byte tables. Each key occupies 30 bytes (prefix, make
scan, then 28 packed action and resulting-holder bytes).

In the commands below, H is src/core/hid, HOLD_OUT is writable scratch,
and WATCOM points to the Open Watcom kit. The WSL replay used
MSYS_NO_PATHCONV=1 and PLATFORMDIR pointing to the pinned platform
checkout. The privacy fixture used HOLD_OUT for its temporary files.

| Command | Exit | Observation |
| --- | ---: | --- |
| `sh "$H/test/test-hold.sh" "$HOLD_OUT"` | 0 | Generator check, C89 build, C fixture, NASM assembly and byte comparison all passed. |
| `python3 -B "$H/gen_kbdhold.py" --check` | 0 | Both generated files match all 308 TSV rows. |
| Same generator check with one stale output in scratch | 1 each | An appended blank line was rejected independently in the C header and the NASM include. |
| `"$HOLD_OUT/tkbdhold" "$H/kbdhold.tsv" "$HOLD_OUT/c-table.bin"` | 0 | 308 TSV rows, 32 sequence checks, 0 failures. |
| `nasm -f bin -I "$H/" -o "$HOLD_OUT/asm-table.bin" "$H/test/tkbdhold.asm"` | 0 | Assembled the generated include. |
| `cmp "$HOLD_OUT/asm-table.bin" "$HOLD_OUT/c-table.bin"` | 0 | All 330 bytes match. |
| `cmd.exe /d /c src\core\hid\test\build-hold.cmd` | 0 | Open Watcom wcc386 flat and wcc -ml DOS compile checks passed. |
| `sh "$H/test/trace/run-trace.sh"` | 0 | 50 byte-identical bodies (16 per NT profile and 6 per DOS/9x profile), 0 ledger entries. |
| `python -B scripts/check_names.py` | 0 | Passed. |
| `python -B scripts/check_settings.py` | 0 | Passed. |
| `python -B scripts/check_log_keys.py --update-inventory` | 0 | Added the seal requested by the audit for kbdhold_table.inc. |
| `python -B scripts/check_log_keys.py` | 0 | Passed with the new seal. |
| `python -B src/core/diag/test/tearlysinks.py` | 0 | Structural privacy fixtures passed after the inventory update. |

No guest ran.

## Extended trace and host checks

Nine new scenarios per NT profile were captured with the pre-split
87432038 harness and sources. Only the scenario definitions were added
temporarily to that tree. The original 50 goldens and their manifest
rows stayed byte-identical. Replay at head matched 25 NT legacy, 25 NT
WDM, and 6 observations in each of the three DOS/9x groups, with zero
ledger entries. Run the shell commands under WSL with
MSYS_NO_PATHCONV=1 and PLATFORMDIR set to the pinned platform checkout.

| Command | Exit | Observation |
| --- | ---: | --- |
| `sh src/core/hid/test/trace/run-trace.sh --capture "$CAPTURE_OUT"` | 0 | Pre-split capture of 68 observations. CAPTURE_OUT names a new directory. |
| `sh src/core/hid/test/trace/run-trace.sh` | 0 | All 68 observation bodies matched. |
| `sh src/core/hid/test/trace/run-trace.sh --mutations` | 1 | Both keyboard-consumer observations changed as expected. |
| `sh src/core/hid/test/test-hid.sh "$HID_OUT"` | 0 | Portable and NT sizes, member offsets and sizes, and key and LED constants matched. The ring passed 157 rows. Hold-back passed 308 rule rows and 32 sequence checks, and the NASM and C tables matched all 330 bytes. HID_OUT names writable scratch. |
| Same HID host script with a changed portable UKEY_E0 in scratch | 1 | The layout comparison reported the changed constant. |
| `python -B src/core/diag/test/tearlysinks.py` with both new allowlist rows omitted | 1 | The fixture found that the audit accepted a log of `code` inside `HidKbdDiff`. |
| `python -B src/core/diag/test/tearlysinks.py` | 0 | The audit rejected a planted log that passed a key code as an argument. |
| `python -B scripts/check_log_keys.py --update-inventory` | 0 | Refreshed the seals for the two changed source comments. |
| `python -B scripts/check_log_keys.py` | 0 | Passed. |
| `python -B scripts/check_names.py` | 0 | Passed. |
| `python -B scripts/check_settings.py` | 0 | Passed. |

The replay exited 1 on each of K10, K13, K15, K17, K18, K19, K23,
W5, W17 and W18, with differences in the new observations. K10's
anchor follows the Ctrl mask into the shared Pause helper. W1 exited
0 in trace and NT host runs. It is equivalent because the extra
long-item length read is still in bounds and advancing past that
item ends the walk.

Across all 48 mutations, replay caught 45 with exit 1. NT host
fixtures caught W10 and H1 with exit 1 after both replayed with
exit 0. W1 was the sole remaining mutation.

## Follow-up host checks

The six new DOS and 9x scenarios were captured in the detached 87432038
tree using its harness and driver sources. Only the scenario definitions
were copied there for capture. The 18 new golden files cover three
build profiles. Replay matched all 36 DOS and 9x observations, including
all 18 additions. The six scenarios cover negative signed 16-bit motion,
a short report crossing a field, two Mouse applications, missing local
usages after Usage Minimum, a zero-length numbered report, and more
than 16 explicit usages. The final case includes a constant item and
signed absolute axes with a one-byte raw logical maximum. The empty
report fixture also checks that the parser ignores a stale matching ID
in the report buffer when the transport supplied zero bytes.

All 68 existing goldens and their manifest rows are intact. The
ledger still has zero entries. Replay matched 23 of 25 observations
per NT profile. Both profiles differ in the synthetic Push/Pop and
walker-limits probes because those captures record the four-save
stack and the old aliasing of overflowing report IDs. The updated
walker restores eight saves, emits the 33-bit field callback, and
skips IDs 16 and 17 while returning the overflow flag. ID 15 retains
its own two input bits. The walker bounds fixture also checks the
resumed offset for an already indexed ID.

The ring fixture checks PrintScreen and SysRq release pairing, refusal
after a partial group stream, a six-key retry, the repeat clock after a
refusal, and the fallback typematic settings. The hold-back fixture
derives the delivery and remaining holders for each TSV row from the
rule in record 0017 section 3.4 and exercises sources 30 and 31 and a
two-byte group without E0.

| Check | Exit | Observation |
| --- | ---: | --- |
| Baseline trace capture | 0 | Used 87432038. Imported 18 DOS and 9x captures. |
| Trace inventory | 0 | 86 golden files. |
| Trace replay | 1 | 82 matched and four NT walker probe observations changed. |
| Trace with keyboard mutation | 1 | Both keyboard-consumer traces changed in addition to the four walker probe observations. |
| HID host fixtures | 0 | Layout comparison, 171 ring checks, walker bounds, 308 hold-back rules, 41 hold-back sequence checks, and 330 matching table bytes. |
| Complete NT host suite (with no selector) | 0 | All checks passed, including the clean keyboard-log plant. |
| NT legacy and WDM builds | 0 each | All legacy and both WDM architectures passed the image gates. |
| DOS, 9x and enhanced builds | 0 each | Move-check, PS/2 resident, 9x and enhanced images built. |
| 9x host fixtures and I2C fixture | 0 each | The I2C fixture passed all 101 checks. |
| Ring and hold-back compile checks | 0 each | Flat and DOS objects compiled. |
| Driver names, settings, log inventory and structural privacy checks | 0 each | The inventory was refreshed for changed source seals. |
| Difference whitespace check | 0 | Passed. |

| Mutations | Fixture | Exit |
| --- | --- | ---: |
| M1 | Two Mouse applications | 1 |
| M3 | Missing local usage | 1 |
| M4, M8, M10, M16, M17 | Usage cap, constant field and signed absolute axes | 1 each |
| M6 | Short report | 1 |
| M7 | Signed 16-bit motion | 1 |
| M13 | Empty numbered report with a stale ID | 1 |
| R12, R17, R22, R24 | Ring fixtures | 1 each |
| T5, T7, T8, H6, H7, H15 | Hold-back fixtures | 1 each |
| Prior 48 NT mutations | Legacy trace against the current unmutated outputs | 1 for 45, 0 for 3 |
| W10, H1 | NT input fixtures with a staged source mutation | 1 each |
| W1 | Legacy trace against the current unmutated output | 0 |

The prior walk mutations use the current Push, application, report
index, field callback and UsesIds branches. W1 is equivalent for the
observed cases. W10 and H1 passed trace comparison and failed the
signed 16-bit motion and repeat-owner fixtures, respectively.

Image file bytes compared with a build of 24ebc9c7 using the same kits
and platform pin.

| Image | Before | After | Difference |
| --- | ---: | ---: | ---: |
| PLATCORE.BIN | 105758 | 106098 | +340 |
| PLAT.VXD | 200755 | 204851 | +4096 |
| RDCHIDI.SYS (WDM x86) | 89600 | 90112 | +512 |

The remaining compared images had zero file-size changes. The DOS
move-check resident end moved from 80034DD0h to 80034F30h (+352 bytes).
The ring compile-check objects grew from 6461 to 6530 bytes in DOS
mode and from 5558 to 5609 bytes in flat mode. No guest ran.

## D-HID-15 - Keyboard report roles and lengths

Single host readings against 24ebc9c7 and the platform pin. The shared
parser offers report roles by ID and distinguishes truncated descriptors,
exceeded bounds, invalid descriptors and layouts without usable keys.
The NT adapters select keyboard ownership at attach. The keyboard ID
binds to the first input report carrying keyboard usages, even when a
vendor input item on a different ID precedes it. FirstKeyboard limits keys
and LEDs to the first keyboard application. A zero report size or count,
or an unbalanced Pop or End Collection, leaves the keyboard unowned.

The computed input and LED lengths cover the full report for the
selected ID, including padding and the ID byte when present. The input
length includes every wire element even when conversion caps the array
at sixteen. Short reports are zero-padded, processed and counted per
device. Dropping a short report silently stops typing on real devices.
Longer reports are truncated and other IDs are ignored. Boot reports
retain the three-byte minimum, with three- through seven-byte reports
padded and counted. A short LED buffer is refused before any write.
The existing I2C device description includes the raw short-report total
(field: shortkbd=%u). The NT boot count is emitted once
per keyboard at removal, when nonzero (line: kbd: %u short boot reports).

Both keyboard-array-16 traces match their original frozen bodies, leaving
the ledger empty. The six-byte rollover report releases the modifier
and the four-byte empty report releases the held keys. The vendor-first
scenario has two new frozen bodies captured from 87432038. The existing
68 frozen bodies retain their original bytes.

| Check | Exit | Observation |
| --- | ---: | --- |
| Trace replay and frozen inventory | 0 each | 70 scenarios matched. |
| Portable HID suite | 0 | Keyboard, layout, hold-back and table-byte comparisons passed. |
| NT HID host fixtures | 0 | Legacy and WDM fixtures passed. Six new keyboard mutants each exited 1 with a fixture assertion, covering short input acceptance and counting, partial array padding, long input acceptance, the boot minimum and vendor-first ID binding. The wrong-ID, short LED buffer and zero-ID mutants were also caught. |
| NT PS/2 host fixtures | 0 | PS/2 fixtures and mutation checks passed. |
| Legacy NT build | 0 | All images and the monitor built. |
| WDM builds | 0 | All x86 and AMD64 images built. |
| DOS build | 0 | DOS and both move-check VxDs built. |
| Packaged 9x build | 0 | The packaged VxD built after the inventory refresh. |
| Flat and large-model ring build | 0 | Keyboard and walker objects compiled. |
| Names and settings checks | 0 each | Passed. |
| Log-key inventory update and check | 0 each | The initial check exited 1 for three changed source seals. The refreshed inventory passed. |
| Early diagnostic sink fixtures | 0 | Structural privacy fixtures passed after the refresh. |
| Diff whitespace check | 0 | Passed. |

| Image | Baseline bytes | D-HID-15 bytes | Change |
| --- | ---: | ---: | ---: |
| RDCHMON.EXE | 21504 | 21504 | 0 |
| Legacy RDCPS2.SYS | 116224 | 116224 | 0 |
| Legacy RDCSMB.SYS | 129536 | 129536 | 0 |
| Legacy RDCHIDI.SYS | 121344 | 121856 | +512 |
| WDM x86 RDCPS2.SYS | 69632 | 69632 | 0 |
| WDM x86 RDCSMB.SYS | 86528 | 86528 | 0 |
| WDM x86 RDCHIDI.SYS | 89600 | 90624 | +1024 |
| WDM AMD64 RDCPS2.SYS | 86528 | 86528 | 0 |
| WDM AMD64 RDCSMB.SYS | 111104 | 111104 | 0 |
| WDM AMD64 RDCHIDI.SYS | 115712 | 116736 | +1024 |
| PLATCORE.BIN | 105758 | 106478 | +720 |
| PLATDRV.SYS | 18624 | 18624 | 0 |
| PLAT.386 | 140496 | 140496 | 0 |
| PLAT.VXD | 200755 | 204851 | +4096 |
| RDCHID.VXD | 188148 | 188148 | 0 |

The DOS and 9x images above that use the shared HID code link the walker.
The ring caller runs in the host fixture. No guest ran.

### D-HID-15 follow-up on the shared walker

Single host readings on the D-HID-16 base with the pinned platform.
A seven-byte NT boot report released A, and the removal trace showed
one short boot report. The I2C device description showed one short
raw keyboard report. An LED-only role left the I2C keyboard unowned.
The portable fixtures covered bitmap-only binding, a modifier ID
preceding an array on a separate ID, a set bitmap bit just beyond the
received length, zero count, the eighth collection, unmatched Pop and
End Collection, and usage range wrap.

| Check | Exit | Observation |
| --- | ---: | --- |
| Frozen trace replay and inventory | 0 each | All 88 traces matched with the four existing ledger rows. |
| D-HID-15 mutation checks | 1 each for 26 mutations and the restored NT guard mutation | Fixture assertions caught the planted changes. The three equivalent cases exited 0. The seven-byte acceptance change was already in the tested NT input path and passed as the control. |
| Portable HID suite | 0 | 585 keyboard checks, walker bounds, 308 hold-back rows, 41 hold-back sequence checks and 330 table bytes. |
| Full NT host suite | 0 | Legacy NT and WDM fixtures and mutation checks passed. |
| Legacy NT and WDM builds | 0 each | All requested images built for legacy NT and both WDM architectures. |
| DOS, DOS HID, packaged 9x, enhanced mode and ring builds | 0 each | Built the requested images and ring objects. |
| Names, settings, log inventory, early diagnostic sinks and diff checks | 0 each | The log inventory passed after refreshing the two changed source seals. |

## D-HID-16 - Shared keyboard transitions and host adapters

One page-7 map and one transition walk serve NT legacy, NT WDM and
the ring. The NT order sends modifier transitions in bit order, then key
breaks and key makes. The ring option in the shared walk sends key breaks,
modifier breaks, modifier makes and key makes, as record 0017 section
3.4 requires. Both paths recognize boot rollover in the first two key
slots and preserve the key array while processing modifier changes.

The NT sink collects up to 48 events for the existing batch callback in
hidin.c. The ring sink encodes each set 1 event group for the byte writer.
After each accepted group the walk updates the ring's delivered state so
retry can send the remaining difference. For PrintScreen the ring also
saves the modifiers at the accepted make. Repeats and breaks use that
form, including the fake shifts and the Alt form (54h and D4h).
Either Ctrl selects the extended Pause pair. Otherwise Pause sends the
E1 sequence on press and consumes the release.

The two-mode fixture covers PrintScreen and Pause across left and right
modifier changes, rollover and a report changing all modifiers and six
keys. Ring expectations now follow record 0017 section 3.4 where output
order or PrintScreen framing differs. The batch fixture exercises a group
crossing the 48-event cap. The ring fixtures also cover a refused make,
replay after partial acceptance, all six delivery slots, and repeat
timing after refusal and with out-of-range defaults.

The combined host run matched all 88 frozen trace scenarios with the
four ledger rows for D-HID-01, D-HID-03 and D-HID-20. The HID suite
passed 574 keyboard checks,
the batch boundary and walker bounds, 308 hold-back rows and 41 sequence
checks. Changing the ring to modifier-first order, using current
modifiers for PrintScreen breaks or repeats, and restoring faults in
key source ownership, PrintScreen handling or ring ordering each
made the fixture exit 1. The NT keyboard fixture checks
that report ID zero returns the walker invalid result and clears the
layout. It also isolates rejection of a zero ID after the final input.
The full NT host suite, legacy and WDM builds, DOS and 9x builds, and
both ring object builds exited 0.

The original D-HID-16 host readings and size comparison follow.

Set PLATFORMDIR to the pinned platform checkout in each environment.
Use MSYS_NO_PATHCONV=1 for the WSL checks. OUT is writable scratch.
Use the named kits for the Windows host checks and builds.

| Command | Exit | Observation |
| --- | ---: | --- |
| `sh src/core/hid/test/trace/run-trace.sh` | 0 | 26 per NT profile and 6 per DOS/9x profile. |
| `sh src/core/hid/test/trace/run-trace.sh --check-golden` | 0 | All 70 frozen files verified. |
| `sh src/core/hid/test/test-hid.sh "$OUT"` | 0 | 517 keyboard checks, batch boundary, 308 hold-back rows, 32 hold-back sequence checks and all 330 table bytes. |
| `python -B src/nt/test/hosttest.py --hid-only` | 0 | Legacy and WDM passed. All 14 keyboard mutations were caught after refreshing the staging seal and three mutation anchors. |
| `python -B src/nt/test/hosttest.py --ps2-only` | 0 | PS/2 host fixtures and mutation checks. |
| `python -B src/nt/build.py all -PlatformDir "$env:PLATFORMDIR"` | 0 | Legacy NT images and monitor. |
| `python -B src/nt/build_wdm.py all both -PlatformDir "$env:PLATFORMDIR"` | 0 | WDM x86 and AMD64 images. |
| `cmd.exe /d /c src\dos\build.cmd` | 0 | DOS and both move-check VxDs. |
| `cmd.exe /d /c src\dos\build-hid.cmd` | 0 | DOS PS/2 core and loader. |
| `cmd.exe /d /c src\vxd\build.cmd` | 0 | Packaged 9x VxD. |
| `cmd.exe /d /c src\vxd\build-386.cmd` | 0 | Windows 3.x enhanced PS/2 image. |
| `cmd.exe /d /c src\core\hid\test\build-ring.cmd` | 0 | Flat and large-model ring objects. |
| `python -B scripts/check_names.py` | 0 | Passed. |
| `python -B scripts/check_settings.py` | 0 | Passed. |
| `python -B scripts/check_log_keys.py --update-inventory` | 0 | Refreshed the changed keyboard source seal after the initial check exited 1. |
| `python -B scripts/check_log_keys.py` | 0 | Passed with the refreshed seal. |
| `python -B src/core/diag/test/tearlysinks.py` | 0 | Structural privacy fixtures passed. |
| `git diff --check` | 0 | Passed. |

For each mutation, build the portable fixture as in test-hid.sh using a
scratch copy of hidkeyboard.c with the indicated edit. Run the resulting
tkbd_ring with `nt` and `ring` separately. For the cap mutation, build
tkbd_batch with the scratch copy included.

| Mutation | NT exit | Ring exit |
| --- | ---: | ---: |
| Limit the SysRq Alt mask to 04h | 1 | 1 |
| Limit the Pause Ctrl mask to 01h | 1 | 1 |
| Recognize boot rollover only in the first slot | 1 | 1 |
| Change the batch guard from less-than to less-than-or-equal | 1 | |

The same build commands passed against a scratch export of 10693995.
Image sizes in bytes:

| Image | 10693995 | D-HID-16 | Change |
| --- | ---: | ---: | ---: |
| RDCHMON.EXE | 21504 | 21504 | 0 |
| Legacy RDCPS2.SYS | 116224 | 116224 | 0 |
| Legacy RDCSMB.SYS | 129536 | 130048 | +512 |
| Legacy RDCHIDI.SYS | 121856 | 122880 | +1024 |
| WDM x86 RDCPS2.SYS | 69632 | 69632 | 0 |
| WDM x86 RDCSMB.SYS | 86528 | 87040 | +512 |
| WDM x86 RDCHIDI.SYS | 90624 | 91136 | +512 |
| WDM AMD64 RDCPS2.SYS | 86528 | 86528 | 0 |
| WDM AMD64 RDCSMB.SYS | 111104 | 111616 | +512 |
| WDM AMD64 RDCHIDI.SYS | 116736 | 117248 | +512 |
| PLATCORE.BIN | 106478 | 106478 | 0 |
| PLATDRV.SYS | 18624 | 18624 | 0 |
| PLAT.386 | 140496 | 140496 | 0 |
| PLAT.VXD | 204851 | 204851 | 0 |
| RDCHID.VXD | 188148 | 188148 | 0 |
| RDCHCORE.BIN | 30229 | 30229 | 0 |
| RDCHDRV.SYS | 18064 | 18064 | 0 |
| RDCHID.386 | 58201 | 58201 | 0 |

The flat ring keyboard object went from 6414 to 6385 bytes and the
large-model object from 7454 to 7400 bytes. No guest ran.

## D-HID-17 typematic ownership and LED completion

The shared keyboard core stores each source's repeat key and deadline.
WDM routes repeat to the source of the last repeatable make. Legacy NT
delivers through the global class stream and still cancels the current
repeat when any source releases the matching usage. After the owner
releases, the next repeatable make selects the new owner. Ring sources
each have their own scheduler. The shared setter validates delay and
rate independently. Defaults are 500 ms and 30 cps. The accepted ranges
are 100 through 2000 ms and 2 through 50 cps, inclusive. Invalid values
leave the previous setting in effect. A zero rate in the scheduler uses
a 33 ms period.

The NT I2C writer returns the transport result. The shared LED service
records the last status and the number of attempts for the current mask.
A successful write updates the sent mask. Each source gets one attempt
per service pass and at most three attempts per mask, including the
initial write. After exhaustion the unsent mask and last failure remain
visible. A changed mask or a fresh attachment starts a new budget.

The baseline at 24e9c044 replayed all 88 scenarios with the four existing
ledger rows. The post-change replay matched all 88 scenarios with the same four
ledger rows and no D-HID-17 row: no frozen scenario input changed, and
the successful writes keep their exact mask, callback and wake lines.
The refusal, retry and exhaustion cases are covered by the NT host and
portable fixtures, since the frozen baseline has no LED write result.
The frozen inventory passed.

| Check | Exit | Observation |
| --- | ---: | --- |
| Baseline replay and frozen inventory | 0 each | All 88 scenarios. |
| Post-change replay and frozen inventory | 0 each | Both NT LED deltas matched their ledger rows. |
| Portable HID suite | 0 | 598 keyboard checks, walker and batch bounds, 308 hold-back rows, 41 sequence checks and 330 matching table bytes. |
| Legacy NT and WDM keyboard fixtures | 0 each | Both ownership policies, typematic limits, and LED completion and exhaustion passed. |
| Full NT host suite | 0 | All six D-HID-17 mutations were caught. The first run exited 1 on stale diagnostic seals. |
| Legacy NT and WDM image builds | 0 each | All legacy, x86 WDM and AMD64 WDM images. |
| DOS move-check and resident builds, 9x and 3.x enhanced builds | 0 each | The packaged 9x build first exited 1 on stale diagnostic seals and passed after the inventory update. |
| DOS and 9x Windows helper builds, flat and large-model ring builds | 0 each | Built both ring objects and Windows helper sets. |
| Names and settings checks | 0 each | Passed. |
| Diagnostic inventory and structural privacy checks | 0 each | Both first exited 1 on stale seals. The inventory update and subsequent checks exited 0. |
| Diff whitespace check | 0 | Passed. |

The portable fixture exited 1 with each of six independent mutations:
retaining a released owner, accepting an invalid delay, committing a
failed LED write, suppressing the next service, allowing a fourth attempt,
and discarding transport status. The unmodified fixture exited 0.

Sizes in bytes from matching builds of 24e9c044 and D-HID-17.

| Image or object | 24e9c044 | D-HID-17 | Change |
| --- | ---: | ---: | ---: |
| Legacy RDCHIDI.SYS | 122880 | 123392 | +512 |
| Legacy RDCSMB.SYS | 130048 | 130560 | +512 |
| x86 WDM RDCHIDI.SYS | 91136 | 91648 | +512 |
| x86 WDM RDCSMB.SYS | 87040 | 87552 | +512 |
| AMD64 WDM RDCHIDI.SYS | 117760 | 118272 | +512 |
| AMD64 WDM RDCSMB.SYS | 111616 | 112128 | +512 |
| Flat ring keyboard object | 6711 | 6910 | +199 |
| Large-model ring keyboard object | 7770 | 8057 | +287 |

RDCPS2.SYS on legacy NT, x86 WDM and AMD64 WDM, RDCHMON.EXE, and the DOS,
9x and 3.x images and helpers all had a zero-byte size change. No guest ran.

## D-I2C-15 NT I2C keyboard LED output

The NT writer uses the LED report size computed from the keyboard layout,
including the report ID when present. It refuses a zero report size.
When an output register is present, it refuses a report whose size plus
the two-byte length word exceeds wMaxOutputLength. A valid register
write sends the little-endian output register, the length word and the
report bytes. The command fallback below uses its own buffer limit.

The writer passes the bus status to the D-HID-17 LED service. A failed
transfer leaves the mask unsent and requests a later service pass while
attempts remain. The observable status and attempt count remain available
after success or exhaustion. The service performs one write per pass
and at most three attempts for the same mask.

USBWIN 1.3's HID path sends the LED mask through USB SET_REPORT and records
the mask before the transfer. Its KBC path resends PS/2 auxiliary commands
after FEh. TOUCHWIN 1.0 has USB class report requests. Neither tree provided
an I2C output-register writer with length validation and retry. No reference
code was copied. This change adds the length guard and transport fixtures
around the existing NT writer and shared keyboard layout and LED service.

Baseline replay at 1caf0b05 and post-change replay each matched 88 scenarios
with the same four D-HID-01, D-HID-03 and D-HID-20 ledger rows.
Both frozen inventory checks passed.
No scenario input, ledger entry, log emission or user-visible string changed.
The replay retained the normalized NT keyboard input path.

The transport fixture checks refusal with zero MaxOut, a limit one byte
short, absent output and command registers, and zero report length. It also checks exact-fit
writes with and without a report ID and propagation of a bus failure.
The keyboard service fixture uses the real descriptor parser, I2C writer
and LED completion path. It checks a failure followed by a successful
later pass, a single write in the failing pass, no write after success,
and exhaustion with the final failure status retained.

All six independent transport mutations exited 1 in the fixture.
They omitted MaxOut validation, accepted an absent register, accepted
an empty report, refused an exact fit, discarded the write result, or
omitted the length word from the wire length. The keyboard fixtures also
caught treating a failure as sent, giving up after the first failure,
and exceeding the attempt limit. The NT transport fixture caught
removing short keyboard report counting.

| Check | Exit | Observation |
| --- | ---: | --- |
| Baseline and post-change trace replay | 0 each | All 88 scenarios matched. |
| Baseline and post-change frozen inventory | 0 each | All 88 frozen files verified. |
| Portable HID suite | 0 | 625 keyboard checks, walker bounds, 308 hold-back rows, 41 sequence checks and 330 matching table bytes. |
| Full NT host suite | 0 | Both I2C LED fixtures passed and all six new transport mutations were caught. |
| NT legacy and WDM x86 and AMD64 builds | 0 each | Driver images and the monitor built. |
| DOS move-check and packaged 9x builds | 0 each | Images built. |
| 9x host and ring suite and flat and large-model ring builds | 0 each | Fixtures passed and both ring objects built. |
| Names, settings, diagnostic inventory and structural privacy | 0 each | Passed after refreshing the diagnostic seal. Its initial check exited 1 on the changed source hash. |
| Stage seals | 0 | Staged 105 files after refreshing the transport source and both fixture seals. |
| Diff whitespace check | 0 | Passed. |

Image sizes in bytes against matching builds of 1caf0b05.

| Image | Baseline | D-I2C-15 | Change |
| --- | ---: | ---: | ---: |
| Legacy RDCHIDI.SYS | 123392 | 123392 | 0 |
| WDM x86 RDCHIDI.SYS | 91648 | 91648 | 0 |
| WDM AMD64 RDCHIDI.SYS | 118272 | 118272 | 0 |

The other legacy NT and WDM drivers, RDCHMON.EXE, DOS move-check images
and RDCHID.VXD had zero-byte size changes. The standalone flat and
large-model ring objects were each 90 bytes smaller in the working
tree build because the embedded source paths were shorter. Their code
and data records matched. No guest ran.

## NT LED command fallback and host source staging

The transport fixture passed 173 checks. For SET_REPORT (Output) it
compared the exact write for an unnumbered report, report ID 7 and the
escape at report ID 15. The final fixture gives all three cases a zero
wMaxOutputLength and checks refusal without either required register,
with an empty report or beyond the command buffer capacity. The
output-register fixture checks zero and one-byte-short output limits.
The transport and keyboard service fixtures covered write failure,
retry and completion. All six command mutations exited 1 on LED command
assertions, covering the opcode, report type, inline ID, escaped ID,
register order and length.

The implementation adapts the Feature command encoder already in the
NT source according to HID over I2C 1.0 section 7.2.2. The USBWIN 1.3
reference encoders and the TOUCHWIN 1.0 hook use Feature reports with
the ID also present in the data field. The reference trees supplied
no code for this change.

For the source isolation check, the live shared diagnostic header was
given a compiler error after staging. The baseline and staged mutant
under that edit both compiled with exit 0 and ran with exit 1 on the
same assertion, with identical fixture output. A control compile pointed
at the live include directory hit the inserted error and exited 2.
The live header was restored byte for byte.

| Check | Exit | Observation |
| --- | ---: | --- |
| Frozen trace replay and inventory | 0 each | All 88 scenarios matched with the four D-HID-01, D-HID-03 and D-HID-20 ledger rows. |
| Portable HID suite | 0 | 625 checks, walker bounds, 308 hold-back rows and 41 sequence checks passed. All 330 table bytes matched. |
| NT legacy and WDM x86 and AMD64 builds | 0 each | Images and monitor built. |
| DOS build, 9x build and 9x host suite | 0 each | Images built and the host fixtures passed. |
| Names, settings, diagnostic inventory and structural privacy | 0 each | Passed with the refreshed diagnostic seal. |
| Full NT host suite | 0 | Transport and keyboard fixtures passed. All six LED command mutations were caught. |
| Stage seals | 0 | All 105 files staged. |

No guest ran.

## Final LED, export and TLEG checks

The NT I2C transport fixture passed 174 checks in the worktree and
source export. It verified exact SET_REPORT bytes with a zero output
limit for unnumbered, inline-ID and escaped-ID reports. Oversized
command reports caused no transfer. Restoring the output limit on the
command path failed the exact unnumbered-report assertion. All seven
LED command mutations were caught.

The TLEG host fixture advances the pending probe when the batch emits
the requested gesture. All ten repetitions passed 68 checks each and
produced identical output while the full NT builds ran in parallel.
The legacy NT, x86 WDM and AMD64 WDM builds exited 0.

The full NT host suite exited 0 in the worktree and in a copy of the
working tree without repository metadata. Both used the pinned
platform checkout.

The package suite exited 0 in the worktree and in the source export.
The export printed a reason for skipping four checks that require
repository history or an index. The package tests ran those checks in
the worktree.

Frozen replay and the frozen inventory check each exited 0 for all 88
scenarios. The trace ledger retained its four entries. The portable
HID suite, names, settings, diagnostic inventory and structural
privacy checks exited 0. The stage verified all 105 seals. No guest ran.

## Pinned HID trace runner

A WSL GCC host run used the platform export for pin f139a25. Both NT
groups used the I2C fixture types and built with the calibration source.

| Command | Observation |
| --- | --- |
| `sh src/core/hid/test/trace/run-trace.sh --capture out/hm-r1-hid-capture` | Captured 26 scenarios per NT group and 48 per DOS/9x group. The capture inventory covered all 196 files. |
| `sh src/core/hid/test/trace/run-trace.sh` | All 196 scenario bodies matched after applying the four existing NT ledger entries. |
| `sh src/core/hid/test/trace/run-trace.sh --check-golden` | Verified all 196 frozen files. Recomputing the frozen inventory produced the same bytes. |

The DOS redirect fixture, built with debug level zero in a temporary
copy, emitted both setup lines for the touch screen and mouse descriptor.
The log inventory check flagged the changed hidmouse.c seal for update.
