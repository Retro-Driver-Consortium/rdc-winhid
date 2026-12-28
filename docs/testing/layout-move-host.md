<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Layout move (T1b) host checks

Record 0001, section 20; record 0002, section 18; roadmap task 5t.2.

The layout move landed as a pure rename commit (5579775) followed by the
path-only fix-ups 555818f and 942f1cb, merged as 1486961. No tracked file
remains under the old `src/engine`, `src/i2chid`, `src/ps2`, `src/smbus`
or `src/touch` folders; `docs/provenance/path-map.txt` holds the old and
new paths.

The host suites were run on the tree that holds the move and every later
merge (6bdd4d7):

- `python src/nt/test/hosttest.py` on the Windows build host with MSVC
  6.0, the NT 4.0 DDK, WinDDK 7.1 and the platform checkout at the pinned
  commit: 312 PASS lines, no failure. Every altered copy the suite builds
  was caught. The x86 and amd64 `RDCTOUCH.SYS` builds passed their import
  and map checks.
- `sh src/core/touch/test/host/build.sh` under WSL with GCC: 13 gesture
  scripts, 187 core checks, 1505 descriptor and contact interface checks,
  1201 settings checks, 17 pad parity fixtures across 3 engines, 434 touch
  host checks, the T4 model fixtures and 72 hybrid touch checks, no
  failure.

The move changes no behaviour a guest can show, so it has no guest
reading.
