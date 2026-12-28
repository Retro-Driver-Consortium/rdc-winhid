<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Touch T4.1 host tests

## Pen and screen collection changes

With GCC in WSL, `sh src/core/touch/test/host/build.sh` passed 434 touch
host checks and caught all 27 altered copies. The host released the
pinch's Ctrl when the pen came into range. Empty and low-confidence
screen reports left the pen's left button down until its own lift.
Altered copies that took over with an empty frame, took over based on the
raw report count, ignored the current collection's lift, or rejected
pen hover failed assertions.

The same run passed 187 parser and engine checks, 1405 descriptor and
contact interface checks, 1201 settings checks and 17 pad parity
fixtures. The eight model descriptors and stub-QEMU protocol fixtures
passed, and all 14 altered model copies failed assertions. No guest or
hardware run was performed.

## Reset and collection ownership checks

Ran `sh src/core/touch/test/host/build.sh` in WSL with GCC. The parser and
engine passed 187 checks, the descriptor and contact interface passed
1405, settings passed 1201, and all 17 parity fixtures passed. The touch
host passed 404 checks and caught all 23 altered copies.

The added fixture pinched until Ctrl was down, sent a pen out-of-range
report, and then lifted the fingers. It observed Ctrl up at the pen report
and an idle host after the touch lift. The mode-less pen was claimed with
zero feature bytes, while a composite screen and mouse with the Device
Mode usage removed was declined. Altered copies that removed collection
cleanup, rejected the mode-less pen, or claimed the mode-less composite
all failed their assertions.

## Earlier host run

Ran `sh src/core/touch/test/host/build.sh` from the repository root in WSL
with GCC 15.2.0. The script extracted the MTOUCH report descriptors from
the USB QEMU model and fed reports directly to the OS-independent host.

| Suite | Result |
|---|---|
| TOUCHWIN parser and gestures | 187 checks, 0 failed |
| Descriptor and contact interface | 1405 checks, 0 failed |
| Settings | 1201 checks, 0 failed |
| Pad parity | 17 fixtures across three engines, 0 failed |
| Touch host | 386 checks, 0 failed |
| Altered touch hosts | caught 20 of 20 |

The touch host suite checked the multi-input feature bytes, an undersized
mode buffer, and collection ownership. It sent numbered screen reports
and an unnumbered digitizer report. Parallel and hybrid frames exercised
tap, drag, hold, two-axis scroll, pinch, three-finger actions and lift.
The suite checked Ctrl timing, extended scan codes, key transition order,
reset with a button or key held, and defaults for invalid settings.

Each altered host compiled and failed a test assertion. The script
prints the alteration and its first failing assertion.
