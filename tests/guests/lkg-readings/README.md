# Last Known Good selection reading

Build the probe in a scratch directory with the NT Setup kit environment
and REPO set to the repository root.

```bat
cl /nologo /c /O1 /Gy /W3 /WX "%REPO%\tests\guests\lkg-readings\lkgprobe.c"
link /nologo /nodefaultlib /opt:ref /entry:LkgProbeEntry /subsystem:windows,4.0 /out:LKGPROBE.EXE lkgprobe.obj kernel32.lib advapi32.lib
```

Place LKGPROBE.EXE on read-only media and boot a disposable NT 4.0
overlay through the guest queue with COM1 captured.

`LKGPROBE.EXE <tag> [mark]` takes a tag of 1 to 16 letters or digits
and writes one COM1 line:

```
LKG tag=<tag> [Mark=written] Current=X Default=X Failed=X LastKnownGood=X Marker=X LkgMarker=X
```

Each X is eight hexadecimal digits, `absent` for a missing value in an
open key, `error:` with the Win32 error of a failed open or read, or
`invalid:` with the registry type of a value with the wrong type or
size. The first four fields are the SYSTEM\Select DWORDs. Marker is
the DWORD `RdcLkgMarker` under CurrentControlSet\Control. LkgMarker is
the same value under ControlSetNNN\Control for the LastKnownGood
number, or `none` when that number is not a DWORD from 1 to 999. With
`mark`, the probe first writes `RdcLkgMarker` = 524C4B47 into the
current set's Control key, flushes the key and reports `Mark=`. A
missing or malformed tag gives `LKG tag=invalid usage` and exit code 4.

The leg gives every probe invocation a new tag and accepts only the
COM1 line that carries it, so a delayed line from an earlier run cannot
count as a later reading. It logs on, waits a minute for logon to copy
the current set to Last Known Good, marks the current set and probes
again. The baseline establishes distinct sets only when Marker is
524C4B47, Current equals Default (so the marker is in the default set),
LkgMarker is `absent` and LastKnownGood names another set. The leg then restarts with RDCOFF.EXE, presses Space at
the loader prompt, waits for the recovery menu, presses L to select
Last Known Good and, when the menu offers D to switch back to the
default, presses Enter to boot. After logon it probes once more.

| Result | Exit code | Condition |
|---|---|---|
| `result: last known good selected` | 0 | Current, Default and LastKnownGood are set numbers 1 to 999, Marker `absent`, Current equals the baseline LastKnownGood (the saved set booted) and Failed equals the baseline Default |
| `result: inconclusive (...)` | 2 | Distinct sets not established at baseline (including a zero or out-of-range set number), the default set booted (Marker present), Select unchanged, or any other set change, including a new set number without the marker |
| error text | 1 | No probe line, an unexpected line format, an unreadable Current, Default or LastKnownGood, a failed marker write, or a loader screen not captured |

The guest log line `exit <code>, seconds <n>` ends every run.

`test_guest.py` checks the line parser and these classifications on the
host, including a set change that is not the saved Last Known Good set.

## Queue setup

Copy leg.ps1 and guest.py into the winhid-a2 scratch stage. Put
LKGPROBE.EXE and the guest reboot helper RDCOFF.EXE in medium/ under
that stage. Keep site.json beside the scripts in the scratch stage.
Stage the whole folder (leg.ps1, guest.py, site.json and medium/) as
one unit; guest.py and the medium are read from the folder leg.ps1
runs in.

Under site.json's machines key, supply entries with queue_machine
values local and box3. Each entry gives python (the interpreter
executable), vm (the writable VM root), qemu (the emulator executable),
rig (the directory containing the guest helper), and images.nt4.path
(the verified nt40-std-pic.img base). The box3 entry also gives
queue_root and pylib (the interpreter library directory). Use the
paths as seen on each selected machine.

The queue runs leg.ps1 with owner winhid-a2 and an ID of the form
winhid-a2-lkg-nt40-r<N>. For an input check the queue sets
GUESTQ_MACHINE=local and GUESTQ_DRYRUN=1. A real run requires box3
and a matching GUESTQ_RROOT. It uses TCG and keeps a fresh overlay
and serial.log under the configured VM root in winhid-a2/<job-id>.
The queue log includes every tagged COM1 reading and the result line.
