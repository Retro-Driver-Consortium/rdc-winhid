# The NT host tests (record 0002, section 9)

Replaced: SD card readers live in rdc-mmcwin. The SD card reader readings,
findings and test rows in this record are history; the code they read was
removed from this repository.

What was run, and what it read.

- Repository: rdc-platform-drivers, branch `wt/nthost` (step 1's tests, `thidin` and the step 2 header
  reductions, the step 3 block layer and SCSI port tests, and the section 5
  module adaptation tests).
- Compiler: MSVC 6.0 (`VC98/Bin/CL.EXE`, with `Common/MSDev98/Bin` on
  `PATH`).
- DDK: the NT 4.0 DDK (`inc` and `inc/ddk`, `libfre/i386`), for the
  kernel-mode compiles of the header contract, the storage checks and
  the single-image sources.
- Run: `python src/host/nt/test/hosttest.py` with `MSVC6DIR` and `NTDDKDIR`
  naming the kits.

## Results

The section 5 follow-up passed the host suite and the NT4 image build.
The strengthened cases first failed against the original module code.
Removing the SD detach, clearing the SD retry flag before attachment,
and removing the PS/2 held-data flush each failed its focused check.
The merge-gate follow-up passed the host suite and NT 4.0 build. Ten
focused variants each failed the corresponding check when the fix was
removed, covering legacy and WDM MDLs, CID swaps and eject prevention,
claimed-slot pass-through, guarded and unfiltered _CRS, secondary-bus
ownership, and retained Intel and FCH pads.

The next host pass added checks for deferred SMBus setup and hand-off,
PS/2 retry state, AML guard state, SD media identity and prevention,
default-deny SCSI pass-through, and shutdown and failed enqueue. All 32
focused scratch variants met their expected results. A four-attempt SD
retry variant passed the new behavioral test and failed the old exact
attempt-count assertion.

The final merge-gate pass ran 822 checks and built the NT 4.0 image.
Thirteen isolated source variants each failed their targeted regression.
They covered anonymous claims, writes queued or running during the first
claim, legacy MDL mapping success and BUSY completion, GNVS reads and
blocked AML in discovery, setup and wake, I2C controller recovery and SD
recovery with broken detect. The NT image linked with 51 imports present
on every target from NT 3.1 through 4.0. The remaining guest checks are
recorded in [the NT host issue log](../issues/01-nt-host-guest-checks.md).

The next pass ran 866 checks across 17 host runs and linked the NT 4.0
image with the same 51 imports. The host regressions cover claim release
during I/O and queued completions, shared MDL mapping on WDM, partial
mapping failure and cancellation on NT 3.x, nested AML restrictions,
controller-local fallback, failed I2C wake cleanup and SD notification
before I/O. Retail kernel inspection confirmed that the NT 3.x
locked-page mapper ignores MDL_MAPPING_CAN_FAIL while the inspected NT
4.0 kernels honor it. The host tests exercise the two mapping paths
with fakes. The image built here contains the input modules and leaves
storage to the separate image step.

The third merge-gate follow-up passed 884 checks across 17 host runs.
The NT 4.0 build linked with 51 imports present on NT 3.1 through 4.0.
Seven scratch variants each failed the intended check after the fix
was removed. They covered routed AML writes, capped delays, PCI_Config
BDF ownership, BAR inventory of an unprobed controller and its retention
on rescan, HID presence after reset release, and PREVENT authorization.

The next follow-up passed 913 checks across 17 host runs and linked the
NT 4.0 image with 51 imports. Nineteen isolated source variants failed
their corresponding checks. Coverage includes field-sized SystemMemory
checks, resolved PCI routes and configuration bounds, read-only AML
queries, new and cached GPIO mappings, cleanup after a failed presence
read, and replacement of stale PCI BAR entries.

The I2C presence and AML address-space follow-up on `wt/nt-next` passed 930
checks across 17 host runs and linked the NT 4.0 image. The fake pads
exercise a 250 ms settle time during discovery, wake and generic fallback,
plus cleanup at the 300 ms deadline in discovery and wake. The AML fixtures
check unsupported address spaces and confirm that an EC read in _STA keeps
the HID eligible while a SystemIO read blocks it.

| Step | Result |
|---|---|
| stage | PASS: every file of `layout.txt` hashed and laid out under `out/host/nt/stage/` |
| `tptp` | PASS: 17 checks, exit 0 |
| `tps2pad` | PASS: 20 checks, exit 0 |
| `tps2give` | PASS: 44 checks, exit 0 |
| `tsmbtp` | PASS: 30 checks, exit 0 |
| `taml` | PASS: 74 checks, exit 0 |
| `thidin` | PASS: 35 checks, exit 0 |
| `tblkvirt` | PASS: 100 checks, exit 0 |
| `tmedchange` | PASS: 197 checks, exit 0 |
| `tmedchange_wdm` | PASS: 21 checks, exit 0 |
| `ti2cpm` | PASS: 70 checks, exit 0 |
| `ti2cown` | PASS: 57 checks, exit 0 |
| `ti2cown policy` | PASS: 34 checks, exit 0 |
| `tsmbpm` | PASS: 77 checks, exit 0 |
| `tsmbown` | PASS: 12 checks, exit 0 |
| `tsdhpm` | PASS: 33 checks, exit 0 |
| `trtsxpm` | PASS: 23 checks, exit 0; warnings, C4244 and C4761 in the arrived `rtsxpci.c` |
| `tsdpm` | PASS: 86 checks, exit 0; one warning, C4761 in the arrived `sdcard.c` |
| contract, kernel mode | PASS (`/W3 /WX`) |
| `ntps2.c` and `smbtp.c`, kernel mode | PASS (`/W3 /WX`) |
| contract, harness mode | PASS (`/W3 /WX`) |
| blkvirt kernel | PASS (`/c /W3 /WX`, the DDK flags of the contract) |
| ntscsi kernel | PASS (`/c /W3 /WX`, the DDK flags of the contract) |
| single-image kernel C | PASS: all 17 sources of `platnt.sys` (`/c /TC /W3 /WX`, the image build flags) |

The single-image check uses the working-tree sources and takes the source
list, include paths and DDK flags from `build.py`. In a scratch copy with
the original mixed declaration restored in `aml.c` and its staging hash
updated, `taml` and `ti2cown` passed. The kernel C compile of `aml.c`
failed with C2143 and the runner returned exit 1.

