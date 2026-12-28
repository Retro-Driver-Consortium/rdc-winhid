# 0012f Common core hook catalogue

Supplement to [0012](0012-common-core.md), covering decisions in
[0012a](0012a-ps2.md), [0012b](0012b-engine.md), [0012c](0012c-smbus.md),
[0012d](0012d-i2chid-hid.md) and [0012e](0012e-platform-build.md).
Task 8.30 establishes the catalogue and its header and fixture checks.
The names below identify the logical seam. A wrapper can forward to a
shared hook where stated. Private parser and state-machine subroutines
have no adapter interface.

## Types, ownership and results

The declarations use C89 and the width-checked types in 0012e E.2.
Winhid keeps wh_types.h and wh_transport.h. The platform owns
include/plat_types.h and its hook header include/plat_ops.h. The type
header sets stay independent, with scalars, records and results
converted at the binding. Under platform record 0007 section 10.5 at
design-record revision 053f307, include/plat_i2c_bus.h declares the logical
PLAT_I2C_BUS table and PLAT_I2C_BUS_NT_V1, the alias of native NT
I2C_BUS v1. Never cast the native alias to the logical table.
include/plat_smb_bus.h supplies PCI configuration read/write and
claim-checked SMBus window accessors.
Cookies are opaque wh_u32 identifiers, checked against the owning adapter
or instance. Zero is invalid. An adapter retains its native handles and
uses a slot and generation or equivalent lifetime check for cookies.
For withdrawn or reused slots, stale callbacks report NO_TARGET or are
discarded before entry. A byte pointer names borrowed flat storage with
an explicit capacity or length. Provide aligned wh_s32 arrays for
configuration. Use explicit byte offsets for aggregate payloads and
fixed-width fields. Keep compiler packing and native handles out of
payload layouts. Input and output buffers are valid for the call.
Poll START borrows the caller's output buffer for the call. Inline OK
writes the bytes before return and leaves no pending read. Poll PENDING
keeps only the owner and requested length from START. Any staging kept
by the adapter is private storage. The caller can reuse the START
buffer immediately after return. COLLECT supplies its own output buffer.
Release operations consume each valid acquired reference once, even when
the underlying cleanup reports an error. Other PENDING operations keep
any reference needed to finish cleanup.

Every signature returns wh_s32 status except wh_now_ms, which returns a
wrapping wh_u32 millisecond clock. Assign common values as follows.

| Code | Value | Meaning |
|---|---:|---|
| OK | 0 | Completed or accepted. Output fields are valid as specified. |
| PENDING | 1 | Outstanding operation or retained cleanup. Collect or service it. For PS/2 probe, resume on ps2_feed or a tick. |
| IDLE | 2 | No byte, work or notification available. For ps2_read, the byte is still due and its deadline has not been reached. |
| DEFERRED | 3 | Operation has yet to start. Retry as directed by the deadline. |
| END | 4 | End of enumeration. Read the completeness output where applicable. |
| SHORT | 5 | A transfer completed with fewer bytes. Inspect used before decoding. |
| ABSENT | 6 | Setting, optional metadata or probe signature absent. |
| UNSUPPORTED | -1 | Optional operation or device capability unavailable. |
| INVALID | -2 | Out-of-range arguments, malformed data or invalid probe result. |
| BUSY | -3 | Resource or transfer temporarily occupied. |
| FULL | -4 | Capacity or queue bound reached. |
| NO_MEMORY | -5 | Attach storage unavailable. |
| NACK | -6 | Device refused the command or transfer. |
| TIMEOUT | -7 | Deadline expired. Transfer may have had side effects. |
| NOT_READY | -8 | Provider or route temporarily unavailable. |
| NO_TARGET | -9 | Target absent, retired or revoked. |
| DENIED | -10 | Ownership or policy forbids the operation. |
| IO | -11 | Other transport, controller or cleanup failure. |
| WAKE_FAILED | -12 | Provider failed its wake operation. |
| PROTOCOL | -13 | Controller reports a protocol error, such as an invalid SMBus wire count. |

Outputs are valid on OK unless specified otherwise. Counts on SHORT
describe actual bytes. The I2C no_bytes flag is initialized on every
return and is set only when the provider guarantees that no transfer
byte was issued. On DOS/9x the platform logical table computes the
result and flag from the native code and the provider's revocation
state. At the pinned client boundary native -2 and -3 both give
logical NOT_READY (-23) with the flag set. Identified revocation gives
NOT_READY with the flag cleared after a command was issued and set
when no byte was issued. Ordinary -1 gives ERR (-21). The logical
platform I2C table has no BUSY result. The adapter maps logical
NOT_READY to wh NOT_READY and passes the platform flag through to
no_bytes. The flag establishes byte-issue certainty for retrying the
current request. Check readiness separately and reacquire the target
on loss before any retry. Retry only when the flag is set or device-specific
recovery establishes replay safety. If progress is unknown, discard
partial output and recover device state or surface failure.
Enumeration completeness and fallback permission are explicit even at
END. Initialize optional policy outputs to the documented defaults on
ABSENT. Match native values by meaning in the adapters.

## Execution constraints

The rows in the hook tables use the caller classes below. The five
columns also constrain adapter entries to core. An entry may call only
hooks permitted in its actual context. PASSIVE/APC/DISPATCH means all
three are permitted. DIRQL is limited to the owning interrupt or its
synchronized callback on the same port.

| Class | NT legacy | NT filter | NT WDM | VxD | DOS32 |
|---|---|---|---|---|---|
| A | PASSIVE attach | PASSIVE attach | PASSIVE attach | Attach in task/event context | Foreground attach |
| W | PASSIVE worker | PASSIVE worker | PASSIVE worker | Task/event with IRQs enabled | Foreground service with IRQs enabled |
| B | PASSIVE setup or bounded DIRQL under controller ownership | PASSIVE setup or bounded synchronized DIRQL through i8042prt | - | Bounded hardware ISR or serialized task/event | Bounded IRQ12 or serialized foreground |
| Z | PASSIVE or bounded PS/2 DIRQL | Bounded synchronized DIRQL during probe, or PASSIVE | PASSIVE | Bounded hardware ISR, tick or task/event | Bounded IRQ12 or foreground |
| H | PASSIVE/APC/DISPATCH or bounded PS/2 DIRQL | PASSIVE/APC/DISPATCH or bounded PS/2 DIRQL | PASSIVE/APC/DISPATCH | Hardware ISR or event/task, bounded | IRQ12, tick or INT 33h, bounded |
| Q | PASSIVE/APC/DISPATCH | PASSIVE/APC/DISPATCH | PASSIVE/APC/DISPATCH | Non-hardware event/task or bounded tick | Tick or INT 33h, bounded |
| T | PASSIVE/APC/DISPATCH | - | PASSIVE/APC/DISPATCH | Serialized tick or event/task | Tick or serialized INT 33h/foreground |
| S | PASSIVE worker | - | PASSIVE worker | Task/event with IRQs enabled | - |
| R | PASSIVE worker | - | PASSIVE worker | Serialized tick or event/task; bounded register steps | - |
| I | PASSIVE worker | - | PASSIVE worker | Task/event, or bounded nonblocking tick with provider permission | Foreground, or bounded nonblocking tick with provider permission |
| J | PASSIVE/APC/DISPATCH | PASSIVE/APC/DISPATCH | PASSIVE/APC/DISPATCH | Non-hardware tick or event/task | Non-IRQ12 tick or INT 33h |
| K | PASSIVE worker; PS/2, engine and HID input deadlines can also dispatch at DISPATCH | PASSIVE worker or PS/2/engine DPC | PASSIVE worker; engine/HID input deadlines can also dispatch at DISPATCH | Event/task or nonblocking tick | Foreground, or bounded tick/INT 33h for nonblocking steps |

Class W and A also cover WDM only for subjects present in the image.
The filter column covers the i8042prt PS/2 attachment; the WDM column
covers the other WDM clients. Apply the subject restriction in a hook
row as well as its caller class. For example, SMBus has no DOS32
production caller and I2C never executes at PS/2 DIRQL.

All NT core code, live state, tables and reached callbacks are
nonpaged. VxD core runs in locked code (_LTEXT) with locked state and
tables. Hardware interrupt context never blocks on VxD or DOS. Core
allocation is attach-time only, including workspace, route storage and
any slots reserved for later reattach. Free after quiesce and rundown in
worker/task context. Serialize entries per instance in the adapter,
including device lifetime, in-flight transfers, sink changes and
deadline generations. No sleeping operation runs with interrupts
masked or with a spin lock held. A bounded stall is nonblocking in
this table but counts against the interrupt latency budget.

For NT PS/2 interrupt entries supply the sampled time as an argument.
OsTimeMs has lock restrictions at DIRQL and must be called only from a
permitted lower IRQL. Use an adapter-provided DIRQL-safe clock or sample
derived from that clock domain at DIRQL, with elapsed semantics
preserved. Use resident cached settings and prebound engine storage in
filter detection. Any output at DIRQL only stages bounded records for
lower-IRQL delivery. There is no timer or work request at DIRQL,
including indirect requests from output or reset hooks. The ISR can
latch state and trigger the owning interrupt path's DPC handoff. The DPC
requests timer or worker service at its allowed IRQL. Keep source
classification and transaction caps within i8042prt's synchronized
contract. Split a command that exceeds that bound into steps or
hand it off to a permitted context. Service long reply waits through
receive or deadline steps without spinning.

On DOS32 the IRQ12 path samples, frames and queues only bounded work.
Run delayed ALPS flush, watchdog and gesture expiry on the tick path
or deferred service, and keep INT 33h entry serialized against both.
Use INT 33h to service bounded pending input and read the adapter's
snapshot; controller claims, drains that can wait and power work run
in foreground service. Budget IRQ12 stack for entry and saved registers,
nested callbacks, the deepest reachable core call chain and allowed
interrupt nesting. Reserve workspace at attach; measure high-water with
all enabled families and ISR nesting. Record bytes used and available
from the actual adapter stack and reject a build that exceeds it.
No descriptor walks, large report arrays, allocation or formatting on
the IRQ stack. Apply the same bounded-step rule to masked VxD polls.

