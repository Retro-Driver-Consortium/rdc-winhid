# 0012: one common core per driver engine, thin platform layers

Record 0018 section 3.4 retired the local mixed-image builds in R5. Build descriptions for those images describe the earlier layout.

Status: proposed. This record amends record 0001, section 20.1, and
adds roadmap tasks 8.30 to 8.39. Section 13 records the decisions
and the working answers to open questions.

## 1. What this record decides

1. Where driver engines and protocols live, and what their platform
   adapters own (sections 2 and 4).
2. How the old implementations are extracted and their differences
   resolved with independent proof of each step (sections 3 and 7).
3. The common host and transport interfaces, including what winhid
   needs from the platform bus providers (sections 5 and 6).
4. The slice order, lane ownership, provenance, build changes and guest
   readings (sections 8 to 12).

Record 0001, section 20.1, placed reusable code compiled into both
lines in `src/core`. This record makes that rule apply to every
subject. The current layout still carries implementations from
USBWIN's separate trees. The counts below are source lines in the
comparison baseline.

| Subject | DOS and 9x | NT |
|---|---|---|
| Gesture engine | `ptp.c` 685 | `ptp.c` 879 |
| PS/2 pads | `ps2tp.c` 1144 | `ps2pad.c` 1568 |
| SMBus | `smbtp.c` 835 | `smbtp.c` 1795, `smbtpdec.c` 512, `smbus.c` 1082 |
| HID over I2C | `i2c.c` 1248, `i2c-client.inc` 979 | `i2chid.c` 1028 |
| HID parsing | Simple pointer parser in `src/dos/core/hidmouse.c`, also built for 9x | The HID parser under `src/core/hid` is NT-only |

Among the engines and protocols compared here, `src/core/touch` and
`src/core/ps2/tpoint.c` already have a single source. The TrackPoint
implementation still depends on the NT-shaped transport header.
The `dos9x/` and `nt/` subject directories go away as their slices
land. The driver models and the product scope follow record 0001.

The comparisons and individual decisions are in
[0012a, PS/2](0012a-ps2.md),
[0012b, gesture engine](0012b-engine.md),
[0012c, SMBus](0012c-smbus.md),
[0012d, I2C HID and HID parsing](0012d-i2chid-hid.md), and
[0012e, platform and build](0012e-platform-build.md).
Difference ids below refer to those supplements.

## 2. Rules after acceptance

- One source file set per subject lives in `src/core/<subject>/`.
  Every platform that enables the subject builds that set.
- Protocol decoders, protocol state machines, gestures, descriptor
  walks and wire sequences belong in the core. `src/dos`, `src/vxd`,
  `src/nt` and `src/wdm` hold adapters for ports, 8042, PCI and MMIO,
  time, memory, locks, IRQ/DPC/poll scheduling, delivery, settings and
  installation. The adapter owns the controller and OS lifecycle.
- The families in the device list (8.6 and 8.8 to 8.19) enter through
  their merged subject. This includes ALPS v1/v4/v6/v8, ELAN v1, older
  Synaptics absolute, FocalTech, Cypress, Sentelic, Lifebook, BYD,
  VMware absolute mouse, TrackPoint variants and I2C or SMBus vendor
  quirks. Section 7 defines the build and source check.
- Resolve each behavioral difference by its supplement id. HOOK
  assigns a host dependency to the adapter. TAKE-DOS and TAKE-NT
  select the existing behavior from the named line. FIX-BOTH gives
  both lines one corrected behavior. Every retained host distinction
  has an explicit contract.
- Provenance follows the code through every move and split (section 10).

## 3. Two steps per slice

Freeze the following baseline builds before moving production code.
Capture byte-exact commands, packets, callback order, clock steps,
transport results, failure and teardown for each build and enabled
subject. Keep the fixture and source revision with each trace.

| Build script | Baseline configuration |
|---|---|
| `src/dos/build.cmd` | DOS move-check `PLATCORE.BIN`, flat `wcc386 -mf -zp4`, with neither `PKG_HID` nor `WIN9X`. The DOS entry objects use `NO_SMBUS` and the image excludes the SMBus pad code. |
| `src/dos/build.cmd` | Windows 3.x enhanced-mode move-check `PLAT.386`, plain `i2c.obj`, with neither `PKG_HID` nor `WIN9X`. This VxD links SMBus. |
| `src/dos/build.cmd` | Windows 9x move-check `PLAT.VXD`, without `PKG_HID`. `WIN9X` selects the touch-host path in `i2c9x.obj` and is also set for `platvxd9x.obj` and `vxdent9x.obj`. The other shared objects use the plain VxD flags. |
| `src/vxd/build.cmd` | Package `RDCHID.VXD`, flat `wcc386 -mf -zp4` with `PKG_HID` and `WIN9X`, using `hidi2c.obj` and the touch host. |
| `src/nt/build.py` | Legacy x86 `rdcps2.sys`, `rdcsmb.sys` and `rdchidi.sys`, without `RDC_WDM_PINCH`. |
| `src/nt/build_wdm.py` | WDM x86 and amd64 builds of those three images with `RDC_WDM_PINCH`. SMBus and I2C HID have their own image defines, and I2C HID also enables the touch host. Freeze each architecture and image separately. |

Counting source preprocessor directives that test the named macro
(`#if`, `#ifdef`, `#ifndef` or `#elif`), the DOS/9x `ps2tp.c`,
`smbtp.c` and `i2c.c` have 31, 32 and 49 `PKG_HID` tests. `i2c.c`
also has 11 `WIN9X` tests and `i2c-client.inc` has one. DOS/9x
`ptp.c` has one `PKG_HID` test. The NT `ptp.c`, `ptp.h`, `smbtp.c`
and `i2chid.c` have 10, 2, 4 and 3 `RDC_WDM_PINCH` tests.

