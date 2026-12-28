<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# TrackPoint host checks

Ran the NT host suite (`src/nt/test/hosttest.py`) on Windows with MSVC 6.0,
the NT 4.0 DDK, WDK 7.1 and the pinned platform checkout. The run exited
zero. The main build and run tally was 65 PASS and 0 FAIL, counting the
WDM input fixture once. The base (`c5c2609`) had 63 PASS on the same count.
Including the 13 preflight checks that ran and eight additional WDM
version runs gave 86 PASS and 0 FAIL. The Git-writing preflight block was
omitted from the run. Its three checks were reported as skipped: pin
clone, pin clean clone and pin staged addition. All 16 mutation groups
passed, catching 216 of 216 altered copies.

The revised `ttpoint` executable passed all 188 checks against a synchronous
PS/2 register model. It read the two ID bytes for all seven variants,
including IBM and ALPS. It returned no TrackPoint on a plain mouse's
rejection, a timeout on either reply byte, and an out-of-list variant.
Both pass-through choices used the I/O supplied for the guest device.

The model observed `E2 location` followed by one reply byte for reads,
`E2 81 location value` for writes, and `E2 47 location mask` for toggles.
It checked the toggle address limits and that reads, writes and toggles
stopped at each rejected byte in turn. After two acknowledged read bytes,
a missing reply timed out and left the output byte untouched. Each IBM
setting was applied independently. A subset was reapplied after a
simulated reset. For every non-IBM variant, only sensitivity and press
to select reached the wire. The IBM safety step
cleared two-handed mode, source tagging and middle-button disable while
preserving other settings, including bits sharing those registers. It
emitted only reads when the three bits were already at their defaults.
Rejection during either of the first two safety toggles suppressed all later
commands. Rejection during the second setting in an apply preserved the
first write and suppressed the third setting. A missing I/O route failed
cleanly for the probe, register operations, IBM safety step and apply
(including an empty settings list). The non-IBM safety step succeeded
without I/O. The model checked the description for each variant and
short-buffer output.

All six TrackPoint mutations were caught. With the original 159-check
fixture, both safety short-circuit mutations and the mutation that ignored
a failed setting survived. The toggle range, write byte order and non-IBM
filter mutations already failed that fixture. With the original module,
NULL I/O caused access violations in the register operations, IBM safety
step and a nonempty apply. An empty apply incorrectly returned success.
The revised module passed all of those cases.

Before the implementation existed, MSVC 6.0 compiled the fixture with
warnings treated as errors. Linking without the implementation failed
with LNK1120 and eight unresolved TrackPoint symbols, including
`_TpDetect`, `_TpApply` and `_TpSafetyDefaults`.

The revised fixture and module also built with MSVC 6.0 `/WX` and passed
all 188 checks. The original module compiled separately with warnings
treated as errors in the MSVC 6.0 NT 4.0 DDK environment and with the
WDK 7.1 x86 and amd64 compilers. The three objects referenced only
`UsbFormat` externally.
A separate MSVC 6.0 build of the fixture using the pinned platform's
`UsbFormat` passed the original 159 checks.

These are host-model readings for record 0001, sections 19.8 and 19.9.
Pad framing, probe ordering with the IntelliMouse knocks, and motion
and button delivery depend on the later driver integration. No QEMU,
guest or hardware run was performed.