Deadlines use the host monotonic domain with unsigned 32-bit elapsed
arithmetic and horizons below half the range. Store deadlines per
(subject, instance cookie), including PS/2 RX, PTP gesture and modifier,
SMBus poll/recovery, I2C service and HID output. Preserve distinct
pending reasons within a subject instance and publish its earliest
deadline. wh_request_work carries the subject, instance and absolute
deadline. One native timer may wake at the minimum across slots if it
dispatches each due subject instance independently. Updating one slot
cannot clear or delay another. Validate generation and admission before
dispatch and cancel only the retiring instance's slots. Route native
wakeups to the appropriate row below before invoking blocking work.

## Subject tables

Caller classes resolve to the platform contexts above. `Out` means core
calls adapter. `In` means adapter calls core entry.

### PS/2

| Hook | C89 signature | Decisions | Results | May block | Direction | Callers |
|---|---|---|---|---|---|---|
| `wh_ps2_bind_engine` | `wh_s32 wh_ps2_bind_engine(wh_u32 instance, wh_u32 *engine);` | D-PS-01, D-PTP-01 | OK, NO_MEMORY, DENIED | No | Out | B |
| `wh_ps2_relative_parameters` | `wh_s32 wh_ps2_relative_parameters(wh_u32 port, wh_u8 *rate, wh_u8 *resolution);` | D-PS-43 | OK, ABSENT, INVALID | No | Out | B |
| `wh_ps2_choose_companion` | `wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address, wh_u32 caps, wh_u8 *route);` | D-PS-22, D-PS-49, D-SMB-40 | OK, DENIED, NOT_READY, UNSUPPORTED | Yes | Out | W |
| `wh_ps2_quiesce_route` | `wh_s32 wh_ps2_quiesce_route(wh_u32 port, wh_u8 route, wh_u8 reason);` | D-PS-49, D-SMB-37, D-SMB-41 | OK, BUSY, DENIED, NO_TARGET, IO | Yes | Out | W |
| `wh_ps2_begin_transaction` | `wh_s32 wh_ps2_begin_transaction(wh_u32 port, wh_u8 purpose, wh_u32 *transaction);` | D-PS-44, D-PS-48, D-PS-53, D-X-02 | OK, BUSY, DENIED, TIMEOUT, IO | No | Out | B |
| `wh_ps2_end_transaction` | `wh_s32 wh_ps2_end_transaction(wh_u32 transaction, wh_u8 disposition);` | D-PS-03, D-PS-53, D-X-02 | OK, TIMEOUT, IO | No | Out | B |
| `wh_ps2_send` | `wh_s32 wh_ps2_send(wh_u32 transaction, wh_u8 byte);` | D-PS-02, D-PS-48, D-PS-51, D-SMB-37, D-X-02, D-X-03 | OK, NACK, TIMEOUT, BUSY, NO_TARGET, IO | No | Out | B |
| `wh_ps2_read` | `wh_s32 wh_ps2_read(wh_u32 transaction, wh_u32 deadline, wh_u8 *byte);` | D-PS-02, D-PS-23, D-PS-48, D-PS-51, D-SMB-37, D-SMB-45, D-X-02, D-X-03 | OK, IDLE, TIMEOUT, BUSY, NO_TARGET, IO | No | Out | B |
| `wh_ps2_read_aux` | `wh_s32 wh_ps2_read_aux(wh_u32 port, wh_u8 *byte);` | D-PS-50, D-X-02 | OK, IDLE, NO_TARGET, IO | No | Out | B |
| `wh_ps2_preserve_foreign_input` | `wh_s32 wh_ps2_preserve_foreign_input(wh_u32 port);` | D-PS-50, D-PS-51, D-PS-52, D-X-02 | OK, FULL, NO_TARGET | No | Out | B |
| `wh_ps2_schedule_rx` | `wh_s32 wh_ps2_schedule_rx(wh_u32 host, wh_u32 instance, wh_u32 deadline);` | D-PS-54, D-X-02 | OK, NO_TARGET, FULL | No | Out | Q |
| `wh_ps2_poll_rate` | `wh_s32 wh_ps2_poll_rate(wh_u32 port, wh_u8 mode, wh_u16 *period_ms, wh_u8 *rate_hz);` | D-PS-54 | OK, UNSUPPORTED, DENIED | No | Out | B |
| `wh_ps2_claim_aux` | `wh_s32 wh_ps2_claim_aux(wh_u32 port, wh_u8 route);` | D-PS-55, D-X-02 | OK, BUSY, DENIED, NO_TARGET, IO | Yes | Out | W |
| `wh_ps2_release_aux` | `wh_s32 wh_ps2_release_aux(wh_u32 port, wh_u8 reason);` | D-PS-55, D-X-02 | OK, PENDING, IO | Yes | Out | W |
| `wh_ps2_reset_notice` | `wh_s32 wh_ps2_reset_notice(wh_u32 instance, wh_u32 now, wh_u8 reason);` | D-PS-45, D-PS-55 | OK, NO_TARGET | No | In | H |
| `wh_ps2_feed` | `wh_s32 wh_ps2_feed(wh_u32 instance, wh_u32 now, wh_u8 byte);` | D-PS-01, D-PS-03, D-PS-50, D-PS-53, D-PS-54, D-PS-55, D-SMB-45, D-X-02 | OK, IDLE, INVALID, NO_TARGET | No | In | H |
| `wh_ps2_init` | `wh_s32 wh_ps2_init(wh_u32 instance, wh_u32 port, wh_u32 engine);` | D-PS-01, D-PS-55, D-X-02 | OK, INVALID, NO_TARGET | No | In | A |
| `wh_ps2_probe` | `wh_s32 wh_ps2_probe(wh_u32 instance, wh_u32 now);` | D-PS-01, D-PS-03, D-PS-53, D-PS-55 | OK, PENDING, ABSENT, UNSUPPORTED, IO, BUSY, TIMEOUT | No | In | B |
| `wh_ps2_tick` | `wh_s32 wh_ps2_tick(wh_u32 instance, wh_u32 now);` | D-PS-01, D-PS-03, D-PS-53, D-PS-54, D-PS-55, D-SMB-45 | OK, IDLE, NO_TARGET | No | In | Q |
| `wh_ps2_stop` | `wh_s32 wh_ps2_stop(wh_u32 instance, wh_u32 now, wh_u8 reason);` | D-PS-49, D-PS-53, D-PS-55 | OK, PENDING, IO | Yes | In | W |
| `wh_emit_contacts` | `wh_s32 wh_emit_contacts(wh_u32 sink, wh_u32 now, const wh_u8 *frame, wh_u16 size);` | D-PS-13, D-PS-47, D-PTP-12, D-PTP-13, D-PTP-34, D-SMB-35, D-X-01 | OK, FULL, DENIED, NO_TARGET, INVALID | No | Out | H |

### Engine

| Hook | C89 signature | Decisions | Results | May block | Direction | Callers |
|---|---|---|---|---|---|---|
| `wh_ptp_read_pad_config` | `wh_s32 wh_ptp_read_pad_config(wh_u32 host, wh_u32 instance, wh_s32 *values, wh_u16 count);` | D-PTP-15, D-X-01 | OK, ABSENT, INVALID, DENIED | Yes | Out | A |
| `wh_ptp_pinch_route` | `wh_s32 wh_ptp_pinch_route(wh_u32 sink, wh_u8 *route);` | D-PTP-26, D-X-01 | OK, UNSUPPORTED, DENIED, NO_TARGET | No | Out | H |
| `wh_ptp_deliver_zoom` | `wh_s32 wh_ptp_deliver_zoom(wh_u32 sink, wh_u32 now, wh_u8 op, wh_s32 detents);` | D-PTP-26, D-X-01 | OK, PENDING, BUSY, DENIED, NO_TARGET | No | Out | H |
| `wh_ptp_adapter_busy` | `wh_s32 wh_ptp_adapter_busy(wh_u32 sink, wh_u32 now, wh_u32 *deadline);` | D-PTP-26, D-PTP-31, D-X-01 | OK, IDLE, NO_TARGET | No | Out | H |
| `wh_ptp_init` | `wh_s32 wh_ptp_init(wh_u32 instance, const wh_s32 *values, wh_u16 count, const wh_u8 *geometry, wh_u16 size);` | D-PTP-01, D-PTP-15, D-PS-01 | OK, INVALID, NO_TARGET | No | In | A |
| `wh_ptp_frame` | `wh_s32 wh_ptp_frame(wh_u32 instance, wh_u32 now, const wh_u8 *frame, wh_u16 size);` | D-PTP-12, D-PTP-31, D-PTP-34, D-PS-47 | OK, INVALID, FULL, NO_TARGET | No | In | H |
| `wh_ptp_relative` | `wh_s32 wh_ptp_relative(wh_u32 instance, wh_u32 now, wh_s32 x, wh_s32 y, wh_s32 wheel, wh_s32 pan, wh_u8 buttons);` | D-PTP-29, D-PTP-34, D-PS-47, D-SMB-35 | OK, FULL, NO_TARGET | No | In | H |
| `wh_ptp_tick` | `wh_s32 wh_ptp_tick(wh_u32 instance, wh_u32 now);` | D-PTP-26, D-PTP-31 | OK, IDLE, FULL, NO_TARGET | No | In | H |
| `wh_ptp_busy` | `wh_s32 wh_ptp_busy(wh_u32 instance, wh_u32 now, wh_u32 *deadline);` | D-PTP-26, D-PTP-31 | OK, IDLE, NO_TARGET | No | In | H |
| `wh_ptp_cancel_tap` | `wh_s32 wh_ptp_cancel_tap(wh_u32 instance);` | D-PTP-29 | OK, NO_TARGET | No | In | H |
| `wh_ptp_buttons` | `wh_s32 wh_ptp_buttons(wh_u32 instance, wh_u8 *physical, wh_u8 *effective);` | D-PTP-29 | OK, NO_TARGET | No | In | H |
| `wh_ptp_reset` | `wh_s32 wh_ptp_reset(wh_u32 instance, wh_u32 now);` | D-PTP-26, D-PTP-29, D-PTP-31 | OK, PENDING, FULL, NO_TARGET | No | In | H |

