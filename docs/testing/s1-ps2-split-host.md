# S1 NT PS/2 decoder split

This is the host reading for the behavior-preserving split in record
0012 at source revision `ab78c3f6a986c8d37a0b2ef142e586586f861b4a`.
The split retained all 68 function bodies and the declarations in
`ps2.h`. The ALPS probe retains its original version dispatch and setup
in one function. The split left the DOS/9x sources as they were.

| Check | Reading | Exit |
|---|---|---:|
| PS/2 trace runner, GCC in WSL | All 99 trace bodies matched. The independent comparison with the frozen tree found only path edits to 72 golden headers. Their baseline blob IDs were retained. | 0 |
| NT PS/2 host fixtures, MSVC 6.0 and NT 4.0 DDK | Staged 95 files and passed `tps2pad`, `talpsmodel` (1234 checks), `ttpoint` (188 checks) and `tps2give`. All 99 existing PS/2 mutation checks were caught. | 0 |
| NT legacy, WDM x86 and WDM amd64 object compiles | Each toolchain compiled all six decoder source files. Legacy used MSVC 6.0 and the NT 4.0 DDK. Both WDM targets used WinDDK 7.1. | 0 |
| Repository names, log keys and settings checks | All three passed. The log keys check also passed with the pinned platform inputs. | 0 |
| Checkout pin and direct `hosttest.py --ps2-only` | The available platform checkout had a different HEAD from `src/platform.commit`. Both entry points stopped at the pin check. | 1 |

The successful host fixture run, log keys check and object compiles used
the 72 manifest inputs exported from the exact pinned commit. The staged
host run used the normal hash checks and PS/2 fixture selection, with the
temporary export supplied in place of the checkout gate. This reading
covers host execution and kernel object compilation. Image linking and
guest execution were outside this run.

## PS/2 adapter bindings and fault fixtures

The native NT relative decoder and the pad route deliver through
wh_emit_pointer. The S1 shim resolves delivery through the bound native
pad context. The direct NT fixture covers queued relative input during
takeover and delivery after give-back. The host decision fixture checks
the relative record, including pan and held extra buttons, and reports
WH_NO_TARGET for an unbound sink.

The NT and DOS/9x diagnostic adapters call wh_diag. The dispatcher
delivers a typed probe status or a wire counter and returns the sink's
status. The host decision fixture covers saturation, unsupported event
IDs, and separate probe and wire status.

Catalogue signatures still pending include the numeric instance and
engine handles for wh_ps2_bind_engine, numeric sink and time/absolute
fields for wh_emit_pointer, and the instance-handle diagnostic binding
for wh_diag. wh_emit_contacts still takes native contacts; the
timestamped canonical contact records remain pending. Transaction
creation and teardown use references in the direct 8042 binding and its
ownership fixture. The VxD still calls the native checked begin and close
to preserve the CCB outcome and rollback bookkeeping. Its immediate event
wrapper uses wh_ps2_schedule_rx. The relative one-shot timer uses the native
scheduler directly to preserve the distinction between a timer and an event
when a short deadline expires during dispatch. The interrupt AUX
sampler returns WH_IDLE for an empty or keyboard-owned slot. Synchronous
probe reads still use relative budgets and only report a byte or timeout.
Absolute deadlines, pending continuations and typed reply ownership
require a common transaction binding across the remaining hosts.

The DOS and NT engine vectors deliver through their bound outputs. DOS
uses measured geometry (50 x 40 mm in the fixture). The NT D-PS-22
compatibility policy keeps 1000 and 600 tenths of a millimetre even with
the same resolution supplied. Flipping the NT policy fails the
geometry assertion.

In the WDM dispatch fixture, each failed FF, F2, F3, rate argument,
E8, resolution argument, E6 and F4 stops the restore at the refused
command. The retry starts after 500 ms of quiet and reaches F4 with
the saved ID, rate and resolution. An optimistic restore mutant fails
the quarantine assertions.

The DOS fixture probes ALPS through the DOS adapter with both family
flags disabled and with both enabled. The same three device reports
exercise Pinnacle, Dolphin and v7 in both builds. Removing either v1
or v6 exclusion admits that report as Pinnacle in the enabled build
and fails its individual assertion. The DOS shim retries EA after
an uncertain exit and requires a verified reset when the retry
also loses its ACK. The EC identification and v3 guest-enable
fixtures cover both an EA that was never executed and an EA whose
reply was lost after the hardware changed mode. The pre-fix F6
fallback fails the fixture because F6 encodes a register nibble
in ALPS command mode.

