<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT SMBus PnP ID host checks

## Discovery decision and ID retention

The focused fixtures used MSVC 6.0 and the NT 4.0 DDK with the pinned
platform headers. With the new assertions and the original driver,
tsmbstart failed nine checks and twdm failed seven. Generic IDs ended
service deferral, work requests stopped after the first generic ID,
and full lists dropped later pad IDs.

With the change, tsmbstart passed 45 checks across both Smbus modes.
It observed refresh without sleep or stall while waiting, a single
probe pass when SYN3052 arrived, and the mode-specific decision for
an unlisted vendor ID. It checked that ForcePad suppressed the
Synaptics probe, that the deadline worked across clock wrap, and that
the original missing-ID message appeared once only for mode 1 with
no IDs at the deadline.

twdm passed 2238 checks. Its work item kept the early generic mouse
and found the pad on a later pass at the one-second retry boundary.
The fixture observed duplicate removal and retention of listed IDs
at both the per-node and collected limits. A full generic snapshot
also kept a later vendor ID for the mode 2 decision. The tpadids
conversion checks passed, the legacy tsmbown fixture passed 12 checks,
and twdm_smb and twdm_hidi passed eight skew checks each. The focused
fixtures caught all 19 new mutations.

## Work-item discovery

The focused twdm harness built with MSVC 6.0 and the NT 4.0 DDK. With
the original GUID, the harness compared it to the registry spelling
and failed at "SMBus uses GUID_DEVINTERFACE_MOUSE". It passed 1006
checks after the GUID correction.

With the notification implementation, the replacement harness failed
the checks for discovery on START, rediscovery, and returning from
PnP teardown without waiting for discovery. It passed 1381 checks
with work-item discovery. The fixture enumerates both a PS/2 and a
non-PS/2 interface in one list. It checks the one-second refresh limit
and requests refresh while discovery is queued and while it is running.
It covers failed opens and relation queries, rejects stale results
after STOP and restart, and completes queued work after SURPRISE_REMOVAL
or REMOVE with the extension poisoned. It checks that work, buffers and
references are all released.

The tsmbstart fixture failed against the original service when it
expected a refresh on passes with missing IDs. It passed all 35 checks
with the refresh call and verified that refresh stops when IDs arrive,
the deferral expires, or the probe uses an explicit address.

The NT host suite finished with 354 passing steps and zero failures
using MSVC 6.0, the NT 4.0 DDK and WDK 7.1. The pinned platform check
passed. The three pin cases that require cloning and staging in Git
were skipped. RDCSMB passed the ACPI symbol exclusion check on x86
and amd64. All 68 x86 imports were present on Windows 2000 and all 57
amd64 imports were present on Windows XP x64.

## Earlier notification implementation

RDCSMB subscribed to mouse interface arrivals, including interfaces
already present when the SMBus function started. The callback copied the
interface link and queued a work item. The work item opened the interface
with FILE_READ_ATTRIBUTES, queried the PDO with TargetDeviceRelation and
published hardware and compatible IDs from nodes reporting a PNP0Fxx ID.

WinHID's entry installed the SMBus PnP wrapper after the pinned host's
entry succeeded. The wrapper retained the current dispatch routine. It
unregistered the notification and drained callbacks and work items before
forwarding stop, surprise removal or removal. The host fixture verified
that rundown waited at PASSIVE_LEVEL outside WdmLock. The legacy NT 3.1
through 4.0 SMBus build continues to use the ACPI table reader.

## Before the entry change

The focused twdm fixture built with the original WinHID entry, which
only wrapped AddDevice. It exited 1 with
"FAIL existing mouse queues work before SMBus start returns".

## Host readings

Used MSVC 6.0, the NT 4.0 DDK and WDK 7.1 on Windows. The standalone
pin check passed for all 72 referenced files. The host suite exited zero
with 338 passing steps and zero failures. It ran 25 executables across
33 invocations and caught all 216 mutations across 16 groups. All three
legacy input images, all six WDM input image builds and both RDCTOUCH
builds passed their import and map checks. A temporary launcher omitted
pin clone, pin clean clone and pin staged addition because that fixture
writes Git metadata.