### SMBus

| Hook | C89 signature | Decisions | Results | May block | Direction | Callers |
|---|---|---|---|---|---|---|
| `wh_smb_probe_i801_resources` | `wh_s32 wh_smb_probe_i801_resources(wh_u32 host, wh_u32 bdf, wh_u32 *base, wh_u8 *may_change_mode);` | D-SMB-02, D-X-04, D-X-24 | OK, INVALID, DENIED, NO_TARGET | Yes | Out | S |
| `wh_smb_enumerate_owned` | `wh_s32 wh_smb_enumerate_owned(wh_u32 host, wh_u16 index, wh_u32 *bdf);` | D-SMB-01, D-SMB-03, D-X-04, D-X-05, D-X-24 | OK, END, NOT_READY, DENIED | Yes | Out | S |
| `wh_smb_claim_window` | `wh_s32 wh_smb_claim_window(wh_u32 host, wh_u32 bdf, wh_u8 kind, wh_u32 base, wh_u16 size, wh_u32 *window);` | D-SMB-02, D-SMB-03, D-SMB-05, D-SMB-06, D-SMB-09, D-X-04, D-X-24 | OK, BUSY, DENIED, NO_TARGET, NO_MEMORY, IO | Yes | Out | S |
| `wh_smb_release_window` | `wh_s32 wh_smb_release_window(wh_u32 window);` | D-SMB-03, D-SMB-06, D-SMB-09, D-X-04, D-X-24 | OK, IO | Yes | Out | S |
| `wh_smb_pci_read` | `wh_s32 wh_smb_pci_read(wh_u32 host, wh_u32 bdf, wh_u16 offset, wh_u8 width, wh_u32 *value);` | D-SMB-02, D-SMB-03, D-SMB-05, D-SMB-08, D-SMB-09, D-X-04, D-X-24 | OK, DENIED, NO_TARGET, INVALID, IO | Yes | Out | S |
| `wh_smb_pci_write` | `wh_s32 wh_smb_pci_write(wh_u32 host, wh_u32 bdf, wh_u16 offset, wh_u8 width, wh_u32 value);` | D-SMB-02, D-SMB-03, D-SMB-08, D-X-04, D-X-24 | OK, DENIED, NO_TARGET, INVALID, IO | Yes | Out | S |
| `wh_smb_claim_pm` | `wh_s32 wh_smb_claim_pm(wh_u32 host, wh_u32 bdf, wh_u8 kind, wh_u32 *window);` | D-SMB-05, D-SMB-06, D-SMB-09, D-X-04, D-X-24 | OK, BUSY, DENIED, NO_TARGET, UNSUPPORTED, NO_MEMORY, IO | Yes | Out | S |
| `wh_smb_pm_read8` | `wh_s32 wh_smb_pm_read8(wh_u32 window, wh_u8 index, wh_u8 *value);` | D-SMB-05, D-SMB-06, D-SMB-09, D-SMB-15, D-X-04, D-X-24 | OK, DENIED, NO_TARGET, BUSY, IO | No | Out | R |
| `wh_smb_pm_write8` | `wh_s32 wh_smb_pm_write8(wh_u32 window, wh_u8 index, wh_u8 value);` | D-SMB-05, D-SMB-06, D-SMB-09, D-SMB-15, D-X-04, D-X-24 | OK, DENIED, NO_TARGET, BUSY, IO | No | Out | R |
| `wh_smb_claim_imc` | `wh_s32 wh_smb_claim_imc(wh_u32 host, wh_u32 bdf, wh_u32 *window);` | D-SMB-05, D-SMB-06, D-SMB-09, D-X-04, D-X-24 | OK, BUSY, DENIED, NO_TARGET, UNSUPPORTED, NO_MEMORY, IO | Yes | Out | S |
| `wh_smb_imc_read8` | `wh_s32 wh_smb_imc_read8(wh_u32 window, wh_u8 index, wh_u8 *value);` | D-SMB-05, D-SMB-06, D-SMB-15, D-X-04, D-X-24 | OK, DENIED, NO_TARGET, BUSY, IO | No | Out | R |
| `wh_smb_imc_write8` | `wh_s32 wh_smb_imc_write8(wh_u32 window, wh_u8 index, wh_u8 value);` | D-SMB-05, D-SMB-06, D-SMB-15, D-X-04, D-X-24 | OK, DENIED, NO_TARGET, BUSY, IO | No | Out | R |
| `wh_smb_read8` | `wh_s32 wh_smb_read8(wh_u32 window, wh_u16 offset, wh_u8 *value);` | D-SMB-03, D-SMB-06, D-SMB-09, D-X-04, D-X-11, D-X-24 | OK, DENIED, NO_TARGET, BUSY, IO | No | Out | R |
| `wh_smb_write8` | `wh_s32 wh_smb_write8(wh_u32 window, wh_u16 offset, wh_u8 value);` | D-SMB-03, D-SMB-06, D-SMB-09, D-X-04, D-X-11, D-X-24 | OK, DENIED, NO_TARGET, BUSY, IO | No | Out | R |
| `wh_smb_restore_pci_decode` | `wh_s32 wh_smb_restore_pci_decode(wh_u32 host, wh_u32 bdf);` | D-SMB-08, D-SMB-09, D-X-04, D-X-24 | OK, DENIED, NO_TARGET, NOT_READY, TIMEOUT, IO, UNSUPPORTED | Yes | Out | S |
| `wh_smb_quiesce_reason` | `wh_s32 wh_smb_quiesce_reason(wh_u32 instance, wh_u8 *reason);` | D-SMB-07, D-X-05 | OK, NO_TARGET | No | Out | R |
| `wh_smb_read_host_notify` | `wh_s32 wh_smb_read_host_notify(wh_u32 window, wh_u8 *address);` | D-SMB-16, D-X-04, D-X-24 | OK, IDLE, UNSUPPORTED, NO_TARGET, BUSY, IO | No | Out | R |
| `wh_smb_block` | `wh_s32 wh_smb_block(wh_u32 instance, wh_u8 address, wh_u8 command, wh_u8 op, wh_u8 *bytes, wh_u16 cap, wh_u16 *used);` | D-SMB-13, D-SMB-17, D-X-05, D-X-11, D-X-24 | OK, PENDING, IDLE, DEFERRED, BUSY, NACK, TIMEOUT, NO_TARGET, IO, PROTOCOL, INVALID | No | Out | R |
| `wh_smb_schedule_poll` | `wh_s32 wh_smb_schedule_poll(wh_u32 host, wh_u32 instance, wh_u32 deadline);` | D-SMB-16, D-SMB-17, D-SMB-18, D-X-05 | OK, NO_TARGET, FULL | No | Out | R |
| `wh_smb_input_attach` | `wh_s32 wh_smb_input_attach(wh_u32 instance, const wh_u8 *geometry, wh_u16 size);` | D-SMB-35, D-SMB-36, D-X-05 | OK, NO_MEMORY, DENIED, INVALID | Yes | Out | S |
| `wh_smb_input_frame` | `wh_s32 wh_smb_input_frame(wh_u32 sink, wh_u32 now, const wh_u8 *frame, wh_u16 size);` | D-SMB-35, D-PTP-34, D-X-05 | OK, FULL, NO_TARGET, INVALID | No | Out | R |
| `wh_smb_input_stick` | `wh_s32 wh_smb_input_stick(wh_u32 sink, wh_u32 now, wh_s32 x, wh_s32 y, wh_u8 buttons);` | D-SMB-35, D-PTP-34, D-X-05 | OK, FULL, NO_TARGET | No | Out | R |
| `wh_smb_input_tick` | `wh_s32 wh_smb_input_tick(wh_u32 sink, wh_u32 now);` | D-SMB-35, D-X-05 | OK, IDLE, FULL, NO_TARGET | No | Out | R |
| `wh_smb_input_release` | `wh_s32 wh_smb_input_release(wh_u32 sink, wh_u32 now, wh_u8 reason);` | D-SMB-07, D-SMB-35, D-SMB-36, D-X-05 | OK, PENDING, FULL, NO_TARGET | No | Out | R |
| `wh_smb_ps2_prepare` | `wh_s32 wh_smb_ps2_prepare(wh_u32 instance, wh_u32 port, wh_u32 *transaction);` | D-SMB-37, D-SMB-41, D-X-05 | OK, BUSY, DENIED, NO_TARGET, TIMEOUT, IO | Yes | Out | S |
| `wh_smb_ps2_commit` | `wh_s32 wh_smb_ps2_commit(wh_u32 instance, wh_u32 transaction);` | D-SMB-37, D-SMB-41, D-X-05 | OK, BUSY, DENIED, NO_TARGET, IO | Yes | Out | S |
| `wh_smb_return_to_ps2` | `wh_s32 wh_smb_return_to_ps2(wh_u32 instance, wh_u32 port, wh_u8 reason);` | D-SMB-18, D-SMB-37, D-SMB-41, D-X-05 | OK, PENDING, BUSY, NOT_READY, DENIED, NO_TARGET, IO | Yes | Out | S |
| `wh_smb_probe_policy` | `wh_s32 wh_smb_probe_policy(wh_u32 host, wh_u32 instance, wh_u8 *mode, wh_u8 *syn_address, wh_u8 *elan_address);` | D-SMB-10, D-SMB-40, D-X-05 | OK, DENIED, INVALID | Yes | Out | S |
| `wh_smb_handoff_state` | `wh_s32 wh_smb_handoff_state(wh_u32 instance, wh_u8 *state, wh_u32 *generation);` | D-SMB-41, D-X-05 | OK, NOT_READY, NO_TARGET | No | Out | R |
| `wh_smb_get_ps2_ids` | `wh_s32 wh_smb_get_ps2_ids(wh_u32 host, wh_u8 refresh, wh_u8 *ids, wh_u16 cap, wh_u16 *used);` | D-SMB-42, D-SMB-43, D-X-05 | OK, ABSENT, NOT_READY, FULL, UNSUPPORTED, DENIED | Yes | Out | S |
| `wh_smb_start` | `wh_s32 wh_smb_start(wh_u32 instance, wh_u32 now, wh_u8 kind);` | D-SMB-02, D-SMB-03, D-SMB-35, D-SMB-37, D-SMB-40, D-X-05 | OK, PENDING, BUSY, DENIED, NO_TARGET, NO_MEMORY, IO | Yes | In | S |
| `wh_smb_service` | `wh_s32 wh_smb_service(wh_u32 instance, wh_u32 now);` | D-SMB-16, D-SMB-17, D-SMB-35, D-SMB-41, D-X-05 | OK, IDLE, PENDING, DEFERRED, NO_TARGET, IO | No | In | R |
| `wh_smb_quiesce` | `wh_s32 wh_smb_quiesce(wh_u32 instance, wh_u32 now, wh_u8 reason);` | D-SMB-07, D-SMB-35, D-SMB-41, D-X-05 | OK, PENDING, IO | Yes | In | S |
| `wh_smb_resume` | `wh_s32 wh_smb_resume(wh_u32 instance, wh_u32 now);` | D-SMB-08, D-SMB-09, D-SMB-41, D-X-05 | OK, PENDING, BUSY, NOT_READY, NO_TARGET, IO | Yes | In | S |