A forced hash mismatch in an isolated stage fixture returned exit 1 and
stopped before any build step. The stale stage was left unused. The full
suite also passed on a scratch archive of `wt/nthost` with the storage
changes overlaid, including `thidin` (35 checks) and the SCSI port
compile with the host's kernel `ntdrv.h`. In isolated copies, restoring
media-change eviction, removing the claim or output header guard, and
releasing the running target before completion caused the corresponding
checks to fail. The shutdown race check failed when the worker guard was
removed and when the worker left completion to the shutdown drain.
The claim replacement checks failed when registration or queue submission
used only the current claim's presence. The queue fake also rejected an
insertion made after dropping the claim lock. An injected detach stall
failed at the test's bounded wait. An independently stalled executable
was terminated by the runner, which reported the timeout and continued
with the remaining steps. The release regression fails when release leaves
the block queue linked. The barrier regression fails when a marker can
overtake the earlier write or when class FLUSH and SHUTDOWN complete in
dispatch without joining the queue.

`thidin` (written for step 2) parses the report descriptors of a keyboard, a
mouse with a wheel, a precision touch pad, a touch screen and a pen with
`HidParse*`, feeds boot keyboard, mouse and digitizer reports through
`HidExtAdd` and `HidExtReport` with fake `OsKbdInput` and `OsMouseInput`
recording what is delivered, and checks key make and break, the LED delivery
to a keyboard's callback (`HidService`: the initial state and the changed
caps + num bits), the typematic repeat (its deadline and its cancellation on
release), mouse buttons, motion and wheel, and the absolute touch and pen
positions.

## Build

`python src/host/nt/build.py nt4` (or `src\host\nt\build.cmd nt4`) compiles the
host files and the NT line modules, compiles the version resource, and links
`out/host/nt/nt4/platnt.sys` with the DDK's `link.exe`
(`-driver -subsystem:native,3.10 -entry:DriverEntry@8 -nodefaultlib
-base:0x10000 -align:0x20`) against `int64.lib`, `ntoskrnl.lib` and `hal.lib`:

- **Link clean:** no undefined symbol.  The 64-bit helpers `_allmul`,
  `_allshl` and `_aullshr` that the AML interpreter's `ULONGLONG` arithmetic
  emits come from `int64.lib`, so the image does not import them from
  `ntoskrnl` (which only NT 4.0 exports).
- **Import check passing for the five NT versions:** `build/fixpe.py` (run as
  it arrived) verifies every import against the export lists of NT 3.1 RTM,
  3.1, 3.5, 3.51 and 4.0 in `src/host/nt/build/`, refuses the DLL flag and a
  missing relocation section, and sets the checksum. The image is 726656
  bytes with 51 imports, all present in NT 3.1-4.0 (`IoDeleteDevice` for a
  failed shutdown registration or an unpublished port, `ObReferenceObjectByHandle`
  to wait for the worker thread on the failure path).
- **Map scan clean:** the link map holds no USB host symbol - no `Usb` name
  beyond the helpers of record 0002, section 2, and no `Xhci`, `Ehci`,
  `Uhci`, `Ohci` or `Msc` name.

All 17 host runs passed.

## Test options

The four tests of step 1 are WINUSB 1.4's, written for gcc (their heads say
`gcc -m32`). They build unedited with these options:

- `tps2pad`: `-Dvsnprintf=_vsnprintf`; `tps2pad.c` line 22 calls the C99
  `vsnprintf`, which MSVC 6.0 names `_vsnprintf`.
- `taml`: `/TP -DNULL=0`; `taml.c` mixes declarations with statements (for
  example line 169), which MSVC 6.0 accepts only when compiling C++; in C++
  the harness `NULL` of `usbos.h`, `((void *)0)`, does not convert to other
  pointer types, so `NULL` is given as `0`, as MSVC 6.0's C++ headers define
  it. The test includes the AML interpreter to check package copies and
  supplies `AcpiInit` and `AcpiTable` over its hand-built table.

## The section 5 adaptation tests

Eight additional programs cover the module adaptations of record 0002,
section 5. Each is built under `USB_HARNESS` with
fakes for the hardware the module touches; where the module reads MMIO through
the `MmioRd*` macros, the test redefines the macros in the test file and pulls
the module in with `#include`, a difference kept out of the module.

- `tps2give` feeds mouse bytes through the PS/2 ring, DPC and poll timer.
  It checks IRQ selection, a 1 ms bound on a stuck IBF, synchronized F5,
  and passive-level waits during give-back and re-arm in interrupt and
  polled mode. It checks the shared reply budget after RESEND, an ACK
  received during a later drain, a lost reply followed by a good command,
  a DPC queued after a rejected start during re-arm, data behind F5 or
  arriving after a timeout, keyboard make and break behind a held AUX byte,
  packet delivery after re-arm releases AUX, and packet resynchronization
  when the deferred AUX buffer overruns. It runs the DPC before reading the
  final command acknowledgement.
- `taml` checks method results and resource parsing at the namespace path
  limit, including failed lookups, null device handles, parent prefixes
  empty or oversized resource sources, empty packages and partial copies.
  Unsupported address spaces fail before either region operand is evaluated.
  SystemIO still raises a policy denial.
- `ti2cpm` gates fake DesignWare MMIO on PCI D0, memory decoding, the mapped
  BAR and controller power. It checks rollback of both BAR dwords after
  BAR or command write failures, command readback, and the component ID
  after reset. It verifies probe and wake power order, one power call for
  two HIDs, suspend and resume of both HIDs, preservation of the old bits
  in the command write. After a failed decode readback, it checks the retry
  delay, restored input when decode returns, and the retry limit during a
  persistent failure. It also checks descriptor refresh, polling, input
  state and attach cleanup. A fake pad starts in reset and NACKs
  any read before the driver releases its reset line. It ACKs only after
  250 ms in discovery and wake. A silent pad gets one cleanup at the full
  300 ms deadline, measured from reset release even when _PS0 sleeps.
  Generic fallback also finds a pad that first ACKs at 250 ms.
- `ti2cown` compares physical addresses and MMIO mappings. A zero count
  excludes ACPI and FCH addresses while claimed PCI controllers can
  still probe. Discovery resolves a PCI controller behind a bridge and
  drops candidates behind an unresolved bridge. A bad duplicate cannot
  erase a route found earlier in the same scan. The fixture checks the encoded boundaries
  of every Device object and the two scopes. The owned pad supplies
  its descriptor register and reset GPIO. The guarded _CRS fixture verifies
  that a blocked OperationRegion rules out the inactive literal address,
  an owned parent cannot write to an unowned controller's region, and a
  child cannot read its own owned parent's region during discovery. The
  AML fixture also checks that the probe flags are restored after a
  blocked read. With ownership filtering absent, failed evaluation
  leaves a raw candidate and the controller probes its address.
  The source-less root HID fixture checks removal of an existing raw
  candidate even when ownership is unfiltered. A PCI_Config store follows
  a controller behind a bridge. A write to a different function is blocked.
  When the bridge disappears, the test checks both the evaluation failure
  and the lack of a PCI write. The test uses the same C++ and
  NULL options as `taml`.