- tpadids passed with zero failures. It checked prefix and suffix
  handling, uppercase conversion, duplicate removal, the eight-ID
  limit, rejection of invalid and truncated inputs, and detection of
  PNP0Fxx even with a full ID list.
- twdm passed 1012 checks. It covered an existing mouse with ACPI\SYN3052
  and *PNP0F13, a later arrival, a non-PS/2 node, and open and relations
  failures. The failed relations request completed with an unusable
  Information value. The fixture also checked that the callback did
  no I/O and that stop waited for independently paused callback and
  work-item execution. A late callback from the prior subscription
  was rejected after restart. Both surprise removal and final removal
  drained queued work and released references.
- tsmbstart passed 35 checks. Service returned without waiting on each
  pass while IDs were pending. A late SYN3052 ID enabled the Synaptics
  probe before ten seconds. At the deadline with no IDs, mode 1 skipped
  Synaptics and logged once, and mode 2 tried both protocols. A nonzero
  SmbusTouchpad bypassed the deferral and the missing-ID log.
- The WDM SMBus source-list check passed. The x86 and amd64 RDCSMB builds
  passed map checks. The Windows 2000 x86 and Windows XP x64 export tables
  contained all 70 and 59 imports, respectively. Restoring acpi.c and
  its original calls in a scratch copy caused both linked builds to
  exit 1 with
  "map scan: ACPI symbols present in WDM rdcsmb: AcpiInit, AcpiTable".

## Stacked with the NT skew checks

The mouse notification fixture used to reset the image define to PS/2
before the skew assertions. The SMBus and HID-over-I2C builds then
expected STATUS_SUCCESS for both platnt refusals and ran the PS/2
UpperFilters check. Compiling the notification fixture's SMBus entry
after the skew assertions preserves the image selected by each build.

With the same kits, twdm passed 1002 checks, including the notification
lifecycle and the PS/2 instance filter check. twdm_smb and twdm_hidi
each passed eight skew checks. Both function images returned
STATUS_UNSUCCESSFUL for both platnt probes. All three builds caught
the swapped-status mutation, and twdm caught the Device Parameters
lookup mutation.

The NT host suite exited zero with 356 passing steps, 35 runs of 27
executables, and all 220 mutations caught. All three legacy input
images, all six WDM input images and both RDCTOUCH builds passed
their build, map and import checks. The read-only launcher skipped
the pin clone, checked the pinned checkout directly and supplied a
simulated staged-addition status for the pin rejection check.

## Discovery and removal log checks

The NT host harness passed tpadids, twdm (16789 checks), twdm_smb
(10 checks), tsmbids (17 checks) and tsmbown (12 checks). The former
tsmbstart coverage is split between tsmbids and the WDM lifecycle
and admission fixture in twdm. All six mouse discovery mutations
were caught, including removal of each new log line.

The WDM RDCSMB image built on x86 and amd64 with the pinned platform
inputs. The import checks accepted 92 x86 imports against the Windows
2000 exports and 81 amd64 imports against the Windows XP x64 exports.
Both maps passed the binding and module checks and excluded the ACPI
table reader. The log-key and name checks passed.

## XP guest evidence pending

The smbxp leg uses a new overlay. Its first reading boot uses
`Smbus=1` and `SmbusTouchpad=0x002c` to select the Synaptics probe.
The address override bypasses the ID wait. The next cold boot uses
`Smbus=2` and `SmbusTouchpad=0`. It requires a level 1 discovery
line with PNP0F13 before the attachment line. The generic ID keeps
the wait undecided. At the deadline mode 2 probes the standard
addresses even when the generic mouse is unlisted.

The leg checks the ICH9 devnode's started flag and problem code,
the effective service settings, RMI4 traffic and pointer movements.
It removes the function after the mode 2 reading. The judge requires
the drain line after attachment, successful removal and shutdown.
The driver writes its log separately from the guest script's
serial capture. The result contains hashes for the staged package.

The no-boot preflight printed the emulator and six package hashes,
then reported success. The judge passed 216 tests, including the
smbxp fixture and its twelve rejected variants. The earlier Setup
privacy fixture link failure reproduced at the base. The fixture
links the report's supporting objects in this run.

## Discovery log changes and staging checks