The ledger aligns changes between the saved decision captures on
probe and feed records. D-PS-06 and D-PS-07 contribute the inherited
DOS clock shifts and the local Synaptics query and reset deltas.
D-PS-08 accounts for Synaptics dimensions and their downstream
coordinates. D-PS-15 accounts for AGM contact differences. On
NT, D-PS-22 accounts for the ELAN metadata queries in direct probe
replay. The original L1 capture included the D-PS-25 v3 head/tail
and D-PS-26 v4 motion vectors, which shifted the following ALPS
clock. The current replay uses the frozen stimulus and has no
ledger or clock rows for those decisions. Their vectors run in
decision mode. The audit rejected a DOS ALPS read-budget
row carrying D-PS-07 and rejected a valid budget row with
the wrong probe ordinal. All 99 restored trace bodies replayed.

## Task 5.11 rebase

Single host readings for the rebase at
`ddbf639ad5f2b90279e336377c7b7ada327e770c`, using the pinned platform
export for the DOS, VxD and NT build inputs. The replay ledger is
`src/core/ps2/test/trace/ledger.txt` at that source revision, blob
`e490b9be1805765b89889ccc06c84a2d9060b9cf`.

| Check | Reading | Exit |
| --- | --- | ---: |
| GCC in WSL | All 99 trace bodies replayed, the decision fixtures passed, and 55 mutations reached their named assertions. | 0 |
| Watcom and MSVC trace replay | All 99 trace bodies replayed. The common objects compiled and linked with Watcom wcc -ml. | 0 |
| NT, 9x and RDCHID host fixtures | NT PS/2, staged 9x PS/2, RDCHID PS/2 and I2C owner fixtures passed. | 0 |
| DOS move-check and 9x builds | The DOS core, PLAT.386, PLAT.VXD, RDCHID.VXD and static RDCHID.386 compiled and linked. | 0 |
| Watcom 9x host tests | Controller, lifecycle, wheel, installer and I2C owner fixtures passed. | 0 |
| WDM objects | WinDDK 7.1 compiled the x86 and amd64 objects. | 0 |
| DOS handoff under WSL | The handoff, KBC handoff and DOS and 9x command-byte fixtures passed. The handoff fixture linked the common PS/2 objects with a host stub for the TSC counter. | 0 |

D-PS-52 accounts for the second 20h read and 3 ms quiet interval
in both builds, plus the first 3 ms quiet interval in the plain
build. The six ledger rows cover the three controller scenarios
in each build. A check with an incorrect CCB candidate was rejected.
The golden manifest and the 38 staged input hashes verified. No
guest execution was part of these readings.


In DOS decision mode, the invalid-bounds probe precedes engine-slot
reprobe. Both reach ELAN geometry. With the D-PS-21 bounds check
removed, the slot fixture would fail first while deliberately probing
invalid geometry. This order lets the matrix observe the dedicated
invalid-bounds assertion and still checks slot reuse separately.
The D-PS-14 matrix keeps the NT pressure-31 endpoint as parity and
exercises the invalid-coordinate state change with the DOS vector.

## Setup and recovery host fixtures

These fixture readings correspond to source and ledger revision
`2b6010facacb5facc677e78b86ff9d89da85a05a`. The ledger blob is
`e19b29b6d5af24978530a01474fd7ef76b429254`. The decision fixtures
run in the GCC suite and the L1 matrix uses the frozen stimulus.

The GCC DOS controller fixture covers a failed A8 and CCB rollback,
the keyboard fallback, and a poll retry that fails once before restoring
the saved command byte and replaying the keyboard prefix once. It also
covers a declined setup with ADIS set, two failed CCB writes and a failed
keyboard reopen before recovery. Probing is disabled during the first
case. Both regressions fail with the original DOS setup and poll code.