- `ti2cown policy` starts with a fresh AML namespace. The Intel-style TPD0
  _CRS reads OSYS and TPDM from GNVS. Routed _STA is read-only and _INI
  may write GNVS.
  An owned controller's _PS0 writes BAR1 and its HID attaches. A HID with
  a GPIO register write and Sleep attaches, as does a HID with only capped
  Stall and Sleep. The fixture denies writes to an unprobed PCI sibling's
  BAR and checks that discovery still denies its reads on a second scan.
  An EC read in _STA still lets the pad attach. A SystemIO read in _STA
  drops the pad and blocks its fallback address. EC and GenericSerialBus
  stores return ordinary failures. A denied power method reasserts reset
  or stops wake before descriptor I/O.
- `tsmbpm` checks i801 and FCH restore, semaphore and IMC hand-off release,
  including service recovery after a failed wake once the original AMD
  decode returns and the late transaction completes. An Intel wake
  leaves block mode alone while firmware has the bus and restores it on an
  idle retry. Separate Intel and FCH cases exercise input restoration
  for the same retained SMBus-only pad after the controller recovers
  during service. The suite also covers ICH3 abort and cleanup for an invalid
  block length or a busy final completion timeout. It exercises the registered and absent PS/2
  callbacks, input cleanup and revival of a stopped pad at a later wake.
  The FCH fixture models the hardware registers separately and checks
  hand-off before pad transfers. Failed host restore and PS/2 give-back
  are rate limited. The Synaptics fake checks the F5 command and delay
  before RMI probing and verifies that an interrupted attach does not
  repeat F5 when the host recovers within the same wake.
- `tsmbown` compares the selected PCI bus, device and function and records
  configuration and I/O accesses. It covers missing numbered entries,
  secondary buses, duplicate probe counts, reserved high bits and
  selection by key with 40 functions present.
- `tsdhpm` and `trtsxpm` verify BAR handling, command register rollback,
  and rejection of refused D0, memory-enable, bus master and interrupt
  disable writes before MMIO. They verify that a required clear bit is
  clear before the BAR is written. They cover SDHCI reset failure and Realtek initialization failure,
  target detach and recovery with the eject state still held by the reader.
- `tsdpm` checks wake with a kept, absent or replaced card and recovery
  after failed initialization. It checks that first attach clears stale
  eject state. It verifies the rate of CID polling while
  an ejected card stays inserted. Eject survives a transient absence and
  a wake or target recreation with the same CID. A different CID or two
  consecutive absent polls clear the latch. It also covers oversized
  transfers, removal during a read, one detach call for a departing target,
  and insertion after a wake with an empty socket. Publication failures
  preserve recovery state and retry without another power-up. The tests
  check that publication follows reset and that notifications use a
  published target. The broken-detect fixture keeps presence asserted
  through write timeouts, empty-socket initialization failures and a CID
  swap. It checks the retry interval while the socket stays empty and
  verifies CID and capacity before notifying the block worker when the
  replacement appears. A write that discovers a swap returns UNIT
  ATTENTION before a data command. Identity is recorded before notification
  and when publication fails. PREVENT/ALLOW
  coverage includes short CDBs, 05/53/02, and clearing on reset, transfer
  removal and replacement. Same-card notification preserves prevention.

`thidin.c` is written here and builds without options; it links `hidparse.c`
and `hidin.c` staged under `src/nt/src/`.

## The block layer test (tblkvirt, step 3)

`tblkvirt.c` is written new here, built from `src/host/nt` with the staged
headers on the include path and `blkvirt.c` compiled alongside, `kernel32.lib`
for its two submission threads.  It runs `blkvirt.c` against a fake target (a
RAM card with scripted results) and a fake `ntscsi.c` side (a fake
`OsScsiMediaChange` counting calls, fake `OsLock` and `OsUnlock` over a real
critical section, fake `OsWakeWorker`); the test plays the worker by calling
`BlkVirtService` (one request per slot per pass; a `Service` helper passes
until idle). The detach race cases bound their thread and event waits
to five seconds each. All 100 checks pass.

| Case | Checks | Result |
|---|---|---|
| a slot with no target completes the SRB at once with selection timeout, without waking the worker | 2 | PASS |
| concurrent submission from two threads: every request once, per-slot order | 4 | PASS |
| CHECK CONDITION with a sense buffer: autosense copies the sense | 2 | PASS |
| CHECK CONDITION without a sense buffer: autosense set, nothing copied | 2 | PASS |
| REQUEST SENSE answered from the stored sense, then cleared, bounded by the CDB allocation length, a cleared sense answering NO SENSE, and not reaching the target | 9 | PASS |
| a media change gives UNIT ATTENTION once (INQUIRY and REQUEST SENSE not consuming it) and exactly one `OsScsiMediaChange` | 7 | PASS |
| a media change with writes queued: none reach the target, each 6/28/00 | 2 | PASS |
| detach with requests queued: selection timeout, none reach the next target, reuse only once the queue is empty | 5 | PASS |
| detach during a target command waits for the command and prevents queued work from reaching the detached target | 2 | PASS |
| detach waits for an active completion after success and after BLK_NODEV unpublishes the target | 2 | PASS |
| internal eject sends START STOP UNIT, reports the target rejection and sense, and leaves replacement media alone | 6 | PASS |
| attach with every slot busy: the replacement is served and the detached slot's queue completed with selection timeout | 2 | PASS |
| one request per slot per pass, round robin, so a busy slot does not starve the others | 3 | PASS |
| BLK_NODEV detaches the slot | 3 | PASS |
| a short transfer completes with DATA OVERRUN and the bytes done | 1 | PASS |
| publication while detach reports the media change cannot reuse the slot | 2 | PASS |
| saturation fills all eight slots and rejects another target | 9 | PASS |
| claim replacement and release drain the old queue, and a new claim starts clean | 4 | PASS |
| a first claim invalidates queued unclaimed writes and reports busy during a running command | 3 | PASS |
| stale claim and preparation generations, including a prior media change | 2 | PASS |
| the barrier follows an earlier write and precedes a later one | 3 | PASS |
| targeted abort, barrier waiting for a detached completion, and queue reset | 4 | PASS |
| bus reset unlinks and completes queues on two targets | 3 | PASS |
| the block worker checks cancellation before invoking the target | 1 | PASS |
| direct enqueue to an absent target neither completes inline nor leaves a queued request | 2 | PASS |
| shutdown drain: every queued request with NO DEVICE, a later submission rejected at once, none left pending | 5 | PASS |
| shutdown during eject leaves its target result intact, drains the queue and rejects another eject | 3 | PASS |
| an injected worker pass completes a pending request with NO DEVICE before the shutdown drain or any target call | 2 | PASS |

