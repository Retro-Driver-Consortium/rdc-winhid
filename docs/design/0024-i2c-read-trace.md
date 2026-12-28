# 0024. Windows 9x I2C read trace

The opt-in Step A diagnostic build observes input reads and GPIO admission
without changing the transfer schedule or the normal build. The VxD records
the raw transfer result, successful byte count and HID length header at
level 2 for devices with verified keyboard-free report descriptors. The
trace omits report payloads. A heartbeat
counts device polls and reads, while setup records the GPIO decision even
when ACPI supplies no pin.

A trace-only 1 MiB log ring and matching RDCHCF32 /log build cover 90
seconds at 100 short lines per second. The existing log control format
carries the ring. Trace packages and readings are for diagnosis only.

Build both VxD configurations and check the marker in each binary. Build
the matching client, exercise the poll fixture and check the Step A judge
with overlapping log captures.

## Poll timer gaps

At level 2 the trace adds global timer entries for zero handles, recovery
calls and outcomes, callback gaps over 100 ms, and poll queue attempts
that fail. All carry plat_ms. Callback gap entries also carry the elapsed
milliseconds and can span a deliberate stop and restart.
The timer's queue-pending record carries the maximum observed reservation
age over 100 ms in each completed one-second window. Pending age measures
from reservation until observation and includes both scheduling stages.

The Windows 98 DDK VMM.H wrapper and vxdent.asm both return the ESI
handle from Set_Global_Time_Out. The VxD treats zero as failure. On a
timer callback, the driver attempts recovery immediately if a poll is
already pending or could not be queued. If the re-arm fails and the
priority event is accepted, the timer handle stays zero until dispatch
reaches run_poll, Appy completion, or the Appy scheduling failure path.
The product has no deadline for that dispatch. A failed queue from
plat_kick can recover directly. The deferred poll can also be queued by
a later lifecycle event, and start_polling checks the handle before
publishing the active state. The key and HID retries use separate
conditional 50 ms timers for input delivery and arrival work. Neither
guarantees re-arming the poll timer at that interval. A HID arrival can
reach start_polling if it needs to start the core.

The earlier Windows 98 SE readings showed multi-second gaps in reads
and heartbeats and prompted the timer trace. Both isolated bad boots with the
timer-trace kit recorded zero failed re-arms. The bounded second re-arm attempt
from 677a9c3f and its lifecycle fixture are reverted because the
attempt addressed a failure absent from the readings. The timer trace
and its fixtures remain available.

## Finding: the poll reservation stays pending

Both Windows 98 SE emulator runs below were isolated bad boots on test machine B.
The counts and maxima come from Step A item 2 in each saved result.

| Run | arm-zero | queue-failed | entry-gap over 100 ms | queue-pending | longest_poll_pending_ms | Longest poll gap (ms) |
|---|---:|---:|---:|---:|---:|---:|
| t13_1 | 0 | 0 | 0 | 31200 | 6414 | 6435 |
| t13_3 | 0 | 0 | 0 | 30844 | 6435 | 6446 |

The pending records recur about every 10 ms while vxd_timer
(src/vxd/platvxd.c:1008) runs and re-arms. EV_POLL stays reserved for
up to about 6.4 seconds, matching the longest gaps between reads or
heartbeats. Earlier runs still stalled with Win32 sleeps in place of the
rig's 16-bit DOS waits, and with a single guest on test machine B.

queue_event_impl (src/vxd/platvxd.c:360) reserves EV_POLL and calls
vmm_priority_event with thk_dispatch_poll for the system VM.
vxd_dispatch_poll (src/vxd/platvxd.c:853) then calls SHELL_CallAtAppyTime
through shell_appy_event(thk_poll_appy, 0). vxd_poll_appy
(src/vxd/platvxd.c:838) calls run_poll(1) and clears EV_POLL after it
returns. run_poll (src/vxd/platvxd.c:793) handles pending PS/2 mouse
registration, validates owners, updates SMBus mouse state, calls
core_poll (src/dos/core/corent.c:120), and calls pnp_input_tick.
core_poll calls hid_i2c_poll at src/dos/core/corent.c:137 in RDCHID.

Commit ece72132 moved CONFIGMG work to an allowed context and added I2C
owner verification before polling. The comment at vxd_dispatch_poll
cites VMM.H for Appy time as CONFIGMG_QUICK on Windows 98 and Me and
SHELL.H for CAAFL_RING0 dispatch without GUI services. That arrangement
makes the entire poll wait for Appy time. If Appy time is blocked for
seconds, the touch pointer freezes for those seconds. A running 16-bit
program or a thread holding the Win16 mutex can block Appy time. The
pending age covers both the wait for system-VM dispatch and the wait
for Appy completion. The first readings did not time those stages separately; the stage-split
trace below does. It places the later stalls at the priority event, before
Appy time. The guest-side blocker in the bad boots is not identified.

### Stage-split trace

With RDCH_I2C_TRACE and DebugLevel 2, the priority callback measures
milliseconds from EV_POLL being queued to vxd_dispatch_poll entry. The
Appy callback measures milliseconds from the SHELL_CallAtAppyTime request
to vxd_poll_appy entry. An age over 50 ms is recorded immediately as
`i2c-trace poll event-entry <ms> <age>` or
`i2c-trace poll appy-entry <ms> <age>`.

The trace also emits `i2c-trace poll stage <ms> <max_event_age> <max_appy_age>`
once per completed one-second window with stage observations. A zero can
indicate a stage with no entries in the window. The timestamp is plat_ms
at emission. A capture can end before the current window is emitted.

Step A item 2 keeps per-capture maxima in `i2c_trace.stage` from both
entry and summary records. It compares them with the longest per-device
poll gap (reads and heartbeats) in that capture. The label is `appy` if
the Appy age covers at least half the gap and the event age is below
500 ms, then `event` if the event age covers at least half, and `unknown`
otherwise. Use an isolated stalled Windows 98 SE boot to compare the
stages before attributing the freeze to Appy. The host fixtures check
record timing, throttling and the judge. Both VxD builds check the
markers.

### Outcome

Record [0025](0025-poll-outside-critical-section.md) holds the read and
delivery outside the critical section on Windows 95, 98 and Me, with
the measurements. This record keeps only the trace.
