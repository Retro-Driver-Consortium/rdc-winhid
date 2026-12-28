# PS/2 baseline traces

Run `sh src/core/ps2/test/trace/run-trace.sh` from the checkout in WSL or
Linux with Python 3.9 or later and GCC with x86 multilib. The runner
builds in a temporary directory under the checkout's `out/` directory,
runs the existing assertions, and compares the scenario paths and trace
bodies byte for byte. A missing or extra scenario, a failed fixture, an
unlisted difference or a stale ledger entry produces a nonzero exit.
To inspect a fresh capture, pass `--capture` and a new destination directory.

Each file starts with its group and the Git blob IDs of the captured C
and header inputs selected by the compiler. IDs use LF-normalized bytes
as stored in Git. Golden IDs record the frozen baseline and capture headers
record the current inputs. Before replay, the runner verifies all frozen
files, including their headers, against golden-sha256.txt. Use
--check-golden to run that check alone. The NT golden paths refer to
the original nt/ps2pad.c and nt/ps2pad.h, since moved to ps2.c and ps2.h
and split into protocol-specific source files. Instrumentation is
inserted only in temporary copies.
The DOS/9x trace copy instruments ps2model.h, where the protected
ps2test.c now gets its pad transport. The controller scenarios replace
the command-byte test's synthetic port definitions with their own and
use the landed kbc.c and kbcoutcome.h. The compiler includes both
new headers in the capture provenance. The normal DOS and 9x host
fixtures run the command-byte assertions. Scenario filenames are the
stable keys for comparison.

The trace records wire bytes in hex and prints transport outcomes,
virtual times, decoder inputs, contact frames and pointer callback
arguments in call order. DOS/9x time is in microseconds, NT time is in
milliseconds, and TrackPoint uses read budgets without a simulated clock.
The VxD controller fixture also records port writes and consumed bytes,
including a synthetic keyboard byte queued before controller acquisition.
A binary's final assertion summary appears in its last scenario.

## Expected differences

The ledger records exact splices against one frozen scenario at a time.
Each splice names its decisions and slices, the probe or feed key,
the one-based frozen body line and the exact before and after text.
A separate origin entry records virtual time inherited from earlier
scenarios. Each decision's offset must match the before and after clock
readings in origin-clocks.txt. Replay checks the sum against the observed
first timestamp and validates each splice against the frozen event key
and text. The
reconstructed body must match the observed result byte for byte.

D-PS-52 records task 5.11's controller command-byte confirmation in
the six controller scenarios. Replay checks the original replies and
adds the second 20h request and its 3 ms quiet window in both builds.
The plain build also gains the first 3 ms quiet window. The added time
carries through later events, including release. The golden captures
stay frozen.

Controller stages apply in decision order: D-PS-03, 09, 11, 29, 42, 44,
45, 46, 48, 49 through 55, then the relative rollback. D-PS-48 moved the
VxD onto the common relative negotiation and decode, and each change that
move shows is attributed to the decision whose behaviour it is: the
100 ms ID read and the F6 retry of the wheel knock to D-PS-42, the shared
TrackPoint read and the time it saves to D-PS-44, the framing time base
sampled at start, which makes later reports 2 microseconds later, to
D-PS-45, and the extra buttons held through pan and extended wheel
reports and the overflow report to D-PS-46. D-PS-48 keeps the ALPS v2
pass-through exchange and the moved negotiation diagnostics. A mixed
splice is split at the line where its cause changes.

The DOS ALPS audit uses the probe ordinal to keep each signature and
its replies together. D-PS-02 accounts for the 30-to-50 ms read budget
changes. D-PS-31 accounts for the EA commands issued on partial entry
and after a refused exit. D-PS-06 and D-PS-07 account for clock origins
inherited from preceding Synaptics probes. Outside ALPS detection,
the historical captures align on probe and feed records. Local timing
changes and wire changes retain the decisions that caused them.

The GCC gate runs the per-decision mutations in mutations.txt after
the baseline replay. Use --mutations to run only the table. Each row
must compile and fail its named assertion in an isolated copy of the
fixture sources. The NT parity rows for D-PS-03, D-PS-09, D-PS-11 and
D-PS-29 cover behavior already delivered on NT. The DOS controller and pad
fixtures for these decisions are listed in the
[DOS and 9x controller record](../../../../../docs/testing/s1-dos9x-ps2-decisions-S.md),
alongside D-PS-48 through D-PS-55. The L1 run replays the frozen corpus.
The GCC decision run executes the controller assertions and mutations.
The ELAN v3 gap and v4 five-contact additions run as decisions so their
test input and virtual time stay out of the frozen replay. The D-PS-40
compatibility mutation exercises the retained stick policy.

## Groups

| Group | Host build | Scenarios |
| --- | --- | ---: |
| `dos9x-plain` | GCC x86 with PKG_HID undefined. Shared pad and controller baseline for the DOS, enhanced-mode and plain 9x configurations in record 0012 | 11 |
| `dos9x-pkg-hid` | GCC x86 with PKG_HID defined for the RDCHID pad and controller paths | 16 |
| `nt-legacy` | GCC x86 with RDC_WDM_PINCH undefined | 24 |
| `nt-wdm-x86` | GCC x86 with RDC_WDM_PINCH defined | 24 |
| `nt-wdm-amd64` | GCC amd64 with RDC_WDM_PINCH defined | 24 |