## The SCSI cache and eject-control test (tmedchange, step 3)

`tmedchange.c` exercises `ntscsi.c` through `test/ntdrv.h` with fake
kernel and block services. The object-manager fake maintains its own
pointer counts. The lock fakes check that mounted volumes are marked
while the VPB lock is held and reject logging or dereferencing under
either lock. All 197 checks pass. The WDM variant runs 21 checks,
including SRB completion when the fake safe mapper returns NULL.

| Case | Checks | Result |
|---|---|---|
| media change, shutdown, claim, remove and registration before port creation | 4 | PASS |
| DOS link creation failure deletes the device and leaves the port unpublished | 2 | PASS |
| failed reference and retry, duplicates, distinct devices, and rejection of non-disk or driverless devices | 7 | PASS |
| marking under the VPB lock, retention across media changes, pending verification after a single change, and slot isolation | 8 | PASS |
| a locked VPB retains a pending verify mark and applies it once after mount | 3 | PASS |
| full cache rejects new entries when all 26 are mounted, sweeps stale entries on registration, keeps a locked VPB, records a reclaimed device on a later request, and logs once per full episode | 8 | PASS |
| shutdown drains the cache, skips later notifications and registration, rejects claims during and after shutdown, and accepts registration after port creation | 8 | PASS |
| a claim followed by a class-driver execute SRB registers a volume through SCSI dispatch, media change marks it, and shutdown drops its reference | 5 | PASS |
| direct executes under ownerless and named claims, later cache registration, sibling I/O and rejection of another driver | 7 | PASS |
| two claims for one slot, lock coverage for claims and release, inquiry snapshots under the lock, a fresh claim after release, and busy claim retry without a leaked reference | 9 | PASS |
| removing or releasing a slot drops its references, execute after release returns NO DEVICE and leaves the cache empty, and repeat release leaves both slots alone | 6 | PASS |
| claim replacement before registration or enqueue, delayed execute, release and removal, and same-driver or ownerless replacement | 16 | PASS |
| the block queue can refuse a pending execute with selection timeout, which completes as device absent | 1 | PASS |
| MDL bounds, legacy mapping success and retryable failure with flag restoration, existing mappings, preparation-generation snapshot and release of a queued write | 7 | PASS |
| targeted abort, queue flush and reset status for queued and empty cases | 12 | PASS |
| FLUSH and SHUTDOWN queue a no-data barrier | 2 | PASS |
| cancellation before enqueue, while queued and after dequeue | 4 | PASS |
| device and bus reset scope with pending work on two targets and an ignored bus-reset target address | 3 | PASS |
| dispatch ordering of FLUSH and SHUTDOWN between two writes | 8 | PASS |
| capability pointer is kernel-only and user requests can receive a structure copy | 3 | PASS |
| pass-through validates lengths and overlap, checks output clearing and status translation, and accepts adjacent or empty regions | 17 | PASS |
| claimed-slot pass-through classifies unknown opcodes, service actions, load and eject, PREVENT and ALLOW on claimed and unclaimed slots, and unspecified transfers, and tests known claimants and siblings, anonymous claim denial and read access, and direct IOCTL rejection | 40 | PASS |
| pass-through returns enqueue failure, completes a queued request when shutdown interposes before wake, and rejects a late read | 3 | PASS |
| eject initializes dirty request storage and returns success, I/O failure, or device absent | 4 | PASS |

`thidin.c` is written here and builds without options; it links `hidparse.c`
and `hidin.c` staged under `src/nt/src/`.

## What the contract binds

The header contract binds every symbol of record 0002, section 2 to its
WINUSB prototype. `NtPs2Init`, `NtPs2Poll` and `NtPs2Service` are declared in
WINUSB's `ntdrv.h`; that header is not included by the contract (its other
declarations need DDK types the harness mode does not provide), and the three
are `void (void)`, so `contract.c` writes them out with their `ntdrv.h` line
numbers.

Not bound, having no header declaration: the keyboard and pointer port
devices of section 2's "input ports" (kernel device objects, `ntinput.c`),
and the report translation `HidExt*` calls (`KbdReport`, `MouseReport`,
`HidTick`; `hidin.c`).

No guest run: this step is host tests only.


## Per-image NT host structure (record 0004, section 9, step 1)

On `wt/nt-next`, all 17 existing host runs and four new cases passed.
The new tests compile the production code against the NT 4.0 DDK types
and use local kernel stubs.

| Test | Result |
|---|---|
| `tentry` | PASS, 14 checks. Fake image callbacks exercise driver init, boot and worker service, the poll DPC, suspend and resume dispatch, and shutdown after the timer and worker stop. |
| `tentry_null` | PASS, 14 checks. The timer rearms with no image poll callback. |
| `tinputops` | PASS, 22 checks. Legacy keyboard and pointer IOCTLs run with a NULL registration, both backends and an HID-only backend. NT 3.x suppresses wheel attributes. |
| `tinputops_wdm` | PASS, 22 checks. The WDM input branch checks button counts and callback order. |
| Header contract | PASS in kernel and harness modes with the new image and input declarations. |
| Image sources | PASS. MSVC 6.0 compiles all 18 `platnt.sys` sources as kernel C. |
| Image build | PASS for `nt4`, `platnt` and `all`. The import list and version resource match the baseline. |

The combined image leaves its power callbacks empty. The suspend and
resume test calls the common dispatch entries with fakes. The map
ownership check was also exercised with a synthetic function map that
accepted shared and assigned objects and rejected a foreign module.

## Split PS/2 and SMBus images (record 0004, section 9, step 1)

The full MSVC 6.0 and NT 4.0 DDK host suite passed on wt/nt-next.

| Check | Result |
|---|---|
| tpadif | PASS, 64 checks. Real image entries and internal query code with fake modules. Covers either startup order, absent peers, a late connection, waiting for the SMBus pointer port, failed take-over, wake and shutdown give-back, table size and version rejection, file and interface references, and every state table cell. |
| tps2give | PASS. The live AUX fixture also checks queued pointer data, button release, keyboard delivery during hand-off, and PS/2 input after refusal or give-back. |
| tsmbpm | PASS, 80 checks. The split failure policy returns pads after persistent transfer errors or a host restore failure. |
| Header contract | PASS in kernel and harness modes with the pad table declarations. |
| Kernel compiles | PASS for the combined host and both split images. |

