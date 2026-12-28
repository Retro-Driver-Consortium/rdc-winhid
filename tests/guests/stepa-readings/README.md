<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Windows 9x Step A readings

> Scope of this tree: the trace build does not write `holder` lines or
> mirror the trace to port E9, and there is no split-poll kit. The
> 98se-ctl-idle, 98se-ctl-dosbox and 98se-ctl-heavy readings, the holder
> evidence of item 2, the split-poll trace kit and the 17-pass series
> belong to the parked branch and cannot produce their evidence here.
> Record 0025 holds the findings.

PLAT 0.3.x supplies the I2C bus. RDCHID runs the I2C client over the
PLAT bus table and sends pointer input through RDCMOU.DRV. The rig name
Step A is separate from the platform Step A matrix, which uses PLAT
0.2.0.0 with its own I2C client and holds off the RDCHID bus-table client.
The host log
records three verdicts and a fourth for an upgrade. The result archive keeps
the underlying evidence. A completed run exits zero when every applicable
item passes.

1. **Pointer delivery.** The first eight button events of boot b4 must
   form the tap, double-tap and drag pairs in order. A pointer move must
   arrive between drag down and up. The judge checks relative motion for
   the mouse collection and tap positions for the absolute collection.
   Event order avoids dependence on the offset between the host clock and
   probe ticks. See winhid record 0007, section 7 and its 0.3.0.0
   Step B entry for the RDCHID bus-table client used here.
   The script plays the other gestures for evidence. Wheel delivery is
   still owed by this reading.
