# A1 Setup boot token reading

A1PROBE is the serial probe used for the warm-restart readings in
[the NT Setup host record](../../../docs/testing/nt-setup-host.md#a1-legacy-setup-boot-token).
It links the production boot, file and system ports and uses the Setup
lock and volatile witness key. It applies to NT 3.1 through 5.x, where
the volatile token is the boot evidence; on NT 6.x Setup reads the
event log instead and the probe reports status 13 without testing.

Build NT Setup with the kit and `src/nt/setup/build.py` as described in
[Build and test](../../../docs/build-and-test.md). From the resulting
`nt3-4` directory, use the same kit environment. Set `REPO` to the
repository root and run the following in a command prompt.

```bat
cl /nologo /c /O1 /Gy /W3 /WX /Gs4096 /I"%REPO%\src\nt\setup" "%REPO%\tests\guests\a1-boot-readings\a1probe.c"
link /nologo /nodefaultlib /opt:ref /entry:BootProbeEntry /subsystem:windows,3.10 /stack:1048576,4096 /out:A1PROBE.EXE a1probe.obj realsys.obj portboot.obj portfile.obj chkstk.obj kernel32.lib user32.lib advapi32.lib
```

The release suppression probes use the same two commands with
`/DA1_SUPPRESS_RELEASE=1`, `2` or `3` added to `cl` and the outputs
`A1PRB1.EXE`, `A1PRB2.EXE` and `A1PRB3.EXE`. In the numbered
acquisition round, such a probe closes the owner handle without
`ReleaseMutex` and keeps the rest of the round unchanged.

Use the guest queue to boot a writable overlay with no network adapter,
a COM1 serial capture, and read-only media holding `A1PROBE.EXE`. Log
on as an administrator and run the probe once on a clean boot before
any Setup APPLY invocation. Keep the same overlay across a warm
restart and run the probe again before Setup runs.

Each boot should report an
`A1 probe 8 suppress 0 status 0 token ... repeat ... control ... locks 0 2 0 prepared 4 0 0 workers 0 0 0 omitted 3 0 threads 0 join 0 teardown 0 NT ...`
line on COM1. The probe revision follows `probe`. All result fields
use the `enum setup_status` values in `src/nt/setup/setupcore.h`. The
`locks`, `prepared` and `workers` fields give, for each of three
acquisitions, the lock result, the preparation result and the result
of the second-thread check. The first acquisition runs in preview, so
preparation must fail and write nothing. Before the second, a thread
takes the lock and exits holding it. The probe must then receive the
abandoned lock with `PORT_PENDING` and establish the token. The third
is a normal acquisition that reuses the token. Each acquisition is
released once on one path, and then a second thread must acquire the
lock. Both token reads are previews after release. The rounds stop at
the first failure, so no later round writes the token.

Before the first acquisition the probe opens a keeper handle to the
same mutex and keeps it open until it exits. Each second-thread check
therefore sees the mutex object of the round before it, never a new
one. After the token reads, a control round acquires the lock and
closes the owner handle without `ReleaseMutex`. The owner handle is
kept until its close succeeds. The second thread must then get
`PORT_CONFLICT`, shown first in `omitted`. The keeper handle releases
the mutex on every exit after the acquisition, and the second thread
must then get `PORT_OK`, shown second.

Each cleanup failure is reported in one place.

| Failure | Where it shows |
|---|---|
| Creating, joining, reading or closing a worker thread | `PORT_FAILURE` from that worker, `threads 1` and status 9. The rounds stop. |
| A worker that could not be joined | `join 1` as well. Its handles are left to process teardown. |
| Release or close in the second thread, or a failed close after its timed-out wait | `PORT_FAILURE` in `workers` or `omitted`. `teardown` is not set. |
| Release or close of the owner handle in a round | `teardown 1`. The round fails. |
| Close of the owner handle in a suppression round or in the control round | `teardown 1`, even when the recovery release succeeds. |
| Release through the keeper handle, when it is opened, after a suppression round or in the control round | `teardown 1`. |
| Close of the keeper or abandoned handle at the end of a run | `teardown 1`. Status 10 when all checks held. |
| Writing the serial line or closing COM1 | Exit code 12. |

The Setup lock reports `PORT_FAILURE`, not `PORT_CONFLICT`, when the
close of its handle after a timed-out wait fails.

| Status | Meaning |
|---|---|
| 0 | All checks held. |
| 1 | The two preview reads before preparation did not both hold without a token. |
| 3, 4, 5 | The first, second or third acquisition failed. |
| 6 | The two token reads disagreed. |
| 7 | The control round did not detect the missing release. |
| 8 | The keeper handle could not be opened. |
| 9 | A worker thread error voids the lock checks of that run. |
| 10 | All checks held, but a teardown close or release failed. |
| 11 | The Windows version was not recognised. |
| 13 | NT 6.x or later, where this probe does not apply. |

The exit code is the status. It is 2 when COM1 cannot be opened and 12
when the line was not written in full or COM1 could not be closed.

Compare the lines from both boots and require different tokens with
the same active control set. Launch the probe only once per boot,
because its first reads require an absent witness.

On a further clean boot of the same overlay, run one suppression probe
instead of A1PROBE. Repeat on separate clean boots for the other two.
`A1PRB1.EXE` must report status 3 with `workers 3 4 4`. `A1PRB2.EXE`
must report status 4 with `workers 0 3 4`. `A1PRB3.EXE` must report
status 5 with `workers 0 0 3`. Each line shows `suppress` with its
round number, and `threads 0 join 0 teardown 0` must hold.
