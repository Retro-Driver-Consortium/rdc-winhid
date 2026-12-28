# K1 HID baseline traces

From the checkout root in WSL or Linux, set `PLATFORMDIR` to the pinned
platform checkout or an export named `platform-<pin>`, using a Linux path.
Python 3.9 or later and GCC with x86 multilib are required.

```sh
sh src/core/hid/test/trace/run-trace.sh --check-golden
sh src/core/hid/test/trace/run-trace.sh
sh src/core/hid/test/trace/run-trace.sh --capture out/hid-capture
sh src/core/hid/test/trace/run-trace.sh --mutations
```

Replay verifies the SHA-256 inventory before compiling and checks scenario
paths and bodies byte for byte. Each file starts with its build group and
LF-normalized Git blob IDs of the captured sources, fixture definitions
and selected headers. The descriptor line identifies the exact descriptor
by byte count and SHA-256. Capture writes the same layout and a manifest
to a new directory. The frozen header preserves the original inputs when
replay runs against later revisions.

The runner places compiler output and the instrumented walker copy in a
temporary directory under `out/`. The walker records each Input, Output
or Feature callback and the final report table. The traces also record
parsed layouts, field values, boot conversion, set 1 events and callback
batches, simulated clock ticks in milliseconds, LED payloads and callbacks,
and DOS/9x pointer callbacks. Key data comes solely from the synthetic
fixtures. The consumer and system collections exercise report ID filtering,
alongside the keyboard-page usages that reach the baseline `MapUsage`.

| Group | Source configuration | Scenarios |
| --- | --- | ---: |
| `nt-legacy` | `thidin` host defines, including `PLAT_HIDI_TOUCH` | 26 |
| `nt-wdm` | `thidin_wdm` host defines, adding `PLAT_HIDI_WDM` | 26 |
| `dos9x-plain` | The walker with no host options | 6 |
| `dos9x-pkg-hid` | `WIN9X` and `PKG_HID` from `src/vxd/build.cmd` | 6 |

The NT groups use the same defines as the corresponding keyboard fixtures
in `hosttest.py`. Its separate PTP fixture and WDM image checks use
`RDC_WDM_PINCH`. On legacy NT the keyboard fixture observes
`OsKbdInput`. On WDM it observes the callback registered with
`HidExtSetKbdOutput`. The DOS/9x fixture observes the arguments to
`plat_mouse` and `plat_mouse_abs`. These are host readings.

Scenario filenames are the stable replay keys. A missing or extra
scenario, an unlisted difference or a stale ledger entry fails replay.
The ledger holds exact replacements approved by a design decision.
Each row identifies one scenario, a decision and
the exact contiguous old and new trace lines.

`--mutations` changes one `MapUsage` case in a temporary `hidkeyboard.c`
copy. A build and replay that finds the required scenario difference
returns 1. A missing expected difference or a build or inventory failure
returns 2. The temporary copy is removed after the run.