Standalone builds and the all target passed. Each image's imports were
checked against the NT 3.1 RTM, 3.1, 3.5, 3.51 and 4.0 export lists.

| Image | Imports | Link map |
|---|---:|---|
| platnt.sys | 51 | No USB host symbols |
| platps2.sys | 46 | PS/2 and shared objects only |
| platsmb.sys | 49 | SMBus and shared objects only |

Guest installation, mouse class attachment and hand-off on real hardware
are pending. The host exercises the SMBus resume callback directly.

## I2C controller and HID split (record 0004 section 9.2)

The results below include the follow-up checks run with MSVC 6.0 and the
NT 4.0 DDK after the SD and relocation images landed.

| Test | Result |
|---|---|
| ti2cbus | PASS, 29 checks. Fake DesignWare controller, two passive client threads, table version and size, references, write/read and repeated start, guarded methods and GPIO, suspend draining a transfer, and input restored by the next HID worker pass after controller resume. |
| ti2cpm | PASS, 70 checks. Existing controller restore, BAR protection, presence polling and HID power and retry coverage through the split. |
| ti2cown and ti2cown policy | PASS, 57 and 34 checks. Existing address ownership, BAR inventory and AML guard fixtures. |
| taml | PASS, 76 checks, including GPIO resource refusal before mapping and a successful claim. |
| tpadif | PASS, 294 checks. An answering override pad stays on PS/2 until hand-off and attaches once over SMBus in either startup order. The fixture also covers refusal, SMBus-only pads, missing or unreadable i8042prt Start, I2C table validation, references and user-request refusal. |
| ti2cown p2sb | PASS, 7 checks. With the NT 3.1 raw PCI configuration model, a hidden P2SB without SBRG is claimed and rehidden before mapping. Claim refusal leaves it hidden and forces polling. A mismatched BAR is rejected. |
| thidiimg | PASS, 11 checks. The HID image logs a missing provider once, retries, closes after a failed start, and stops HID before closing the provider at shutdown. |
| tentry and tentry_null | PASS, 25 checks each, including host dispatch of the internal kernel I2C query. |
| Header contract and kernel C compiles | PASS for all seven image source lists and the existing module checks. |

`python src/host/nt/build.py all` linked all seven images. Every import is
present in the NT 3.1 RTM, 3.1, 3.5, 3.51 and 4.0 export lists. Each split
image passed its module map check. The input and I2C images are listed below.

| Image | Imports | Map |
|---|---:|---|
| platnt.sys | 55 | Combined host and both I2C parts, no USB host symbols |
| platps2.sys | 48 | PS/2 and shared objects |
| platsmb.sys | 51 | SMBus and shared objects |
| plati2c.sys | 46 | I2C controller, AML, GPIO and shared objects |
| plathidi.sys | 41 | HID over I2C, input and shared objects |

Guest installation, hardware input and removal checks remain pending.

## SD and PCI relocation boot images (record 0004 section 9.3)

Tools were MSVC 6.0 and the NT 4.0 DDK. The host runner and
`python src/host/nt/build.py all` both exited 0.

| Check | Result |
|---|---|
| `tboot_sd` | PASS, 67 checks. Covers port creation before probes, claim before relocation, moved claim before probing, conflict skip, disabled and failed port paths, SCSI dispatch, and reader and card resume order. A write SRB submitted after the shutdown notification completes through the worker with media polling stopped. |
| `tboot_rel` | PASS, 15 checks. Exercises DriverEntry with the relocation table. Only an explicit 2 runs the move. Initialization runs without a worker or device. |
| `tpcireloc` | PASS, 16 checks. Exercises the real local relocation path. A missing 32-bit bridge window blocks the move. An oversize BAR is rejected before any window reads or Resizable BAR access. Both refusals restore the original BAR and command register. A successful move fits the BAR inside an open window, clears the high dword, and leaves the bridge untouched. Removed with the SD card readers (it tested their local move). |
| `platsd.sys` | PASS, 53 imports available on NT 3.1 RTM through 4.0. Its map contains SDHCI, Realtek, SD card, virtual SCSI port and block layer, the image table and shared host and claim code. |
| `platrel.sys` | PASS, 40 imports available on the same systems. Its map contains the relocation image table and shared host code, with the mover included through `platutil.c`. |
| Combined and other split images | PASS, all five link and pass their import checks. The combined map contains no storage modules. |

Retail NT service group order, SD disk numbering, disk class binding,
mounted-volume shutdown and card swap, and the order of the global move
relative to PCI consumers remain open in the
[guest check record](../issues/01-nt-host-guest-checks.md).


## WDM host and PS/2 filter (record 0004 section 9.4, part 1)

| Check | Result |
|---|---|
| twdm | PASS, 251 checks across both WDM images. The fake PnP manager drives ID matching, filter AddDevice failures, the start barriers, lower query failure, per-device power, surprise removal and final removal. The real filter IOCTL and ISR paths exercise the hook, duplicate connect, reset, native ring, Windows 2000 ACK detection and reuse of the XP interrupt object after D0. The inventory checks the configured UpperFilters service. |
| tinputops and tinputops_wdm | PASS, 22 and 31 checks. Includes independent mouse ports, shared open and enable counts, class references taken under the delivery lock, and disconnect isolation. |
| WDK 7.1 kernel C | PASS, wxp x86 and wnet amd64 sources at /W3 /WX. |
| build_wdm.py platps2 both | PASS, both images and version resources link. x86 imports 56 symbols present on Windows 2000. amd64 imports 49 symbols present on XP x64. Both link maps pass the function ownership and USB symbol checks. |
| build.py all | PASS, seven NT 3.1-4.0 images link and pass their import and module checks. |