1. Extract one implementation. Temporary `WH_PROFILE_` bits in core
   code are limited to pure packet/report decoding and arithmetic. Use
   the NT lifecycle and transaction state machines from the start,
   including the SMBus Start/Collect job machine (D-SMB-17) and the
   I2C HID client. The old DOS/9x SMBus poll makes inline transfers.
   The DOS/9x I2C client reads synchronously and has distinct owner,
   reset and retry paths. Use their frozen traces as an
   expected-difference ledger keyed by build, fixture and D-id.
   Record the precise delta and the slice that resolves it. Check
   all other observations against the frozen build trace. Fail on
   unlisted deltas and on stale entries whose expected delta is no
   longer observed. Adapter hooks carry host scheduling and lifetime
   constraints.
2. Apply the decisions in difference-id order within each slice.
   Prove each with a before/after fixture, tighten the ledger and
   remove the corresponding compatibility bits. Tick a slice task
   only when its subjects have zero profile bits and all its gates
   pass. Section 8 specifies the PS/2 rows completed in S2.

Keep the frozen traces for comparison with the original builds.

## 4. Subjects and files

| Supplement | PLATFORM NEED | DRIFT | FIX-IN-ONE | Total |
|---|---:|---:|---:|---:|
| [0012a, PS/2](0012a-ps2.md) | 9 | 22 | 26 | 57 |
| [0012b, gesture engine](0012b-engine.md) | 3 | 18 | 13 | 34 |
| [0012c, SMBus](0012c-smbus.md) | 14 | 14 | 17 | 45 |
| [0012d, I2C HID and HID parsing](0012d-i2chid-hid.md) | 10 | 18 | 21 | 49 |
| [0012e, platform and build](0012e-platform-build.md) | 13 | 1 | 1 | 15 |
| **Total** | **49** | **73** | **78** | **200** |

D-PS-18 is FIX-IN-ONE. The DOS/9x write helper
rejects versions outside 2 through 4. NT's helper defaults to the v4
sequence, though its current probe rejects unsupported versions before
calling it. Take the DOS/9x guard. D-I2C-17 is already FIX-IN-ONE:
NT suppresses repeated short reports and DOS/9x has no equivalent
filter. Keep the report-kind-aware fix. D-PTP-08 and D-I2C-27 cover
the same zero-ID SET_REPORT prefix difference. Use one wire fixture
for both rows and retain NT's Pad Type query.

The 0012e row counts the classified D-X entries, including
the classified prose entries. D-X-13 through D-X-22 record build and
check references. D-X-26 records a provenance decision.

Use the larger, newer NT implementation as the history base unless
the supplement identifies a different source for the function.
Move each surviving base with `git mv`. Delete the replaced copy in
the same slice once both builds use the shared source. Its earlier
revisions remain in git. For split files, section 10 records each
contributing path.

### 4.1 PS/2 (0012a)

| Target under src/core/ps2 | Source and responsibility |
|---|---|
| `ps2.h`, `ps2.c` | Move `nt/ps2pad.h` and `nt/ps2pad.c` as the base. Extract shared transport, command/reply, probe, framing and lifecycle. |
| `synaptics.c` | Split NT Synaptics setup and packets, carrying DOS/9x capabilities and AGM cases from `dos9x/ps2tp.c`. |
| `elan.c` | Split NT ELAN setup and packets, carrying DOS/9x readiness, geometry and companion hints per D-PS-18 through D-PS-27. |
| `alps.c` | Split the NT family table, common command and register operations, and v2 framing. Carry the DOS/9x v2 decisions. |
| `alps_v3.c`, `alps_v7.c` | Split later ALPS setup and decode from the NT pad base, including Pinnacle, Rushmore and Dolphin. |
| `mouse.c` | Extract relative setup and decode from NT `src/nt/ps2/ntps2.c` and `src/nt/wdm/wdmps2.c`, incorporating `dos9x/ps2.c` and DOS relative handling per D-PS-42 through D-PS-47. The host files retain their adapter roles. |
| `tpoint.c`, `tpoint.h` | Retain the existing common TrackPoint sources and switch their transport include. |

The hooks bind engine storage (D-PS-01), choose relative parameters
(D-PS-43), and deliver pointer and contacts (D-PS-47). The adapter
chooses and quiesces a companion route (D-PS-49), reads source-qualified
AUX data and preserves foreign input (D-PS-50), and opens and closes
8042 transactions (D-PS-53). It schedules receive work and rate changes
(D-PS-54), claims and releases AUX and reports reset (D-PS-55), and
accepts typed diagnostics under section 5 (D-PS-57).

### 4.2 Gesture engine (0012b)

| Target under src/core/engine | Source and responsibility |
|---|---|
| `ptp.h`, `ptp.c` | Move the NT header and engine as the base. Own contact state, gestures, relative output and deadlines. Freeze both frame and timing traces and carry approved host differences through hooks. |
| `ptpmath.c`, `ptpmath.h` | Extract bounded geometry, scaling, gain and detent arithmetic from the engines. |
| `ptphid.c`, `ptphid.h` | Extract PTP frame assembly and feature payload handling from the engine and NT HID input path. Use the common HID field access after S5. |

Hooks cover state ownership and the resident pool (D-PTP-01),
pinch route and zoom delivery (D-PTP-26), and serialization, deadlines
and scheduling (D-PTP-31). D-PTP-15 and D-PTP-32 also recommend
adapter hooks for validated settings and typed diagnostics. The contact interface lets S2 proceed
without the final S5 walker. Keep the necessary existing parser
entry points until S5 completes the extraction.

### 4.3 SMBus (0012c)