### I2C

| Hook | C89 signature | Decisions | Results | May block | Direction | Callers |
|---|---|---|---|---|---|---|
| `wh_i2c_enumerate_candidates` | `wh_s32 wh_i2c_enumerate_candidates(wh_u32 bus, wh_u16 index, wh_u32 *candidate, wh_u8 *complete, wh_u8 *provenance, wh_u8 *fallback);` | D-I2C-01, D-I2C-04, D-I2C-06, D-X-06, D-X-07, D-X-23 | OK, END, NOT_READY, DENIED, FULL | Yes | Out | W |
| `wh_i2c_open` | `wh_s32 wh_i2c_open(wh_u32 bus, wh_u32 candidate, wh_u32 *target, wh_u8 *address, wh_u8 *speed, wh_u16 *registers, wh_u8 *count);` | D-I2C-01, D-I2C-06, D-X-06, D-X-07, D-X-11, D-X-23 | OK, NOT_READY, NO_TARGET, DENIED, NO_MEMORY, IO | Yes | Out | W |
| `wh_i2c_prepare_target` | `wh_s32 wh_i2c_prepare_target(wh_u32 target, wh_u32 now, wh_u8 *ready_steps);` | D-I2C-08, D-I2C-28, D-X-06, D-X-07, D-X-23 | OK, PENDING, NOT_READY, UNSUPPORTED, DENIED, WAKE_FAILED, NO_TARGET | Yes | Out | W |
| `wh_i2c_unprepare_target` | `wh_s32 wh_i2c_unprepare_target(wh_u32 target, wh_u8 ready_steps, wh_u8 reason);` | D-I2C-08, D-I2C-23, D-I2C-28, D-X-06, D-X-07, D-X-23 | OK, PENDING, NOT_READY, UNSUPPORTED, DENIED, NO_TARGET, IO | Yes | Out | W |
| `wh_i2c_xfer` | `wh_s32 wh_i2c_xfer(wh_u32 target, wh_u8 speed, const wh_u8 *w, wh_u16 wn, wh_u8 *r, wh_u16 rn, wh_u16 *used, wh_u8 *no_bytes);` | D-I2C-08, D-I2C-15, D-X-06, D-X-07, D-X-11, D-X-23 | OK, SHORT, NOT_READY, NO_TARGET, DENIED, NACK, TIMEOUT, IO | Yes | Out | W |
| `wh_i2c_poll` | `wh_s32 wh_i2c_poll(wh_u32 target, wh_u8 op, wh_u8 *r, wh_u16 cap, wh_u16 *used, wh_u8 *no_bytes);` | D-I2C-21, D-I2C-23, D-X-06, D-X-07, D-X-11, D-X-23 | OK, SHORT, PENDING, IDLE, DEFERRED, NOT_READY, NO_TARGET, DENIED, NACK, TIMEOUT, IO | Yes | Out | I |
| `wh_i2c_gpio` | `wh_s32 wh_i2c_gpio(wh_u32 target, wh_u8 op, wh_u8 *asserted);` | D-I2C-07, D-I2C-08, D-I2C-21, D-X-06, D-X-07, D-X-11, D-X-23 | OK, UNSUPPORTED, NOT_READY, NO_TARGET, DENIED, IO | Yes | Out | I |
| `wh_i2c_eval` | `wh_s32 wh_i2c_eval(wh_u32 target, wh_u8 method);` | D-I2C-08, D-I2C-28, D-X-06, D-X-07, D-X-11, D-X-23 | OK, UNSUPPORTED, NOT_READY, NO_TARGET, DENIED, WAKE_FAILED, IO | Yes | Out | W |
| `wh_i2c_state` | `wh_s32 wh_i2c_state(wh_u32 target);` | D-I2C-21, D-I2C-23, D-I2C-24, D-X-06, D-X-07, D-X-11, D-X-23 | OK, NOT_READY, NO_TARGET, DENIED | Yes | Out | I |
| `wh_i2c_attached` | `wh_s32 wh_i2c_attached(wh_u32 target);` | D-I2C-01, D-I2C-14, D-X-06, D-X-07, D-X-11, D-X-23 | OK, NO_TARGET, DENIED, IO | Yes | Out | W |
| `wh_i2c_close_admission` | `wh_s32 wh_i2c_close_admission(wh_u32 target, wh_u8 reason);` | D-I2C-23, D-I2C-28, D-X-06, D-X-07, D-X-23 | OK, NO_TARGET | No | Out | I |
| `wh_i2c_close` | `wh_s32 wh_i2c_close(wh_u32 target);` | D-I2C-23, D-I2C-28, D-X-06, D-X-07, D-X-11, D-X-23 | OK, IO | Yes | Out | W |
| `wh_i2c_resume_target` | `wh_s32 wh_i2c_resume_target(wh_u32 instance, wh_u32 old_target, wh_u32 *target);` | D-I2C-24, D-X-06, D-X-07, D-X-23 | OK, PENDING, NOT_READY, NO_TARGET, DENIED, WAKE_FAILED, IO | Yes | Out | W |
| `wh_i2c_load_policy` | `wh_s32 wh_i2c_load_policy(wh_u32 host, wh_u8 *mode);` | D-I2C-01, D-I2C-25, D-X-06, D-X-07, D-X-23 | OK, ABSENT, INVALID, DENIED | Yes | Out | A |
| `wh_i2c_schedule_service` | `wh_s32 wh_i2c_schedule_service(wh_u32 host, wh_u32 instance, wh_u32 deadline);` | D-I2C-21, D-X-06, D-X-07, D-X-23 | OK, NO_TARGET, FULL | No | Out | J |
| `wh_i2c_start` | `wh_s32 wh_i2c_start(wh_u32 instance, wh_u32 target, wh_u32 now);` | D-I2C-01, D-I2C-08, D-I2C-14, D-I2C-25, D-X-06, D-X-07, D-X-23 | OK, PENDING, NOT_READY, DENIED, NO_MEMORY, NO_TARGET, IO | Yes | In | W |
| `wh_i2c_service` | `wh_s32 wh_i2c_service(wh_u32 instance, wh_u32 now);` | D-I2C-15, D-I2C-21, D-I2C-26, D-X-06, D-X-07, D-X-23 | OK, IDLE, PENDING, DEFERRED, NOT_READY, NO_TARGET, IO | Yes | In | I |
| `wh_i2c_quiesce` | `wh_s32 wh_i2c_quiesce(wh_u32 instance, wh_u32 now, wh_u8 reason);` | D-I2C-23, D-I2C-28, D-X-06, D-X-07, D-X-23 | OK, PENDING, IO | Yes | In | W |
| `wh_i2c_resume` | `wh_s32 wh_i2c_resume(wh_u32 instance, wh_u32 now);` | D-I2C-24, D-X-06, D-X-07, D-X-23 | OK, PENDING, NOT_READY, NO_TARGET, IO | Yes | In | W |

For the DOS/9x v2 binding, the speed captured by the provider at target
open governs all three transfer forms regardless of the per-call
speed argument to wh_i2c_xfer.

### HID

