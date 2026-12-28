<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# W2 DOS peer contract host checks

The DOS host suite ran under WSL with platform pin 9c85322 and exited
with HOSTDOS PASS. The peer check reported matching C and NASM layout
constants and a 2334-byte block within the 4096-byte cap. Compiling the
headers as 32-bit C89 passed the size and field-offset assertions.

The pinned winmod.h had neither new import. Synthetic headers accepted
matching macro definitions and matching enum entries, including an
implicitly numbered entry. Mismatches for either service failed.

Run the DOS host suite from the repository root with
`sh src/dos/test/run-host.sh PLATFORMDIR OUT`. The script also accepts
`PLATFORMDIR` and `OUT` from the environment. It includes the W2
module admission, ring and peer fixtures.

The resident host fixtures exercised absent and late platform replies,
peer refusal and retry on the IRQ stack, both DEVICE= orders with a
held button, a veto, deferred resume, and timer replay with InDOS set.
The C fixtures exercised resident BIOS and mailbox ownership, interleaved
10h and 11h button levels, the ninth-source limit, delivered button-up,
and evidence bounds with odd and even sequences.

Assembly listings measure the resident endpoint at 2D15h (11541 bytes)
before W2, 37CEh (14286 bytes) at the starting HEAD, and 382Eh (14382
bytes) with the handover and refresh fixes. The fixes add 96 bytes.
The full W2 increase is 2841 bytes, comprising the 2334-byte peer
block and 507 bytes of code, state and padding, within the separate
512-byte allowance. The DOS device image measures 22688 bytes at the
starting HEAD and 22784 bytes with the fixes.

The full DOS build at the starting HEAD exited 0 with a 48129-byte
RDCHI2C.MOD after the calibration consumer. The full worktree build
with the resident fixes and concurrent module changes exited 0 with a
48257-byte module against the 49152-byte limit. The initial 80185-byte
module carried 44048 bytes of BSS, including the platform utility
object's unused standalone log ring and allocator state and the shared
client's static per-owner scan caches. The calibration-consumer image
carried 16960 bytes of BSS.

The standalone I2C suite passed 101 checks and the mutation suite caught
all 22 variants. The VxD's I2C and precision-pad object records matched
the previous build after excluding source-path metadata.

The frozen host replay peaked at 2896 bytes charged to the module pool.
A separate run with a terminal scan result peaked at 3536 bytes charged
and returned to zero after shutdown. The quota fixture charged exactly
16384 bytes, refused further allocations with one log line, and
allocated again after freeing the block. The charge includes aligned
payloads and worst-case platform and module allocator overhead.

The golden host replay recorded in w2-golden-replay.md exited 0 with
zero differences against F across six scenarios using the documented
Y correction for absolute pen and touch packets. This is the recorded
calibration-consumer replay.

## Resident handover and peer retry

The DOS host suite, full DOS build and linked-image fixture ran with
platform pin 9c85322. The platform handler model chains first in both
DEVICE= orders, shuts down the module only on CX=0 and defers the
module resume to poll.

The production-core fixture queues a native click and checks that
validation retains the queue, decoder and callback state. It checks
press and release delivery following a veto or local refusal, and
checks that acceptance clears the queued input during commit. A
controller failure injected at commit logs the failure and leaves the
resident stopped. The broadcast fixture checks both DEVICE= orders
with the queued click and a held ring button. It checks local refusal
before chaining, retention through a lower veto and destruction only
after lower acceptance.

When a valid capability reply is followed by a failed ring query, the
ring fixture checks the bounded retry, no repeated capability scan,
and button delivery after publication. Both DEVICE= orders check
re-registration after a platform-only slot clear on 1606h and after
the low-cadence interval. The platform stub counts repeated identical
registrations without changing the live slot. The deferred resume and
refused-withdrawal fixtures also pass.

Before the fixes, the four native core cases exited 1 on state
preservation during validation. The discovery retry case exited 30.
The two platform-only slot-clear cases and the two retained-slot
refresh cases exited 82 in the broadcast fixture. Those cases exit 0
with the fixes. The changed-sequence evidence fixture still passes.
The paired P1 binaries and guest legs were not run.

## Keyboard replay and timer ordering

The DOS host suite exited 0 with the platform development checkout.
The client-free acceptance fixture observed the queued Ctrl release
at the 8042 data port in both handler orders. The fixture exited 83
when the acceptance path skipped replay. The accepted path did not
ask the core to refill the queue through FN_SHUTDOWN.

The timer fixture checked that busy, private-stack and polling gates
block the work and that publication follows a deferred resume on the
same INT 08h tick. With the previous order the fixture exited 46.
After publication the next poll can start a module waiting on the
peer slot.

The resident endpoint was 37FEh (14,334 bytes) in the assembled image.
Relative to the pre-W2 endpoint this is 2,793 bytes of growth, of
which 2,334 bytes are the peer block and 459 bytes are other resident
growth. The DEVICE= option buffer is discarded with the INIT data.
The DOS device image was 22,832 bytes.

The normal DOS build stopped at the platform pin check. The supplied
checkout was at 01b2699 and the recorded pin was 9c85322. A scratch
build with that checkout and the pin check omitted exited 0. The
module measured 48,257 bytes against its 49,152-byte image limit.
The link reported that a stack segment was absent.

## Flat I2C bus table admission

A live DOS run with the P1 platform pair reported a 92-byte table with
version 1. The module's former size-and-version check rejected it
before starting the I2C client.

A single WSL host run against the pinned 9c85322 export exited 0.
The module replay confirmed client registration with the base table
and the 84-byte and 92-byte layouts, all at version 1. Registration
was refused for an 84-byte table reporting version 2 and for a
version 1 table one byte shorter than the base struct. An altered
validator requiring an exact base size exited 10 on both extended
layouts. The module replay exited 0 with zero differences across all
six frozen scenarios. The DOS host suite exited 0 with the pinned
export. The log-key check exited 0 with the platform development
checkout.

## Neutral button levels at Windows transitions

The resident broadcast fixture starts 1605h and 1606h with DX bit 0 set
and a delivered left button held. It checks that the BIOS callback
receives a release before each lower handler runs and that DOS polling
continues. The standard exit cases in both DEVICE= orders still refresh
the peer slot. The legacy enhanced-start fixture still observes the
release before the lower handler. The client-free enhanced fixtures in
both DEVICE= orders observe the release after acceptance and before the
broadcast returns. A lower veto preserves the delivered button and the
pending native input.

The production-core fixtures cover the BIOS and mailbox routes. They
check that a transition discards staged motion and presses, a fresh
button-up report leaves the level released, and a fresh button-down
report presses once. The enhanced exit case exercises the deferred
platform ring reset before the fresh reports.

The full host DOS suite exited 0 against the 9c85322 export. The
altered loaders that omitted the standard start and exit releases
exited 84 and 85 respectively. The altered core that retained ring
button levels exited 1 when an up report revived a held level. The
log-key inventory, names, settings and Setup checks exited 0.

The assembled device image was 22,880 bytes and its resident endpoint
was 382Eh (14,382 bytes), both 48 bytes above the previous measurement.
The resident growth excluding the 2,334-byte peer block was 507 bytes
against the 512-byte budget.

The local DOS build command exited 1 at the pin check because the
9c85322 export has no Git metadata. The build did not reach compilation
or linking. The host suite with the default development checkout
exited 1 when the module fixture generated duplicate capability and
peer service cases.
