# Serial touch guest readings

The NT readings cover the kernel driver leg of design record 0002,
sections 26.2 and 26.4, on NT 4.0 and on NT 3.1, 3.5 and 3.51. Use the
shared E0 rig. NT 4.0 uses the Standard PC base used by the I2C reading,
`nt40-std-pic.img`. NT 3.1, 3.5 and 3.51 use `nt31-base.img`,
`nt35-base.img` and `nt351-base.img`. The wrapper takes the Python
executable, stock emulator executable, base image, directory containing
the shared run_e0.py, writable work root and system (`nt4`, `nt31`,
`nt35` or `nt351`, default `nt4`), in that order. Submit it through the
shared guest queue with one guest and the system's base. It uses the
first three ports of the assigned block for the monitor, display and
COM1 socket.

## Stage

Build from the driver tree with the pinned platform checkout and the
usual NT build kits. The stage command checks the shared test inputs.

    python -B src/nt/build.py rdctser
    python -B src/nt/test/stage.py

Copy this reading directory into the queue stage. Put rdctser.sys from
out/host/nt/nt4, RDCTSER.REG and RDCTSER.INI from src/nt/inf, and, for
NT 4.0, the shared NT 4.0 RDCOFF.EXE into its pkg directory. The NT 3.x
legs do not use RDCTSER.REG or RDCOFF.EXE. Build sprobe.c into that
directory with MSVC 6.0 and no C runtime, because the MSVC 6.0 runtime
imports kernel32 functions that NT 3.1 does not export. The one image
serves all four systems. Check its imports against NT 3.1.

    cl /nologo /W3 /WX /O1 /Zl /c sprobe.c
    link /nologo /nodefaultlib /entry:entry /subsystem:windows,3.10 /machine:x86 /out:pkg\SPROBE.EXE sprobe.obj kernel32.lib user32.lib advapi32.lib
    python -B src/win32/check-imports.py --nt31 pkg\SPROBE.EXE

With RDCTSER_SPROBE set to the built image, the no-guest suite also runs
`SPROBE.EXE install RDCTSER.INI "COM1 9600 elo" dry` on the host. That
checks that the INI's writes equal those of RDCTSER.REG and SERIAL.REG,
and that altered INIs are refused.

## Read

On NT 4.0, SPROBE.CMD runs `SPROBE.EXE probe`, which writes its report to
COM2 itself. Stage the two files from one checkout: a probe and a batch
file of different versions leave the probe lines out of COM2 or report
`E0 SERIAL FAILED`, and the reading fails. The first boot uses an overlay with the two serial ports present and
RDCTSER absent. It plays a tap and a drag and checks that the guest
cursor stays still and the window receives no input in either window.
It then copies RDCTSER.SYS and imports the shipped NT 4.0 registry
file. SERIAL.REG selects explicit SmartSet framing on COM1 at 9600.
The INI is staged with the package and is for NT 3.x.

The second boot plays the same packets. The saved-run check compares both
COM1 capture files with the full expected packet stream. COM2 captures the kernel service
state, the port device names, DEVICEMAP and the probe's cursor positions
and mouse messages. The probe queries the NT object directory because
DEVICEMAP alone does not establish that the device objects exist. The
judge requires a running RDCTSER service, both port objects mapped to
RDCTSER, and the stock class map for PointerClass0. The class connection
is inferred from cursor delivery during serial playback with that class
map and the no-driver control. The tap must move the cursor and send
a left click at the target. The drag must move the cursor while the
left button is held and release near its endpoint.

After the last phase the probe reports the final service state. The
control boot still has no RDCTSER service before installation. The reading
boot keeps RDCTSER running and COM1 silent, so the reader remains in its
normal idle read loop going into shutdown. The probe samples service state
and playback records the last byte sent. The rig does not trace individual
kernel read requests. Both boots log the power-off command before calling
RDCOFF.EXE. The staged command uses RDCOFF's default Windows shutdown
request for the NT 4.0 Standard PC HAL. The clean-poweroff check requires
Windows shutdown to finish on both boots within 60 seconds of observing
each marker. Each boot's poweroff entry in result.json records the
outcome and elapsed seconds. An `exited` entry requires QEMU exit code
zero. A `safe-screen` entry records the NT 4.0 "It is now safe to turn
off your computer" message on the 640x480 VGA screen before the rig
quits QEMU. The rig saves that screen with the boot's name. A guest
reboot keeps QEMU running. A timeout, nonzero QEMU exit or missing
completion entry fails the saved-run check.

