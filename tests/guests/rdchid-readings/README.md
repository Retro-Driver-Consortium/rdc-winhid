<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHID guest readings

This rig covers the PS/2, refusal and log readings, platform input-build
coexistence, and RDCHCF32 window and command-line saves from design record
0007, section 11. QEMU runs the Synaptics NAV50 PS/2 pad. Each leg starts
from a new qcow2 overlay and leaves the serial captures, screenshots,
package hashes, file read-backs and per-check and overall verdicts in
`runs/<run-id>/<guest>/result.json` and the files beside it. The `runs` folder is beside the stage folder so queue
re-staging cannot remove the files QEMU is reading. Dry runs create no run folder.
The original disk is a read-only backing file.

| Leg | Reading |
|---|---|
| `ptr-98se`, `ptr-me`, `ptr-95`, `ptr-98fe` | One finger moves the pointer and taps. Two fingers scroll in both directions without button events from injection start through the delivery allowance. Fingers moving down scroll down (a negative wheel delta, or SB_LINEDOWN on the 95 route). The 95 listener observes which wheel route the driver actually uses. The log identifies the pad and the report and settings are collected. |
| `levels-98se`, `levels-me` | One reading per level. Each gets a drag and keyboard input. Ordinary lines must be absent from `/log` and the same boot's report start head and ring at level 0. At levels 1 and 2, `/log` and the report's start head must each show the versioned startup banner and the pad identification. If the report says the start head is full, its ring can supply any missing startup line. The judge checks all three locations for keyboard privacy and packet lines. PS/2 and SMBus packet lines must be absent from all three locations below level 2. At level 2 at least one of the three must contain a PS/2 packet line with bytes. System and Drivers and logs must both report the level set for that boot. The `/log` startup banner at levels 1 and 2 must give that level and the staged driver's version. At level 2, `/log` starts with the pointer and touch report warning, and the report puts the warning immediately after the level in both System and Drivers and logs. Each section uses the level from its own read and omits the warning at levels 0 and 1. |
| `noirq-98se`, `noirq-me`, `noirq-95` | With the aux IRQ disabled, motion fails, refusal 34 is persisted, and the PS/2 device appears in Devices as "Not started - Why: no interrupt from the PS/2 mouse port". A restart without touching the pad reads the earlier refusal before changing Ps2Poll. On the next boot, opt-in polling restores motion and taps, persists reason 23, and reports "Served with fewer features - Why: no interrupt: polled" for the PS/2 device. During the polling drag the probe must receive A, X and Z, each down and up in order. |
| `coex-98se` | PLAT loads beside RDCHID. The initial PS/2, SMBus and touch pad refusals use reason 3. The platform switches permit RDCHID to drive the pad on the second boot, while the old platform version still holds the I2C client. |
| `cf32-98se`, `cf32-xp`, `cf32-nt4` | Checks the report, log, settings, snapshot and quick save switches. The window also exercises Save Report, Save Snapshot and Quick save through File. On 98 SE the judge checks the start queries and compares the raw and decoded snapshots with the served pad in the report. On XP and NT 4.0 the switch must refuse both attempts, and the window check verifies the unavailable notice and the empty snapshot folder. Both XP quick saves return a ZIP. |
| `smbxp` | XP x86 on q35 with the ICH9 SMBus function and the RMI4 pad at address 0x2c. Install the function and mouse child, then boot with `Smbus=1` and `SmbusTouchpad=0x002c`. A second cold boot uses `Smbus=2` and `SmbusTouchpad=0`, so discovery runs before the timeout permits a probe of the unlisted pad. Both reading boots require a started controller, pad setup traffic and two pointer movements. Discovery also requires a PNP0F13 log before attachment and a third movement after query-remove. After the restart the final boot requires the same controller started again with RDCSMB as its Service, the driver log's start and pad attachment, and a fourth movement. |