The focused NT host harness passed tpadids, twdm (17037 checks),
twdm_smb (10 checks), tsmbids (17 checks) and tsmbown (12 checks).
It caught 55 of 55 mutations, including 8 of 8 for WDM mouse
discovery, 4 of 4 for ID retention and 11 of 11 for SMBus ID deferral.
The discovery fixture checks an unchanged pass, changes in both counts
and the first ID, and the first pass of a new generation. The removal
fixture catches a log emitted while mouse ID work is still pending.

Both WDM RDCSMB images built with the pinned platform inputs. The import
checks accepted 92 x86 imports against the Windows 2000 exports and
81 amd64 imports against the Windows XP x64 exports. The binding and
module map checks, the log-key check and the name check passed.

The judge passed 217 tests. Its SMBus cases reject the old removal
wording and both missing and mismatched staging hashes. The XP leg dry
run matched all six package hashes against the staging manifest and
exited successfully. A manifest with a different valid SHA-256 for
RDCSMB was rejected with exit 4. The staged x86 driver SHA-256 was
`29de3f790bc14ff04ea83294ee6010d0a5a840f6d2cad61df278a5817c6ad5d5`.

There was no XP guest run. Task 2.2a still needs the guest reading.

## XP shared rig compatibility

The earlier XP job stopped before its first boot because the shared
reading constructor did not accept the profile keyword. Staging with
the same older rig now fails before creating the stage. Staging with
the winhidi2c rig succeeded.

The runner and the shared reading, QEMU and screen modules loaded in
an isolated interpreter from the new stage. The host check constructed
the XP reading and checked the profile, signing hook, keyboard layout,
window watcher and consecutive QMP and VNC ports. It prepared the
poller medium, checked all six package hashes and generated the
headless q35 command for setup, install, override and discovery.
The overlay and emulator calls were replaced with host test doubles.

The judge suite passed all 217 tests. The XP leg dry run printed the
emulator and six package hashes, reported dry run ok and exited 0.
The staged x86 driver SHA-256 was
`29de3f790bc14ff04ea83294ee6010d0a5a840f6d2cad61df278a5817c6ad5d5`.
No overlay was created and no XP guest booted.

## XP paused launch preflight

The queued setup launch failed before the guest started. QEMU reported
`Bus 'xpide.0' not found` because the disks preceded their PIIX3 IDE
controller. The runner now places the controller before its children.
The XP backing image uses legacy IDE on the q35 machine.

The smbxp stage used the winhidi2c shared rig and the pinned QEMU 11.1.2
model build. Preflight ran the generated setup, install, override and
discover arguments with the existing TCG accelerator and added `-S`
and `-display none`. All four launches reported QMP `prelaunch` after
eight seconds and exited successfully on QMP `quit`.

A separate paused setup launch confirmed the VGA device and the
PIIX3 `xpide.0` bus with `hd0` at unit 0 and `md0` at unit 1. The
RMI4 pad appeared on q35's ICH9 SMBus `i2c` bus. QMP reported two open
file-backed serial ports and VNC listening on loopback on the port
following QMP.

The judge suite passed all 218 tests. Restoring the late controller
in a scratch stage reproduced the missing bus error in QEMU and made
the dry run exit 4 during setup. The positive and negative preflights
removed their temporary overlays and media. No guest OS booted.

The staged x86 driver SHA-256 was
`29de3f790bc14ff04ea83294ee6010d0a5a840f6d2cad61df278a5817c6ad5d5`.

## XP base boot on q35

The queued setup reached SeaBIOS and printed `A disk read error occurred`
after the hard disk boot began. The local QEMU probe reproduced that
screen with q35, the PIIX3 IDE primary master and the FAT medium on
primary slave. A `pc` control with its built-in IDE reached the XP desktop.

SeaBIOS reported physical geometry 16383/16/63 on both machines.
It used LBA translation on `pc` and reported logical geometry
1024/255/63. It used no translation for the add-on PIIX3 controller on
q35 and reported 1024/16/63. A boot floppy calling INT 13h function 08h
on drive 80h returned maximum head 254 on `pc` and 15 on q35. Explicit
`cyls=16383,heads=16,secs=63,bios-chs-trans=lba` and removing the FAT
medium each left the q35 maximum head at 15. The extended read of
sector 63 returned the boot signature on both machines.