| Hook | C89 signature | Decisions | Results | May block | Direction | Callers |
|---|---|---|---|---|---|---|
| `wh_emit_pointer` | `wh_s32 wh_emit_pointer(wh_u32 sink, wh_u32 now, wh_u8 absolute, wh_s32 x, wh_s32 y, wh_s32 wheel, wh_s32 pan, wh_u8 buttons);` | D-PS-01, D-PS-47, D-PTP-30, D-HID-12, D-X-01, D-X-03, D-X-07, D-X-08, D-X-09, D-X-11 | OK, FULL, DENIED, NO_TARGET | No | Out | H |
| `wh_emit_key` | `wh_s32 wh_emit_key(wh_u32 sink, wh_u32 now, wh_u16 scan, wh_u8 prefix, wh_u8 make);` | D-HID-16, D-HID-17, D-HID-18, D-X-07, D-X-08, D-X-09, D-X-11 | OK, FULL, DENIED, NO_TARGET | No | Out | T |
| `wh_emit_touch` | `wh_s32 wh_emit_touch(wh_u32 sink, wh_u32 now, const wh_u8 *events, wh_u16 size, wh_u8 count);` | D-HID-18, D-X-07, D-X-09 | OK, FULL, DENIED, NO_TARGET, INVALID | No | Out | T |
| `wh_hid_load_touch_config` | `wh_s32 wh_hid_load_touch_config(wh_u32 host, wh_u32 instance, wh_s32 *values, wh_u16 count);` | D-HID-18, D-X-09 | OK, ABSENT, INVALID, DENIED | Yes | Out | A |
| `wh_hid_publish_roles` | `wh_s32 wh_hid_publish_roles(wh_u32 host, wh_u32 instance, wh_u32 roles, wh_u8 buttons, wh_u32 *sink);` | D-I2C-14, D-HID-15, D-HID-19, D-X-07, D-X-08, D-X-09 | OK, NO_MEMORY, DENIED, UNSUPPORTED, INVALID | Yes | Out | A |
| `wh_hid_release_input` | `wh_s32 wh_hid_release_input(wh_u32 sink, wh_u32 now, wh_u8 reason);` | D-I2C-19, D-I2C-23, D-HID-19, D-X-07, D-X-08, D-X-09 | OK, PENDING, FULL, NO_TARGET | No | Out | T |
| `wh_hid_key_policy` | `wh_s32 wh_hid_key_policy(wh_u32 host, wh_u8 *owner, wh_u16 *delay_ms, wh_u16 *period_ms);` | D-HID-15, D-HID-17, D-X-08 | OK, ABSENT, DENIED, INVALID | Yes | Out | A |
| `wh_hid_led_report` | `wh_s32 wh_hid_led_report(wh_u32 sink, wh_u8 report_id, const wh_u8 *bytes, wh_u16 size);` | D-HID-17, D-I2C-15, D-X-08 | OK, PENDING, NOT_READY, NACK, TIMEOUT, NO_TARGET, UNSUPPORTED, IO | Yes | Out | W |
| `wh_hid_attach` | `wh_s32 wh_hid_attach(wh_u32 instance, const wh_u8 *descriptor, wh_u16 size);` | D-I2C-14, D-HID-15, D-HID-18, D-HID-19, D-X-07, D-X-09 | OK, INVALID, UNSUPPORTED, NO_MEMORY, DENIED | Yes | In | A |
| `wh_hid_feed` | `wh_s32 wh_hid_feed(wh_u32 instance, wh_u32 now, const wh_u8 *report, wh_u16 size);` | D-HID-12, D-HID-16, D-HID-18, D-HID-19, D-X-07, D-X-08, D-X-09 | OK, INVALID, IDLE, FULL, NO_TARGET | No | In | T |
| `wh_hid_serial_feed` | `wh_s32 wh_hid_serial_feed(wh_u32 instance, wh_u32 now, const wh_u8 *bytes, wh_u16 size);` | D-X-09 | OK, IDLE, INVALID, FULL, NO_TARGET | No | In | T |
| `wh_hid_build_descriptor` | `wh_s32 wh_hid_build_descriptor(wh_u32 instance, wh_u8 *bytes, wh_u16 cap, wh_u16 *used);` | D-X-09 | OK, INVALID, FULL | No | In | A |
| `wh_hid_tick` | `wh_s32 wh_hid_tick(wh_u32 instance, wh_u32 now);` | D-HID-17, D-HID-18, D-X-08, D-X-09 | OK, IDLE, FULL, NO_TARGET | No | In | T |
| `wh_hid_led_update` | `wh_s32 wh_hid_led_update(wh_u32 instance, wh_u8 mask);` | D-HID-17, D-I2C-15, D-X-08 | OK, PENDING, NO_TARGET | No | In | T |
| `wh_hid_led_service` | `wh_s32 wh_hid_led_service(wh_u32 instance, wh_u32 now);` | D-HID-17, D-I2C-15, D-X-08 | OK, IDLE, PENDING, NOT_READY, UNSUPPORTED, NO_TARGET, IO | Yes | In | W |
| `wh_hid_detach` | `wh_s32 wh_hid_detach(wh_u32 instance, wh_u32 now, wh_u8 reason);` | D-HID-19, D-I2C-19, D-X-07, D-X-08, D-X-09 | OK, PENDING, IO | Yes | In | W |

### Platform/common

| Hook | C89 signature | Decisions | Results | May block | Direction | Callers |
|---|---|---|---|---|---|---|
| `wh_now_ms` | `wh_u32 wh_now_ms(wh_u32 host);` | D-PS-45, D-PTP-14, D-PTP-31, D-SMB-10, D-SMB-17, D-I2C-21, D-X-01, D-X-11 | Clock | No | Out | Q |
| `wh_stall_us` | `wh_s32 wh_stall_us(wh_u32 host, wh_u16 us);` | D-PS-23, D-PS-53, D-SMB-17, D-X-02, D-X-04, D-X-11 | OK, INVALID | No | Out | Z |
| `wh_wait_ms` | `wh_s32 wh_wait_ms(wh_u32 host, wh_u16 ms);` | D-SMB-17, D-I2C-08, D-X-04, D-X-11 | OK, INVALID | Yes | Out | W |
| `wh_request_work` | `wh_s32 wh_request_work(wh_u32 host, wh_u32 instance, wh_u8 subject, wh_u32 deadline);` | D-PS-54, D-PTP-31, D-SMB-16, D-SMB-17, D-I2C-21, D-HID-17, D-X-02, D-X-05, D-X-06, D-X-07, D-X-08, D-X-11 | OK, NO_TARGET, FULL | No | Out | J |
| `wh_work_due` | `wh_s32 wh_work_due(wh_u32 host, wh_u32 instance, wh_u8 subject, wh_u32 now);` | D-PS-54, D-PTP-31, D-SMB-16, D-SMB-17, D-I2C-21, D-HID-17, D-X-08, D-X-11 | OK, IDLE, NO_TARGET | Yes | In | K |
| `wh_alloc_zero` | `wh_s32 wh_alloc_zero(wh_u32 host, wh_u32 bytes, wh_u8 **block);` | D-PS-01, D-PTP-01, D-SMB-36, D-I2C-04, D-I2C-14, D-HID-19, D-X-04, D-X-05, D-X-06, D-X-07, D-X-08, D-X-09, D-X-11 | OK, NO_MEMORY, INVALID | Yes | Out | A |
| `wh_free` | `wh_s32 wh_free(wh_u32 host, wh_u8 *block);` | D-PS-01, D-PTP-01, D-SMB-36, D-I2C-23, D-HID-19, D-X-04, D-X-05, D-X-06, D-X-07, D-X-08, D-X-09, D-X-11 | OK | Yes | Out | W |
| `wh_setting` | `wh_s32 wh_setting(wh_u32 host, wh_u16 id, wh_s32 *value);` | D-PS-43, D-PTP-15, D-SMB-40, D-I2C-25, D-HID-18, D-X-01, D-X-05, D-X-08, D-X-09, D-X-11 | OK, ABSENT, INVALID, DENIED | Yes | Out | A |
| `wh_diag` | `wh_s32 wh_diag(wh_u32 instance, wh_u16 event_id, wh_u32 status, wh_u32 count);` | D-PS-56, D-PS-57, D-PTP-32, D-SMB-44, D-I2C-26, D-X-03, D-X-10, D-X-11, D-X-12 | OK, FULL | No | Out | H |
| `wh_aux_evidence` | `wh_s32 wh_aux_evidence(wh_u32 instance, wh_u16 event_id, const wh_u8 *bytes, wh_u16 size);` | D-PS-57, D-SMB-44, D-X-10, D-X-11, D-X-12 | OK, FULL, DENIED, UNSUPPORTED | No | Out | H |

## Hook semantics

- PS/2 claim/release controls IRQ12, BIOS coexistence or i8042prt
  ownership. A transaction separately excludes live RX for command
  replies. Begin snapshots controller state and applies AD/A7/CCB
  operations only where the adapter owns those registers. End takes a
  commit or rollback disposition. A failed checked close retains the
  transaction until rollback restores or retires it. Keyboard and
  foreign bytes remain in adapter storage. read_aux reads an atomic
  status/data observation and returns only a source-qualified AUX
  byte. preserve_foreign_input replays or forwards staged foreign input
  within host ownership. ps2_send returns OK only on a qualified ACK.
  ps2_read checks for a source-qualified reply in one bounded step.
  It returns IDLE if no byte is ready before the absolute deadline
  and TIMEOUT if the deadline expires without a reply. D-SMB-45
  uses 100 ms for each E9 response byte, with a separate deadline
  per byte. ps2_probe preserves the transaction and probe state on
  PENDING. Resume on ps2_feed or ps2_tick, handing off to a permitted
  class B context if the next step needs it. Keep each retry bounded.
- choose_companion returns a granted route or refusal. quiesce_route
  closes input admission and settles output before switching owners.
  poll_rate returns the adapter's sampling and device-rate parameters
  without changing the negotiated mode. The core requests the actual
  command through the transaction seam. schedule_rx is the PS/2
  wrapper for request_work. reset_notice records host reset or
  rearm evidence and invalidates stale framing without scheduling
  from DIRQL.
- emit_contacts and smb_input_frame carry complete stable-ID frames,
  signed down-positive axes, actual and located counts, separate
  clickpad press and full physical buttons, including an empty lift.
  Geometry carries ranges, physical size and device capabilities.
  The adapter can forward to ptp_frame with a prebound engine.
  smb_input_stick carries independent motion and buttons; the
  adapter merges its physical sources at the output seam. The engine
  delivers pointer changes synchronously or stages them in order.
  pinch_route distinguishes modifier and agent routes. deliver_zoom
  carries zoom or release intent. Modifier delivery owns the accepted
  make, wheel and break ordering, retries a declined break and
  reports a pending release through ptp_adapter_busy even on route
  loss. An agent route receives zoom without synthetic key state.