| Target under src/core/smbus | Source and responsibility |
|---|---|
| `smbus.h`, `smbpci.h` | Split the portable register and transfer declarations from NT `smbtp.h` and move NT `smbpci.h` as the PCI id and matching base. |
| `smbhost.c`, `smbtrans.c` | Move NT `smbus.c` as the controller-protocol base for shared host register sequences. Split start/step/collect and bounded transfer logic. Check DOS/9x transaction deltas against D-SMB-17 and carry Host Notify through its hook. |
| `smbrmi.c`, `smbelan.c` | Split RMI and ELAN command and setup paths from the NT `smbtp.c` base. |
| `smbtpdec.c` | Move the NT decoder and incorporate the DOS/9x input and geometry cases. |
| `smbidentify.c` | Extract PS/2 identity sequences and eligibility rules from NT `smbtp.c` and `smbtpdec.c`, carrying DOS/9x probe decisions. |
| `smbtp.c` | Move NT `smbtp.c` for the shared per-pad lifecycle, polling, recovery and contact publication. |

The hooks cover authorized resources and PCI windows (D-SMB-02/03),
PM/IMC access and arbitration (D-SMB-06), orderly drain or abandon
(D-SMB-07), and restoration of PCI decode (D-SMB-08). They cover
Host Notify, polling and permitted waits (D-SMB-16/17), input
attachment, frames, stick output and release (D-SMB-35), and PS/2
preparation, commit and give-back (D-SMB-37/41/45). D-SMB-45
uses 100 ms per E9 response byte using nonblocking steps and a
separate deadline for each byte. The adapter supplies probe
policy/settings and firmware or PnP ids (D-SMB-40/42),
and renders typed diagnostics (D-SMB-44). DOS and Windows 3.x
standard mode keep PS/2 under P10.

### 4.4 HID over I2C and HID parsing (0012d)

| Target | Source and responsibility |
|---|---|
| `i2chid/descriptor.c` | Extract descriptor decoding, bounds and candidate-register handling from NT `i2chid.c` and DOS/9x `i2c.c`. |
| `i2chid/wire.c` | Extract NT register, command and report framing as the base, carrying DOS/9x feature and wire cases. |
| `i2chid/client.c` | Move NT `i2chid.c` for the setup, power/reset, retry, dispatch and teardown state. Account for DOS/9x trace differences from `i2c.c` and `i2c-client.inc` under their D-ids. Keep provider and owner lifetime in the adapters. |
| `hid/hidwalk.c`, `hid/hidwalk.h` | Move NT `hidparse.c` and its declarations as the walker base. Include DOS/9x parser coverage and checked bit access. |
| `hid/hidpointer.c` | Split pointer layout and report decode from NT `hidparse.c` and `hidin.c`, carrying `src/dos/core/hidmouse.c` cases. |
| `hid/hidkeyboard.c` | Split keyboard layout, diff and LED payloads from NT `hidparse.c` and `hidin.c`. |
| `hid/hidptp.c` | Split PTP descriptor layout and feature selection from NT `hidparse.c` and DOS/9x engine parsing. The engine owns frame assembly and gestures. |

The I2C hooks cover provider candidate enumeration (D-I2C-01),
target preparation (D-I2C-08), input steps and scheduling (D-I2C-21),
admission, drain and release (D-I2C-23), resume (D-I2C-24), policy
(D-I2C-25) and sanitized facts (D-I2C-26). HID hooks cover pointer
format and source transitions (D-HID-12), touch settings and batched
delivery (D-HID-18), and role publication and release (D-HID-19).
The touch lane owns any adoption by `src/core/touch` and RDCTOUCH.

### 4.5 Platform and build (0012e)

D-X-01 through D-X-03 cover time, state/output, PS/2 transport and
8042 ownership. D-X-04/05 cover authorized SMBus access, settings and
firmware identity. D-X-06/07 cover I2C bus and target operations.
D-X-08/09 cover HID and touch delivery, deferred work and attach
configuration. D-X-10 covers typed diagnostics, D-X-11 the common
headers, D-X-23 the pinned I2C bindings and D-X-24 authorized SMBus
windows and PCI access. Sections 5, 6 and 11 carry these hooks into
the build and adapter contracts.

## 5. Platform interface

| Header in src/include | Purpose |
|---|---|
| `wh_types.h` | C89 fixed-width core scalars with compile-time width checks. |
| `wh_host.h` | Host services, scheduling, settings, output and typed diagnostics. |
| `wh_transport.h` | Transport operations and the controller ownership boundaries used by each protocol. |

[0012f](0012f-hooks.md) is the complete hook catalogue. It gives
the signatures, D-ids, result codes, blocking rules and allowed
callers. Task 8.30 lands the catalogue and headers.

Use direct adapter calls where possible and callbacks for multiple
routes or fixtures. The adapter serializes entry and delivery per
instance, holds references and adapter-owned async buffers through
collect or drain, and owns admission during suspend or removal. The
Poll START caller buffer is borrowed only for the call. Use elapsed unsigned
32-bit milliseconds and test deadline wrap. Keep independent due
work for PS/2, SMBus and I2C per instance, including when one host
scheduler wakes them. PCI configuration and authorized PM/IMC access
are adapter operations. The core can interpret returned values for
AMD decode and detection.

| Platform | Execution context |
|---|---|
| NT | Keep core code and interrupt-reachable state nonpaged. At PS/2 DIRQL use bounded receive/admission work and a DIRQL-safe handoff. NT `OsTimeMs` takes a spin lock and timer requests such as `KeSetTimer` belong at DPC level or below. Use an approved clock sample where needed at DIRQL. Run blocking work at PASSIVE_LEVEL and allocate during attach. |
| VxD | Keep core code in locked `_LTEXT` and interrupt-visible state locked. Hardware IRQ handlers do bounded work. Defer blocking work to an allowed event context. |
| DOS | IRQ12 work is bounded by the measured nested IRQ stack budget. Tick and INT 33h entries have their own context limits. Defer work requiring foreground context to that context, including when a tick or INT 33h call signals it. |