Stage this leg separately with `stage.py --shared <winhidi2c-stage>
--smb-tools <folder>`, the SMBus model build and the x86 WDM RDCSMB
build. Pass the winhidi2c staging root that contains `rig/guests`.
Staging rejects a shared rig whose `run_e0.Reading` constructor cannot
accept the `profile` keyword. The tools folder supplies
`E0CM.EXE` and `TDEVINST.EXE` from the XP I2C rig. Use the shared XP
poller and `winxp-base.qcow2`. The XP disk uses PIIX3 IDE primary master
on q35. Its logical geometry (1024 cylinders, 255 heads and 63 sectors)
matches SeaBIOS on the `pc` machine where the base was installed. Without
the override, SeaBIOS gives the XP disk 16 heads on q35 and the boot sector
reports a disk read error. The FAT transfer disk stays on primary slave.
The launcher also disables q35's default 64-bit PCI window to avoid the
ACPI stop `0xA5` during XP startup.

The settle boot uses the same q35 hardware and overlay as setup. It
cancels the Found New Hardware wizard for the unbound controller using
the shared XP watcher. When XP asks to restart after installing system
devices, the watcher matches the active question from
`screen-templates/smbxp-restart.png` and answers Yes. QEMU turns that
guest restart into a clean exit during settle. If XP reaches a stable
desktop with no restart question, the runner requests ACPI shutdown.
The next boot checks for a stable XP desktop before opening Run.
Setup, install, override, discover and after all use the settled overlay
in sequence. The runner keeps the prompt and clean desktop screenshots.
For local preflight set
`RDC_WINHID_VM` and `RDC_WINHID_BASES`. The launcher defaults to
`qemu-models/smbxp/bin` under the VM root. The staged package and emulator
are hashed during preflight. The launcher and runner compare the SMBus
package against the SHA-256 manifest written at staging. Preflight
launches the generated QEMU arguments for settle, setup, install, override
discover and after with the CPUs stopped. Each launch must reach QMP prelaunch
and exit cleanly on QMP quit. Preflight removes its temporary overlay
and medium after the check. The run saves raw driver serial output
separately from the guest batch output and writes the before and after
model counters for each movement beside `result.json`. Idle polling
can also increase the report counter. The traffic verdict establishes
that polling continued during the movement window, and the pointer
verdict checks the resulting screen movement.

The `override` and `discover` boots save the ICH9 controller row from
`E0CM tree` in `controller.txt`. The judge checks the devnode's started
bit and zero problem code. The `discover.removal.refused` check requires
`E0CM remove` to return exit 3 and report that a restart is needed. The
same node must still be started with zero problem code in
`controller-after-remove.txt`. The `move-three` probe then requires
pointer movement and a rising model report counter before clean shutdown.

Live removal is restart-gated by the host's design, so the refusal
and the pad still working prove the removal step. The restart is not
an uninstall: XP enumerates the controller again and binds RDCSMB.
The `after` boot saves the controller's tree row in `controller.txt`,
the `E0CM find` output in `controller-find.txt`, the `reg query` of the
instance's Enum key in `controller-enum.txt`, and a `move-four` probe.
The `discover.removal.restart` check requires the instance of the
discovery boot, started with zero problem code, find exit 0 with that
instance, reg query exit 0 with Service `rdcsmb` as REG_SZ in that key,
and the driver log's RDCSMB start line followed by the RMI4 version and
the SMBus pad attachment. The `move-four` probe follows the same
pointer and traffic rule as `move-one`. Every record of the boot must
sit in batch order between `E0 BEGIN after` and `E0 END after`. The
check detail records the DeviceDesc and FriendlyName values without
judging them. The `after.completed` check records batch completion.
The host `twdm` test covers the removal drain.

The judge checks the Windows build, the client version, the x86 processor
architecture, the local time and the save command against the selected leg.
System must show the computer maker, model and BIOS version from SMBIOS
or Windows BIOS inventory. If neither source supplies all three fields,
System must contain the client's SMBIOS unavailable message and the
Incomplete list must name System.
Each report section heading must appear exactly once, either on the first
line of the report or after an empty line. A refusal step name such as
Coexistence follows its Step field and is part of the record. The
judge checks the rendered refusal fields against the record bytes and
requires the relevant refusal in the report and the same boot's registry
export. On a boot where the rig loads RDCHID and reads /log, Drivers and
logs must contain the driver's log. The report preserves the /log start
head and the ring's existing prefix while the ring has room. This also
applies to Save Report and both Quick save reports on 98 SE.
For 9x readings it checks the report's driver file and version, the log
levels, the machine's Options, DebugLevel and Ps2Poll values, and the
SYSTEM.INI mouse entries against the leg's configuration. The coexistence
leg also checks the reported PLATDRV switches before and after the change.
Where the leg expects a probed PS/2 pad, the Devices entry must match the
NAV50 model, protocol, route, firmware ID, axis bounds and resolution.
The same checks apply to the 98 SE configuration leg's saved report copies.

