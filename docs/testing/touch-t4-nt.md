<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# T4.2 NT I2C touch host

## Touch output outside the global lock

The host suite in `src/nt/test/hosttest.py` ran on Windows with MSVC 6.0,
the NT 4.0 DDK and WDK 7.1. It passed 302 steps with no failures, including
30 executable runs and nine image builds. All 207 altered copies were
caught. The separate fixture that modifies a temporary platform clone
was skipped. The platform pin and staged source hashes were checked.

The legacy and WDM touch fixtures observed pointer and keyboard callbacks
with the lock released. Ctrl make and break surrounded the pinch wheel
output. The legacy DPC woke the worker without delivering the pending
button release itself. Both fixtures caught all 17 altered touch
adapters, including output under the lock and reversed batch delivery.
No guest or hardware run was performed.

## Zero-length input and deferred mode writes

Ran the host suite in `src/nt/test/hosttest.py` on Windows with MSVC 6.0,
the NT 4.0 DDK and WDK 7.1. The platform pin and staged hashes were
checked. The separate fixture that creates and changes a temporary
clone was skipped. The suite logged 296 passing steps and no failures,
including 30 executable runs and all nine legacy and WDM image builds.
All 201 altered copies failed their expected assertions.

`ti2cpm` passed 124 checks and detected all 16 altered I2C hosts.
Polled and interrupt-line zero-length reads left a held tap or pen
stroke alone. A host-issued reset released input, and a zero after the
reset deadline left the host alone. A transient mode-write failure
retained touch and retried mode on the next pass with the line quiet. Permanent failure and exhaustion
of the eight-pass limit fell back, including when the bus stayed
unavailable. The fixture checked the approved startup log and the
screen and pen Info names. `ti2cstart` passed 33 checks. No guest or
hardware run was performed.

## Reset recovery and start retry checks

Ran `python src/nt/test/hosttest.py -PlatformDir <pinned checkout>` on
Windows with MSVC 6.0, the NT 4.0 DDK and WDK 7.1. The final run exited
zero. All 22 host executables and the header, kernel, image, map and
import checks passed. The legacy, x86 WDM and amd64 WDM images for
`plathidi.sys` used 41, 59 and 52 allowed imports, respectively.

- `thidin` and `thidin_wdm` used the same real multitouch descriptor
  to attempt the switch and to parse the fallback mouse collection.
  A permanent write error delivered an absolute mouse report through
  the legacy path. A temporary error left the input slot unattached.
  The pen-only descriptor attached without a mode write. Each build
  caught all 14 altered NT touch adapters.
- `ti2cpm` passed 93 checks. An empty poll left the touch host alone.
  A zero-length reset completion released the host and resent the same
  mode bytes. A failed resend switched dispatch to the legacy layout.
  A temporary write error at start returned `I2C_NOT_READY`. All 12
  altered I2C copies failed an assertion, including four new copies.
- `ti2cstart` passed 33 checks. The installer checks verified the eight
  shared pointer settings in PLATHIDI.INF, PLATHIDI.REG and PLATHIDI.INI.
  A separate local comparison applied the same checks to the three
  pre-change files from Git. Each pre-change file failed the defaults
  check and each current file passed.

An earlier attempt had a transient LNK1104 opening a Synaptics mutant
executable. The final run built and caught all 13 Synaptics mutants.
No guest or hardware run was performed.

## Earlier host run

Ran `python src/nt/test/hosttest.py -PlatformDir <pinned checkout>` on
Windows using the checkout at `src/platform.commit`, MSVC 6.0, the
NT 4.0 DDK and WDK 7.1. The suite exited zero. All 22 host executables,
the header and kernel checks, and the legacy, x86 WDM and amd64 WDM
images passed their checks. The import checks for `plathidi.sys` found
41 legacy imports, 59 x86 WDM imports and 52 amd64 WDM imports, all in
the existing lists.

| Fixture | Reading |
|---|---|
| `thidin`, `thidin_wdm` | The multitouch descriptor switched modes. A tap pressed and released at the expected absolute position. Two-finger scroll supplied signed wheel and Pan detents, pinch made and broke Ctrl, and removal released a pending button and an extended key combination. A rejected switch released the host slot and allowed the legacy digitizer path. |
| `ti2cpm` | 88 checks passed, including the feature write bytes, I2C payload boundaries and physical keyboard dispatch across mode success and failure. |
| `ti2cstart` | 33 checks passed, including the keyboard child capability for translated touch. |
| Altered copies of the NT glue | 12 of 12 caught in each of the legacy and WDM HID tests. Each copy compiled and failed a test assertion. |

The MSVC 6 object symbol tables showed only touch-core references in
the linked touch objects. WDK 7.1 emitted memory and stack-protection
helpers resolved by the existing kernel link libraries. The installer
DWORDs matched the defaults table in all three installation files.

No guest or hardware run was performed. Pan was observed at the
`USB_MOUSE_EVENT` seam. The existing NT class delivery consumes vertical
wheel detents and leaves Pan unused.