The work folder retains the per-boot logs, sent bytes, screenshots,
overlay and result.json. Recheck a saved reading or run the judge's
no-guest suite from this directory.

    python -B run_serial.py check RUN_FOLDER/nt4
    python -B test_serial_judge.py

## NT 3.1, 3.5 and 3.51

The NT 3.x legs use the same two boots, playback and judge. NT 3.1 runs
on a 486 with 32 MB. NT 3.5 and 3.51 run on a Pentium with 64 MB. NT 3.51
also has no local APIC and uses `-icount shift=auto,sleep=on`, as in the
NT 3.x machine options of the rdc-usb-windows NT rig. The rig logs on as
Administrator. Only the first logon on the overlay needs the extra Enter.
It then opens File, Run in Program Manager.

NT 3.x has no regedit import and RDCOFF.EXE does not load on NT 3.1, so
the medium holds SPROBE.EXE and PKG with RDCTSER.SYS and RDCTSER.INI.
The Run command is `SPROBE.EXE run <drive> <boot>`. It opens COM2 at
115200 baud and reports the boot marker and the same probe lines as on
NT 4.0. On the control boot it copies RDCTSER.SYS into
system32\drivers. It then writes the REGINI subset of RDCTSER.INI with
the registry API. That subset has key lines, `Name = REG_SZ text`,
`Name = REG_DWORD number` and `;` comments. It also writes
Parameters\SerialTouch="COM1 9600 elo", waits five seconds and reports
the install marker. Both boots report the power-off marker. SPROBE then
asks for the shutdown RDCOFF.EXE requests by default, `EWX_SHUTDOWN` with
`EWX_FORCE` and the shutdown privilege.

NT 3.x shutdown ends at a "Shutdown Computer" box that says "It is now
safe to turn off your computer." SAFE_SCREENS in run_serial.py holds the
rows, columns and digest of that message for each system. The rig saves
the matching screen as `screens/<boot>-shutdown.ppm` and as a picture. A
saved-run check matches the saved screen again and refuses a safe-screen
entry without it. A shutdown that times out saves its last screen. To
record the message of another display, print the digest of the text's box
from a saved screen. The NT 3.x shutdown limit is 120 seconds, and the
NT 4.0 limit stays at 60 seconds.

    python -B run_serial.py glyphs RUN_FOLDER/nt31/screens/control-shutdown.ppm TOP BOTTOM LEFT RIGHT
    python -B run_serial.py check RUN_FOLDER/nt31


## Logged-in desktop and static VxD readings

Pass the desktop wrapper one positional profile (2000, xp, 98se, 98fe,
me, 95rtm or 95osr2). On 95, 98 and Me a second argument, `stress`, adds
the port stress run below.
Use a fresh overlay per profile and submit through the guest queue. The
stage contains desktop-leg.ps1, run_desktop_serial.py, run_serial.py,
serial_judge.py, pkg and a copy of the shared E0 guests directory at
rig/guests. Keep run_e0.py, qemuguest.py, screens.py, rig98 and
screen-templates in their original locations within that copy. Exclude
job outputs, runs, logs and temporary files. The guest subfolder
must contain E0SETUP.BAT, E0POLL.BAT and E0SETUP.REG for 98 SE and Me.
For 2000 and XP it must contain E0SETUP.CMD, E0POLL.CMD, E0RUN.VBS,
E0SETNT.REG and E0OFF.VBS. Windows 2000 uses the last two during set-up
and shutdown. The Windows 95 and 98fe profiles use the 98 SE and Me files and also
need boot95/Boot.img, the MS-DOS 7.1 boot floppy of the OSR2 floppy set.
The runner refuses any other image by its SHA-256.

On a remote box, GUESTQ_RROOT supplies the root for vm, bases and
tools/python/python.exe. Locally, set RDC_WINHID_VM and RDC_WINHID_BASES
or put vm and bases in the stage's site.json. The wrapper finds
python.exe on PATH locally. Set RDC_WINHID_PYTHON to override the
Python path or RDC_WINHID_QEMU_DIR to override the QEMU directory.
QEMU defaults to winhidi2c/qemu under the VM directory, with an optional
local qemu entry in site.json when RDC_WINHID_VM is unset.