With `lcyls=1024,lheads=255,lsecs=63` on the q35 XP disk, INT 13h returned
maximum head 254. The hard disk boot passed the disk read failure and
reached XP's ACPI stop `0xA5`. The next probe also set
`q35-pcihost.x-pci-hole64-fix=off` to suppress the default 64-bit PCI
window. It reached the XP desktop with the SMBus model attached. The
boot disk remained primary master, the FAT medium stayed on primary
slave and the BIOS boot order stayed `c`.

Each hard disk probe used the pinned QEMU 11.1.2 TCG build and a
disposable overlay of the same XP base. QMP screenshots at 90 seconds
show the control desktop, the original q35 disk error, the geometry-only
ACPI stop and the corrected q35 desktop. The probes ended and the
overlays were removed after capture. This reading covers startup to the
desktop. Driver installation and the SMBus readings were outside the
boot probes.

The new stage used the winhidi2c shared rig. The standalone launch
check and the launcher dry run both reached QMP `prelaunch` and exited
cleanly for setup, install, override and discover. The dry run checked
the emulator and all six package hashes. All 218 judge tests passed,
including the firmware options and IDE argument ordering fixture.
The staged x86 driver SHA-256 was
`29de3f790bc14ff04ea83294ee6010d0a5a840f6d2cad61df278a5817c6ad5d5`.

## XP hardware settle on q35

The queued setup reached the desktop, but System Settings Change
covered Run and withheld the E0SETUP command. The captured active
caption, restart question and Yes label now identify that dialog.
The first boot uses the same q35 devices and overlay as the next boot.
The shared XP patterns identify the Found New Hardware wizard and the
watcher cancels it. The restart answer lets XP finish shutting down
before the runner boots setup on the same disk.

The first bounded TCG probe reached the Found New Hardware restart
balloon. A second TCG probe sent Yes to the System Settings Change
question at 145 seconds and reached the probe cutoff before a clean
guest exit could be confirmed. A single-threaded TCG probe cancelled
the wizards and also reached its cutoff. The WHPX probe answered Yes
at 91 seconds and the guest shut down at 99 seconds. The next boot from
that overlay again displayed four Found New Hardware wizard windows.
After their cancellation, the desktop matched the shared clean XP
setup variant. A separate observation applied the corrected desktop
gate during that boot and saved the clean desktop and active Run box.
No signing dialog was seen during these probes.


A repeat used the staged runner's normal setup entry point with WHPX.
The runner sent Yes at 84 seconds and recorded shutdown at 92 seconds.
It started setup on that overlay and cancelled four wizard windows.
The clean desktop and active Run box were captured about 73 seconds
into the setup boot. The probe stopped at Run, before submitting
E0SETUP. The disposable overlays were removed after the probes.

The winhidi2c stage passed the standalone paused launch check and the
launcher dry run for settle, setup, install, override and discover.
Each QEMU launch reached prelaunch and quit cleanly. The dry run
verified the emulator and six package hashes and returned exit 0.
All 219 judge tests passed. The staged x86 driver SHA-256 was
`29de3f790bc14ff04ea83294ee6010d0a5a840f6d2cad61df278a5817c6ad5d5`.
## XP controller state and removal evidence

The queued XP reading on q35 completed settle, setup, install and both
movement readings. Mode 2 showed PNP0F13 before pad attachment. In both
reading boots, E0CM find wrote only the controller's PCI instance ID.
The judge expected a status row. E0CM tree gets the status and problem
code from Configuration Manager. The revised batch saves the ICH9 row
and the judge requires DN_STARTED and problem zero.

In discovery the queued guest recorded E0CM exit 3. E0CM returns this
after successful DIF_REMOVE if the installation parameters carry
DI_NEEDREBOOT or DI_NEEDRESTART. The old batch treated that result as a
batch error and powered off. The revised batch goes to clean shutdown
without reporting a batch error. The queued driver's serial output
contains discovery, pad attachment and controller timeouts. Neither
that output nor the guest and emulator logs show the function removal
drain line through shutdown.