2. **Controller disable and re-enable.** The 98 SE controls measured
   about 110 seconds of startup in which the system VM held the VMM
   critical section and the touch poll event stalled. Every item 2 reading
   waits for 120 seconds of guest uptime in b4 before HOME and before
   starting the held-drag probe. STEPAUX uptime-wait 120 logs the
   GetTickCount values before and after the wait. The 17-pass series times
   item 2 only after the guest reaches that uptime. The -ctl-* controls
   retain their own flow, including the startup interval.

   HOME moves the pointer to the start of the held drag before the probe
   starts. HOLD touches down at
   that point, waits for the model to count the guest read, then
   jumps 175 frame units horizontally and waits for the next read.
   The jump covers about 2800 engine units, over twice the default
   TapSlop of 1000. The touch-screen engine starts a drag when motion
   exceeds TapSlop within the default HoldTime of 900 ms. Small
   alternating moves continue for seven seconds from the acknowledged
   touch-down, with the tip kept down until the guest requests release.
   HOME gates its first two frames, with ten seconds for touch-down
   and one second for the next frame. HOLD allows 15 seconds for
   touch-down, five seconds for the jump, and one second for each
   nudge. The runner polls every 20 ms. The guest waits 24 seconds for
   HOME and 26 seconds for each HOLD before sampling the pointer.

   Windows 95 uses the same batch block as 98 SE and Me. The guest
   emits E0 HOLD attempt N and logs STEPAUX output in held-N. If the
   held check fails, the guest requests a lift, waits eight seconds,
   and tries again, up to four attempts. The runner gates each retry
   lift for up to five seconds. Controller disable starts only after
   the held check succeeds.

   STEPAUX position records the cursor position and guest tick, the
   foreground window, and the window under the pointer. Each window
   entry gives its class and title. The serial log contains
   position-before-home, position-after-home, position-before-hold-N,
   and position-after-hold-N. Item 2 records the position-before-home
   tick as guest_uptime_at_home_ms. A reading below 120000 ms yields
   NOT-OBSERVED with classification startup-window and reason
   "rig: stimulus started inside the startup window (uptime < 120 s)".
   HOME must change the cursor coordinates.
   An unchanged position makes item 2 NOT-OBSERVED with the reason
   "rig: HOME did not move the pointer".

   In result.json, steps.b4.home.frames and the frames in each
   steps.b4.hold.attempts entry record the model reports counter before
   and after each frame, the gate wait in milliseconds, and whether it
   timed out. Retry lift evidence is stored with the preceding attempt.
   Scheduled, submission and observation times use the host monotonic
   clock. Each frame also carries the preceding guest position tick
   and when the runner observed its block. The following position
   block samples the reports counter after the guest wait.

   A HOME touch-down timeout makes item 2 NOT-OBSERVED and classifies
   it as rig-starved. A HOLD touch-down timeout ends that attempt's
   playback. Jump and nudge timeouts remain in the frame evidence as
   playback continues. A successful retry adds "held after N attempts"
   to a passing verdict. Four unsuccessful attempts give NOT-OBSERVED
   with classification rig-starved if any gate timed out or reports
   lagged, and product-suspect otherwise. Lag includes a report
   deficit, a HOLD gate wait or pending report at least 900 ms old,
   or a jump read at least 900 ms after touch-down. The judge records each held block
   and its cadence in item 2.

   The rdchid-log block precedes HOME and rdchid-log-hold captures
   RDCHCF32 /log after HOLD on both held-check outcomes. The 9x touch
   host passes a null logger to TouchInit, so increasing DebugLevel
   alone cannot add the engine's gesture lines to this capture.

   The 98se-diag and me-diag variants stage and verify DebugLevel 2 in
   b3 with RDCSTAGE stage/status 2 0 0. RDCSTAGE writes the four-byte
   registry value and flushes it. RDCHID reads that value at b4 startup.
   The other arguments leave Ps2Poll and PLAT coexistence at zero. The
   variants capture rdchid-log-boot before the first b4 probe, then
   capture rdchid-log-hold as usual. Item 2 records the IRQ setup decision
   as classification_evidence.irq_mode (follows, polling, or unknown).
   The I2C input path captures reports in binary snapshots, so these text
   logs have no per-report I2C marker and hold_report_lines is null.
   The model counter and HOLD gate timestamps supply read cadence. Prompt
   reads with the probe in place and no button down still implicate the
   product's input path.

   On four failed HOLD attempts, a late read that can be matched to a
   submitted frame is evidence that the model queued the report. The
   model asserts its IRQ output while reports are queued. The judge lists
   these attempts in late_model_irq_attempts. With HOME movement, the
   probe in place, and no button down, a polling decision or a confirmed
   level-2 boot with unknown IRQ mode makes the result product-suspect
   even when the report gates timed out. The counter records model reports
   consumed by guest reads. A follows decision with late reads retains
   rig-starved because follows describes the setup check at boot.

   The probe must see left down and movement while down before disable.
   The judge looks for a left up within four seconds of the pre-disable
   tick and checks that the samples from release onward show the button
   up. Older captures use the held-check tick. The bound allows time for
   controller disable and probe message delivery. Configuration Manager
   must confirm disable and re-enable. PLAT must stay quiet between its
   exit trace or PnP stop and re-enable. This reads the release-on-stop or
   lost-grant contract in platform record 0006, section 7.1, and the
   detach contract in winhid record 0007. The shutdown reading in
   platform record 0006 separately covers release during orderly
   shutdown and checks the System_VM_Terminate and System_Exit traces.
3. **RDCHID absent and dynamically loaded.** Boot b3 must show RDCHID
   absent and then present after dynamic load, with both probes completed.
   While RDCHID is absent, the report count must show no reads, the probe
   must show no buttons or movement beyond the initial move to (320, 240),
   and PLAT must log no faults. The result retains PLAT banners and
   unclassified lines. The evidence flag dynamic_load_client_started
   records whether the report count advanced after load. For the default
   readings either value can pass. The RDC mouse variant stages and
   verifies the RDC mouse entries in SYSTEM.INI after the absent probe
   and before loading RDCHID. It requires the report count to advance
   during the loaded gestures and the rdchid-log3 block to show the
   TCH0 touch-screen engine start after the VxD dynamic load line.
   Both readings apply the same checks to the absent phase and accept
   a loaded phase with no tap event.

Stage legA.ps1 beside the rig, with the SSDT there and the debug package
in pkg/9xd. Stage run_stepa.py and ILEGA.BAT under rig/i2c beside
run_i2c.py, i2c_gestures.py and ILEG.BAT from the I2C readings. Keep the
shared guest scripts under rig/guests. Put the following helper and the
shared E0CM executable in rig/bin. Build RDCSTAGE for the debug package
as described in the RDCHID readings.