Retail Have Disk installation, attach order, synchronized XP detection
after D0, and surprise removal are pending in the
[guest check record](../issues/01-nt-host-guest-checks.md#ps2-wdm).

## WDM SMBus function (record 0004 section 9.4, part 2)

| Check | Result |
|---|---|
| PLATSMB and PLATSMOU INF IDs | PASS. Both architecture model sections agree with the PCI table and the private Mouse ID. Both generated packages carry a build-stamped DriverVer, with ASCII and CRLF line endings. |
| twdm | PASS, 652 checks across the WDM roles. SMBus coverage includes translated i801 windows, exact PM, SMBus and IMC mapping lengths, claim and map refusal in D3, and release on stop and removal. Refusing both PM ranges leaves the devnode started without a host, child, claim or mapping. Retail PNP0C02 behavior remains open. |
| tsmbstart | PASS, 28 checks. Exercises FCH PM MMIO on SB800, Hudson and KERNCZ, indexed fallback when MMIO decode is disabled or its claim or mapping fails, refusal of both PM ranges, and an indexed wake with MMIO decode still enabled. Checks live MMIO selection, indexed masking and cache hits, changed decode and SMBus base, and wake across a retained hand-off when PM 2Fh changes the selector register. |
| WDK 7.1 kernel C | PASS at /W3 /WX for x86 and amd64, including the SMBus image and modules on both. |
| build_wdm.py platsmb both | PASS. The x86 image imports 65 symbols present on Windows 2000. The amd64 image imports 54 symbols present on Windows XP x64. The export lists cover IoReportResourceUsage, HalTranslateBusAddress and MmMapIoSpace. Both maps pass the USB symbol and function ownership checks. |
| build.py all | PASS. All seven NT 3.1-4.0 images link and pass their import and map checks. |

Removing any one of the guards for pre-barrier Mouse start, delivery
after Mouse REMOVE, or window access in D3 fails its corresponding
fixture. Making the Mouse FDO request device power on a system IRP also
fails its power fixture.

Retail SetupAPI and mouclass binding, hardware resources and input,
sleep and surprise removal remain open in the
[guest check record](../issues/01-nt-host-guest-checks.md#smbus-wdm).

## WDM DesignWare I2C and HID over I2C (record 0004 section 9.4, part 3)

| Check | Result |
|---|---|
| twdm | PASS, 652 checks. Links the WDM GPIO and claim code. A refused single window leaves the pin unresolved for polling. A refused second community unmaps and releases the first while preserving an earlier controller's claim. Shutdown releases the remaining windows. Also checks the WDM caller's use of the ACPI lookup result, child relations, interface references, class ports, and D0/D3 order. |
| trefdriver | PASS, 7 checks. Links the real `NtRefDriver` from `ntos.c`. Covers a successful reference, both not-found statuses, access denial, type mismatch, and each missing export. |
| ti2cstart | PASS, 32 checks. Exercises private controller power with and without the ACPI driver, HID polling after GPIO refusal, LPSS reset and report bounds, SET_POWER sleep for AML and raw ACPI targets, wake failures, and transfer revocation on stop. |
| ti2cpm | PASS, 72 checks. On NT 3.1-4.0 the HID client now sends SET_POWER(SLEEP) after draining its transfer and before private HID _PS3 on both suspend and stop. Each fixture observes the command count when _PS3 runs. |
| thidin_wdm | PASS, 39 checks. Also verifies typematic ownership across two keyboards, including release of the same usage by a different keyboard and removal of each keyboard. |
| INF model checks | PASS. Both architecture model sections agree with the shared controller IDs and private HID and input child IDs. Every generated package has a build-stamped DriverVer. |
| Legacy regression | The NT 3.1-4.0 images build and pass their import and module checks. |

| Image | x86 bytes / imports | amd64 bytes / imports |
|---|---:|---:|
| plati2c.sys | 93696 / 66 | 116736 / 55 |
| plathidi.sys | 45568 / 58 | 58368 / 51 |
| platps2.sys | 42496 / 56 | 51200 / 49 |
| platsmb.sys | 64512 / 65 | 83456 / 54 |

The x86 imports match Windows 2000 exports. The amd64 imports match XP x64
exports. All link maps pass their module checks.

| Fixture | Independently changed code that fails a check |
|---|---|
| twdm (I2C) | Parent gone and parent inactive interface guards, BAR 0 match, minimum translated length, x86 above-4-GB check, controller stop before unmap, and each shutdown power guard. |
| twdm (HID) | Inactive port parent, clearing the class output slots on port removal, sleeping function, bus table validation, and terminal refusal. |
| ti2cstart | Clearing the mapped register pointer, LPSS private reset bounds, maximum input report and report descriptor lengths, suspended polling, failed wake returning to suspended, SET_POWER sleep, both private _INI call paths, and controller AML at target open. |
| thidin_wdm | Repeat ownership when another keyboard releases the same key or is removed. |
| twdm (FCH) | Sleeping claim and map guards, each of the three mapping lengths, and the required IMC claim. |
| tsmbstart | Changed SMBus base, PortSel cache hit and invalidation, changed PM decode, revision-only MMIO selection, missing indexed fallback, and unprotected indexed PM reads. |

For valid PnP sequences, making HidFunctionStop always request power-down
is equivalent. Orderly STOP already requests it. For surprise removal or
REMOVE, the WDM host marks the function gone and stops the image first.
Image shutdown disconnects the active HID target and drops its interface
before HidFunctionStop runs, so its later disconnect has no target on
which to issue power commands.

Retail installation, class binding, sleep/wake and hardware coverage are
listed in the [guest check record](../issues/01-nt-host-guest-checks.md#i2c-and-hid-over-i2c-wdm).

### FCH, GPIO and HID power mutations

Each mutation was applied independently with fresh staging hashes and
run through the full host suite. Each built successfully and failed the
fixture listed below.

| Mutation | Fixture that caught it |
|---|---|
| m1. Skip the PortSel invalidation before restoring FCH | tsmbstart |
| m2. Skip the PortSel invalidation after FchSetup | tsmbstart |
| m3. Mask interrupts only after the indexed PM register write | tsmbstart |
| m4. Treat a PM decode byte of FFh as valid | tsmbstart |
| m5. Skip SET_POWER(SLEEP) in I2cHidStop | ti2cpm |
| m6. Skip SET_POWER(SLEEP) in I2cHidClientSuspend | ti2cpm |
| m7. Allow WDM _INI evaluation through BusEvaluate | ti2cstart |
| m8. Keep a GPIO claim in the cumulative list after refusal | twdm |
| m9. Bypass the indexed PortSel cache hit | tsmbstart |
| m10. Skip SET_POWER(SLEEP) in I2cHidDeviceSleep | ti2cstart |
| m11. Skip FCH when the PM MMIO claim is refused | tsmbstart |
| m12. Cache the PM MMIO port selection | tsmbstart |
| m13. Keep earlier GPIO community claims after OpenCtrl fails | twdm |
| m14. Suppress private WDM controller power methods with acpi.sys absent | ti2cstart |
| m15. Run private WDM controller power methods with acpi.sys present | ti2cstart |
| m16. Reject indexed wake when MMIO decode was already enabled at probe | tsmbstart |
| m17. Skip FCH when the claimed PM MMIO window cannot be mapped | tsmbstart |
| m18. In `wdmi2c.c`, infer ACPI presence from the returned pointer, bypassing the `ntos.c` absence classification | twdm |
| m19. In `ntos.c`, classify any failed driver lookup as absent | trefdriver |

## SD WDM

This table records the initial SD WDM checks. The current requestor-mode
coverage is under [SCSI dispatch completion](#scsi-dispatch-completion).

| Check | Result |
|---|---|
| `twdmsd` | PASS, 405 checks. Runs the SD role, parent and disk PDO dispatch, and the SDHCI probe. Covers translated windows and 64-bit BAR stride, card-detect bit stability, pre-barrier and late START, recreated readers, query-stop versus query-remove, disk property output bounds and contents, user-mode SRBs passing to the block layer (the pass-through gate separately refuses user pass-through), surprise removal, and power and shutdown ordering. |
| `tsdclaim` | PASS, 25 checks. Exercises real disk controls and SCSI claims with a fake block queue. Covers SCSI_GET_ADDRESS and capabilities, media-change notice on unbind, removal and replacement fences, the final PDO check at enqueue, and RESET_BUS authorization and scope. |
| `tmedchange_wdm` | PASS, 24 checks. Includes a WDM SD read that returns SD_ENODEV mid-transfer, retains the block target, and notifies the mounted volume to verify. |
| `tblkvirt` | PASS, 102 checks, including retiring a stopped slot's claim while a detached cancellation list is still draining. |
| x86 image | PASS. 59,392 bytes and 69 imports, all available on Windows 2000. PE subsystem 5.00. |
| amd64 image | PASS. 76,800 bytes and 62 imports, all available on XP x64. PE subsystem 5.02. |
| Regressions | The legacy build and all five WDM builds pass. Both SD link maps pass the module ownership and USB symbol checks. |

Earlier mutation checks detected bypasses of the installed service,
minimum BAR size and PCI header write guards, misclassification of orderly
or surprise removal, bypassing the worker pause before D3, requesting D3
during shutdown, skipping claim release, and accepting I/O or a claim from
a stale PDO.

Each change below was compiled and run separately against a passing
baseline. A failed assertion detected every change.

| Independently changed code | Result |
|---|---|
| Copy the full storage descriptor into a short output buffer | Caught by twdmsd |
| Clear RemovableMedia in the device property | Caught by twdmsd |
| Accept user-mode IRP_MJ_SCSI | Caught by twdmsd |
| Set a reader active before admission | Caught by twdmsd |
| Advance by one BAR index after a 64-bit BAR | Caught by twdmsd |
| Drop the SD_ENODEV transfer notice | Caught by tmedchange_wdm |
| Keep the binding on child surprise removal | Caught by twdmsd |
| Keep ChildContext on child surprise removal | Caught by twdmsd |
| Route SRBs from a gone child to its old slot | Caught by twdmsd |
| Allow IOCTLs on a gone child | Caught by twdmsd |
| Drop the media-change notice on unbind | Caught by tsdclaim |
| Keep SlotPdo on RemoveBinding | Caught by tsdclaim |
| Drop IsSlotPdo at final enqueue | Caught by tsdclaim |
| Drop the caller's PDO check in RESET_BUS | Caught by tsdclaim |
| Allow a gone PDO candidate to bind again | Caught by twdmsd |
| Probe after shutdown notification | Caught by twdmsd |
| Drop the removable-media characteristic from the disk PDO | Caught by twdmsd |
| Keep ChildContext on parent stop | Caught by twdmsd |
| Continue SD polling after shutdown notification | Caught by twdmsd |
| Accept parent QUERY_STOP with a started child | Caught by twdmsd |
| Report different PIO values in the adapter descriptor and capabilities | Caught by twdmsd |
| Leave a late reader unadmitted | Caught by twdmsd |
| Index SdBrokenCd by the active host count | Caught by twdmsd |
| Allow RESET_BUS during class shutdown | Caught by tsdclaim |
| Allow RESET_BUS without access to the claim | Caught by tsdclaim |
| Probe from the start callback without admission | Caught by twdmsd |
| Cancel every slot queue on RESET_BUS | Caught by tsdclaim |
| Report a fixed target in SCSI_GET_ADDRESS | Caught by tsdclaim |

Retail SetupAPI binding, data transfers, media replacement and partition
discovery, sleep and shutdown, and restoration of the original controller
package are pending in the [SD guest checks](../issues/01-nt-host-guest-checks.md#sd-wdm).

## Legacy fixed-disk placeholder

The block fixture parses the generated MBR and EBRs for 1, 2, 4, 5 and 24
windows and checks values above the limit and the off setting. It exercises
the virtual command set, mapping of primary and logical partitions, bad
entries and bounded EBR chains, missing media, failed table reads, and the
write gate for FAT and NTFS. It also checks the exact boot-sector fields,
real and virtual transfer boundaries, per-window latches, and logging.
The SD target fixture sends VERIFY to the last valid sector, across the real
end, and at the real end. The block fixture republishes a socket with a write
still queued, verifies the generation bump and terminal write rejection,
and restores two lost sockets to their own slots in reverse order.

The fixed-disk class model in `tmedchange` submits through the actual block
queue. It models retries for 6/28/00, BUSY, bare CHECK CONDITION, plain
SRB_STATUS_ERROR and SRB_STATUS_BUS_RESET. It checks that a write queued,
running, or prepared before a change cannot reach the replacement by retry. It covers target-reported changes, the
no-autosense completion and re-arming the mounted-volume verify flag.
Pass-through boot reads of a fenced window terminate with selection
timeout before reaching the target. A successful target boot read
overtaken by a generation change leaves the new window fenced.
A whole-disk read that spans window sector 0 can open it early, including a read dispatched
before a generation change and queued afterward. The removable setting
keeps the target's RMB and the 6/28/00 generation-mismatch completion.

The same fixture runs the real SD target against a card model. A reset or
an initialization retry with the same CID and capacity preserves queued
writes and their generation. An unidentified head request stays parked
while another slot is served. The suite covers all episode endings:
identity known, deadline reached, and switch change. It covers recovery
at four seconds, a recovery first seen after the deadline, a second
episode, and a switch insertion that advances the generation before
power-on. At expiry, a head barrier still completes and re-arms volume
verification. A later boot read returns 2/3A immediately without parking
or calling the target. The 9x RAM-card cases cover the first absent poll
after eject, a second absent poll that clears the latch, and reinsertion
before latch clear. They also consume the early notification after a
failed init and register the card after the successful retry.

The per-target-call generation check, idle expiry in the block worker,
and the init path's NotifyAbsent on ENOMEDIUM are defence in depth.
The read/write entry and completion also check the generation. Request
processing checks expiry when work is queued, and a later command that
reports 2/3A also invalidates the generation. The SD fixture checks that
`TryCardInit` clears presence and signals ABSENT once on SD_ENOMEDIUM
with the placeholder enabled. With it disabled, presence and media
identity are retained and no signal is sent.

| Host fixture | Result |
|---|---|
| `tblkvirt` | PASS, 469 checks |
| `tblkvirt_wdm` | PASS, 102 checks |
| `tmedchange` | PASS, 199 checks |
| `tmedchange_fixed` | PASS, 56 checks, including the debug-level-3 window, SRB status and generation logs |
| 9x `tblkvirt ram-card` | PASS, 92 checks |
| `tmedchange_wdm` | PASS, 24 checks |
| `tsdpm` | PASS, 93 checks |

The fence tests detected ten separately built mutations covering the
window fence, terminal sense, no-autosense completion, target swap and
unidentified reports, same-card reason, CID comparison, switch ordering,
pass-through opener and verify re-arming. Separate mutations confirmed
the republish slot preference and generation bump, pass-through boot-read
rejection, opener generation recheck, expired boot read, barrier
notification, class retries, and both eject-latch notifications. The
table and gate also have the earlier mutation coverage below.

| Guard changed | Detection |
|---|---|
| Terminal stale status replaced with 6/28/00 or bare CHECK CONDITION | The class model retried an old request whose failure should have been terminal. |
| Per-window fence removed or made global on the first boot read | The class model detected writes accepted before their own window boot reads. |
| Queued, prepared, running or table-I/O generation check removed | The class model or block fixture observed a stale request reaching command processing or completing without the terminal sense. |
| Mapping offset, real extent, virtual extent, window crossing, or VERIFY mapping and range removed | The block fixture caught changed physical addresses, unexpected target calls or incorrect range errors. |
| Table write, no-card write, empty-window write, or protective-entry gate removed | The block fixture detected access outside writable partitions or the wrong sense. |
| Cache drop, single read per generation, sector-0 failure, EBR failure, or failed table cache removed | The block fixture detected stale mapping, repeated reads, or loss of the table error. |
| FAT form and size, NTFS OEM ID, sector size, declared size or LCN bounds, or protected boot fields bypassed | The block fixture detected writes that should have been refused. |
| Write latch, VERIFY latch, oversized-window gate, or refusal and latch logging bypassed | The block fixture detected unsafe write acceptance or missing logs. |
| Zero off, upper limit, late publication, EBR link length, loop detection or chain cap changed | The block fixture detected enumeration or layout differences. |
| SD target VERIFY range check removed | The SD fixture accepted VERIFY across or at the card's real end. |
| `MscVirtUsesPlaceholder` condition removed from the SD_ENOMEDIUM branch | The placeholder-off case failed because initialization cleared presence and signalled ABSENT. |

Legacy and WDM image builds passed their import and link-map checks.
The `platsd-test-reset` target produces `platsd-testreset.sys` under
`out/host/nt/test-reset/` with a version description that identifies it as a
reset test build. Set the service's Parameters value `DebugResetCard`
(REG_DWORD) to a new nonzero number for each reset. The worker reads the
value every 500 ms and resets all served cards between poll and I/O passes.
Debug level 3 logs each fence rejection with its window number and SRB
status, sector-0 reads that open a window, and generation bumps. Window 0
means the rejected command addresses no partition window. The test image
also logs the start and end of each triggered reset. The release map and
image strings were checked for the trigger symbol and registry value name.

The full 9x suite passed. The counts were `t_host` 106/106, RAM card 92/92,
`tblkvirt` 238/238, blank default 7/7, blank with no slots 4/4, and
`tvxdlife` 414/414. The header contracts and the resolver and ownership
checks passed.
The guest observations for the static layout do not establish fixed-disk
remount or safe removal timing. Retail mount, replacement, format, repair
and drive-letter cases remain in the
[guest check list](../issues/01-nt-host-guest-checks.md#legacy-sd-placeholder).

## SCSI dispatch completion

The CLASS2 fixture marks the upper stack location pending before calling
the port. The fake completion routine records the port's pending bit and
propagation from the upper stack. The fake I/O manager adds the deferred
completion when dispatch returns a status other than STATUS_PENDING.
Each request must return STATUS_PENDING and complete once with its
expected status. The synchronous caller fixture checks for both a
pending return and the completion event.

The cases cover user-originated I/O, no claim, generation zero, both
cancel checks, zero and oversized CDBs, MDL bounds, allocation and data
buffer failures, queue refusal, bad target, LUN, path and PDO slot,
missing SRBs, unsupported functions, invalid aborts, and queued success.
The fixture requires one debug-level-4 line per inline SRB completion
and zero inline lines for successful queued dispatch. The boot fixture
drives the storage image's dispatch with both requestor modes and checks
that an unsupported internal IOCTL to the control device completes
synchronously. A mixed-image fixture registers the SCSI, control and
input callbacks together. It checks the kernel pad and I2C queries and
the keyboard and mouse connect IOCTLs. A SCSI port with no registered
SCSI callback uses the shared pending completion helper for rejection.

The WDM fixture checks that a user-originated class SRB reaches its
bound PDO slot, returns pending, and completes once with success.
The pass-through authorization cases remain covered by the media
fixture.

The legacy port fixture loads the real NT configuration table through a
fake registry. An absent MaxPartitions gives four windows, zero disables
the placeholder, and a nonzero value reaches the port. The source check
also requires every literal OsGetConfig name under src/ to appear in the
NT configuration table.

| Fixture | Result |
|---|---|
| Legacy media change and CLASS2 contract | PASS, 222 checks |
| Storage boot and dispatch | PASS, 74 checks |
| Entry and mixed-image routing | PASS, 26 checks in each of the normal, null-poll and mixed-image fixtures |
| WDM SD PDO dispatch and lifecycle | PASS, 405 checks |
| WDM media change and SD claims | PASS, 24 and 25 checks |

Earlier mutations independently reverted each of the 22 shared inline
SRB completion sites to synchronous returns and restored the legacy
requestor-mode rejection. The host fixtures detected those regressions.
Removing MaxPartitions from the table failed both the source check and
the registry-backed port fixture.

| Independently changed code | Detected by |
|---|---|
| Restore requestor-mode rejection on the WDM disk PDO | WDM SD PDO dispatch |
| Restore the image-wide intercept for major code 0x0F | Mixed-image control and input routing, and storage boot dispatch |
| Complete a SCSI port request synchronously when the dispatcher is absent | Entry dispatch |
| Restore a second debug line for a missing claim | CLASS2 inline log count |
| Suppress the missing-SRB debug line | CLASS2 inline log count |

All seven legacy images and all five WDM images for each architecture
passed their import and link-map checks. The 9x build and full available
host suite passed. Retail NT boot and fixed-volume access remain open,
including a Windows 2000 or XP DASD read or format.