## Pending guest readings

- Setup applying RDCMOU.INF and RDCSMBD.INF during install and upgrade from
  the platform input build, then uninstall with the original bindings and
  settings restored. The legs stage registry and INI values directly, using
  the INFs' system and registry locations. For the coexistence reading PLAT
  keeps its own static load in SYSTEM.INI and the PS/2 devnode keeps RDCHID
  as its DevLoader.
- The Windows 95 SMBus pad reading, including its refusal record and log
  (3.9-R). SMBus pads have no QEMU model in this rig.
- The I2C touch pad readings on 98 SE and Me through the platform bus table.
  RDCHID requires the platform to define capability bit 4 at version 0122h
  or later and to leave its in-tree I2C client off.
- The coexistence refusals and log lines with the platform's Step A build
  when it is available. The current coexistence leg uses the input build
  with and without the switches.

Windows 3.x is deferred with RDCHID.386.

## Build and stage

`stage.py` copies the rig and builds the guest-only console helper with
Open Watcom 2 (`wcl386 -bt=nt -q -wx -we -fe=RDCSTAGE.EXE rdcstage.c`).
Watcom's `h` and `h/nt` directories are on INCLUDE and its `binnt64`
directory is on PATH for that invocation. The helper build and temporary
files stay under the stage. Supply existing build outputs and toolkits.

```text
python -B stage.py --stage <scratch-winhidvxd/rig> --shared <winhidi2c-stage> --model <synpad/bin> --vm <vm-root> --qemu <vm-root>/winhidvxd/qemu --qemu-img <shared-qemu/qemu-img.exe> --watcom <watcom-root>
```

The worktree is inferred from the script location or can be passed with
`--worktree`. The stage copies RDCHID.VXD, RDCMOU.DRV and RDCWHL.EXE
from `out/9x` and RDCHCF32.EXE from `out/win32`. Repeat staging after
RDCHCF32 has been built if the earlier stage reported it missing.
The existing I2C package supplies the PLAT files. The whole
QEMU model bin directory, including firmware and libraries, is copied
alongside the VM files. The existing shared QEMU supplies the overlay
tool when the model bundle lacks it. Stage the scratch rig and VM unit together for
remote TCG. Set `RDC_WINHID_REMOTE_ROOT` to `<remote-root>` when staging
outside the queue. Within the queue `GUESTQ_RROOT` supplies it. The
generated `GUESTJOBS.txt` is the queue manifest.

The generated `site.json` beside `leg.ps1` supplies the local paths when
the queue has no environment. If `--vm` is omitted, staging takes the VM
root two levels above `--qemu`. Use `--bases` if the bases folder is
outside `<vm-root>/bases`.

The rig reuses the staged I2C rig's `run_e0.py`, `qemuguest.py`,
`screens.py`, `rigcore`, guest setup, pollers and E0SEND framing.
The early 9x legs use `rig95/plat9x_rig.py`, its screen references,
and the First Edition serial bridge. The bridge routes the same COM1
messages via the emulated debug port because the FE base can return
a COM1 write fault after reboot. The First Edition base must have the
startup RDGO.BAT hook. RDGO.BAT calls D:\WAIT.BAT and then D:\JOB.BAT
when present. The setup boot's JOB.BAT calls D:\E0SETUP.BAT D.
Setup and all later FE phases force a restart with `SHExitWindowsEx 6`
to avoid the BIOS power-off call on the ACPI-disabled machine. The
runner checks for QEMU's `-action reboot=shutdown`, which ends the
emulator when Windows restarts. Only recognized hardware wizards are
answered by the runner. E0SETUP installs RDE9X.COM before the batch emits
the shutdown markers through the bridge. The runner removes JOB.BAT
after that boot's medium check and before the next phase.

On 98 SE and Me, E0SETUP copies E0OFF.BAT to C:\E0 before confirming
completion. The runner opens that batch through Run. The batch emits
E0 END setup and E0 POWEROFF on COM1 immediately before requesting
shutdown. If ordinary Run input is withheld after E0SETUP confirms
completion, the runner can use Ctrl+Esc, then R, when the screen has no
active title bar. The runner checks for a title bar before typing the
command and makes at most three attempts. On 95 a
key note of `dialog98 copy-files` means any window the 98 classifier
does not recognize on 95.