Windows 2000 uses win2k-clean.qcow2 from the bases directory, with
w2k-sp3.qcow2 as the fallback. XP uses winxp-base.qcow2 from the bases
directory when GUESTQ_RROOT is set. Locally, XP looks first under
hcdperf/bases in the VM directory, then in the bases directory.
Windows 98 SE uses w98se-nonusb.qcow2. Me uses
winme-fat16-base.qcow2 locally and winme-stock-base.qcow2 when
GUESTQ_RROOT is set. Set RDC_WINHID_BASE_2000, RDC_WINHID_BASE_XP,
RDC_WINHID_BASE_98SE or RDC_WINHID_BASE_ME to use another base path.
Windows 95 uses win95-rtm-first.img (4.00.950) and dos-win95-osr2.img
(OSR2, 4.00.1111) from the bases directory. Locally they fall back to
win95/base/first/disk.img and win95/base/osr2/disk.img in the VM
directory. RDC_WINHID_BASE_95RTM and RDC_WINHID_BASE_95OSR2 override
them. The OSR2 base is the plain OSR2 installation that the other
Windows 95 readings use. The OSR 2.1 base adds only the USB supplement,
which a serial reading does not need. 98fe (4.10.1998) uses w98fe-base.img,
or RDC_WINHID_BASE_98FE, and the Windows 95 set-up, machine and time limits.
A missing file is reported as `missing: <path>` with exit code 4.
The standard Windows 2000 profile expects the Standard PC HAL and a
working desktop logon.

On Windows 2000, setup stalled behind an auto-opened D: Explorer window
in `winhidser-j14-2000-f`. Closing that window fixed the stall. Setup then
stalled behind a restart prompt over an inactive Explorer window in
`winhidser-j25-2000`. Handling the restart prompt and the inactive
Explorer window fixed that stall.

The wrapper uses GUESTQ_PORTBASE for the monitor, display and COM1.
Each job writes to runs/GUESTQ_ID beside the stage directory.
GUESTQ_DRYRUN=1 with GUESTQ_PORTBASE=0 checks the inputs and imports the
modules without starting QEMU or creating a run directory.

The shared rig boots the fresh overlay once to install the poller using
E0SETUP. This one-time bootstrap uses the shared rig's screen-checked
Run handling and records its confirmation in serial-setup.log. For
each subsequent boot the host places E0LEG.BAT or E0LEG.CMD on the
medium with the appropriate SDESK.EXE argument. The logon poller finds
the medium and launches the probe without a keyboard Run dialog. The
control and reading boots share the overlay. The poller leaves COM1
available for touch input.

The Windows 95 set-up boot reads and types into no Windows screen. The
OSR2 boot floppy starts MS-DOS with its own AUTOEXEC.BAT and CONFIG.SYS.
The floppy batch copies E0POLL.BAT and E0SETUP.REG from the medium (D:)
to C:\E0. It deletes C:\AUTOEXEC.BAT, which is "@ECHO OFF" on both
bases, writes its own and reports `E0 SETUP OK 95` on COM1. At the first start from the
disk, before Windows loads, the new AUTOEXEC.BAT imports the poller's
Run value with the disk's own real-mode REGEDIT. It exports the Run key
again and does not repeat the import once the value is there. Both bases
were installed without serial ports, so the same start also imports a
standard COM1 device (3F8h, IRQ 4) with the entries of MSPORTS.INF.
With that device the driver's first open of COM1 can find the port
already open (error -2) while Windows starts. RDCHID tries again every
two seconds. The no-port-refusal check accepts that one refusal when the
next line about COM1 says it is served, and no other.
The first release's REGEDIT refuses the floppy's MS-DOS 7.1, as the
Windows 95 installer readings of rdc-usb-windows record. On Windows 95
E0LEG.BAT starts SDESK.EXE without waiting. The poller's console then
ends before the probe restarts Windows, because a console still running
at shutdown holds Windows 95 at a "Closing - E0POLL" box. The Windows 95
machine is the one the bases were installed on: pc without USB, a
Pentium, 64 MB and `-icount shift=2`. The runner allows three times
longer for each boot.

COM1 receives identical SmartSet bytes in the control and reading boots. The initial
untouch packets let the reader establish framing without a press.
On Windows 2000 and XP, COM2 captures the desktop probe in
`serial-control.log` and `serial-reading.log`. On 95, 98 SE and Me, SDESK
tries Win32 LPT1, which QEMU captures in `parallel-<boot>.log`. If LPT1
does not open and the emulator debug port responds, SDESK writes to
port 0xE9, which QEMU captures in `debugcon-<boot>.log`. The host uses
the non-empty capture to time playback, and the judge requires exactly
one non-empty capture per boot.

Build SDESK.EXE from desktop_probe.c with the x86 Win32 kit, Windows
subsystem version 4.00, and the following inputs from src:

- Include directories include, core/calib and core/store.
- Compile core/calib/calib.c, core/store/rdchbind.c,
  core/store/inifmt.c, core/store/rdchcrc.c and core/diag/rdchdiag.c.
