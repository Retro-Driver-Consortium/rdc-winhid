# RDCHID I2C bus-table client host checks

Open Watcom 2 and NASM built the 32-bit VxD host harness on Windows.
The harness used stub tables and the pinned platform's own `i2cif.c`
with mocked controller I/O. These are host readings. The tests used a
synthetic PLAT 0122h capability word for attachment and the pinned
0121h word for the reason 3 hold.

## Fail-before readings

Run these commands from the repository root with the Open Watcom 2,
NASM and pinned platform paths in `WATCOM`, `NASM` and `PLATFORMDIR`.

```cmd
cmd /d /c src\vxd\test\test.cmd
cmd /d /c "%SCRATCH%\winhidvxd-expanded-before\run.cmd"
```

The first run included the initial client assertions with the original
VxD sources. It reached the RDCHID lifecycle test and failed 7 of 263
checks. Service 1 was never called, the invalid tables did not produce
reason 11, registration and attach did not run, and the client never
released a reference.

The second run rebuilt the expanded fixture against the original
`platvxd.c`, `vxdent.asm`, `corent.c` and `i2c.c` in the scratch
directory. The fixture retained its original nested-arrival expectation
for that build. It failed 26 of 286 checks, including the inventory
refusals, required descriptor validation, busy-read retry, both
platform suspend and resume callbacks, and the release on dynamic exit
while registration was still pending. The 0121h hold was already
present and passed in both runs.

The committed slice 6 tests reproduced 28 failures of 296 checks against
the pre-slice sources (268 passed). In a fresh scratch directory, take
the source tree and build script from `7b7dd6c` and overlay just the
three lifecycle test files from `88a69e2`. The older build script links
the pre-client objects.

```cmd
mkdir "%SCRATCH%\winhidvxd\l7"
git archive 7b7dd6c | tar -xf - -C "%SCRATCH%\winhidvxd\l7"
for %F in (tvxdlife.c tvxdi2c.inc thidi2c.inc) do git show 88a69e2:src/vxd/test/%F > "%SCRATCH%\winhidvxd\l7\src\vxd\test\%F"
pushd "%SCRATCH%\winhidvxd\l7"
cmd /d /c src\vxd\test\test.cmd
popd
```

## Slice 6 follow-up checks

| Fixture | Fail-before | Passing run |
|---|---|---|
| An NVS-valued _DSM presents no hint at the table boundary. A wrong hint returns invalid data. A NACK at the hint stops immediately. Reason 18 requires exhausting the six registers. | 3 of 350 lifecycle checks failed. The NACK check already passed. | The descriptor checks passed in the 362-check lifecycle run and in the final run. |
| The platform refuses an owner reference. | 2 of 364 failed, covering reason 13 and the level-1 line. | Both checks passed in the final run. |
| A first device yields a descriptor but fails setup. A second attempt is cancelled during bus open. | 1 of 371 failed because the first descriptor was published for the second device. | All 371 lifecycle checks passed. |

The Windows VxD host suite and RDCHID build passed. The portable suites
passed 36 coexistence and 685 diagnostics checks, and the Watcom VxD
compile-only check passed. The DOS move-check build ran against the base
sources and the changed sources in the same scratch build directory.
All four rebuilt binaries had identical SHA-256 hashes between builds.
All 43 files in the working tree's move-check output also kept their
before-run hashes.

## Original slice results

- `src/vxd/test/test.cmd` passed. RDCHID lifecycle passed 339 checks (349 on the branch
  base that also holds the 8042 command-byte transaction tests),
  the move-check VxD lifecycle passed 1041, Windows 3.x poll recovery
  passed 16, and the legacy core I2C harness passed 29. The platform
  owner, resolver and bus interface module tests passed.
- `src/vxd/test/run.cmd` passed 120 Win16 installer helper checks.
- `wsl -e sh src/vxd/test/build.sh` passed 36 coexistence checks.
  `wsl -e sh src/core/diag/test/build.sh` passed 685 diagnostic checks
  and the VxD compile-only check.
- `python -B src/vxd/test/modtest.py --i2c` passed 101 checks on the
  existing module's report, touch and power paths. The touch mutation
  run caught all 22 mutations.
- `src/vxd/build.cmd` and `src/vxd/build-win.cmd` built the VxD and
  helpers. The RDCHID map, log, keyboard logging and DDB checks passed.
  Inserting each of six controller object names into copies of the map
  made the RDCHID link check fail.
- `src/dos/build.cmd` and `src/dos/build-win.cmd` passed. The seven
  move-check binaries and both temporary installer binaries match their
  before-build SHA-256 hashes. The marker and 26 other files also
  matched. Two linker maps and seven intermediate objects differed.
- `scripts/check-platform-pin.ps1` passed for all 73 listed inputs.
  The check scripts listed as planned in `scripts/README.md` have
  no implementation to run.

The version 1 inventory does not carry a per-device _STA result.
Reason 17 describes the absence of a candidate in a complete
inventory for an open PCI owner, with _STA left unknown. The
inventory can show an unresolved owner and give the entry count,
but it does not give the number of candidate owners. Reason 16 uses
the pinned platform's eight-entry ACPI scan limit when the view is
incomplete and its entries have resolved owners.

## Reset refusal, scheduled discovery and draft inventory message

The final fixtures ran against the earlier discovery code. Six of
412 lifecycle checks failed. The reset timeout lacked reason 21, the
pointer poll tried a terminal reset again, a later inventory rescan
probed the same failed device, transient discovery ran during the
pointer poll, the timer-only check found discovery had already run,
and the per-owner retry budget was not enforced.

The final RDCHID lifecycle run passed all 403 checks. It exercised a
reset on an alternate ACPI resource and verified step 10, reason 21,
the actual target address and the recorded one-second wait. A later
inventory scan skipped the failed device. A timeout queued a separate
discovery event for a transient open failure. After four unsuccessful
events, subsequent ticks performed no discovery for that owner. The
retry delay is measured from completion of the attempt. A discovery
event handles one due owner and yields between setup attempts when its
time budget is spent.

The state wiring check failed before the empty-inventory log line was
marked as a draft and added to record 0007 section 12. It passed with
both the marker and record entry present.

## Touch-host allocation failure

The owner-start fixture supplied a touch screen with no mouse collection
and failed the touch-host allocation. Against the previous code the
next scan skipped that instance, failing the retry check. The lifecycle
run had 415 checks with five failures, four of them from the serial
fixture. The fixed path retried the same instance after the allocation
became available, read the descriptor again and initialized its touch
host. The final lifecycle run passed all 487 checks. This was a host
reading.

## Per-report diagnostics

The composite input fixture exercises a range of report IDs and sizes,
including keyboard, mixed and unknown IDs, at all three log levels.
It detected live lengths at level 2 on the unchanged driver. After
removing the I2C diagnostics call, all cases passed without a per-report
line. This was a host reading.