- SMBus enumerates only offered owners. Claim and policy hooks run
  before any PCI write or register access. A stale foreign owner can
  be overridden only when the adapter's policy explicitly authorizes it. probe_i801_resources returns
  the assigned base and permission to change mode. PCI access uses
  BDF and width 1, 2 or 4 with checked offsets; reject all-ones reads
  where identity or decode is required. The adapter authorizes even
  the companion LPC config reads for IMC detection. Core interprets
  AMD PM decode, selector and IMC detection using the authorized
  config/PM primitives. The adapter maps the aperture, serializes
  each indexed address/data pair and mediates can-change-decode
  permission. Core drives PM/IMC protocol and FCH semaphore
  ordering. release_windows hands claims back to the platform claim code
  in reverse acquisition order via smb_release_window (0012 section 6).
  restore_pci_decode owns
  OS power/assignment, with core revalidation of identity, base and
  decode before further register I/O. After surprise removal,
  quiesce_reason permits abandon and input release only; orderly
  drain requires a live claim.
- smb_block is the logical pad-to-controller transaction seam.
  The returned used count reflects the wire count on completed reads,
  even when the caller's capacity requires a truncated copy. Preserve
  NACK precedence over combined terminal error flags. The built-in
  register backend uses shared incremental
  start/step/collect code with the claimed accessors. A synchronous
  startup driver runs only at worker/task level. Host Notify returns
  an address only after sampling and acknowledging an authorized
  pending notify. ID snapshots carry complete fixed-size eight-byte
  IDs; refresh is explicit. smb_ps2_prepare grants the transaction
  used by ps2_send/ps2_read; smb_ps2_commit commits the handover.
  The give-back and return_to_ps2 requests share smb_return_to_ps2.
  handoff_state reports peer presence, grant, restart readiness or
  pending relinquish, with a generation for retry. schedule_poll is
  the SMBus wrapper for request_work. wait_us maps to bounded
  wh_stall_us; longer delays use deadlines or wh_wait_ms on a
  schedulable path.
- I2C candidate provenance and completeness gate fallback. Referenced
  candidates resolve to provider-authorized targets, which remain
  valid through transfers and notification rundown. Keep provider
  references, registration and callback replay in the adapter. Prepare
  and unprepare cover only the authorized power/reset transitions,
  reporting completed transitions for precise unwind. Use gpio for
  interrupt/HAS_RESET/reset operations and eval for firmware methods.
  For I2C tick service, the only GPIO operation allowed is a provider
  sample proven nonblocking in that context. Firmware and removal
  drain use task/worker or foreground; tick service can take only
  bounded nonblocking provider steps, otherwise it posts deferred
  work. read_input_step uses i2c_poll with START/COLLECT, and drain
  uses its DRAIN operation in class W. release_target uses i2c_close.
  Close admission before rundown, preserve same-address wake versus
  stale sleep ordering and never transfer after revoke. schedule_service
  is the I2C wrapper for request_work. Report refusal, health and
  retry facts through wh_diag.
- HID emits independent signed wheel/pan and an explicit absolute
  flag with 0..65535 absolute axes and a five-button snapshot. Key
  records carry explicit prefix and make/break state. emit_touch is
  the emit_touch_batch operation, delivering ordered typed touch
  events after the adapter releases any engine-state lock used to
  build the batch. An output may stage ordered records while
  serialized; external callbacks run at permitted context after
  releasing incompatible locks. A FULL return requires reconciliation
  of held output so releases cannot vanish. HID role publication and
  release preserve child lifetime and per-device held state. LED
  intent and completion are separate; retain the desired LED state
  until delivery succeeds or the route is retired. For I2C LED
  delivery on DOS/9x, native -2 and -3 or identified revocation map to
  NOT_READY under the I2C result rules above. The I2C binding owns LED
  retries and reissues a report only when the no-byte-issued flag is
  set or device-specific recovery establishes replay safety.
- wh_setting is the generic validated setting reader. Subject config
  loaders adapt it at attach, including SMBus read_settings via
  smb_probe_policy and wh_setting. wh_diag covers diagnostic_event,
  pad_diagnostic and publish_i2c_fact with fixed event IDs, audited
  status/count fields and nonblocking staging. Format and publish at
  the adapter edge. No key-bearing payloads or unclassified bytes.
  wh_aux_evidence is a distinct opt-in, bounded path for proven
  pointing data under the existing diagnostic rules, never for
  CCB candidates, keyboard or unknown-source traffic.

## Execution-context table for core entries

Use the serialized context in each cell. A dash means the entry has no
caller in that adapter. Blocking steps in work_due are dispatched only
in the context of the corresponding service row. NT legacy and WDM
may dispatch nonblocking HID input deadline steps at DISPATCH. PS/2
feed and tick resume pending probes in class B context or hand them
off to that context.

| Core entry | NT legacy | NT filter | NT WDM | VxD | DOS32 |
|---|---|---|---|---|---|
| `wh_ps2_reset_notice` | DIRQL ISR, DISPATCH DPC or PASSIVE | DIRQL filter callback, DISPATCH DPC or PASSIVE | - | Hardware ISR or event/task | IRQ12, tick or foreground |
| `wh_ps2_feed` | DIRQL ISR or DISPATCH DPC/poll | DIRQL filter callback or DISPATCH DPC | - | Hardware ISR or bounded poll | IRQ12 or bounded serialized poll |
| `wh_ps2_init` | PASSIVE attach | PASSIVE attach | - | Attach task/event | Foreground attach |
| `wh_ps2_probe` | Bounded step at PASSIVE or owning synchronized DIRQL | Bounded step at PASSIVE or synchronized DIRQL through i8042prt | - | Bounded step in serialized task/event or hardware ISR | Bounded step in serialized foreground or IRQ12 |
| `wh_ps2_tick` | DISPATCH or lower | DISPATCH or lower | - | Tick or event/task | Tick or INT 33h |
| `wh_ps2_stop` | PASSIVE | PASSIVE | - | Task/event | Foreground |
| `wh_ptp_init` | PASSIVE attach | PASSIVE attach | PASSIVE attach | Attach task/event | Foreground attach |
| `wh_ptp_frame` | DISPATCH/DIRQL PS/2 or lower | DISPATCH/DIRQL PS/2 or lower | DISPATCH or lower | Hardware ISR or event/task | IRQ12, tick or INT 33h |
| `wh_ptp_relative` | DISPATCH/DIRQL PS/2 or lower | DISPATCH/DIRQL PS/2 or lower | DISPATCH or lower | Hardware ISR or event/task | IRQ12, tick or INT 33h |
| `wh_ptp_tick` | DISPATCH/DIRQL PS/2 or lower | DISPATCH/DIRQL PS/2 or lower | DISPATCH or lower | Hardware ISR or event/task | IRQ12, tick or INT 33h |
| `wh_ptp_busy` | DISPATCH/DIRQL PS/2 or lower | DISPATCH/DIRQL PS/2 or lower | DISPATCH or lower | Hardware ISR or event/task | IRQ12, tick or INT 33h |
| `wh_ptp_cancel_tap` | DISPATCH/DIRQL PS/2 or lower | DISPATCH/DIRQL PS/2 or lower | DISPATCH or lower | Hardware ISR or event/task | IRQ12, tick or INT 33h |
| `wh_ptp_buttons` | DISPATCH/DIRQL PS/2 or lower | DISPATCH/DIRQL PS/2 or lower | DISPATCH or lower | Hardware ISR or event/task | IRQ12, tick or INT 33h |
| `wh_ptp_reset` | DISPATCH/DIRQL PS/2 or lower | DISPATCH/DIRQL PS/2 or lower | DISPATCH or lower | Hardware ISR or event/task | IRQ12, tick or INT 33h |
| `wh_smb_start` | PASSIVE | - | PASSIVE | Task/event | - |
| `wh_smb_service` | PASSIVE | - | PASSIVE | Serialized tick/event/task | - |
| `wh_smb_quiesce` | PASSIVE | - | PASSIVE | Task/event | - |
| `wh_smb_resume` | PASSIVE | - | PASSIVE | Task/event | - |
| `wh_i2c_start` | PASSIVE | - | PASSIVE | Task/event | Foreground |
| `wh_i2c_service` | PASSIVE | - | PASSIVE | Task/event or nonblocking tick | Foreground or nonblocking tick |
| `wh_i2c_quiesce` | PASSIVE | - | PASSIVE | Task/event | Foreground |
| `wh_i2c_resume` | PASSIVE | - | PASSIVE | Task/event | Foreground |
| `wh_hid_attach` | PASSIVE attach | - | PASSIVE attach | Attach task/event | Foreground attach |
| `wh_hid_feed` | DISPATCH or lower | - | DISPATCH or lower | Tick/event/task | Tick, INT 33h or foreground |
| `wh_hid_serial_feed` | DISPATCH or lower | - | DISPATCH or lower | Tick/event/task | Tick, INT 33h or foreground |
| `wh_hid_build_descriptor` | PASSIVE setup | - | PASSIVE setup | Task/event setup | Foreground setup |
| `wh_hid_tick` | DISPATCH or lower | - | DISPATCH or lower | Tick/event/task | Tick, INT 33h or foreground |
| `wh_hid_led_update` | DISPATCH or lower | - | DISPATCH or lower | Tick/event/task | Tick, INT 33h or foreground |
| `wh_hid_led_service` | PASSIVE | - | PASSIVE | Task/event | Foreground |
| `wh_hid_detach` | PASSIVE | - | PASSIVE | Task/event | Foreground |
| `wh_work_due` | PASSIVE worker or nonblocking DISPATCH | PASSIVE worker or nonblocking DISPATCH | PASSIVE worker or nonblocking DISPATCH | Task/event or nonblocking tick | Foreground or nonblocking tick/INT 33h |

