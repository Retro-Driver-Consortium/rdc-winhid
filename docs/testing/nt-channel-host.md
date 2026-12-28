<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT wheel and button channel host checks

The NT host suite uses MSVC 6.0, the NT 4.0 DDK, WDK 7.1 and the
pinned platform checkout. Set MSVC6DIR, NTDDKDIR, WINDDK71DIR and
PLATFORMDIR to those local inputs. Run python src/nt/test/hosttest.py
and scripts/check-platform-pin.ps1 with the pinned checkout.

## Before the change

The added control assertions failed on the legacy PS/2 image and on
the WDM SMBus and HID over I2C images. Get version did not advertise
the channel bits, and the short wheel wait, mouse wait and capture
requests returned invalid device request instead of buffer too small.
The added RDCHMON logic checks failed to build under MSVC 6.0 because
MonWheelBytes was missing (C4013 with warnings treated as errors).

## Fixtures

The input port fixture uses the real driver's wait and route functions
with a simulated cancel spin lock, clock, file objects and console
session IDs. It checks the three wheel layouts, zoom isolation, held
counts, capture and its deadline, file ownership, session handover,
cancellation and rundown, WheelMode and the zoom gate. The WDM
fixture drives both PS/2 output paths and the engine's child and agent
routes. The control fixture checks dispatch, capability advertisement,
pending ownership and the shutdown and deletion hooks.

The RDCHMON logic fixture records injected actions. It checks layout
selection, an already-held Ctrl, the time from the last detent, release
on interruption and the rule that only a successful make permits a
break. The build checks the helper's direct imports against NT 3.1
and rejects a planted newer direct import.

The mutation copies are built outside the source tree by hosttest.py.
The fixtures exercise simulated input, kernel and session APIs. The
guest readings for Windows session changes, user-mode injection and
elevated windows remain open.


## Verification

The legacy input port fixture passed 50 checks. The WDM input port
fixture passed 80 checks each on its Vista and 7 profiles and 77 checks
on each of its seven other version profiles. The control fixtures passed
242 checks on legacy PS/2 and 445 checks each on WDM SMBus and HID over
I2C. The PS/2 WDM fixture passed 1218 checks. The 26 mutations added for
this slice were all caught.

The three legacy driver images passed the NT 3.1 through 4.0 import
checks. The three WDM images passed the Windows 2000 x86 and XP x64
import checks. RDCHMON passed its NT 3.1 import check, and the planted
GetVersionExA import failed that check.

The confined host run reported 435 passed steps and zero failures.
It skipped the disposable clone and staged-addition fixture because
that fixture writes Git metadata. The platform pin check passed for
72 referenced files. The separate pin check and the suite's read-only
platform and staging checks cover the actual checkout used by the builds.