```bat
cl /nologo /O1 /MT /Fostepatool.obj /FeSTEPAUX.EXE stepatool.c /link /subsystem:console,4.00 /machine:x86 user32.lib advapi32.lib
```

Step A uses STEPAUX sleep for its fixed waits so the Win32 thread
can yield while the system VM delivers the events that drive the
RDCHID poll. In the t_b2 and t_b3 result.json I2C traces, polling
normally ran at 15-30 reads per second and sometimes stalled for
4-9 seconds. In t_b3 the heartbeat went from 37656 to 46637 ms while
plat_ms kept advancing. The stalls line up in duration with the DOS
box waits, which may starve system VM event delivery. Rebuild and
stage STEPAUX.EXE before running this version of the batch.

The package also needs PLAT.VXD, WIN4G.VXD, PLATDEV.INF with the debug
option, rdcprobe9x.exe, RDCHID.VXD, RDCMOU.DRV, RDCWHL.EXE and
RDCHCF32.EXE. Set GUESTQ_RROOT for the queued layout or I2C_VM_ROOT and
I2C_PYTHON for local staging. The wrapper prints package hashes.
Pass a reading to legA.ps1 with -Reading.

| Reading | Guest base in the queued bases directory |
|---|---|
| 95, 95-rdcmouse, 95-upgrade | dos-win95-osr2.img |
| 98fe, 98fe-rdcmouse, 98fe-upgrade | w98fe-pci.img |
| 98se (default), 98se-rdcmouse, 98se-upgrade, 98se-diag, 98se-trace, 98se-blocker, 98se-ctl-idle, 98se-ctl-dosbox, 98se-ctl-heavy | w98se-nonusb.qcow2 |
| me, me-rdcmouse, me-upgrade, me-diag, me-trace, me-blocker | winme-stock-base.qcow2 |

With local staging, the early bases are win95/base/osr2/disk.img and
plats0/w98fe-plat.img under I2C_VM_ROOT. The other bases are under its
bases directory. I2C_ME_BASE overrides the Me base.

Stage the working early-9x rig in rig95/ beside rig/, using the layout
from the I2C readings. It contains run_i2c95.py, plat9x_rig.py, ILEG95.BAT, E0CM.EXE,
RDE9X.COM, the wizard and startup-menu data, guests/ (including guest/
and rig98/), ref95/ and ref98/. Add run_stepa95.py and ILEGA95.BAT from
this directory's rig95/. Keep the shared rig/i2c and rig/bin layout above.
The early runner uses the working I2C rig's hardware and poller medium for SETUP.
It stages the Step A payload before b1.
The Windows 95 medium uses RDCPROBE.EXE and native shutdown.
ILEGA95.BAT chains to the shared phase script for all b4 evidence. The 98 FE
medium routes its serial evidence through RDE9X.COM. Early readings
reserve three consecutive ports, with GUESTQ_PORTBASE at most 65533.

Boot b1 stages the package, b2 runs the hardware wizard, b3 records
the absent and dynamic-load probes, and b4 records pointer delivery and
controller disable and re-enable. The early runner uses the early wizard
handling for b2. All guests ask E0CM.EXE to disable and enable
PCI device 8086:9D61. These checks require the Windows exports
CM_Disable_DevNode and CM_Enable_DevNode and a successful return from each.
On Windows 95 the result depends on the installed Configuration Manager.
A missing export or a failed call produces a guest failure marker and
the controller verdict cannot pass.

For an upgrade, stage the old debug kit in pkg/9xold with the same file
names as pkg/9xd. Build its PLAT.VXD from platform 9c85322 with the in-tree
I2C client, and its RDCHID.VXD, RDCMOU.DRV, RDCWHL.EXE and RDCHCF32.EXE
from winhid 3c7a76aa. Both INFs need the debug option. The wrapper passes
the old directory as --old-package. The wizard installs the old kit
from b1. In the extra b2u boot, UPGRADE.ON selects the new files, which
overwrite the staged INF and installed driver files. The host checks
that PLAT started through Plug and Play with the in-tree client capability
before the replacement took effect.
The normal absent and pointer readings follow. Item 4 requires a
successful replacement stage, the client-free PLAT marker with
capability word 80000062h in both b3 and b4 debug logs, and items 1-3
to pass.