## Checks for task 8.30

- Compile the declarations with the C89 width checks in 0012e. Verify
  that adapter calls and entries agree with the signature and context
  tables and that each shipping link has one provider per core external.
- Fixture the native result conversions, borrowed buffer bounds, target
  reference and adapter-private staging retention through drain, and no
  access after withdrawal. Reuse the Poll START buffer immediately after
  return, including on PENDING, and use a separate COLLECT buffer.
  Inject distinct PS/2, PTP, SMBus, I2C and HID deadlines, including two
  instances of one subject. Cancel or rearm one slot while the others
  are due and assert the individual wakeups across clock wrap.
- Exercise the filter's DIRQL path and DOS/VxD hardware interrupt paths
  with doubles that detect forbidden clock, allocation, timer, firmware
  and blocking calls. Measure the DOS32 IRQ12 stack and check NT and
  VxD code/data placement in the actual image maps.

## Counts and decision index

| Subject | Core calls adapter | Adapter calls core | Total |
|---|---:|---:|---:|
| PS/2 | 15 | 6 | 21 |
| Engine | 4 | 8 | 12 |
| SMBus | 30 | 4 | 34 |
| I2C | 15 | 4 | 19 |
| HID | 8 | 8 | 16 |
| Platform/common | 9 | 1 | 10 |
| Total | 81 | 31 | 112 |

The index covers 52 decisions explicitly marked HOOK and 36
additional decisions with adapter dependencies, for 88 unique decision IDs.
Each named hook or core entry is counted once. Aliases and provider table
operations described in prose do not add to the total.