The NT 4.0 leg uses the I2C poller and power-off helper. Its serial reader
recognizes known markers after a mouse-detection prefix and preserves
the contents of framed logs. A setup command with no confirmation leaves
a screenshot. NT 4.0 runs every RDCHCF32 switch through
`RDCSTAGE.EXE run` because START /WAIT loses the child's exit code.
The helper uses CreateProcess and returns the child's exit code. A
launch or wait failure, including the two-minute timeout, returns 255.
XP and 9x switch batches use START /W. `rdcstage.c` adapts `imouse.c`
to stage RDCHID and read back its settings. It skips a mouse instance whose Driver value cannot be
read as a NUL-terminated registry string. The helper's input probe records
motion, wheel and key messages and left, right, middle and X-button
presses, releases and double clicks when the guest delivers them. On 95,
the probe also records the WM_VSCROLL wheel route.
The runner uses E0SEND for text and length-checked hex frames for
snapshot and quick-save files, including the ZIP. The 9x report and
quick-save report must show the start type from the same boot's
registry export. The static registration gives `Start type: 0`. The
device-initialization line applies when the service key is absent.
The judge requires the stage, binding and settings-transition read-backs
where the batch collects them, including the PS/2 class binding,
SYSTEM.INI mouse entries, wheel startup and the platform's input switches
on the coexistence leg. Each completed phase has one boot, begin, end
and power-off marker in order.

The probe watches for four seconds on the guest clock before the batch
sends E0 WANT. The host sends F7 and waits for the probe's acknowledgement
before playing the first frame. It sends F8 after playback and release.
The probe records both keys as timing markers on the same GetTickCount
clock as its event rows. The batch relays the acknowledgement through
the same serial or debug output as E0 WANT. The runner logs the host
playback offsets from receipt of E0 WANT.

For the polling and log-level legs the runner sends A, X and Z at three
points during the drag. The judge requires all six key events in order
between F7 and F8. Captures need the serial request and acknowledgement
before the event block, as well as the probe's timing markers.

Button events during a scroll or motion-only drag fail that probe,
including a drag during key playback. A tap needs one left-button
press and release.

For the other probe events, including the tap press, the judge allows
up to 1500 guest ms after F8. The start margin includes the time to
relay the acknowledgement and schedule the first frame. The runner
polls every 250 host ms and allows up to 90 host seconds to get the
acknowledgement. The end margin allows delayed delivery of touch and
wheel messages under TCG. The probe
records for at least 2000 guest ms after F8 and has a 90 guest second
watchdog. These margins bracket playback in guest time and allow for
queueing and scheduling on both sides. Events of the expected kind
before F7 fail the reading. A tap release can arrive through the end
of the probe because the driver and guest clocks can diverge under
emulation. For the refusal reading, the entire probe must show no motion.
Native wheel events must be signed multiples of a notch. The legacy
route allows SB_ENDSCROLL alongside the directional line events.
The tap result reports the guest milliseconds from press
to release. Both markers and the completion record are required. Older
captures without the markers need a fresh reading. Duplicate captures
fail.

On 98 SE a failing switch checks the return code from START /W. Both
snapshot switches must return 0. Their captures must contain exactly the
first set and then both sets. Two switch snapshots in the same minute
start at set A, preserve the first set and advance the set letter. Each set, including
window snapshots and Quick save, must contain exactly one raw and decoded
pair per reported device, using its ordinal in the device list. Each PS/2
snapshot must contain the NAV50 start queries and responses. Its raw
identity and protocol state must agree with the same served device in the
report, and its 8042 state must contain aux interrupt evidence. Every
decoded block must match the raw data.
The sidecars for the served PS/2 pad must contain its settings without
a snapshot-unavailable notice.

On 98 SE, Me, 98 FE and 95, the configuration boot after a successful
identity boot can pause at Enter Windows Password with the new user name
and an empty password. If E0 BOOT has not arrived 45 seconds after boot
start, the runner sends Enter. It repeats every 20 seconds while waiting
for E0 BOOT, up to six presses in that boot. A second press can confirm
the empty password if Windows opens another dialog. The runner records
each press in host.log and saves screens/config-timeout.png if the boot
still times out.