The runners take the base guest name with --guest and an explicit --base.
The RDC mouse variants pass --rdcmouse and stage B3R.ON for b3.
The diagnostic variants pass --diag and stage DIAG.ON for b3 and b4.

The 98se-trace and me-trace readings are diagnostic and are never used as
release evidence. They stage DebugLevel 2 the same way as -diag. Stage
pkg/9xtrace with the same files as pkg/9xd, replacing RDCHID.VXD with
out/9x-trace/RDCHID.VXD and RDCHCF32.EXE with
out/win32-trace/RDCHCF32.EXE. Set RDCH_I2C_TRACE=1 for both
src/vxd/build.cmd and src/win32/build.cmd to build those images.
The matching client is needed to export the 1 MiB trace ring with /log.
Read and heartbeat lines require a verified keyboard-free descriptor.

Item 2 keeps trace lines by capture and summarizes read counts by
driver-clock second and reason, plus the longest read gap per device.
The longest_poll_gap_ms field gives the longest gap between consecutive
read or heartbeat lines for each device in each phase's capture.
A device with only one such line has a null gap. Snapshots can include
earlier phases. Repeated reads across overlapping captures count once
in the read totals. Only bins with observed reads are listed.
The timer evidence counts each timer record type across overlapping
captures and groups recovery outcomes by caller. It reports the longest
recorded entry gap and pending age, with null for either measurement
when the captures contain no corresponding record.

The driver clock (plat_ms) and GetTickCount have different origins.
For post_startup, the guest exports rdchid-log-uptime after logging
uptime-after and before position-before-home. The judge checks that
both guest ticks place that snapshot at or after 120000 ms. It locates
the last event-entry from that snapshot in the post-HOLD ring, then
uses the next event-entry timestamp as a conservative lower bound on
the driver clock. Only reads and individual event-entry samples with
timestamps strictly greater than that bound count. Read gaps use two
reads of the same device within the window. The event age is measured
at dispatch, and the stage summaries can include earlier samples.
The window begins at the first eligible trace sample after the gate,
so it can omit some time after 120 seconds. When the snapshots have
no unique shared anchor or the eligible samples are missing, the
corresponding values are null. The capture-wide evidence remains
available for those runs.

### Win16 blocker control

The 98se-blocker and me-blocker readings use pkg/9xtrace and stage
pkg/block16/BLOCK16.EXE and BLOCKER.ON on the PKG medium for b4. Use the
same reading with the release kit. The blocker readings are diagnostic.

Set WATCOM to the Open Watcom checkout and run
`build-block16.cmd pkg\block16 tmp\block16` from a working directory
with those package and temporary folders. The build uses the 16-bit
wcc -ml -zw -bt=windows with the Watcom h\win headers, and wlink system
windows, as for winwheel. BLOCK16.EXE accepts seconds, default 8. The
rig adds the log argument to publish the boundary ticks in C:\E0.

The DOS batch starts BLOCK16 asynchronously and sends E0 WANT hold
as soon as the start stamp exists. It makes one attempt. No Win32
helper is needed to dispatch the stimulus while Win16 holds the mutex.
The regular STEPAUX held check runs after the block, and the successful
path continues through the existing disable and release checks. The
touch-down gate expires after two host seconds in this reading to
prevent a jump after an eight-second Appy stall. BLOCK16 records its
own GetTickCount stamps so a delayed Win32 helper cannot widen the block.
The before-HOLD and held STEPAUX records also carry guest ticks.

Item 2 reports the guest start/end ticks and in-window reads and
heartbeats from the post-HOLD trace. The blocker comparison requires
trace reads bracketing the block on the same tick scale as the blocker
stamps. With in-window payload reads, the longest read gap is clipped to
the block boundaries. With zero in-window payload reads, the gap runs
from the last read strictly before the start to the first read strictly
after the end, clipped to 500 ms beyond each boundary. Both reads are
required. The new kit must establish the held drag on that attempt, pass
disable/release, and report blocker_longest_read_gap_ms below 500 ms
with at least two in-window payload reads.

