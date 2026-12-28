# Program Manager protocol readings

Use the NT 3.1 through 4.0 Setup kit environment. Set REPO to the
repository root and run these commands from a scratch output directory.

```bat
cl /nologo /c /O1 /Gy /W3 /WX /Gs4096 "%REPO%\tests\guests\progman-readings\pmprobe.c"
link /nologo /nodefaultlib /opt:ref /entry:ProbeEntry /subsystem:windows,3.10 /stack:1048576,4096 /out:PMPROBE.EXE pmprobe.obj kernel32.lib user32.lib advapi32.lib
```

Boot a clean disposable overlay through the guest queue with COM1
captured and the executable on read-only media. Log on as an
administrator and launch PMPROBE.EXE once. The worker writes
`PMPROBE BEGIN` and `PMPROBE END` around the readings.

Requests show the DDE transaction result, DDE error, byte count, and
exact CF_TEXT bytes alongside a printable rendering. Execute returns an
acknowledgement and transaction status without a CF_TEXT payload.
The group file census prints actual read lengths and FNV-1a hashes
before an execute, immediately after it, and two seconds later.
The failure cases use a missing item and an empty AddItem after
ReplaceItem. The scope case uses distinct item names for the proposed
personal and common instances of RDC PROBE.

On NT 4.0 the probe records the active desktop and its DDE reply,
then targets a separately started Program Manager process by PID.
The same worker tries a fresh ShellLink load after saving to each
registered common folder and deletes the test link. The COM1 log
records HRESULTs and the loaded target. Group and link writes belong
only on a disposable overlay.