The configuration legs move the switch Quick save into CLIQUICK before
opening the client. The guest helper reads the client window title and
reports it over COM1 with the window's visibility and foreground state.
It also reports dialog transitions. After the title screenshot the
runner uses the File menu by keyboard, saves UIREPORT.TXT, selects the
ZRDCSNAP desktop folder for Save Snapshot, and lets Quick save create a
fresh folder under Reports. The older Save As folder-picker fallback
uses RDCHSET.TXT in ZRDCSNAP. Menu commands get up to two retries. The
runner keeps a screenshot when an action fails and closes the window
with Alt+F4 after the saves. The batch sends the window files
independently over COM1 and the checks name missing output files.

Save Report must say "Made by: Save Report" and both Quick save reports
must say "Made by: Quick save". The system fields allow additional
Windows BIOS inventory rows. The 9x Devices section needs a Windows
inventory row when the inventory can be read. Until Setup's messages
are defined, reports on every guest omit its log. The Setup log section
must contain exactly
`Setup log unavailable.` and is counted as complete. The judge checks
command-line reports, window reports and Quick save copies, including
ZIP members. The judge also checks saved text and file names for either
original name. It recognizes CRLF in report files and keeps the guest ANSI
bytes within each line. Each Quick save
must have its own complete file list and folder. The window must report
the outcomes in menu order, once per action and before closing.
On XP and NT 4.0 each standalone /snapshot must return 1 (refused)
and yield a complete empty bundle. The window check verifies the
"Not read on this version of the driver." dialog and an empty ZRDCSNAP.
On XP and NT 4.0 /log must return 3 with that same notice. On 9x a
successful log has flags, a start head and a ring. The full-buffer
messages agree with the flags. Each buffer contains captured text or
the client's explicit empty message.

On 98 SE the judge compares the documented machine settings in /settings
with the WinHid key and its immediate DeviceN keys from the same boot.
It checks the types and client format, including unsigned decimal numbers
for DWORD and four-byte binary settings. Before running the client, the
batch seeds a synthetic SecretToken and the installer default of an
empty REG_SZ SerialTouch. Both must appear under the WinHid key in the
registry export. SerialTouch must also appear as an empty value in the
settings listing. Options and the helper values BackKeys, ForwardKeys
and NoAutoScroll are strings. An unreadable or unsupported-type mark
fails. The judge checks the saved client output, including ZIP members,
for the seeded secret data and for disclosure of withheld names with
their data. The Diagnostics subkey has its own evidence checks. The switch and window reports, snapshot .SET files
and Quick save RDCHSET.TXT files must agree with /settings. User settings,
when present, are compared with /settings because the export covers the
machine key. The pointer, log-level, missing IRQ and coexistence
reports also have to match the settings switch from the same boot.

On XP and NT 4.0 both Quick save RDCHSET.TXT files must have the snapshot
unavailable notice followed by the same settings as /settings from that
boot. The saved reports must show the same settings. An empty settings
dump must say "No settings found." These legs capture no registry exports
for the services' Parameters keys or the user's WinHid key, so the judge
cannot verify those values against the registry. Standalone snapshots on
these two guests have no settings sidecars. Each XP ZIP must contain
exactly the same files and bytes as its saved folder, with no archive
or member comment, extra field or trailing data. Each local header
must give the same name, method, CRC and sizes as its central entry.
The client stores its members without data descriptors.

## Run and recheck

```powershell
$env:GUESTQ_DRYRUN = '1'
powershell -NoProfile -File <stage>/leg.ps1 ptr-98se
```

Run the same wrapper through the guest queue for the actual readings.
It uses `GUESTQ_PORTBASE`, with the next ports reserved for VNC and
the early 9x screen monitor. `GUESTQ_RROOT` selects the remote layout
(`vm`, `bases` and `tools/python/python.exe` under that root). The
wrapper also accepts these environment variables for local or remote use.

