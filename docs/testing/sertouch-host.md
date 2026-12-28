<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHMON serial touch host readings

The Win32 host suite ran with stubbed serial communication and input
injection. It exercised exclusive open failure, setup failure with
restoration of the previous line settings, ELO packet decoding through a
fitted engine, a tap and drag, button release on port loss, reason 55 and
the bounded retry window, reopening and waiting for a finger-up packet,
virtual-desktop coordinates, and extended scan-code key down and up.
The existing pipe and stale-open fixtures ran in the same suite.

| Command | Exit | Observation |
|---|---|---|
| `src/win32/test/test.cmd` | 0 | The original serial fixture passed. Each of the six altered copies failed its targeted assertion with exit 255. The other Win32 fixtures passed. |
| `python -B src/win32/rdchmon/build.py` | 0 | Built the x86 RDCHMON.EXE used by the NT x86 and x64 packages. |
| `python -B src/win32/check-imports.py --nt31 RDCHMON.EXE` | 0 | The baseline and rebuilt image each had the same 185 named imports in four DLLs. SendInput and the optional coordinate helpers are looked up at run time. |
| `python -B src/include/gen_rdchset.py --check` | 0 | The generated settings header matches the settings tables. |
| `python -B scripts/check_settings.py` | 0 | The agent uses the generated setting names and the engine recognizes the generated mappings. |

The log-key inventory gate passes (`python scripts/check_log_keys.py` exits 0).

The Win32 reader publishes typed device status and stream results.
Calibration receives decoded contacts. Raw serial bytes stay in the
decoder path, and generated scan codes stay in input delivery.

These are host and image readings. Windows guest playback and physical
serial hardware are pending under 5t.7.
