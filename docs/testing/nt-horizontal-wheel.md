<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT horizontal wheel host checks

Ran `python -u src/nt/test/hosttest.py -PlatformDir <pinned checkout>`
on Windows using MSVC 6.0, the NT 4.0 DDK and WDK 7.1. The suite exited
zero. Platform staging and pin checks, input defaults and INF checks,
header contracts and kernel compiles passed. The `platps2`, `platsmb`
and `plathidi` images passed the build, map and import checks in all
three configurations (legacy, x86 WDM and amd64 WDM).

The suite ran these 22 host executables.

- `tptp`, `tps2pad`, `talpsmodel`, `tps2give`, `tsmbtp`, `thidin`,
  `thidin_wdm`, `ti2cpm`, `ti2cstart`, `tsmbpm`, `tsmbstart`, `tsmbown`
- `tpadif`, `thidiimg`, `tentry`, `tentry_null`, `tentry_mixed`, `tboot_rel`,
  `trefdriver`, `twdm`, `tinputops`, `tinputops_wdm`

The WDM input fixture ran in separate processes for simulated Vista, 7,
2000, XP, Server 2003, NT 4.0 and NT 3.51 versions, a missing version
export and a later version (6.2). Vista and 7 passed 35 checks each.
The callback received +240 for two detents to the right and -120 for
one detent to the left. The combined report put the horizontal record
after the vertical wheel, button and movement record. Turning on
MouseInvertWheel reversed both relative scroll values. The other
versions passed 32 checks each and delivered no record for Pan alone.

The mutation checks caught all 197 altered copies. The four Pan copies
reversed the sign, removed the version gate (run as XP), omitted the
delta multiplier, or used the vertical wheel flag. Each failed a Pan
assertion. A separate build of the current WDM fixture against the
pre-change ntinput.c failed four Pan assertions each on simulated Vista
and 7 and passed on simulated XP.

No guest or hardware run was performed.
