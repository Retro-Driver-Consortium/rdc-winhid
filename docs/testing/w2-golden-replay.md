<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# W2 DOS module golden replay

Single x86 host replay with a virtual clock and bus. Run
`python3 -B src/core/i2chid/test/trace/run-module.py OUTPUT_DIR` with
`PLATFORMDIR` set to the F export and an existing output directory.
The runner checks the F archive SHA-256, the exported tree digest and
the checked-in golden inventory. The fixture supplies the loader
imports, owner notifications and a valid peer block.

The runner compares the module's pointer calls by millisecond and
the ordered I2C command bytes with F. It compares the entries captured
from the platform ring writer with F's ring stream, substituting 11h
for F's source 10h. A separate replay feeds the module's calls through
F's 8042 model and compares its complete output with the frozen trace.
The resident fixture feeds the module's calls through the ring reader
under the frozen timer and idle schedule and compares the ordered
four-byte BIOS callback packets with F's drained D3h bytes.

For pen and touch-screen packets, the expected Y displacement is the
arithmetic negation of F's signed Y value. The same correction applies
to the absolute packets in the mixed touch-mouse stream. Relative
packets and all other fields must match. The earlier wheel-nibble
difference and missing relative reports in the mixed descriptor are
fixed. The replay exited 0 with no differences across six scenarios.

The resident model consumes pending BIOS callback packets at each
admitted poll. Its byte comparison does not model the resident's timer
queue drain under InDOS, D2h output, mailbox calls or 8042 timing. The
separate DOS host suite exercises the timer drain and mailbox paths.
Live P1 acceptance, real module placement and guest behavior remain
unverified.

The BUSY case retried one no-byte BUSY at the next 1 ms poll and
preserved report order and pointer values. The module recovered when
the first owner reference was refused and after shutdown and deferred
resume of a retained owner. The terminal-cache case transferred at a
valid address on the initial scan and issued no further transfers to
that address on retry. After repeated starts filled the evidence area,
a report-descriptor failure remained visible with its device index,
validated HID descriptor and overwrite count.

The replay measured a 2896-byte peak across the regular and BUSY cases
and 3536 bytes with the terminal cache. The allocation boundary fixture
passed at 16384 bytes. The DOS host loader fixture recorded the pinned
loader's unknown-import refusal for both services. Its control loaded
the same image and resolved both imports. A version-gate substitute
failed the refusal-reason assertion. Disabling terminal lookups
reproduced the transfer on retry and failed the terminal fixture.
The host peer fixture confirmed that held buttons are released before
the next publication takes effect, including a generation change during
the copy.

The DOS host suite and the 9x I2C host suite exited 0. The 9x I2C
suite reported 109 passing checks. The I2C touch mutation suite exited
0 and caught all 22 mutations.

The full DOS build exited 0 with a 47749-byte module under the
49152-byte gate. The earlier oversize failure is fixed. The linker
reported W1014 for the flat image's absent stack segment.

## Task K calibration and lock state

The DOS host suite exited 0. The peer fixture observed the same raw
sample with an accepted fit, through odd and interrupted updates
that retained that fit, and after an accepted zero slot restored
identity. A malformed slot restored identity and produced one
evidence record. Lock updates were accepted independently of
settings. Odd and interrupted lock reads retained the last even copy.
The calibration mutation suite exited 0 and caught five alterations.
The 9x I2C host suite exited 0 with 109 passing checks. The I2C touch
mutation suite exited 0 and caught all 22 alterations.

The WSL replay exited 0 across the six golden scenarios. An additional
run of the mixed touch-mouse scenario checked the module ring entries
with a live fit: absolute X was halved with rounding, and other fields
and relative entries matched the baseline. The keyboard log check
exited 0 after the inventory refresh. The new evidence record carries
only its type and the rejected calibration source index.

The DOS build exited 0 at 48129 bytes, below the 49152-byte module
gate, with the flat image's existing W1014 stack-segment warning.
The module uses the shared record decoder and affine application
with size optimization.
