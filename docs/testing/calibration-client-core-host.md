# Win32 calibration client core host readings

Record 0013 sections 5, 6 and 7.1 cover the wire protocol, capture and
commit sequence. Run src/win32/calcli/test/build.sh with TMPDIR set to an
existing scratch directory. The host fixture compiles with GCC under WSL
using C89, pedantic warnings, and warnings as errors.

- The client fixture passed, exit 0. A scripted touch source fed the real
  rdch_cap producer. The cases covered inset identity, inverted X and
  swapped axes, and a pen tuple with non-full native bounds. The clock
  crossed its 32-bit wrap during capture.
- The fixture observed a single worst-target retry, a second failure,
  overflow redraw with the retry still available, and hold restarts after
  motion, multiple contacts, wrong tool and discontinuity. A second
  target timed out when the tool never lifted after the first.
- The fixture observed teardown after cancellation, target or preview
  timeout, inactivity, the 180 s cap, a display change and malformed
  replies. It also checked preview Retry, the 256-position limit and
  trace clearing. A rotation change at Save prevented authorization.
- The fixture checked Save result mapping for stale, expired and invalid,
  all five Save flags, abandonment of a write token and Apply results 0
  and 9 using simulated canonical readback.
- The existing src/core/calib/test/build.sh host suite passed, exit 0.
  It reported passes for the fit, capture producer and reload fixtures.

These readings cover the client engine over a host link with scripted
clock, display and input callbacks. They do not exercise a Windows UI,
real device transport or durable storage.


## First-use registry binding

The calcli host suite under WSL with GCC passed with exit 0. The added
native NT and hosted fixtures observed an absent binding as an empty
snapshot, Reset with no live revision creating nothing, and a first Save
under the registry mutex. With live revision 7, Save read back the exact
sealed revision 8 and left backup absent. Missing installed roots,
access denial, case conflict, failed Identity and failed authorization
left the store untouched. The existing 9x first-use Save and Reset
fixtures also passed.

With only calstore.c restored to its original contents, the native NT
fixture failed at the first snapshot assertion with exit 134. These
are host adapter readings using a fake registry.


The Win32 build and its manifest and import checks passed with exit 0.
The Win32 test command passed with exit 0, including 8620 core checks
and 48 output-cap checks. The DBCS private-name trail-byte fixture was
skipped because it requires ANSI code page 932.

## Initial exits and binding root check

The Open Watcom host fixture src/win32/calcli/test/test_exit5.py,
also run by src/win32/test/test.cmd, passed with exit 0 on Windows
without an emulator. Mock dialogs recorded one Access denied message
for an unauthorized Identity or a denied elevation retry and one
unavailable message for an unsupported or malformed Identity. Refused,
stale and successful Identity responses returned their expected outcomes
with no dialog.

With the original binding creation code, the fixture exited 1 after
both a different root and a longer root sharing the expected prefix
reached the mock registry create call. With the check in place, both
paths returned CAL_STORE_UNAVAILABLE without reaching the mock open or
create calls. A case-insensitive root match followed by a backslash
passed the expected relative subkey to the mock create call.

## Idle display changes

The WSL session suite injected the latched display change during an
idle target and during an idle preview. Both ended capture with
CAL_DISPLAY_CHANGED within the simulated polling interval after the
notification and released the lease. Preview also cleared its trace.
Two altered builds omitted the polling check in the corresponding phase
and exited 1 at the target and preview result assertions. The session
suite also injected a display change during the poll immediately before
Save authorization and checked that no Save request was sent and the
lease was ended.