Contact IDs, geometry and button state cross the contact seam.
Adapters deliver pointer, key and touch events and own modifier
routes and pending releases. Core diagnostics use fixed-arity typed
numeric fields. Keep key data out of diagnostic payloads and qualify
pointing packet capture in the adapter under record 0007 (D-PS-57,
D-SMB-44). D-X-12 updates the log checks and tests direct and indirect
sinks, including macro wrappers, renamed aliases and report slices.

## 6. Platform bus interface

Winhid record 0001 section 9.3 assigns firmware discovery, controller
ownership and PCI/ACPI/LPSS fallback eligibility to the provider.
The winhid adapter binds eligible targets. The common client owns
HID descriptor probes, requests, framing and report state (D-I2C-01,
D-I2C-08, D-I2C-23 and D-X-23).

Adopt platform record 0007 section 10.5 at design-record revision
`053f307`. Keep `src/platform.commit` at its current pin until step 1b
delivers and verifies the relevant headers.
`include/plat_i2c_bus.h` defines the versioned logical table
`PLAT_I2C_BUS`, its results and target/candidate records.
`PLAT_I2C_BUS_NT_V1` aliases native NT `I2C_BUS` v1 and is never cast
to the logical table. The platform owns `include/plat_types.h` and its
hook header `include/plat_ops.h`. Winhid keeps `wh_types.h` and
`wh_transport.h`, converts scalars, records and results at the binding,
and keeps the type header sets independent.

`include/plat_smb_bus.h` supplies PCI configuration read/write and
claim-checked SMBus window access (D-X-24). Winhid's adapter manages
its mappings and access, verifies the claim before I/O or MMIO, and
hands it back to the platform claim owner in the image that made it.
Adapter access ends at hand-back or forced loss. Claim release and
retained exclusion stay with the platform claim owner even when both
run in the same image (D-X-04). The owner keeps the claiming image
loaded and retains the claim and exclusion at the
original tuple across adapter exit, stop, removal, surprise removal
and rebind, including after the last device is removed, while BUSY
persists, an IMC acknowledgement is missing or claim unwind is
unverified. Unload with unresolved state is forced loss. The platform
retains the claim and exclusion at the original tuple until restart.
A reload starts quarantined at that tuple with admission closed.
Release after forced loss requires a platform reset that proves the
state clear. With live authority, release requires verified unwind
and hand-off completion or such a reset
(D-SMB-09, platform record 0007 section 8.3 and platform record 0004
section 3.1 as amended).

The `wh_i2c_*` names are thin winhid adapter calls over the pinned
logical table. Open and close map to Open and Close. Transfer selects
Write, Read or WriteRead, and poll passes START, COLLECT or DRAIN to
Poll. GPIO, evaluate, state and attached map to their corresponding
entries. The adapter owns reference/release and inventory. It keeps
target references and any adapter-private staging valid through close
and drain. Poll START borrows the caller buffer only for the call.
Validate version, size and required entries before use. An optional
unsupported operation returns -27. Compatible suffixes are advertised
by size and incompatible semantics require a version change.

| System | Binding and lifetime |
|---|---|
| NT | Legacy `i2cif.c` and the queried WDM interface bind the native I2C_BUS v1 at PASSIVE_LEVEL. Preserve its existing entry order, including Evaluate before Gpio and one Poll entry. Hold the provider reference until all targets close. |
| 9x and DOS, v1 | Platform record 0006 section 2.2 and record 0007 section 10.2 define `I2C_IF`: separate image and owner references, inventory total and completeness, opaque bus token, synchronous target-addressed transfer, GPIO and task-context client notifications. AML stays provider-side. Keep the v1 prefix for existing clients. A stale token is NOT_READY. Callback return closes admission before the provider drains and retires resources. |
| 9x and DOS, v2 | The `I2C_IF` Version field stays 1. The name v2 denotes the size-advertised suffix. Use its appended entries in platform record 0007 section 10.5: provider-owned target open and close with per-target speed, one target-bound transfer for Write, Read and WriteRead, target GPIO, provider evaluation of `_STA`, `_PS0`, `_PS3` and `_INI`, async poll, State and Attached. A synchronous provider may complete a poll inline with the same admission and drain guarantees. 9x gets the service through PLAT.386 or PLAT.VXD. The DOS target uses the protected-mode .MOD host service and the event ring of winhid record 0001 section 7.5. |

Preserve the NT v1 logical results (0 OK, 1 PENDING, 2 IDLE,
3 DEFERRED, -20 NACK, -21 ERR, -22 TIMEOUT, -23 NOT_READY,
-24 NO_TARGET, -25 DENIED, -26 WAKE_FAILED). The logical table
also defines -27 UNSUPPORTED and has no logical BUSY. On DOS/9x the
platform logical table computes the result and no-byte-issued flag
from the native code and the provider's revocation state. Winhid passes
the flag through. The pinned client contract requires logical NOT_READY
(-23) with the flag set for both native -2 and -3, and logical NOT_READY
with the flag cleared for identified revocation after a command was
issued. Revocation before any byte was issued sets the flag. Ordinary
-1 maps to ERR (-21).
The flag establishes byte-issue certainty for retrying the current
request. Check readiness separately and reacquire the target on loss
before any retry. Retry only when the flag is set or device-specific
recovery establishes replay safety. If progress is unknown, discard
partial output and recover device state or surface failure.

Platform record 0007 section 10.5 at `053f307` supersedes its binding at revision `d078390`.
Preserve the native v1 ABI, including Evaluate before Gpio and a single
Poll slot, and validate the native alias and separate logical layout.

