<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Modern serial calibration host checks

Record 0013, sections 4, 5.4 and 7.

The RDCHMON C89 host suite ran under WSL and returned 0. The injected
clock covered the two-second deadline, a frame at the deadline, a
missing stream, invalid frames between valid frames, cancellation,
timestamp wrap and 30-second terminal retention. Frames for ELO,
MicroTouch, PenMount and eGalax went through the shared decoders.
The fixtures checked the pipe size limits and the active-session,
impersonation and administrator decisions using supplied facts.

The calibration client C89 host suite ran under WSL and returned 0.
Its stream fixture used the real rdch_cap engine for authorization and
Apply. It applied a repaired blank COM tuple, checked the stream, saved
flag 2 with the check ID and applied the next revision. It exercised
both a verified baud and a durable unverified result. Advancing the
producer clock without a client request expired the sample lease.
The existing UI and store fixtures also passed.

The RDCHMON build returned 0. Watcom compiled the new Win32 adapters,
MSVC 6 compiled the existing monitor entry, and the linked image passed
the NT 3.1 import check.

The host fixtures use supplied sessions and a simulated stream.
Windows qualification still needs live controller traffic, DACL and
impersonation checks, console handoff, native-view readback, and tray
and elevation readings.

The Open Watcom client build returned 0. RDCHCF32 passed the manifest
and import checks, RDCHCFN passed the NT 3.1 import check, and the store
adapter passed its independent import check.

The Win32 test command returned 0 with 8620 core checks and 48
output-cap checks passing. ZIP interoperability, streaming and the
resource wording check also passed.

## K6 and K7 integration

Both C89 host suites returned 0 under WSL after the merge. The store
fixture opened kind 5 in the native registry view, read an empty
baseline, published flag 2, confirmed the stored bytes for Apply and
read back the verified baud. The publication fixture continued to cover
target and peer Apply outcomes, readback classification and exit 5
before an operation starts.

The Open Watcom build returned 0 for RDCHCF32 and RDCHCFN, including
their import checks and the RDCHCF32 manifest check. The RDCHMON build
returned 0 and passed its NT 3.1 import check. The Win32 test command
returned 0 with 8620 core checks and 48 output-cap checks passing. All
four repository Python checks returned 0 after the log-key inventory
was resealed.

## Serial framing and tray checks

Both C89 host suites ran under WSL and returned 0. The framing
fixture checked truncated, oversized and trailing-byte replies.
On the Windows build host, a separate local message-pipe fixture
opened a byte-read client with explicit read and write data access.
PeekNamedPipe reported the size of the first message with a second
message queued.

The Watcom client build returned 0, including the manifest and
client/store import checks. The RDCHMON build linked its icon
resources and passed the NT 3.1 import check. The six icon files
each had distinct glyphs, both dimensions, both palette depths and
transparency masks in the resource data inspection.

The Win32 test command returned 0 with 8620 core checks and 48
output-cap checks passing. ZIP and resource wording checks passed.
All four repository Python checks returned 0. These checks used
host fixtures and built images. Live console switching, impersonation,
COM release, tray display and elevation were not exercised.

## Registry readback and connection cleanup

The RDCHMON C89 host suite passed sealed registry readback, changed
payload and checksum rejection, and refusal of an unsealed value at
Apply. It also passed the timer, decoder, message framing and authority
fixtures. The calibration client C89 session, UI and store suites
returned 0.

The Watcom Win32 build passed the client manifest and client and store
import checks. The RDCHMON build passed its NT 3.1 static import check.
The Win32 console tests used a local message pipe to verify that a
reply with trailing bytes closes the client handle and prevents its
reuse. The core and output-cap suites passed 8621 and 48 checks,
respectively. The ZIP and resource-string checks passed. No guest or
physical COM device was used.

## Serial receive batches and startup backup admission

Both C89 host suites passed under WSL. The monitor fixture accepted a
valid native-view seal, required a seal for backup admission, and
rejected backups for a different protocol or baud. The stream timer
fixture checked the 2000 ms deadline, 30-second result retention,
cancellation and wraparound.