The NT groups build with the Cypress and Sentelic families off, because
the frozen corpus predates their probes, whose commands would appear in
every probe. The decision suites build with both on, and
`src/core/ps2/test/tfamcysb.c` checks the probes and their order.

The families and generations of record 0027 have traces of their own, with
the full family mask, in `src/core/ps2/test/famtrace`: one file for each
of the builds `nt`, `wdm` (x86 with RDC_WDM_PINCH), `nt64`, `9x` (PKG_HID)
and `dos` (the DOS decoder build), the DOS and 9x ones through `ps2tp.c` and
`kbc.c`. `src/core/ps2/test/run-famall.py` compares them and writes them
with `--capture`. They have no ledger: a change is reviewed as the
difference of the file.

The WDM host touch agent stub declines the pinch route. The DOS/9x pad
fixture supplies its existing mocked transport. The controller fixture
runs the real `ps2.c` and `kbc.c` with a simulated 8042, the shared ALPS
model, and VMM/VPICD callbacks. The Explorer case supplies scripted
identify replies and relative packets.

## DOS/9x scenarios

| Scenario | 0012a observations present in the trace |
| --- | --- |
| `synaptics` | D-PS-02, D-PS-03, D-PS-06 through D-PS-11, D-PS-13 through D-PS-15, D-PS-22, D-PS-40, D-PS-47 |
| `hpmini` | D-PS-06 through D-PS-10, D-PS-13, D-PS-14, D-PS-47 |
| `elan` | D-PS-03, D-PS-18 through D-PS-23, D-PS-26, D-PS-47 |
| `alps-detection` | D-PS-01 through D-PS-03, D-PS-28 through D-PS-31 |
| `alps-pad` | D-PS-28 through D-PS-30, D-PS-34, D-PS-47 |
| `alps-special` | D-PS-28, D-PS-34, D-PS-36, D-PS-47 |
| `alps-stick` | D-PS-05, D-PS-34 through D-PS-37, D-PS-40, D-PS-47 |
| `alps-interleave` | D-PS-05, D-PS-34 through D-PS-37, D-PS-47 |
| `controller-alps` | D-PS-01, D-PS-03, D-PS-29, D-PS-30, D-PS-41, D-PS-47, D-PS-50 through D-PS-57 |
| `controller-enable-failure` | D-PS-03, D-PS-41, D-PS-42, D-PS-44, D-PS-50 through D-PS-53, D-PS-55, D-PS-56 |
| `controller-explorer` | D-PS-41 through D-PS-43, D-PS-45 through D-PS-47, D-PS-50 through D-PS-53, D-PS-55 |
| `nav50` (PKG_HID) | D-PS-10, D-PS-14 through D-PS-16, D-PS-47 |
| `syn-secondary` (PKG_HID) | D-PS-13 through D-PS-15, D-PS-47 |
| `syn-single` (PKG_HID) | D-PS-14 through D-PS-16, D-PS-47 |
| `syn-edge-tap`, `syn-edge-drag` (PKG_HID) | D-PS-16, D-PS-47 |

The PKG_HID traces also record diagnostic query and report callbacks
where the driver calls them (D-PS-56 and D-PS-57).

## NT scenarios

| Scenario | 0012a observations present in the trace |
| --- | --- |
| `synaptics` | D-PS-01 through D-PS-03, D-PS-06 through D-PS-11, D-PS-13 through D-PS-15, D-PS-40, D-PS-47 |
| `synaptics-packets` | D-PS-05, D-PS-10, D-PS-13 through D-PS-15, D-PS-17 |
| `elan` | D-PS-03, D-PS-18 through D-PS-23, D-PS-26, D-PS-47 |
| `elan-packets` | D-PS-05, D-PS-24 through D-PS-27 |
| `alps-v7-stick`, `alps-v7-clickpad` | D-PS-29, D-PS-31, D-PS-33, D-PS-39, D-PS-47, D-PS-48 |
| `alps-v2` | D-PS-02, D-PS-03, D-PS-05, D-PS-28 through D-PS-30, D-PS-34 through D-PS-37, D-PS-40, D-PS-47 |
| `alps-profiles` | D-PS-05, D-PS-38 |
| `engine-edge` | D-PS-16 and D-PS-34 at the engine seam |
| `alps-model-pass`, `alps-model-dual`, `alps-model-pad` | D-PS-28 through D-PS-30, D-PS-34, D-PS-41, D-PS-47 |
| `alps-model-shared-buttons` | D-PS-34, D-PS-40, D-PS-47 |
| `alps-model-interleaved` | D-PS-34 through D-PS-37, D-PS-47 |
| `alps-model-fallback-v1`, `alps-model-fallback-v6`, `alps-model-fallback-unknown` | D-PS-03, D-PS-28, D-PS-29, D-PS-41 |
| `alps-model-extras` | D-PS-28, D-PS-34, D-PS-47 |
| `alps-model-commands` | D-PS-29, D-PS-30, D-PS-34, D-PS-41, D-PS-53 at the device command seam |
| `trackpoint-detect`, `trackpoint-framing` | D-PS-44, D-PS-48 |
| `trackpoint-apply`, `trackpoint-safety`, `trackpoint-null-io` | D-PS-48 |

The table indexes the relevant parts of each decision. Full coverage of
each row requires the additional fixtures listed in record 0012a. The
goldens cover GCC host execution. Shipping DOS/VxD binaries, native NT
DDK images, actual BIOS and IRQ scheduling, NT adapter ownership and
teardown, and the WDM pinch route with an active agent require their
respective toolchains and runtime fixtures.