expected_on_old_kit: blocker_longest_read_gap_ms >= 4000 ms, touch-down
gate timeout and held drag absent. The HOME touch-down gate must complete
and HOME must move the pointer. Item 2 is NOT-OBSERVED with classification
blocker-control when this evidence is present.

### Trace fields

- setup: time in ms, device index, mode, pin-present flag, pin, whether
  the initial pad sample was readable, and whether RESET asserted the line.
- read: start time in ms, device index, reason, line state (1 asserted,
  0 deasserted, -1 unknown), transfer result, bytes read on success, HID
  length header in hex, and polls since the previous read.
- beat: time in ms, device index, polls, reads, and current idle counter.
  Counts cover the prior heartbeat interval. A delayed poll can lengthen it.
- timer: record type and time in ms. arm-zero and queue-failed have no
  other fields. recover adds the caller and outcome. entry-gap and
  queue-pending add the elapsed milliseconds when greater than 100.

GUESTQ_DRYRUN=1 validates the selected base, rig and packages and checks
the selected runner's help before reporting success.

An optional MODEL_KIND file beside run_stepa.py selects mtouch (the
default) or touch. It must contain that single ASCII value, with
optional surrounding whitespace. Step A uses the selection for QEMU,
playback and the pointer judge. The ordinary I2C runner always uses
mtouch, including when staged in the same directory.

From this directory, run the host fixtures with the shared guest
script directory as the argument.

```sh
sh run-host.sh /path/to/rig/guests
sh run-host.sh /path/to/rig/guests --dump
STEPA_RIG95=/path/to/working/rig95 sh run-host.sh /path/to/rig/guests
```

The second command regenerates all three replay inputs. Each row
gives elapsed milliseconds and engine X and Y, with -1,-1 for a lift.
The nominal gated replay checks for one left down at the touch-down
point within HoldTime, movement while held past HoldTime, and one
left up at lift with zero right clicks. The rejected slow stimulus
preserves the opening tap and 45 slow steps of the second contact.
The old starved replay begins at the moved position because the
guest first read the contact after the old ramp. Both rejected
contacts reach HELD with no drag.


## Windows 98 SE poll holder controls (parked branch only)

All three readings use pkg/9xtrace and the usual b1-b3 phases. They
report item 2 with status control. Run each on the same base and check
accel-b4.txt for the accelerator QEMU actually selected.

| Reading | b4 activity |
| --- | --- |
| 98se-ctl-idle | IDLE.EXE sleeps for 150 seconds, then powers off. |
| 98se-ctl-dosbox | A minimized DOS box runs timed CHOICE waits for 150 seconds, then calls IDLE.EXE to power off. |
| 98se-ctl-heavy | The usual Step A trace flow, including the E0POLL DOS box, COM1 transfers and held-drag stimulus. |

For the quiet readings, b3 replaces the E0LEG Run value that launches
E0POLL.BAT with a StepAIdle Run value. Both b4 variants leave COM1
unused. From the first RDCHID I2C setup line, the host sends the existing
tap sequence every 10 host seconds until QEMU exits. The quiet boot
timeout is the guest wait in seconds plus 240 host seconds. Direct
runner invocations can set --control-seconds from 10 through 600 for
idle or dosbox. The controls do not judge the held drag.

Stage the rebuilt STEPAUX.EXE and IDLE.EXE in rig/bin and IDLEBAT.BAT
in rig/i2c. Build IDLE.EXE with MSVC6 from idle.c.

```bat
cl /nologo /O1 /MT /Foidle.obj /FeIDLE.EXE idle.c /link /subsystem:windows,4.00 /machine:x86 user32.lib
```

Pass tcg or whpx as the optional second argument to legA.ps1, or set
RDCU_QEMU_ACCEL in its environment. With neither, the rig keeps its
default. A WHPX request can fall back to TCG under the rig's accelerator
policy. The archive includes the actual accelerator record.

Item 2 takes the control evidence from debugcon-b4.log. It includes the
event-entry count, maximum and nearest-rank p50, p90, p95 and p99, the
number of guest seconds with a reported stage maximum over one second,
the longest consecutive-read gap per device and overall, and the holder
sample counts and dominant handles for ages over five seconds. See the
[host evidence](../../../docs/testing/stepa-i2c-trace-host.md).