The Watcom client build and the RDCHMON build passed, including the
client manifest and import checks and the monitor NT 3.1 static imports.
The Win32 console suite passed 8621 core and 48 output-cap checks. ZIP
and resource-string checks and the four repository Python checks passed.

The receive-queue purge, late-open deadline, overlapped reconnect and
session-epoch changes were source-reviewed and compiled. Target Windows,
shell and physical controller qualification remain pending.

## K7 host regression fixtures

The WSL calcli and RDCHMON suites passed. The stream fixtures counted
coordinate frames, ignored accepted non-coordinate packets, reset on
decoder errors and distinguished a busy port from cancellation. The
connection fixture covered cross-session rejection and the one-reply
policy.

The Watcom Windows test command passed 8621 core and 48 output-cap
checks, ZIP interoperability and the wording check. Its monitor fixture
checked the interactive ACE mask and opened a pipe built with the
production DACL while impersonating a restricted token. It checked
the mutex owner and DACL decisions. While a simulated COM open was
blocked on an event, a second thread completed both the Status call
and the tray view. A session change during the open prevented the
result from being installed.

The Watcom client build passed the manifest and import checks.
RDCHMON built with Watcom and MSVC 6 and passed its NT 3.1 import
check and Windows logic fixture. The four repository Python checks
passed. These readings used host fixtures and did not exercise a
physical controller, live console switching or Explorer tray recovery.

## K7 on final K6

Both WSL host suites returned 0. The calibration store fixture observed
an empty snapshot for a missing serial binding in the native registry
view. A missing installed root and a refused stream-check Save left
the binding absent. An authorized verification created the binding
under the registry gate and produced sealed readback before Apply.

The Watcom exit-5 fixture returned 0 for the initial Identity and
elevation cases. The Win32 client build returned 0 with the manifest
and import checks, and the RDCHMON build returned 0 with the NT 3.1
import check. The Win32 host test command returned 0 with 8621 core
checks and 48 output-cap checks, ZIP and wording checks, and the
restricted-token pipe and blocked serial open fixtures. All four
repository Python checks returned 0. These were host readings.

## K7 pipe token query

In one Windows XP emulator reading (job winhidcalib2-client-xp-r9),
RDCHCF32 reported "Access denied". The monitor queried
TokenImpersonationLevel into a one-byte Open Watcom enum.
GetTokenInformation returned ERROR_INSUFFICIENT_BUFFER, so the
monitor left the request unauthorized.

On the Windows build host, the Open Watcom fixture compiled the
production facts function with a mock token API requiring four bytes.
With the old enum declaration it returned 1: the one-byte query
denied an identification-level console administrator before checking
group membership. With the DWORD declaration restored it returned 0:
the query supplied four bytes and the fixture passed the console
administrator, interactive non-administrator, network, non-interactive,
cross-session and anonymous cases.

The RDCHMON C89 host suite returned 0 under WSL. The RDCHMON build
returned 0 and passed the NT 3.1 import check. The Win32 test command
returned 0 with the token-query fixture, 8621 core and 48 output-cap
checks, ZIP and wording checks, and the pipe and blocked serial open
fixtures. All four repository Python checks returned 0 after the
log-key inventory was resealed.

## K7 serial port mutex

On the Windows build host an injected access denial at the per-port mutex
returned PORT_FAILED before the fix and the regression fixture exited 1.
With the shared mutex claim, the fixture checks PORT_BUSY on access denial
and PORT_FAILED on an invalid handle. It checks that the production mutex
DACL has one ACE for the supplied owner, with wait, release and security
inspection rights only.

The RDCHMON and calibration client host suites returned 0 under WSL.
The RDCHMON build returned 0 and passed the NT 3.1 import check.
The Win32 host test command returned 0, including the serial mutex
decision and DACL cases.
All four repository Python checks returned 0 after the log-key inventory
was resealed.
