<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Keyboard log privacy host checks

The focused Windows host run used the NT host suite's staging and
compiler options with MSVC 6.0, the NT 4.0 DDK, WDK 7.1 and the pinned
platform checkout.

The original driver code built successfully. The new trace comparison
failed in thidin, thidin_wdm and ti2cpm because changing the keys
changed the log. The source
check flagged the HID and I2C payloads and the unverified PS/2 replies.

With the fixes, thidin and thidin_wdm each delivered a typematic make
and produced identical trace text for two modifier and key sequences.
ti2cpm delivered both sequences through the I2C keyboard dispatch,
and compared the traces, with duplicates from the firmware included. The
line that reports such duplicates names the device and does not depend on
the keys. ti2cstart and tps2give passed.

The source check passed with the referenced platform files. The
planted calls failed for the previous HID report, typematic, I2C
report and PS/2 replies, a MakeCode, a renamed report byte, raw
report text, a dynamic format, scan codes in debug calls, and report
buffers in DOS logging and in snapshot capture. The check also caught
a missing keyboard source and a planted platform call. Both HID
runtime mutants and the I2C runtime mutant failed their new trace
assertions. The existing NT and VxD keyboard path checks passed.

## Source paths read

| Paths | Diagnostic data observed |
|---|---|
| `src/core/hid/nt/hidin.c`, `src/core/i2chid/nt/i2chid.c` | The keyboard trace now carries length. The I2C trace carries device name and length. HID key history and I2C duplicate detection serve input delivery. The I2C device description gives inventory and a report count. |
| `src/nt/ntinput.c`, `src/core/engine/nt/ptp.c`, `src/nt/wdm/wdmhidi.c`, `src/nt/wdm/wdmsmb.c` | Port and class routing, status, configuration, I/O control numbers and PCI locations. The fixed Ctrl break error refers to failure to deliver the engine's generated release during removal. |
| `src/nt/ps2/ntps2.c`, `src/core/ps2/nt/ps2pad.c`, `src/core/ps2/tpoint.c` | In this earlier reading the keyboard self-test line logged an error without the unclassified reply. Controller startup logged the command byte with the keyboard interface disabled, device presence, the aux test result and the mouse identity. The shared controller input ring drains into the keyboard and mouse delivery paths. The pad and TrackPoint descriptions use auxiliary device queries. |
| `src/nt/ps2/wdmps2.c`, `src/nt/wdm/wdmps2.c` | Both hook histories are fed by the i8042 mouse ISR callback and hold its auxiliary bytes and mouse state. |
| NT image entry files, `rdchctl.c`, `rdchset.c`, `rdcrefuse.c`, and NT SMBus source | Start and control status, settings, bus and pad inventory, capacity and counters. The NT diagnostic read and snapshot IOCTLs currently return `STATUS_NOT_IMPLEMENTED`. NT SMBus input history serves pointer processing. |
| `src/dos/winstor.asm`, `src/dos/platdos.c`, `src/dos/core`, `src/vxd/platvxd.c`, `src/vxd/vxdent.asm` | Loader, bus, IRQ and setup diagnostics and a fixed queue-full error. 8042 and VKD keyboard queues deliver input. The DOS log read copies formatted ring text. |
| `src/core/ps2/dos9x`, `src/core/smbus/dos9x`, `src/vxd/vxddiag.c`, `src/core/diag/rdchdiag.c` | Snapshot producers capture PS/2 auxiliary packets and pad query replies, SMBus pad button and sensor frames and setup replies, and controller configuration/status. PS/2 reads distinguish the auxiliary stream with the 8042 status bit, and the command-byte reader diverts queued keyboard bytes for delivery. Evidence records device, resource and refusal metadata. The common serializer writes those records and allows packet blocks only at the diagnostic level. |
| `src/core/i2chid/dos9x/i2c.c`, `src/core/engine/dos9x/ptp.c`, `src/vxd/hidlog.c`, `src/vxd/pnp.c`, `src/vxd/pnpin.c` | I2C discovery and descriptor fields, touch and pointer gestures, and Plug and Play or registry-restore metadata. The VxD ring, debug copy and start head share the formatted text. |
| `src/wdm/rdctouch.c`, `src/core/touch/core/twgest.c` | USB start and recovery, descriptor and report validation, and touch gesture diagnostics. The test command `TWC_LOG` prints text a test program supplies. No keyboard input reaches this driver. |
| `src/win32/rdchmon` | The agent reads Ctrl, Shift and Escape for scroll, zoom and cancel behavior. Its driver channel carries pointer, wheel and zoom events. These paths have no diagnostic or report writer. |
| Referenced platform C sources in `src/include/platform-files.txt` | The platform formats and stores diagnostic text and logs resource discovery, controller state and start failures. The I2C transfer paths do not dump the HID input payload. |

The full host suite, guest runs and hardware runs were outside this
focused reading.

A later host check verifies that controller startup omits the command byte.
At that stage the A9h aux test still reported pass or fail.

The subsequent host fixtures fed two keyboard reports and repeated one
until duplicate suppression took effect. The unchanged code logged the
live lengths and the duplicate notice. The updated code kept both
captures empty and still suppressed duplicates. The PS/2 fixture varied
the first bytes returned after reset and A9h. The old startup log
changed with those replies. The updated startup log was identical
across the two inputs and keyboard initialization still reached polled
mode.

The current NT PS/2 start-up lines report when the controller is left
to i8042prt, is absent or does not answer. When set-up proceeds, they
give the keyboard and mouse presence summary with the mouse ID and any
detected pad name, plus IRQ failures and polled mode when applicable.
Mouse set-up can also log pad identification and mode or retry a wheel
identification. Keys pressed during controller set-up can change the
logged outcomes, which cannot show which key was pressed.