The controller model splits a Synaptics ordinary report across the
physical ACK of a sliced guest command and verifies the wrapped identity
after the suffix. It also verifies a direct non-IBM TrackPoint and
retains VxD IRQ and BIOS ownership on ambiguous CCB reads and failed BAT.
The packaged VxD lifecycle fixture retries a pending hand-back after
the fault clears. The ALPS v2 guest model verifies identity, deselection
and refusal to stream after failed deselection. The static RDCHID host
event model verifies a latched relative reset is restarted and delivers
motion. The common controller model supplies the BAT-to-latch reading.

The NT decision fixture checks that missing ACK and partial reply
stimuli for Synaptics Q(08) and ELAN v4 Q(04) are absent from the
synchronized probe. Those queries remain available in the direct
probe. The DOS fixture covers short ELAN Q(03), Q(04) and Q(01)
replies and a late tail that stays ahead of the recovery reset.
The NT direct re-arm fixture delivers an owed status byte after the
first wait window and checks that reset and relative enable follow it.

## Short status, receive loss and controller close fixtures

Host fixtures against the changes based on
`eaf6fb469d5dae424be2bc1b406545310115994a` exercised direct NT startup
with a late or missing optional ELAN status tail. In both cases the
port remained enabled after verified relative setup and delivered motion.
An NT DPC serviced an overflow after the wire bytes arrived and kept
a partial AA 00 motion header from triggering a reset. The original
startup and framing code failed those assertions.

Decision-mode Synaptics and ALPS vectors withheld the end of
acknowledged status replies, including an ACK-shaped byte. The probe
retained ownership of the unread bytes and sent no command before
recovery. A refused status request incurred no debt. The DOS/9x queue
fixture retained an AGM secondary, dropped the following primary and
verified that the next primary could pair only with fresh data.

The controller fixture held IBF busy through keyboard reopen. A
foreground retry reopened the interface and replayed the saved break
once. Conflicting CCB reads, trailing bytes and a byte delayed into
the drain all declined programming and replayed proven keyboard input
in order. Source status cannot distinguish a CCB from a scan with the
same legal bit layout. When the bursts disagree, those ambiguous values
stay out of replay. With 31 or 30 scans saved before the command,
a scan ahead of the first or second 20h reply took the last staging
slot. The drain then read the reply, dropped it and counted one loss
before AE, and replay held only the saved and reserved-bit scans. The
earlier drain left the reply in the controller for the keyboard owner
and failed both cases.

The resident entry fixture `src/dos/test/rdchkbc.c` links the resident
core with the shipping controller code. A scan is in flight at load and
IBF stays busy from the first 20h through every keyboard enable attempt,
so the initial begin fails with the keyboard closed. A poll and a
shutdown during the stall leave the cleanup owed, and shutdown returns
1. When IBF clears, the late 20h reply is drained, the next poll sends
one AE and replays the scan once, and shutdown then returns 0. The
earlier resident core returned 0 from shutdown with the keyboard closed.

The route-close fixture `src/dos/test/rdchclose.c` starts the pad, then
stalls IBF for 3 s at the command byte write of a route close: during
the enhanced-mode hand-over (`shutdown`), the fallback after a failed
reprogram (`reprogram`), standard-mode parking (`park`), and the close
that restores the original AUX bits after Windows returns (`left`).
Shutdown returned 1 while the close was owed. After IBF cleared the
polls reopened the keyboard and cleared the transaction, and hand-back
returned 0; in `shutdown` the next start took the pad again. The earlier
close left the transaction open and the keyboard disabled in every case.
Each case runs as its own process with the name as its argument.
The trace runner builds and runs it with the route-close fixture below
(see the trace README, `PLATFORMDIR`). To build it alone, use the
ownership fixture's flags from the checkout root in WSL:

```sh
gcc -m32 -D__cdecl= -DRDCH_DOS_RESIDENT -fno-builtin -ffunction-sections \
    -fdata-sections -Wl,--gc-sections -Wno-unknown-pragmas \
    -I"$plat"/src/common/winusb9x -I"$plat"/src/host/9x/core \
    -I"$plat"/src/host/9x/inc \
    -Isrc/dos/core -Isrc/include -Isrc/core/ps2/dos9x \
    -o "$out/rdchkbc" src/dos/test/rdchkbc.c src/dos/core/rdchring.c
"$out/rdchkbc"
```

The VxD decision fixture dispatched IRQ and C2
during a pending hand-back and again after retirement. It kept the
lower handlers isolated until the hand-back succeeded.

