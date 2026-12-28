# K1 HID baseline

Single host reading on WSL with GCC x86 multilib and the platform
checkout at the commit in src/platform.commit. The baseline captures
the pre-split walker, NT keyboard and pointer parsing, and the DOS/9x
pointer decoder. The production sources stayed at the baseline revision.

| Build group | Scenarios |
| --- | ---: |
| nt-legacy | 16 |
| nt-wdm | 16 |
| dos9x-plain | 6 |
| dos-redirect | 6 |
| dos9x-pkg-hid | 6 |
| Total | 50 |

Set PLATFORMDIR to the WSL path for the pinned platform checkout. Run
these commands from the repository root.

| Command | Exit | Observation |
| --- | ---: | --- |
| `sh src/core/hid/test/trace/run-trace.sh --capture out/k1-hid-capture` | 0 | Captured 50 scenarios and a manifest, then placed them under the trace directory. |
| `sh src/core/hid/test/trace/run-trace.sh --check-golden` | 0 | Verified all 50 frozen files. |
| `sh src/core/hid/test/trace/run-trace.sh` | 0 | Replayed all 50 scenarios byte for byte against the unchanged sources. |
| `sh src/core/hid/test/trace/run-trace.sh --mutations` | 1 | Both NT keyboard-consumer traces differed after changing the MapUsage case for usage 85h in a temporary copy of hidin.c. The runner removed the copy. |
| `python -B scripts/check_names.py` | 0 | Name check passed. |
| `python -B scripts/check_log_keys.py` | 0 | Log-key check passed with the existing inventory. |

The NT host fixtures can be rerun at the split revision with Windows
Python and MSVC 6.0. Set PLATFORMDIR, MSVC6DIR and NTDDKDIR to Windows
paths. See the [split test record](k1-hid-split.md) for the six HID
fixtures and their mutation results.

| Command | Exit | Observation |
| --- | ---: | --- |
| `python -B src/nt/test/hosttest.py --hid-only` | 0 | Platform pin, input header, staging, all six fixtures and their mutation blocks passed at the split revision. |

The NT trace flag sets match thidin and thidin_wdm. The latter enables
PLAT_HIDI_WDM. The separate tptp_wdm test and the shipping WDM image
build use RDC_WDM_PINCH. The DOS core's forced dosi2ctrace.h and
DOS_I2C_REDIRECT give it its own build group. No guests ran.