Step 1b of platform record 0007 section 12 delivers
`include/plat_smb_bus.h` before S3 (task 8.33) and
`include/plat_i2c_bus.h` with the 9x/DOS `I2C_IF` v2 suffix before
S4 (task 8.34). Bump `src/platform.commit` to the verified delivery
before switching each binding. Before first live use of the SMBus
accessors, the pinned client must prove retained exclusion at the
original tuple. Verify stuck BUSY, late B4, unacknowledged B5 and
unverified claim unwind across adapter exit, core drain, stop, restart,
ordinary removal and surprise removal, with powered and forced-loss
cases as applicable. Include last-device removal with the claiming
image held, forced loss on unload with unresolved state and reload
quarantined at the original tuple. Verify zero hardware access after
forced loss and release after forced loss only by a platform reset that
proves the state clear (platform record 0007 sections 8.3 and 12).

With each bump, update the pinned manifest, build path resolution and
checks for the relocated files, including `src/i2c/i2chid/i2cif.h` moving
to `include/i2c/9x/i2cif.h`. Record the pinned I2C client binding contract
in the manifest (platform record 0007 section 10.5). Require logical
NOT_READY (-23) with the no-byte-issued flag set for each of native -2
and -3, and logical NOT_READY with the flag cleared for revocation after
a command was issued. Verify existing builds against the new pin before
extracting against it.

## 7. Proof for each build

Use one vector corpus per subject under `src/core/<subject>/test/vectors`.
Encode fixture fields as fixed-width byte records with explicit byte
order. Record clock steps, expected operations and result codes as
well as output and release events.

| Subject | Shared vectors |
|---|---|
| PS/2 | Exact command/reply transcripts and packet streams, including interleaved foreign input, lost bytes, timeout, reset, fallback and hand-back. |
| Engine | Contact frames and callback traces for tap, drag lock, edges, scroll, modifier pairing and teardown, including clock wrap and id reorder. |
| SMBus | Register scripts for ownership and transfer results, block and report bounds, RMI and ELAN setup, stuck BUSY and ordered release. |
| I2C HID | Register scripts for descriptor and reset, feature and LED traffic, short transfers, revoke and suspend with pending work. Assert logical NOT_READY (-23) with the no-byte-issued flag set for each of native DOS/9x NOT_READY (-2) and BUSY (-3), and cleared for revocation after a command was issued. |
| HID | Descriptors and reports for numbering, collections, bounds and malformed items, report routing, keys, split buttons and pointer release. |

One harness builds the same core translation units with DOS, VxD, NT
and WDM shims and runs the shared corpus with GCC, flat Open Watcom
`wcc386` and MSVC. Exercise plain-char signedness, promotions and
packing with the actual build flags, including Watcom `-zp4` and
MSVC's per-build packing. Compare normalized common outputs byte
for byte and record hashes. Use fixed-width wire bytes and explicit
byte order rather than copying native structs into trace files.

Keep a per-build expected-difference manifest keyed by D-id and
fixture. During extraction it records the expected deltas from the
old traces. At the gate it records which platform capability vectors
apply and the exact expected outputs, including Q67 family masks,
SMBus disabled on DOS and the availability of a modifier route.
Assert those differences in adapter fixtures. Fail on unexpected
deltas and stale entries whose expected delta is no longer observed.
D-X-25 specifies the replay and shim coverage.

Continue the existing suites and retarget them in the move commit:

| Area | Existing suites and drivers |
|---|---|
| PS/2 | `ps2test.c`, `tps2pad.c`, `talpsmodel.c`, `ttpoint.c` |
| Gesture engine | `tptp.c`, `tparity.c` |
| SMBus | `smbtest.c`, `tsmbtp.c`, `tsmbown.c`, `tsmbpm.c` |
| I2C and HID | `i2ctest.c`, `ti2cpm.c`, `ti2cstart.c`, `thidin.c`, `i2ctouch-mutants.sh` |
| Diagnostics and runners | `tdiag.c`, `modtest.py`, `hosttest.py` |

Write the missing tests in each supplement before extraction. Use the
old sources first wherever behavior is already shared. Representative
gaps include PS/2 partial replies and pass-through (D-PS-41, D-PS-48
and D-PS-50 through D-PS-53), locked drag and release (D-PTP-20 and
D-PTP-31), frozen-clock and block framing (D-SMB-04 and D-SMB-10
through D-SMB-15), and I2C revocation and HID bounds (D-I2C-23,
D-I2C-28 and D-HID-01 through D-HID-11). Use the full test-first
lists in the supplements for each slice.

Give each decided row a mutant in the existing mutant runners. Require
the intended substitution, a successful mutant build, a passing
baseline and failure at the designated assertion. Before removing
each profile bit, flip it and require the relevant compatibility
fixture to reject the changed trace for at least one affected build.

`scripts/check_core_single.py` checks completed subjects. It fails
for a remaining `src/core/<subject>/dos9x` or `nt`, a listed decoder
entry point in a platform folder, divergence from the subject source
list in `src/core/core-files.txt`, or a family source added outside
the core. Reject any `WH_PROFILE_` reference in a completed subject,
including its headers and included fragments. Scope the checks by
slice. Add negative fixtures for each check.

Prefix every externally linked core function and data symbol with
its documented core prefix. Audit each production link map against
the core object symbol lists, accounting for compiler decoration.
Reject duplicate definitions and unprefixed core symbols. Check
compiler support symbols and OS imports against their own allowances.

### 7.1 Source portability and resident limits

DOS input requires a 386 or later. DOS32 is the flat 32-bit .MOD
target. The move-check build uses `wcc386 -mf` for the flat
`PLATCORE.BIN` (D-X-13). All shipped and planned core images run
flat. The NASM stubs and Windows pointer pieces and the 16-bit
wheel helper and installers do not link the core. Keep C89 and
compile-time width assertions, and perform one Open Watcom
`wcc -ml` compile-and-link portability check (Q63).

Use map-size and stack high-water budgets per subject before landing
its slice. Measure the existing target first and record the approved
limit alongside its maps, including IRQ nesting. The supplements give
the following starting size evidence for those measurements.

