# RDCHID.386 I2C host verification

## Admission and context

The host drove the V86 lookup, function 20h probe, version service and
bus table through Init_Complete and the system-VM event. With PLAT
absent there was no platform service call. A failed function 20h
probe prevented the version call. An INPUT or INTREE_I2C word,
version 0122h, VALID clear and BUS clear each gave its expected refusal. The table fixture accepted 44, 76, 84 and 92 bytes. The short
table, wrong version and missing required entry made no connect call.
A table published on the hundredth attempt connected. A table still
pending at that attempt exhausted the retry budget.

With either setting of S4_PER_VM_DELIVERY, a timeout fired in a DOS
box queued an event for the system VM without touching the fake bus.
The event resumed transfers in the system VM. The bus fixture checked
event entry separately from the current VM and checked each forwarded
entry against the poll event or the two final-exit messages. Each
attempted bus operation at hardware-interrupt callback depth returned
its neutral result with the provider call counter unchanged.

## Callback and teardown

PM function 0 cleared the I2C capability after stop or after both
event allocation and timer rearm failed. Failure at initial admission
left no event, timer or provider call. Failure during no-consumer
polling or PM registration closed service. Repeated idle entries
retried allocation and a rearmed timer queued the event that released
the live reference without a later PM call. PM function 1
registered I2C-only with either per-VM setting. With INPUT set it
refused registration and PM function 4 reported the PS/2 port owned.
Function 4 also checked pending registration, ordinary I2C-only,
and I2C-only after the saved-AUX retries ran out.

Registering the same selector kept the queued packets. Unregistration
released delivered buttons and re-registration recovered a held level
without an intervening report. The qualified PS/2-to-SMBus handover
kept the I2C press and release with their motion. I2C stop kept the
queued AUX press and release with their motion and released the I2C
button at the boundary. Failed AUX give-back was followed by a
successful restoration and one route notification both during I2C
service and on I2C stop.

The Win16 assembly fixture runs the production MouseCallback,
BIOS branch of Irq12, BiosCallback, BIOS route enable and Disable. It
checks both report orders and Disable with both sources held. The
fixture records the hardware teardown order with a VxD entry and with
the direct PS/2 reset. The direct IRQ 12 branch requires privileged
8042 I/O and is outside the fixture.

| Win16 DOS mouse fixture | Host reading |
|---|---|
| Driver version 6.0 or later | The BIOS route probes with INT 33h function 24h at enable. Function 20h restarts the driver once as the last hardware step of Disable, after BIOS reporting and its callback are cleared and after VxD function 2 or the 8042 reset. |
| Driver version 5, function 24h absent, or version query failed | Disable issues one AX=0000h reset at the same point. |
| Null vector or IRET entry | Disable issues no INT 33h call. |
| Inactive BIOS route | No DOS vector query at enable. Disable issues no BIOS teardown or INT 33h call. |

The fixture covers direct INT 33h in real mode and its DPMI equivalent
in protected mode. A second Disable is inert. Moving the DOS restart
ahead of the VxD unregister or 8042 reset fails the order assertion.

Sys_VM_Terminate closed admission and left pending I2C teardown
eligible for a poll event or final exit. System_Exit and
Sys_Critical_Exit released the client and canceled wakeups without
calling a retired selector. A synthetic foreign-VM final exit
exercised provider retirement after client exit.

The notice fixture checked hardware-free detach followed by owner
ID reuse, suspend and resume, shutdown inside a transfer, queue
overflow with live image and owner references, and attach enqueued
from inside detach. The last case checked the resulting callback
order and reference counts. The hardware-depth and terminate
cancellation mutations ran as distinct cases.

## Replay against platform F

Six scenarios matched the ordered frozen I2C client stream and the
PM reducer expectations on a common 1 ms clock. The set included
wheel and pan, pen, precision pad, report IDs, a mixed touch and mouse
collection, and a touch screen. The frozen shared-pointer PM schedule
also matched, with HID reports through the parser and decoded PS/2
motion at the AUX delivery boundary. Separate reducer expectations
checked both signed relative clamps, unsigned absolute wrap on both
axes, and the order of press and release within one tick. Decision
D-0018-386-1 records the deliberate
difference. RDCHID.386 delivers one callback per client sample and the
consumer applies deltas in order. Platform F accumulated all samples
between two drains, clamped the relative sum to +/-32767 and let an
absolute sample win the tick. For individually representable relative
samples, the relative-only sums agree unless the sum crosses the clamp. The boundary schedule verifies two X=20000
callbacks in one tick and relative then absolute callbacks in one
tick. The output labels both differences from the F projection.
Platform F PM captures for the six I2C scenarios are unavailable.
Record 0012 traces cover asynchronous PS/2 and SMBus separately.

The production arena exhausted at a full allocation, balanced live
client allocations on stop, tolerated a second stop, preserved an
outstanding allocation on restart, and reused the arena after the
last free. The production client slept on inline suspend and orderly
detach while the provider was STOPPING. Revoked, foreign-VM and nested
detach issued no sleep. Closing from within a live read fenced its
completion. A nested final exit retained the image and owner references
until the production client unwound and released both.

The fixed-up RDCHID.386 file was 87,149 bytes against the 98,304-byte
disk limit. Its LE object sizes totaled 136,098 bytes. The link
fixtures rejected a size one byte over the limit, forbidden controller
symbols and objects, a touch-host object, and invalid constant/BSS
layouts.
The 386 and 9x builds, Windows host suite and WSL host suite passed.
All thirteen host mutations failed their named assertions and all three
replay mutations changed their intended PM stream.

These are host readings with a virtual clock, modeled bus and
recorded callback registers. Live VMM event scheduling, VPICD
interrupt delivery, VKD replay and the PM callback in Windows
remain unverified.