- Link user32, gdi32 and advapi32.

The stress run also needs PORTS.EXE, built from port_stress.c with the same
kit and subsystem version, include directory src/include and the libraries
user32 and advapi32.

Place SDESK.EXE in pkg. The 2000 and XP stage also needs RDCHMON.EXE from
src/win32/rdchmon/build.py. The 98 SE and Me stage needs RDCHID.VXD
from src/vxd/build.cmd, RDCMOU.DRV and RDCWHL.EXE from
src/vxd/build-win.cmd, and RDCSTAGE.EXE built from the adjacent RDCHID
reading. Use the pinned platform checkout for the two 9x builds. The
95 stage uses the same 9x package. SDESK.EXE and RDCSTAGE.EXE import
only functions that the KERNEL32, USER32, GDI32, ADVAPI32 and SHELL32 of
both Windows 95 bases export.

For a reading with no controller named, build SDESK.EXE with
`/DSDESK_SERIAL_AUTO`: on NT it then writes SerialTouch=COM1 and keeps the
same ELO fit, so the tap and the drag pass only if the agent recognizes the
controller from the packets and then applies that fit.

On NT, the probe copies the agent and writes an explicit ELO selection
and a verified identity fit to the serial binding. It launches the
installed agent in the logged-in desktop and matches the agent window
to its process. The fixture exercises delivery with a previously
verified fit. The agent cannot serve the logon screen.

On 9x, the probe copies the driver and mouse helpers, uses the RDCHID
stager for static loading and mouse binding, and writes SerialTouch=COM1.
On the installed boot, it reads the VxD log through its control
interface after playback. The judge requires the COM1 setup line and
rejects port refusal evidence.

Each boot draws the tap point and the drag path in a foreground
window.

The observed explanation is that Windows sends WM_MOUSEMOVE when a window
is shown under a still pointer or when pointer capture or the foreground
window changes. The judge tolerates only moves at exactly the playback
window's start position, with no button events and no cursor movement.

The installed boot must deliver motion and a left button press and
release near the drawn points, with intervening motion during the drag.
Captures, sent bytes, screen images, artifact hashes and the verdict are
in the per-profile run folder.

### Port stress run

`desktop-leg.ps1 GUEST stress` checks that RDCHID's port opens and another
program's do not block each other. It adds a COM2 device and runs PORTS.EXE,
which opens and closes LPT1 and COM2 without a pause from a thread that owns
a window. Its report goes to the emulator debug port 402h, `ports-<boot>.log`,
so it needs no port of its own.

- On the control boot PORTS.EXE opens the ports before RDCHID is installed. This
  is not judged: on 98 SE and Me COM2 exists only from the next start on.
- Two boots, `force` and `stop`, follow the installation. PORTS.EXE waits
  until RDCHID serves COM1 and goes on opening ports for three seconds. It then
  requests a forced restart while the opens go on, or ends its opens and
  requests a shutdown. RDCHID holds COM1 in both. A shutdown during the opens
  is not used: Windows 95 OSR2 and 98 SE can stand still in it without RDCHID.
- On the reading boot it waits for service as well. It then changes the baud
  rate and reloads RDCHID 60 times, restores the setting, and waits for
  service after each reload. The tap and drag follow, after the restart, the
  shutdown and the reloads.

The judge reads the saved logs. It requires all 61 cycles, and RDCHID's log
to show COM1 opened with the other baud rate each time. The other program's
opens must continue between the listed cycles. Every COM2 open must succeed,
and every LPT1 open too unless Windows has no LPT1 device (error 2). After
the forced restart the BIOS must start again. After the shutdown it must
not, and QEMU must end by itself with exit code zero.

On Windows 95 (4.00.950) KERNEL32 can stop a forced restart with a fatal
exception at 0137:BFF76510, also without RDCHID. On that system the rig
presses Enter when the screen shows exactly that message, and saves the
screen as `force-message-<n>.png`. Any other stop fails the run.

    python -B run_desktop_serial.py check RUN_FOLDER/PROFILE
    python -B test_desktop_serial.py

## Guest reading records

- [NT 3.1 to 4.0 RDCTSER.SYS](../../../docs/testing/rdctser-guest.md)
- [Windows 2000 and XP RDCHMON](../../../docs/testing/sertouch-guest.md)
- [Windows 95, 98 SE and Me RDCHID.VXD](../../../docs/testing/serial-9x-guest.md)

These legs used emulated serial ports. They did not cover real serial
hardware.