| Subject | Baseline pressure and size to measure |
|---|---|
| PS/2 | The NT reset path can stack 168 bytes of name and info. Measure nested contact scratch, the resident protocol union and the all-family image. |
| Engine | DOS has six instances covering sixty descriptor slots and 120 current/previous records. Its parser uses 64 bytes of usages and 144 bytes of global saves plus at least roughly 160 bytes of offset records. Budget resident state separately from setup workspace. |
| SMBus | DOS/9x setup can stack roughly 342 bytes of sparse descriptors before alignment plus 163 bytes of nested scratch. NT has 912 bytes of dense descriptors on the heap. Measure a core build and the enabled VxD and NT paths. |
| I2C HID | NT starts with a 512-byte buffer per allocation plus layouts. Measure per-target buffers and active work, including adapter-private poll staging. |
| HID | The DOS/9x simple walker stacks 1024 bytes of offsets, 192 bytes of global saves and 64 bytes of usages before other locals. Budget bounded attach-time scratch and measure the receive path separately. |

Keep scratch out of IRQ/tick frames and widen before shifts and
products. Use no floating point
or new CRT dependency in driver builds. Inspect compiler helpers for
division, shifts and struct copies, and check link maps and imports
for each platform. Host fixtures can use the host C runtime.

## 8. Merge order and slices

Use one branch `wt/winhid-core-sN` per slice from the accepted base,
with tests first, review before landing, and a record of what ran.
Section 3 governs the order within a slice.

| Slice | Task | Contents and gate |
|---|---|---|
| S1 | 8.31 | PS/2 pad decoding, relative mouse and TrackPoint glue (0012a). Keep 8042 access in `kbc.c` on the adapter side with reply, IRQ, polling and hand-off. Coordinate task 5.11 before moving its files. Use the temporary contact seam below. S1 can land before S2, with task 8.31 open until S2 resolves the deferred rows and removes the remaining bits. |
| S2 | 8.32 | Gesture engine, `ptp.h`, `ptp.c`, `ptpmath` and `ptphid` (0012b). Use the frozen build traces, resolve the deferred S1 rows and remove their compatibility bits. |
| S3 | 8.33 | SMBus (0012c). Use the verified SMBus pin from section 6 and retain the SMBus pad ID ownership changes before extraction. |
| S4 | 8.34 | I2C HID client (0012d). Use the verified I2C pin and bindings from section 6. S4 can use the existing HID layout entry points while S5 prepares their common implementation. |
| S5 | 8.35 | HID walker, pointer, keyboard and PTP parser (0012d). Task 8.5 USB WDM touch pads use the shared engine and HID path. Request touch adoption after S5 through the touch lane. |

Defer to S2 the Synaptics edge/tap policy (D-PS-16), consumption
of ELAN physical geometry at the engine seam (D-PS-22), the ALPS v2
edge/tap and merged button policies (D-PS-30 and D-PS-34), and the
stick middle-button policy (D-PS-40). D-PS-22 describes geometry and companion metadata. Defer only
the engine's use of that geometry, including edge calculations.
The probe metadata, companion detection and D-PS-30 wire setup
can land in S1.
Keep the deferred rows' compatibility bits in the temporary replay
and adapter shim until S2. Pure decode and arithmetic are the only
places eligible for core profile bits. Each adapter binds its
existing gesture policy directly.

The shim carries geometry, bounded contact frames with stable IDs
and Y increasing down, raw buttons, and relative motion with wheel
and pan. DOS/9x binds allocation/geometry through `ptp_new_abs`,
frames through `ptp_contacts` and motion through `ptp_relative`. The shim sends pan through
the adapter's existing route when the engine entry takes only wheel.
Where the existing package uses them it forwards `ptp_cancel_tap`
and `ptp_physical_buttons`. NT binds caller storage and geometry
through `PtpInitPad`, frames through `PtpFrame` and motion through
`PtpRelative`. The NT shim preserves adapter delivery of extra
buttons and reports tap cancel and physical query as unavailable
to its callers. S2 supplies the common operations and serialized
release/reset under D-PTP-29 and removes the shim.

The DOS lane owns the controller fixes in task 5.11. Its pad and stick
slices wait for S1. New families under 8.8 to 8.19 depend on the slice
for their subject, PS/2 on 8.31, SMBus on 8.33, I2C on 8.34 and HID
on 8.35. The device-list work can name the target layout ahead of
those slices.

| Risk | Gate |
|---|---|
| DOS resident size, especially with later ALPS families | Measure the map with all selected families, use the approved per-subject budget and qualify the per-build family mask (Q67). |
| Interrupt-time stack | Measure high-water with nesting. Move large descriptor or contact scratch to bounded caller-owned storage and keep blocking work out of interrupt paths. |
| DOS and 9x behavior as decisions land | Record the changed ALPS coverage, drag lock and edge-scroll behavior with before/after traces. Use the maintainer decisions in Q65 to Q67 and obtain approval for user-visible wording. |

## 9. Conflicts with other lanes

Branch comparisons use `9fe346dd` and the scope `src/core`,
`src/include`, `src/dos`, `src/vxd`, `src/nt`, `src/wdm`.
For a branch forked earlier, compare its changes from the actual
fork as well. A branch contributes only changes made after its fork. The files below require coordination
because they move or because both lanes need the same adapter or
test wiring.