| Variable | Default |
|---|---|
| `RDC_WINHID_VM` | `<remote-root>/vm` for the queue, or the staged `<vm-root>`. |
| `RDC_WINHID_BASES` | `<remote-root>/bases` for the queue, or the staged bases folder. |
| `RDC_WINHID_BASE_95`, `RDC_WINHID_BASE_98FE`, `RDC_WINHID_BASE_98SE`, `RDC_WINHID_BASE_ME`, `RDC_WINHID_BASE_XP`, `RDC_WINHID_BASE_NT4` | Override one read-only base. The defaults in the bases directory are `dos-win95-osr2.img`, `w98fe-pci.img`, `w98se-nonusb.qcow2`, `winme-stock-base.qcow2`, `winxp-base.qcow2` and `nt40-std-pic.img`. Locally the wrapper first looks under the VM directory for `win95/base/osr2/disk.img`, `plats0/w98fe-plat.img` and `hcdperf/bases/winxp-base.qcow2` for 95, 98 FE and XP. Set `RDC_WINHID_BASE_ME` if the Me base lives elsewhere. |
| `RDC_WINHID_PYTHON` | Queue Python executable, or `python.exe` from PATH locally. |
| `RDC_WINHID_QEMU_DIR` | Staged `--qemu` when using the staged VM root, otherwise `winhidvxd/qemu` inside the VM directory. |

Exit 0 means all checks passed. Exit 1 means a check or the run failed.
Exit 3 means the configuration screenshot needs manual title confirmation
because the saved COM1 capture lacks the guest's title line and the other
checks passed. Exit 4 means a rig fault or missing or unusable input,
including invalid arguments, occupied run folders or unresolved VM and
bases paths. The runner checks that the base image and required package
files can be opened before creating an overlay or staging the medium.
Preparation errors are recorded as RIG-FAULT in result.json.
The wrapper prints the results path and writes an end line.
QEMU is a child process with no host display window.

QEMU opens the vvfat medium with `snapshot=on` to keep guest writes off
the host files. The runner inventories the medium and hashes each file
before every boot. It checks the complete inventory and file contents
again when the boot ends, including after a timeout or exception. If a
file was added, removed, changed or became unreadable, the runner names
it in the error, stops before the next boot and
records the `RIG-FAULT` verdict and `"rig_fault": true` in `result.json`.

Before each 98 FE, 98 SE or Me boot the runner copies the overlay. If
the guest emits END and POWEROFF and remains running when the shutdown
wait expires, the runner saves the first attempt under `<tag>-stall1`,
including its serial and evidence files. The `poweroff_stall` entry in
`result.json` lists its tag, register files, screenshot and whether RDCHID
was already installed when that boot began. The stage boot starts
without RDCHID and installs it for the following boot. The runner
restores the overlay from before the boot because the stopped guest's
registry writes may still be in memory. It tries that boot once more.
A second stall is saved as `<tag>-stall2` and ends the leg with a
shutdown error. Only boots that emitted both markers qualify for a retry.

Windows 98 SE and Me can stall in Windows code at emulator shutdown
with or without RDC installed (rdc-usb-windows issue 0074). Each stall
must be reported in the testing record. The judge uses the repeated
boot's evidence and prints `NOTE poweroff-stall <tag> rdchid <yes|no>`
for every retained stall. The note itself leaves the verdict unchanged.

```text
python -B -m unittest -v
python -B run_rdchid.py check <run-folder-containing-result.json>
```

The package test runs the stager with fixture inputs and checks the
resulting package against the runner and PowerShell preflight for all
legs. The host privacy test builds the actual Win32 client's filter with
Open Watcom 2 and feeds it the marker format used by the guest helper.
Set WATCOM to the kit directory if it is outside tools\watcom.
Set RDC_WINHID_TEST_TMP to an existing directory to put the host tests'
temporary directories there. Otherwise they use the system temporary
directory.

The check command reads the saved result and captures and prints the
current verdict without modifying the run folder. The configuration
window check requires a readable rig PNG at `screens/config-window.png`
that is at least 640 by 480 and contains more than one pixel colour. A
missing digest or a digest that differs from
`observations.config.screenshot_sha256` fails the check. The judge compares
the title in the guest's `E0 UI-WINDOW` line and requires a visible
foreground window. The picture is retained for a person to inspect.
If `result.json` is missing, unreadable or invalid, the command prints
its path and the reason and exits 4. A saved rig fault still gives
`RIG-FAULT` and exit 4.
Reports with blank sections or bare log labels can fail the current
evidence checks.