The pinned WDM host in src/host/nt/wdm/wdmmain.c rejects query-remove
with STATUS_DEVICE_BUSY while a started device's image is running. It
also guards retained controller resources through WdmSmbHeld. This is
a driver-side veto path independent of the mouse class stack. Exit 3
does not identify the device or dispatch that vetoed the live removal.
The host shutdown callback calls the image Shutdown hook. RDCSMB
withdraws the active controllers there. Final PnP removal follows
SmbPnp in src/nt/wdm/wdmsmb.c. It stops discovery, calls HostPnp and
logs the drain on return or lets MouseIdWork log it when the queued
work finishes. A successful shutdown does not exercise that path.

All 219 judge tests passed with Open Watcom available. Cases cover exit
0 and exit 3, missing or repeated drain lines, incorrect controller
status, a mismatched removal record and a failed guest batch. The old
queued capture still fails the same four checks when rejudged. The
fresh stage used the shared XP I2C rig, and the standalone launch
check and the launcher dry run reached QMP prelaunch and quit cleanly
for all five boots. The staged x86 driver SHA-256 was
`29de3f790bc14ff04ea83294ee6010d0a5a840f6d2cad61df278a5817c6ad5d5`.

One local TCG run on a new overlay reached setup after hardware
settle and started the poller. At 363 seconds an open cmd.exe window
blocked the desktop gate for the System Properties command. The run
ended at 364 seconds without entering install, override or discover.
The setup screenshot and failed run are retained. Controller capture
and final removal remain unverified in the guest. Task 2.2a remains
open.

If immediate live removal is required, first trace which stack
returns the query-remove veto and whether final REMOVE reaches SmbPnp.
If the host's running-image guard is the blocker, scope the change
to query-remove on a quiescible SMBus function. Keep the retained
resource guard and child-stack vetoes, and exercise cancellation and
the existing final removal teardown. A shutdown trace must not
substitute for the final removal drain line.

## Designed removal outcome

Live removal of the running SMBus function is restart-gated by the
host's design: platform record 0009 keeps the query-remove veto for a
started function whose image runs (0007 question 38), and the platform
stays unchanged. The guest reading therefore judges the designed
outcome and no longer requires the removal drain line.

- The host veto is by design. Exit 3 is the observed restart-needed
  result: DIF_REMOVE succeeds and sets the restart flag. The capture
  does not say which stack vetoed the live removal.
- Removal of the running function gives E0CM exit 3, restart needed,
  with no problem code, and the pad keeps working: a movement after
  the attempt shows pointer events with the model report counter
  rising. The judge rejects exit 0, and a capture with more than one
  removal exit code.
- After the clean restart, XP enumerates the controller again and
  rebinds RDCSMB; the restart is not an uninstall. The same instance
  is started with problem 0, its Enum key names Service rdcsmb, the
  driver log of that boot shows the RDCSMB start and the SMBus pad
  attachment, and a fourth movement shows pointer events with the
  model report counter rising. DeviceDesc and FriendlyName are
  recorded in the check detail and not judged.
- The recorded run (8b) shows the restart half that needs no new
  record: the same instance started with problem 0, find exit 0, and
  the RDCSMB start and pad attachment in the driver log. It has no
  Enum query of that boot and no fourth movement. The complete restart
  check, with Enum Service rdcsmb and move-four, is still pending its
  guest reading; the judge fixture's Enum listing and move-four
  capture are synthetic.

The removal drain stays proven by the host test `twdm`. The guest
reading does not prove it.

## Transfer status resample

A modelled controller that carries out START on the first status read
shows the old status, BUSY, on that read, so a first look that comes
late saw a finished transfer as busy and killed it. The driver now
reads the status again before it judges a transfer timed out. A
fixture of a controller with this behaviour completes a late first
look without a KILL, and an altered build without the resample fails
it. The log gets no per-transfer timing; the fixture is the evidence.

## XP reading after the restart

One XP reading on an emulator passed: install, override, discover with the
refused live removal and the pad still working, and the boot after the
restart. After that restart the controller's Enum key holds Service
`RDCSMB`, DeviceDesc `SM Bus Controller`, no Driver and no
MatchingDeviceId value, and ConfigFlags 0x400 (finish install pending).
The node is started with problem code 0, RDCSMB loads, attaches the pad
and the pad moves. Windows finishes the device install at the next
interactive logon, and the driver runs meanwhile.

Owed as a later reading: an Enum snapshot before the removal, and the
setup log of the install, to confirm that the device name returns after
the finish-install.