| Lane or branch | File overlap and disposition |
|---|---|
| `wt/winhid-dos` | `src/core/ps2/dos9x/kbc.c`, `src/core/ps2/dos9x/ps2.c`, `src/core/ps2/dos9x/test/ps2test.c`. Carry the new `kbcoutcome.h` and `test/dos_handoff.c` and `test/dos_handoff_entry.py` with their owning adapter/tests when relocating the PS/2 files. Coordinate `src/dos/platdos.c`, `src/vxd/platvxd.c` and `src/vxd/test/tvxdlife.c` for hand-off and receive wiring. The pad and stick slices wait for S1. |
| `wt/winhide-smbacpi` | `src/core/smbus/nt/smbtp.c`, `src/core/smbus/nt/smbtp.h`, `src/core/smbus/nt/test/tsmbown.c`, `src/nt/wdm/wdmsmb.c`, `src/nt/build_wdm.py`, and `src/nt/test/hosttest.py`, `src/nt/test/layout.txt`, `src/nt/test/stage.py`. Bring forward the WDM mouse-interface ID discovery and deferred probe before S3; keep its PnP ID collection in the NT adapter. |
| `wt/winhidf-touch`, `wt/winhidf-diag` | `src/core/touch/test/host/build.sh` for engine parity and `src/nt/test/hosttest.py`, `src/nt/test/layout.txt` for shared fixture wiring. Coordinate `src/wdm/build.py` where a common source list is consumed. The touch lane owns `src/core/touch` and `src/wdm/rdctouch.c`; it adopts the walker in its own change after S5. |
| `wt/winhidf-t2`, `wt/winhidf-t3`, `wt/winhidf-t3-pre-rebase` | `src/nt/test/hosttest.py` for fixture wiring on all three refs, `src/wdm/build.py` on the T3 refs, and `src/core/touch/test/host/build.sh` and `src/nt/test/layout.txt` on T3. Apply the wiring to the touch tip being integrated. |
| `wt/winhidf-serial`, `wt/winhidf-sertouch` | `src/dos/core/corent.c`, `src/vxd/platvxd.c`, `src/vxd/build.cmd`, `src/vxd/test/test.cmd`, `src/vxd/test/hdrcheck.py`, `src/vxd/test/statecheck.py`, `src/vxd/test/tvxdlife.c`, and `src/nt/test/layout.txt` share adapter or staging wiring. `src/nt/test/hosttest.py` and `src/vxd/test/thidi2c.inc` also overlap on the joined serial ref. Preserve serial scheduling and route ownership when switching core entry points. |
| `wt/winhid-devlist`, `wt/winhid-install` | No file overlap in the scoped comparison. The device list schedules new families against the merged layout. |
| `wt/winhidi2c`, `wt/winhidusb`, `wt/hidinfo` | These tips are ancestors of the base. Their scoped tip diffs have no branch-owned file conflicts to integrate. |
| `wt/winhid-core` | The scoped comparison is empty at the design base. |

## 10. Provenance

The moved base keeps its history. The merged file carries the union
of the notices along its contributing sources, including applicable
USBWIN 1.3 and WINUSB 1.4 text, TOUCHWIN notices and Linux-derived
statements where the relevant functions came from those sources.
As decided by the maintainers, each file following Linux GPL-2.0-only
sources carries the `GPL-2.0-only` SPDX identifier, a source
statement and a `NOTICE.md` row, as `tpoint.c` does. Trace the
split functions into their destination files, including Synaptics,
ELAN, ALPS, mouse and SMBus host and protocol code. Preserve
TOUCHWIN notices and terms for any code carried into another file,
including a walker adoption that takes TOUCHWIN code. New files
with neither Linux GPL-2.0-only nor TOUCHWIN-derived code use
`GPL-2.0-or-later`.

For splits and merged sources, add `docs/provenance/source-files.tsv`
rows with the merged-from paths and their first-arrival hashes. Keep
the earlier origins. Add a common core merge table from the old
paths to the new ones in `docs/provenance/path-map.txt`, including
one-to-many splits. Update `NOTICE.md` and
`docs/legal-provenance.md` in the same slice and retarget the
provenance check (D-X-26).

## 11. Build scripts and source lists

Use one `src/core/core-files.txt` with a list per subject. Each build
selects the subjects it enables, then uses their common source lists.
Adapter inputs, flags and link rules still belong to each toolchain.

| Reference | Build or check change |
|---|---|
| D-X-13/14 | Retarget `src/dos/build.cmd` and `src/vxd/build.cmd` input, include and response lists, including the legacy VxD and package builds. Verify DOS excludes SMBus pad symbols and keep the VxD object and helper checks. |
| D-X-15 | Retarget DOS and VxD Windows helper builds only where shared header paths or ABI consumers move. Their existing 16-bit utilities do not exercise the common core. |
| D-X-16 | Update `src/nt/build.py`, its pinned/local path resolution, per-image symbol lists and NT import allowlists. Replace the historical PTP source alias with the common list. |
| D-X-17 | Update `src/nt/build_wdm.py` and `src/wdm/build.py` for subjects the built image consumes. Preserve RDCTOUCH's source set and import checks until its owner adopts the walker. |
| D-X-18/19 | Update VxD and NT stage maps and hashes, include anchors, `modtest.py` and `hosttest.py`. Remove the old subject paths when the relevant slice lands. |
| D-X-20/21 | Retarget white-box includes and mutant paths and `src/core/touch/test/host/build.sh` for parity. Carry the diag and touch build fixtures that use moved includes or stage aliases. |
| D-X-22 | Retarget `scripts/check_settings.py` and `scripts/check_log_keys.py`. Scan the merged production sources and keep verification that installers write all settings. Keep the pin and name checks against their existing interfaces. |

Build with the kits named by each existing wrapper. Check the actual
per-image objects and imports, including compiler helpers and WDM
variants, with that build. The pinned framework stays referenced from
`src/platform.commit` and `src/include/platform-files.txt`.

## 12. Guest legs

Record each leg in `docs/testing/` with the build, fixture, system
and observations. G1, G2 and G4 can use emulation. G3 needs a
working SMBus pad fixture. The current 98 SE guest rig has no
SMBus pad model.

