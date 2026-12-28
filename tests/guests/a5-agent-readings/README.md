# A5 Setup monitor reading

The probe uses the production Setup monitor and file ports. It copies
its own image to the installed path and captures the installed file. It
starts a test window from the same-name image on the media, reads its
state and calls the stop port while that foreign child runs. It then
launches the installed copy, calls the stop port, and reads back the
process state and exit code. Where the kernel image name is available,
three more installed children follow: one exits with input owed, one
keeps its window, and one marks its window released and stays running.

Build NT Setup first. From the resulting `nt3-4` directory, with the
same kit environment and `REPO` set to the repository root, run:

```bat
cl /nologo /c /O1 /Gy /W3 /WX /Gs4096 /I"%REPO%\src\nt\setup" "%REPO%\tests\guests\a5-agent-readings\a5probe.c"
link /nologo /nodefaultlib /opt:ref /entry:AgentProbeEntry /subsystem:windows,3.10 /stack:1048576,4096 /out:A5PROBE.EXE a5probe.obj realsys.obj portrestart.obj portboot.obj portfile.obj chkstk.obj kernel32.lib user32.lib advapi32.lib
copy A5PROBE.EXE RDCHMON.EXE
```

Place both images on read-only media and boot a disposable writable
overlay through the guest queue with COM1 captured. Use a clean
installation with no RDCHMON at the installed path. Log on as an
administrator and launch A5PROBE.EXE from the media. The probe leaves
its test image in the overlay.

A successful COM1 reading has stage zero and zero for launch and
inspect. The foreign read (`foreign`) and the foreign stop (`fstop`)
are pending (2) on the legacy desktop and zero on Windows 2000 and
later; in both cases the foreign child must survive the stop call.
`bound` is 1 when the kernel names both the primary image and the image
mapping (XP and later). With it, the owned read, stop and readback are
zero and `exit` is 52484d00 (released). `owed` is 6/52484d01 (held for a
restart, input owed), `keep` is 6/1 (held for a restart, child alive) and `linger`
is 0/0 (released mark read, child ended). Without it, as before XP, the
owned read and the stop are pending and the installed child survives
them; the probe ends that child itself.

Stage 2 means the installed file could not be captured as present; the
inspect field gives its port status. Stages 3 and 4 are the foreign
read and the foreign stop. Stage 5 means the installed child did not
reach its test window; the launch field gives the CreateProcessA error
or WAIT_TIMEOUT (258). Stages 6 and 7 are the owned read and the stop,
and stages 8 to 10 the owed, kept and lingering children.