| Decision | Hooks and entries |
|---|---|
| D-PS-01 | `wh_ps2_bind_engine`, `wh_ps2_init`, `wh_ps2_probe`, `wh_ps2_feed`, `wh_ps2_tick`, `wh_ptp_init`, `wh_emit_pointer`, `wh_alloc_zero`, `wh_free` |
| D-PS-02 | `wh_ps2_send`, `wh_ps2_read` |
| D-PS-03 | `wh_ps2_end_transaction`, `wh_ps2_probe`, `wh_ps2_feed`, `wh_ps2_tick` |
| D-PS-13 | `wh_emit_contacts` |
| D-PS-22 | `wh_ps2_choose_companion` |
| D-PS-23 | `wh_ps2_read`, `wh_stall_us` |
| D-PS-43 | `wh_ps2_relative_parameters`, `wh_setting` |
| D-PS-44 | `wh_ps2_begin_transaction` |
| D-PS-45 | `wh_ps2_reset_notice`, `wh_now_ms` |
| D-PS-47 | `wh_emit_contacts`, `wh_ptp_frame`, `wh_ptp_relative`, `wh_emit_pointer` |
| D-PS-48 | `wh_ps2_begin_transaction`, `wh_ps2_send`, `wh_ps2_read` |
| D-PS-49 | `wh_ps2_choose_companion`, `wh_ps2_quiesce_route`, `wh_ps2_stop` |
| D-PS-50 | `wh_ps2_read_aux`, `wh_ps2_preserve_foreign_input`, `wh_ps2_feed` |
| D-PS-51 | `wh_ps2_send`, `wh_ps2_read`, `wh_ps2_preserve_foreign_input` |
| D-PS-52 | `wh_ps2_preserve_foreign_input` |
| D-PS-53 | `wh_ps2_begin_transaction`, `wh_ps2_end_transaction`, `wh_ps2_probe`, `wh_ps2_feed`, `wh_ps2_tick`, `wh_ps2_stop`, `wh_stall_us` |
| D-PS-54 | `wh_ps2_schedule_rx`, `wh_ps2_poll_rate`, `wh_ps2_feed`, `wh_ps2_tick`, `wh_request_work`, `wh_work_due` |
| D-PS-55 | `wh_ps2_claim_aux`, `wh_ps2_release_aux`, `wh_ps2_reset_notice`, `wh_ps2_feed`, `wh_ps2_init`, `wh_ps2_probe`, `wh_ps2_tick`, `wh_ps2_stop` |
| D-PS-56 | `wh_diag` |
| D-PS-57 | `wh_diag`, `wh_aux_evidence` |
| D-PTP-01 | `wh_ps2_bind_engine`, `wh_ptp_init`, `wh_alloc_zero`, `wh_free` |
| D-PTP-12 | `wh_emit_contacts`, `wh_ptp_frame` |
| D-PTP-13 | `wh_emit_contacts` |
| D-PTP-14 | `wh_now_ms` |
| D-PTP-15 | `wh_ptp_read_pad_config`, `wh_ptp_init`, `wh_setting` |
| D-PTP-26 | `wh_ptp_pinch_route`, `wh_ptp_deliver_zoom`, `wh_ptp_adapter_busy`, `wh_ptp_tick`, `wh_ptp_busy`, `wh_ptp_reset` |
| D-PTP-29 | `wh_ptp_relative`, `wh_ptp_cancel_tap`, `wh_ptp_buttons`, `wh_ptp_reset` |
| D-PTP-30 | `wh_emit_pointer` |
| D-PTP-31 | `wh_ptp_adapter_busy`, `wh_ptp_frame`, `wh_ptp_tick`, `wh_ptp_busy`, `wh_ptp_reset`, `wh_now_ms`, `wh_request_work`, `wh_work_due` |
| D-PTP-32 | `wh_diag` |
| D-PTP-34 | `wh_emit_contacts`, `wh_ptp_frame`, `wh_ptp_relative`, `wh_smb_input_frame`, `wh_smb_input_stick` |
| D-SMB-01 | `wh_smb_enumerate_owned` |
| D-SMB-02 | `wh_smb_probe_i801_resources`, `wh_smb_claim_window`, `wh_smb_pci_read`, `wh_smb_pci_write`, `wh_smb_start` |
| D-SMB-03 | `wh_smb_enumerate_owned`, `wh_smb_claim_window`, `wh_smb_release_window`, `wh_smb_pci_read`, `wh_smb_pci_write`, `wh_smb_read8`, `wh_smb_write8`, `wh_smb_start` |
| D-SMB-05 | `wh_smb_claim_window`, `wh_smb_pci_read`, `wh_smb_claim_pm`, `wh_smb_pm_read8`, `wh_smb_pm_write8`, `wh_smb_claim_imc`, `wh_smb_imc_read8`, `wh_smb_imc_write8` |
| D-SMB-06 | `wh_smb_claim_window`, `wh_smb_release_window`, `wh_smb_claim_pm`, `wh_smb_pm_read8`, `wh_smb_pm_write8`, `wh_smb_claim_imc`, `wh_smb_imc_read8`, `wh_smb_imc_write8`, `wh_smb_read8`, `wh_smb_write8` |
| D-SMB-07 | `wh_smb_quiesce_reason`, `wh_smb_input_release`, `wh_smb_quiesce` |
| D-SMB-08 | `wh_smb_pci_read`, `wh_smb_pci_write`, `wh_smb_restore_pci_decode`, `wh_smb_resume` |
| D-SMB-09 | `wh_smb_claim_window`, `wh_smb_release_window`, `wh_smb_pci_read`, `wh_smb_claim_pm`, `wh_smb_pm_read8`, `wh_smb_pm_write8`, `wh_smb_claim_imc`, `wh_smb_read8`, `wh_smb_write8`, `wh_smb_restore_pci_decode`, `wh_smb_resume` |
| D-SMB-10 | `wh_smb_probe_policy`, `wh_now_ms` |
| D-SMB-13 | `wh_smb_block` |
| D-SMB-15 | `wh_smb_pm_read8`, `wh_smb_pm_write8`, `wh_smb_imc_read8`, `wh_smb_imc_write8` |
| D-SMB-16 | `wh_smb_read_host_notify`, `wh_smb_schedule_poll`, `wh_smb_service`, `wh_request_work`, `wh_work_due` |
| D-SMB-17 | `wh_smb_block`, `wh_smb_schedule_poll`, `wh_smb_service`, `wh_now_ms`, `wh_stall_us`, `wh_wait_ms`, `wh_request_work`, `wh_work_due` |
| D-SMB-18 | `wh_smb_schedule_poll`, `wh_smb_return_to_ps2` |
| D-SMB-35 | `wh_emit_contacts`, `wh_ptp_relative`, `wh_smb_input_attach`, `wh_smb_input_frame`, `wh_smb_input_stick`, `wh_smb_input_tick`, `wh_smb_input_release`, `wh_smb_start`, `wh_smb_service`, `wh_smb_quiesce` |
| D-SMB-36 | `wh_smb_input_attach`, `wh_smb_input_release`, `wh_alloc_zero`, `wh_free` |
| D-SMB-37 | `wh_ps2_quiesce_route`, `wh_ps2_send`, `wh_ps2_read`, `wh_smb_ps2_prepare`, `wh_smb_ps2_commit`, `wh_smb_return_to_ps2`, `wh_smb_start` |
| D-SMB-40 | `wh_ps2_choose_companion`, `wh_smb_probe_policy`, `wh_smb_start`, `wh_setting` |
| D-SMB-41 | `wh_ps2_quiesce_route`, `wh_smb_ps2_prepare`, `wh_smb_ps2_commit`, `wh_smb_return_to_ps2`, `wh_smb_handoff_state`, `wh_smb_service`, `wh_smb_quiesce`, `wh_smb_resume` |
| D-SMB-42 | `wh_smb_get_ps2_ids` |
| D-SMB-43 | `wh_smb_get_ps2_ids` |
| D-SMB-44 | `wh_diag`, `wh_aux_evidence` |
| D-SMB-45 | `wh_ps2_read`, `wh_ps2_feed`, `wh_ps2_tick` |
| D-I2C-01 | `wh_i2c_enumerate_candidates`, `wh_i2c_open`, `wh_i2c_attached`, `wh_i2c_load_policy`, `wh_i2c_start` |
| D-I2C-04 | `wh_i2c_enumerate_candidates`, `wh_alloc_zero` |
| D-I2C-06 | `wh_i2c_enumerate_candidates`, `wh_i2c_open` |
| D-I2C-07 | `wh_i2c_gpio` |
| D-I2C-08 | `wh_i2c_prepare_target`, `wh_i2c_unprepare_target`, `wh_i2c_xfer`, `wh_i2c_gpio`, `wh_i2c_eval`, `wh_i2c_start`, `wh_wait_ms` |
| D-I2C-14 | `wh_i2c_attached`, `wh_i2c_start`, `wh_hid_publish_roles`, `wh_hid_attach`, `wh_alloc_zero` |
| D-I2C-15 | `wh_i2c_xfer`, `wh_i2c_service`, `wh_hid_led_report`, `wh_hid_led_update`, `wh_hid_led_service` |
| D-I2C-19 | `wh_hid_release_input`, `wh_hid_detach` |
| D-I2C-21 | `wh_i2c_poll`, `wh_i2c_gpio`, `wh_i2c_state`, `wh_i2c_schedule_service`, `wh_i2c_service`, `wh_now_ms`, `wh_request_work`, `wh_work_due` |
| D-I2C-23 | `wh_i2c_unprepare_target`, `wh_i2c_poll`, `wh_i2c_state`, `wh_i2c_close_admission`, `wh_i2c_close`, `wh_i2c_quiesce`, `wh_hid_release_input`, `wh_free` |
| D-I2C-24 | `wh_i2c_state`, `wh_i2c_resume_target`, `wh_i2c_resume` |
| D-I2C-25 | `wh_i2c_load_policy`, `wh_i2c_start`, `wh_setting` |
| D-I2C-26 | `wh_i2c_service`, `wh_diag` |
| D-I2C-28 | `wh_i2c_prepare_target`, `wh_i2c_unprepare_target`, `wh_i2c_eval`, `wh_i2c_close_admission`, `wh_i2c_close`, `wh_i2c_quiesce` |
| D-HID-12 | `wh_emit_pointer`, `wh_hid_feed` |
| D-HID-15 | `wh_hid_publish_roles`, `wh_hid_key_policy`, `wh_hid_attach` |
| D-HID-16 | `wh_emit_key`, `wh_hid_feed` |
| D-HID-17 | `wh_emit_key`, `wh_hid_key_policy`, `wh_hid_led_report`, `wh_hid_tick`, `wh_hid_led_update`, `wh_hid_led_service`, `wh_request_work`, `wh_work_due` |
| D-HID-18 | `wh_emit_key`, `wh_emit_touch`, `wh_hid_load_touch_config`, `wh_hid_attach`, `wh_hid_feed`, `wh_hid_tick`, `wh_setting` |
| D-HID-19 | `wh_hid_publish_roles`, `wh_hid_release_input`, `wh_hid_attach`, `wh_hid_feed`, `wh_hid_detach`, `wh_alloc_zero`, `wh_free` |
| D-X-01 | `wh_emit_contacts`, `wh_ptp_read_pad_config`, `wh_ptp_pinch_route`, `wh_ptp_deliver_zoom`, `wh_ptp_adapter_busy`, `wh_emit_pointer`, `wh_now_ms`, `wh_setting` |
| D-X-02 | `wh_ps2_begin_transaction`, `wh_ps2_end_transaction`, `wh_ps2_send`, `wh_ps2_read`, `wh_ps2_read_aux`, `wh_ps2_preserve_foreign_input`, `wh_ps2_schedule_rx`, `wh_ps2_claim_aux`, `wh_ps2_release_aux`, `wh_ps2_feed`, `wh_ps2_init`, `wh_stall_us`, `wh_request_work` |
| D-X-03 | `wh_ps2_send`, `wh_ps2_read`, `wh_emit_pointer`, `wh_diag` |
| D-X-04 | `wh_smb_probe_i801_resources`, `wh_smb_enumerate_owned`, `wh_smb_claim_window`, `wh_smb_release_window`, `wh_smb_pci_read`, `wh_smb_pci_write`, `wh_smb_claim_pm`, `wh_smb_pm_read8`, `wh_smb_pm_write8`, `wh_smb_claim_imc`, `wh_smb_imc_read8`, `wh_smb_imc_write8`, `wh_smb_read8`, `wh_smb_write8`, `wh_smb_restore_pci_decode`, `wh_smb_read_host_notify`, `wh_stall_us`, `wh_wait_ms`, `wh_alloc_zero`, `wh_free` |
| D-X-05 | `wh_smb_enumerate_owned`, `wh_smb_quiesce_reason`, `wh_smb_block`, `wh_smb_schedule_poll`, `wh_smb_input_attach`, `wh_smb_input_frame`, `wh_smb_input_stick`, `wh_smb_input_tick`, `wh_smb_input_release`, `wh_smb_ps2_prepare`, `wh_smb_ps2_commit`, `wh_smb_return_to_ps2`, `wh_smb_probe_policy`, `wh_smb_handoff_state`, `wh_smb_get_ps2_ids`, `wh_smb_start`, `wh_smb_service`, `wh_smb_quiesce`, `wh_smb_resume`, `wh_request_work`, `wh_alloc_zero`, `wh_free`, `wh_setting` |
| D-X-06 | `wh_i2c_enumerate_candidates`, `wh_i2c_open`, `wh_i2c_prepare_target`, `wh_i2c_unprepare_target`, `wh_i2c_xfer`, `wh_i2c_poll`, `wh_i2c_gpio`, `wh_i2c_eval`, `wh_i2c_state`, `wh_i2c_attached`, `wh_i2c_close_admission`, `wh_i2c_close`, `wh_i2c_resume_target`, `wh_i2c_load_policy`, `wh_i2c_schedule_service`, `wh_i2c_start`, `wh_i2c_service`, `wh_i2c_quiesce`, `wh_i2c_resume`, `wh_request_work`, `wh_alloc_zero`, `wh_free` |
| D-X-07 | `wh_i2c_enumerate_candidates`, `wh_i2c_open`, `wh_i2c_prepare_target`, `wh_i2c_unprepare_target`, `wh_i2c_xfer`, `wh_i2c_poll`, `wh_i2c_gpio`, `wh_i2c_eval`, `wh_i2c_state`, `wh_i2c_attached`, `wh_i2c_close_admission`, `wh_i2c_close`, `wh_i2c_resume_target`, `wh_i2c_load_policy`, `wh_i2c_schedule_service`, `wh_i2c_start`, `wh_i2c_service`, `wh_i2c_quiesce`, `wh_i2c_resume`, `wh_emit_pointer`, `wh_emit_key`, `wh_emit_touch`, `wh_hid_publish_roles`, `wh_hid_release_input`, `wh_hid_attach`, `wh_hid_feed`, `wh_hid_detach`, `wh_request_work`, `wh_alloc_zero`, `wh_free` |
| D-X-08 | `wh_emit_pointer`, `wh_emit_key`, `wh_hid_publish_roles`, `wh_hid_release_input`, `wh_hid_key_policy`, `wh_hid_led_report`, `wh_hid_feed`, `wh_hid_tick`, `wh_hid_led_update`, `wh_hid_led_service`, `wh_hid_detach`, `wh_request_work`, `wh_work_due`, `wh_alloc_zero`, `wh_free`, `wh_setting` |
| D-X-09 | `wh_emit_pointer`, `wh_emit_key`, `wh_emit_touch`, `wh_hid_load_touch_config`, `wh_hid_publish_roles`, `wh_hid_release_input`, `wh_hid_attach`, `wh_hid_feed`, `wh_hid_serial_feed`, `wh_hid_build_descriptor`, `wh_hid_tick`, `wh_hid_detach`, `wh_alloc_zero`, `wh_free`, `wh_setting` |
| D-X-10 | `wh_diag`, `wh_aux_evidence` |
| D-X-11 | `wh_smb_read8`, `wh_smb_write8`, `wh_smb_block`, `wh_i2c_open`, `wh_i2c_xfer`, `wh_i2c_poll`, `wh_i2c_gpio`, `wh_i2c_eval`, `wh_i2c_state`, `wh_i2c_attached`, `wh_i2c_close`, `wh_emit_pointer`, `wh_emit_key`, `wh_now_ms`, `wh_stall_us`, `wh_wait_ms`, `wh_request_work`, `wh_work_due`, `wh_alloc_zero`, `wh_free`, `wh_setting`, `wh_diag`, `wh_aux_evidence` |
| D-X-12 | `wh_diag`, `wh_aux_evidence` |
| D-X-23 | `wh_i2c_enumerate_candidates`, `wh_i2c_open`, `wh_i2c_prepare_target`, `wh_i2c_unprepare_target`, `wh_i2c_xfer`, `wh_i2c_poll`, `wh_i2c_gpio`, `wh_i2c_eval`, `wh_i2c_state`, `wh_i2c_attached`, `wh_i2c_close_admission`, `wh_i2c_close`, `wh_i2c_resume_target`, `wh_i2c_load_policy`, `wh_i2c_schedule_service`, `wh_i2c_start`, `wh_i2c_service`, `wh_i2c_quiesce`, `wh_i2c_resume` |
| D-X-24 | `wh_smb_probe_i801_resources`, `wh_smb_enumerate_owned`, `wh_smb_claim_window`, `wh_smb_release_window`, `wh_smb_pci_read`, `wh_smb_pci_write`, `wh_smb_claim_pm`, `wh_smb_pm_read8`, `wh_smb_pm_write8`, `wh_smb_claim_imc`, `wh_smb_imc_read8`, `wh_smb_imc_write8`, `wh_smb_read8`, `wh_smb_write8`, `wh_smb_restore_pci_decode`, `wh_smb_read_host_notify`, `wh_smb_block` |