| Leg | Run | Property requiring the guest |
|---|---|---|
| G1 | Run the flat `wcc386` corpus and a DOS PS/2 pad leg with the Synaptics model through the real DOS adapter. | Observe IRQ12, resident stack and INT 33h delivery and release through the adapter. |
| G2 | Windows XP, drive the ALPS v2 model through the merged PS/2 core and NT adapter. | Observe ISR/DPC scheduling and class delivery and release. |
| G3 | Windows 98 SE, exercise the VxD adapter with an SMBus pad. | Observe start/collect scheduling, poll or Host Notify, pointer delivery and release during teardown. |
| G4 | Windows 98 SE with RDCHID or Windows XP with the QEMU i2c-hid model. | Observe the platform binding, descriptor/reset and report delivery, and suspend/resume or removal with work pending. |

## 13. Questions for the maintainers

1. **Q60. Two-step merge.** Working decision: use the frozen traces
   and D-id ledger in section 3, with temporary core profile bits
   only for pure decoding and arithmetic.

2. **Q61. Adapter calls.** Use direct link-time functions or a
   service vtable inside the core? Working decision: direct functions.
3. **Q62. History base.** Use the NT copy as the base? Working decision:
   yes, with the subject exceptions and incoming pieces in section 4.
4. **Q63. 16-bit source.** The maintainers decided to retain C89, width
   assertions and one `wcc -ml` compile-and-link check. No shipped
   or planned image runs core code in 16-bit mode. DOS32 is the
   flat 32-bit .MOD target and DOS input requires a 386 or later.

5. **Q64. Supplement decisions.** Adopt each row's recommendation
   by default? Working decision: yes. List exceptions by difference id.
6. **Q65. Defaults.** Decided by the maintainers: use the NT defaults
   everywhere, including TapTime 250 ms, Speed and ScrollSpeed 100,
   Scroll 2 and EdgeScroll 2 (automatic for one-finger devices).
7. **Q66. DOS and 9x gestures.** Decided by the maintainers: offer
   drag lock, edge scroll and pinch through the common engine.
   Enable pinch only where the adapter provides a modifier route.
   This carries the partial NT drag-lock and pinch work from
   USBWIN 1.3 to DOS and 9x for parity (record 0001 sections 15.1
   and 15.3, rows G6 and G7).
8. **Q67. Later PS/2 families.** Decided by the maintainers: make
   ALPS v3/v5/v7 (Pinnacle, Rushmore and Dolphin) and ELAN/Synaptics
   additions available to DOS and 9x. Use a per-build family mask
   and a resident-size budget the maintainers set from measurements.

9. **Q68. Pointing capture.** Keep the record 0007 level-2 capture
   or ban all raw bytes (D-PS-57)? Working decision: keep typed,
   source-qualified pointing capture in the adapter.
10. **Q69. Palm policy.** Put confidence and the size threshold in
    the engine under one setting? Working decision: yes, after the
    engine merge.
11. **Q70. I2C ownership.** Move the I2C client now while bus
    ownership, ACPI and LPSS fallback stay in the platform?
    Working decision: yes.
12. **Q71. Logical bus header.** Working decision: adopt the
    platform names, meanings and native bindings in section 6.

13. **Q72. SMBus on DOS.** Keep DOS and 3.x standard mode on PS/2
    under P10? Working decision: yes. Share the SMBus source and leave
    its production route disabled in the DOS adapter.
14. **Q73. Touch walker.** Have the touch lane adopt `hidwalk` in
    its own change after S5? Working decision: yes.
15. **Q74. USB WDM touch pads.** Use the same engine and `hidptp`
    through the WDM adapter in task 8.5? Working decision: yes.
16. **Q75. New protocol families.** Admit new families only in the
    merged subject and enforce this in `check_core_single.py`?
    Working decision: yes.
17. **Q76. Layout.** Remove subject `dos9x/` and `nt/` folders
    and keep adapters with their platforms and tests beside core
    code? Working decision: yes.
18. **Q77. Guest legs.** Working decision: run G1 through G4 in
    section 12.

19. **Q78. Order.** Use S1 through S5 in order, with the DOS pad
    and stick slices waiting for S1? Working decision: yes.
20. **Q79. Layout amendment.** Add a one-line pointer to this record
    from record 0001, section 20.1, after acceptance?
    Working decision: yes.

21. **Licence for split files.** The maintainers decided to apply the
    GPL-2.0-only SPDX, source statement and NOTICE rule in section
    10 to files following Linux GPL-2.0-only sources. Retain
    TOUCHWIN terms where applicable and use GPL-2.0-or-later for
    the other new files.
22. **Apple USB trackpads.** Decided by the maintainers: task 8.5
    covers bcm5974 and Magic Trackpad 2 over USB through WDM.
    Logitech receivers and Microsoft extra controls stay outside
    winhid scope.

## 14. Roadmap and index

Tasks 8.30 to 8.39 are added with this record. Record the checks
and readings before ticking their rows.

| Task | Completion |
|---|---|
| 8.30 | Land the hook catalogue, shared headers, baseline traces, replay harness and single-core check with no production behavior change. |
| 8.31 | S1 PS/2 pad, mouse and TrackPoint transport. Tick after S2 removes the deferred compatibility bits. |
| 8.32 | S2 gesture engine and deferred PS/2 policy rows. |
| 8.33 | S3 SMBus, after the verified SMBus pin bump. |
| 8.34 | S4 I2C HID client, after the verified I2C pin bump. |
| 8.35 | S5 HID parsing and shared HID and engine consumption by USB touch pads. |
| 8.36 | Complete the build, checks and provenance changes for the merged tree. |
| 8.37 | Prove the TrackPoint and later PS/2 family paths on DOS and 9x, including ALPS v3/v5/v7 coverage derived from the NT side. |
| 8.38 | Verify removal of the subject `dos9x/` and `nt/` directories and old stage-map paths (D-X-18/19). |
| 8.39 | Record G1 through G4 and run the single-core release check. |

This record and its supplements are indexed in `docs/design/README.md`.
Link the record from 0001, section 20.1, after acceptance.
