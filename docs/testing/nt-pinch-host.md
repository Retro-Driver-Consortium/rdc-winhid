# NT WDM pinch keyboard path

Record 0008, section 7.3. The SMBus and HID over I2C keyboard children
supply Ctrl on Windows 2000 through 7. XP's keyboard.inf supplies
KbdClass.Services and HID_Keyboard_Inst.NT.HW for RDCSKBD.INF. The
device name `SMBus Touch Pad Keyboard (RDC)` remains a draft.

## Earlier PS/2 pinch, attachment and wording

PS/2 pinch now uses the RDCHMON control channel on XP through 7, and
record 0008, section 9 approves the keyboard child-creation diagnostic.

At this earlier stage PS/2 pinch stayed off pending the RDCHMON route.
The test image could simulate RDCHMON attachment for a pad without a
child, while the production attachment hook returned FALSE. The
child-creation diagnostic was still listed as a draft.

## Before the change

The SMBus fixture ran a two-finger zoom before the suspend and restart
sequence. Ctrl was down before restart and still down after Attach
initialized the next gesture state. On the prior WDM engine, both
child routes emitted a wheel detent after rejecting Ctrl make. In a
separate burst in the same fixture, the accepted make preceded the
detents, but a tick at 150 ms of quiet did not send the break while
both fingers remained down.

## Host observations

The integrated NT host suite with MSVC 6.0, the NT 4.0 DDK and WDK 7.1
reported 402 passing steps, 0 failures and 248/248 mutations caught.
The combined WDM fixture passed 1216 checks and the SMBus pinch restart
fixture passed 82. The legacy and x86 and amd64 WDM images passed
their import and link-map checks. The standalone platform pin check
passed for 72 files. The clone, clean-clone and staged-addition
fixtures were skipped because they require Git writes.

The WDM fixture uses the image dispatch code and fake lower stacks.
It checks that a pad-only device gains a keyboard child with
TouchpadPinch set to 1 and that the route needs an open class
connection. Both child routes suppress zoom after a rejected make.
A stationary pair sends no make before zoom or after the quiet break.
Two bursts under one make extend the deadline. Tick at 149 ms after
the latest detent keeps Ctrl down, and tick at 150 ms releases it.
The fixture exercises lift, loss of all contacts, pad reinit, mouse
power-down, child removal and image shutdown.

The SMBus fixture uses the real gesture engine and runs the host's
restart sequence with Ctrl down. It observes one break when Attach
reinitializes the engine. The port fixture checks the kbdclass
callback under the port lock, including rejected make and break,
break retry, sleep and disconnect. The log check scans the NT
keyboard packet functions and rejects a planted scan-code argument.

Source reading of the pinned WDM worker shows an 8 ms active poll.
The SMBus image keeps polling while a pad is attached and calls
PtpTick from pad service. The HID over I2C image keeps polling while
an I2C HID device is attached and calls PtpTick for its active pad
from I2cHidService before checking whether the bus can deliver
reports. Its 2 ms fast poll also services the timer.
The 150 ms deadline is observed on the first service pass at or after
it. The harness uses a deterministic clock.

The pinch mutations remove the SMBus restart release, the quiet
tick, the deadline refresh, the contact-end release or the direct
pad reinit release. Others allow a wheel after a rejected make,
ignore the attached agent or prevent child creation. The driver
retries an unconsumed break while the class connection survives.
At final removal a rejected break can outlive the connection.

Batch B1 guest readings remain open. No guest or hardware input was
observed in this run.

## Pinned keyboard port layout

The WDM fixture attaches the SMBus and HID over I2C keyboard children
through the pinned host's AddDevice. For each keyboard port it compares
RdcPinchOf with the end of the NT_PORT_STATE passed to NtInputInitPort
and with the start of the role bytes calculated from the IoCreateDevice
allocation size. Both comparisons passed in the WDM fixture. Moving
the helper's result forward by one byte in a temporary header made
the fixture report a layout failure.

The branch baseline failed the HID settings, WDM and control fixtures.
The HID settings fixture now expects RDCHIDI as the fallback service.
The WDM fixture supplies the current settings entry signature, and
the control fixture supplies the image descriptor for legacy NT and
the pinch power stubs for both WDM keyboard routes.

The NT host suite against the pinned platform, using MSVC 6.0, the
NT 4.0 DDK and WDK 7.1, reported 418 passing steps and 263/263
mutations caught. The combined WDM fixture passed 1836 checks. The
legacy builds and both WDM architectures passed their import and
link-map checks. The read-only run skipped the three checks that
depend on a disposable Git clone and staging an addition.

## Keyboard log checks

With the original logging, different key inputs produced different log
text in the legacy and WDM HID fixtures and in the I2C fixture. The I2C
fixture also found a payload-dependent message for duplicate packets.
The source check flagged key report bytes, typematic scan codes and
timing, and raw PS/2 self-test and controller replies. With the changed
logging the three fixtures passed, and their planted HID and I2C logging
mutations failed the corresponding comparisons.

The focused source check accepted a commented-out log and a length-only
HID log. It rejected planted HID and I2C payloads, PS/2 replies, a
MakeCode argument, a value copied to a local, raw report output, debug
sink calls, nonliteral formats, and a key log in a pinned platform
fixture. A later pass rejected direct RDCHMON debug and file output that
the earlier check accepted. It also rejected missing input sources and
a planted function pointer to a log sink. These were source and host
fixture readings.

The focused check on the current worktree passed the keyboard source
scans and caught the planted log and missing-source cases.