## Framing, pairing and optional reply fixtures

An ELAN v4 motion packet whose primary and secondary IDs are both
unusable is counted as framed and produces no contact frame, so its
button bits change nothing. The DOS decision fixture sends one with the
left button set while released and one with it clear while pressed. The
earlier decoder delivered a frame for each and failed both checks. The
valid-secondary vector still moves its slot.

A Synaptics AGM secondary followed by a primary that the framer
rejects, or by a partial primary that the DOS wire gap expires, leaves
no pending sample: the next live two-finger primary uses the synthetic
contact IDs, and a fresh secondary pairs again afterwards. The earlier
framer kept the sample in both cases and failed each check.

The NT ALPS decision fixture refuses the v3 stick presence read, then
answers it for another register, for Pinnacle and for Rushmore. With
EA acknowledged both keep the pad in native mode without a stick. The
earlier setup declined the pad in all four cases. A read cut short
after its ACK still declines the pad, defers EA and leaves the reply
debt for the owner, who exits once it expires.

A short optional ELAN v4 Q(03) or Q(04) reply whose tail arrives within
the 10 ms settle interval now completes before the next command. The
DOS decision fixture and the direct NT Q(04) vector check the completed
samples, resolution and companion values, native F4 and a located
contact. A tail held past the interval keeps its reply debt, sends no
further command and leaves the existing rollback and late-tail recovery
in place, as the earlier readings in this record describe. The earlier
decoder stopped native detection in the completed cases and failed
those checks.

The VxD controller fixture now drives the D-PS-54 watchdog worker
through ps2_aux_event for an Explorer mouse whose IRQ never arrives.
With polling disabled the worker released the port, wrote no F3 and
admitted no 2 ms timer. With polling enabled it wrote F3 40, admitted
one 2 ms timer, and a four-byte Explorer report still decoded. A wrong
rate argument fails the enabled assertion. The worker and the rate helper
each check the poll policy, so removing one check alone changes nothing
on the wire; the direct helper check covers the helper.

The controller ledger rows that D-PS-48 carried for the moved VxD
relative path are now split by cause. D-PS-42 has the 100 ms ID reads
and the F6 knock retry, D-PS-44 the shared TrackPoint read and its
10 ms saving, D-PS-45 the 2 microsecond framing clock, and D-PS-46 the
extra buttons held through pan and extended wheel reports and the
overflow report. D-PS-48 keeps the ALPS v2 pass-through exchange and
the moved negotiation diagnostics. The controller stages now run in that
decision order, and all 99 frozen trace bodies replayed against the
split ledger with the frozen stimuli unchanged.

## Decision run at the S1 candidate revision

A single WSL GCC run of `run-trace.sh` at source revision
`5a10daf19924136eaa6ff2472e29ccb1b0f8fe13` exited 0. It used ledger blob
`f85238a91a7d5c4328f52ff41c777f5c31b17f1d`, mutation table blob
`7d8061605224e8418eb0303fd1653bb692f96d2e`, and the fixtures
`tdosdecisions.c` (`b4c28b0bb3b0364038cac15b70fc5741804af5ef`),
`talpsdecisions.c` (`f9c1c5402478303685686c9e435fb5e06ccfab18`),
`trace/controller.c` (`96a68a472f90caf858855fdc2796677d746a37ee`) and
`dos9x/test/ps2test.c` (`538e3c0f28809364496368652a285674384fb0d7`).
All 99 frozen bodies replayed through that ledger, and the NT, DOS/9x
and controller decision suites passed. The run built the resident entry
fixtures `rdchkbc.c` (`fd7f7473d683e1fb553729e6a1c59ab26424c6e4`) and
`rdchclose.c` (`fdc288b4b7f64dec50f427a3d8cdc1d1a19843ee`) with the pinned
platform export as `PLATFORMDIR`, and every case passed. Each of the 91 mutation rows
failed its own named assertion: the runner accepts a row only when the
fixture's output has the FAIL line for that row's assertion, so a row
caught by a different assertion counts as a failure. The equal and
opposite clock-origin ledger mutant was rejected. The ownership fixture
also passed at the same revision. The
L1 replay of the same revision is in `s1-l1-toolchain-corpus.md`.
The commit that adds this section changes no source, fixture or ledger.
