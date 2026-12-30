<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0033: The Windows 95, 98 and Me Setup engine

Status: Accepted. Names and messages marked Draft wait for the maintainers.

This record is slice E of record 0019 (section 6) and the 9x part of
roadmap task 5.8. It says how `SETUP.EXE` in `95/` and `98-me/` gathers
the facts the planner `src/vxd/installer/rdchup.c` needs, applies its
plan through Windows' own device installer, places the USB and I2C bus
files with a hash check, records what it owns and removes only that.
Record 0011 sections 3, 6 and 8 and record 0019 sections 2 and 4 govern
what is installed and restored; this record adds the mechanism and
changes none of their rules. Names and messages marked Draft are drafts
until the maintainers approve them.

## 1. What this record decides

1. The pieces: the Win32 engine `SETUP.EXE`, one source built for each of
   the two folders, and the Win16 device-install helper `RDCHDI.EXE`
   (Draft) taken from rdc-usb-windows (section 2).
2. Entry, switches, result codes and the interim window (section 3).
3. The facts and how each is read (section 4).
4. The components per folder and their detection, and how the choice of
   drivers by device kind (record 0011 section 3.5) selects them
   (section 5).
5. The order of apply, the install record, restart and the
   post-install hash check (sections 6 and 7).
6. Removal (section 8), the Have Disk fallback (section 9), the
   dependencies on other repositories (section 10) and the tests
   (section 11).

## 2. Pieces

| Piece | Built from | Toolchain | Ships in |
|---|---|---|---|
| `SETUP.EXE` | `src/vxd/installer/s9x*.c`, `rdchup.c`, `src/core/diag/sha256.c`, `src/core/kinds/rdchkind.c` | Open Watcom 2 `wcc386`, no default libraries, raw Win32 entry, the Win32 clients' flags | `95/`, `98-me/` (one image per folder; the folder is compiled in) |
| `RDCHDI.EXE` (Draft) | `src/vxd/installer/di/`, which arrives from rdc-usb-windows `src/installer/di` (its `RDCUDI.EXE`) | Open Watcom 2 `wcc` Win16 large model against the Windows 98 DDK `setupx.h` and `setupx.lib` | `95/`, `98-me/` beside `SETUP.EXE` |

The helper exists because SETUPX.DLL, the device installer of these
systems, is a 16-bit DLL with far-pointer routines and no 32-bit import.
It arrives byte-identical with its provenance rows; the changes for
winhid are commits of their own: its name and version stamp, the seven
editions of section 3.2, the header words of its files, one more job,
and two jobs dropped. The job file's first line is `RDCHDI-JOB 1` and
the result file's first line `RDCHDI <build id>`; the arrived helper's
header words are refused. The new job, `section`, runs an INF install
section with no device node (`RDCSMBD.INF [RDC.StaticInstall]`, section
6); with the line `FLAGS nocopy` it runs the section without its files,
GenInstall's flags then leaving out `GENINSTALL_DO_FILES` ("bit fields
for GenInstall ... these can be OR-ed", `setupx.h`), the section's form
of the install job's `DI_NOFILECOPY`, for a section whose files Setup has
already placed and checked; Setup sends it on every section job
(section 6.1). No other flag word is taken on a section job. The `removestale` job (a stale USB bus entry of rdc-usb-windows)
and the `pciread` job (a PCI class read through the configuration
manager) are dropped: this Setup has no such bus entry, and it finds the
SMBus and I2C controller nodes in `HKLM\Enum` (section 4). The rest of the contract is unchanged: one job per
run, operands in a job file, the `END` line of the result file and not
the exit code is the contract, and the helper writes nothing of its own
to the registry.

Setup passes its build id as the helper's version word and the helper
refuses any other, so both images take it from one header:
`build9x.cmd` runs `scripts/gen-build-id.py` once into its object
folder (`buildid.h`, macro `RDCH_BUILD`), builds the helper with that id,
fails when the helper's stamp `RDCHDI <id>` is not that `RDCH_BUILD`, and
puts a copy of the helper beside each `SETUP.EXE`. The product
version of `src/include/rdchver.h` is the one shown: the window title,
the plan heading, the log and the record's `Version=`.

The engine reaches the system only through the table of
`src/vxd/installer/s9xsys.h`, which the Win32 layer `s9xwin.c` fills and
the host tests replace with a fake system. Its later members are added
at the end of the table (`programs_dir`, `shortcut_create` and
`driver_devices` for section 6.3; `short_path`, the 8.3 form of an
existing file's path, because the helper takes only 8.3 path components
and a Windows or kit folder may have a long name; and `lock`, section
4); a Start menu item is removed with `file_delete`. `file_rename`
never replaces an existing file (Windows 95 has no rename that does),
so nothing is published by deleting the old file first (section 6.2).

The Win32 table gives each helper job its own serial in the short form
of the temporary folder (the system drive's root when that has no 8.3
form; from the time the install directory is there that directory
instead, so a later run looks in the same place whatever its temporary
folder is): `RDCJnnnn.JOB`, `RDCJnnnn.RES` and the marker `RDCJnnnn.PND`
(Draft names). The marker is written before the helper starts, and a
helper whose marker cannot be written is not started; it then names the
helper's process, and goes when the process handle says the helper has
ended. A helper an earlier job or run left running therefore never
writes a file a later job reads, and a later run can tell whether it
still runs: a marker older than this start of Windows is of no running
helper, whatever has its process id now, and one of this start that
names no process (a run stopped as it started the helper) is waited for
until Windows restarts.

## 3. Entry

### 3.1 Switches and results

`SETUP.EXE` takes the switches of record 0011 section 3.1 that apply to
9x: `/list`, `/yes` (and its synonym `/unattended`), `/uninstall`,
`/upgrade`, `/vxdonly`, `/ADD:` and `/DROP:` with device kinds (record
0011 section 3.5.8), `/purge`, `/nopause`, `/log <path>`, and `/verify`
(section 7). Unknown, repeated or conflicting switches are refused with
result 1 before any read that could block; the retired `/usb`, `/nousb`,
`/i2c` and `/noi2c` are refused with a hint to the two that replace them.
Results are those of record 0011 section 3.2. A PS/2 or
SMBus node bound to `PLAT.VXD` (the older platform input) refuses the
whole install with result 5 and changes nothing.

Until the NSIS front end of record 0019 section 3.1 (slice G) wraps the
engine, `SETUP.EXE` run without `/yes` shows the rows of record 0011
section 3.5 in a dialog (a check box and a state line each, Next and
Cancel; not with `/vxdonly`, `/uninstall` or `/verify`), then the plan in
one message box and asks to apply it, and asks the restart question in a
second one.
Slice F's `/list /machine` adds to `/list`; it is not part of this
slice. `/list` prints the rows with their state, the components that are
not available with the reason, the
plan and any refusal to standard output (a console is allocated when
there is none) and writes nothing.
A console of Setup's own (/yes and /list with none inherited) opens
before the engine reads SYSTEM.INI, and SYSTEM.INI is flushed then: the
first console of a Windows writes to it.

### 3.2 Which Windows

| Folder | Accepts (`HKLM\Software\Microsoft\Windows\CurrentVersion` `VersionNumber`) |
|---|---|
| `95/` | 4.00.950 (retail, including OSR1), 4.00.1111 (OSR2), 4.03.1212 and 4.03.1214 (OSR2.1 and OSR2.5) |
| `98-me/` | 4.10.1998 (first edition), 4.10.2222 (SE), 4.90.3000 (Me) |

Any other 4.x value, or the other folder's systems, is refused with
result 1 and a message naming the right folder. NT, which has no
`VersionNumber`, is refused the same way: both messages also send
Windows NT 3.1 to 4.0 to `nt3-4\SETUP.EXE`.

## 4. Facts

Every fact is read once into one snapshot before planning, and the
writes that depend on a fact read it again just before the write
(record 0011 section 3). After consent Setup takes the lock and reads
every fact again from nothing (the install record, the kit, the INIs,
the device nodes, the backups, the platform and host facts), resolves
the choice with the user's own changes and makes the plan again. A plan text that differs from
the one shown is not applied (section 9 says how the run goes on, with
"The system changed; review the plan again." (Draft)), nor is the same
text where what
guards the user's files changed: Setup compares a digest of the record
file, the `RDCHPS.*` files, the pairs and the SMBus set, every recorded
file's live bytes, its saved original and its staged copy, the platform
and host facts, the kit list, each component's decision and the
resolver's answer. The device nodes, SYSTEM.INI and WIN.INI are not
compared as a whole: of the device nodes only those Setup binds or has
bound (the PS/2 and SMBus nodes, nodes on its drivers, recorded nodes and
the selected or installed items' nodes) are compared, not the HID
collections below them. Another device that settles or another program's INI
line is no other plan, and what of them matters changes the plan text.
The run goes on from the second read, so it writes over the INIs as
they are then. `/verify` reads the record again under the lock too.

The lock is taken through the system table, which tells a running
Setup from a lock file a stopped one left behind (a crash or a power
cut). A left lock file is taken over: the record says what the stopped
run left, and this run completes it or cleans it up. While a helper
job an earlier run left may still run, Setup is refused with "An
earlier RDC WinHID Setup may still be installing a device; restart
Windows, then run Setup again." (Draft) and result 1.

| Fact | Read from |
|---|---|
| Mouse settings, startup lists, rollback values | `SYSTEM.INI` and `WIN.INI` in the Windows directory, read whole |
| Device nodes the planner walks | `HKLM\Enum`, every instance: PS/2 pointing ids of `RDCMOU.INF`, PCI `CC_0C05` (SMBus), every other instance as `RDCHUP_OTHER` with its `Driver` |
| Which of them are present | `HKEY_DYN_DATA\Config Manager\Enum`, whose subkeys each hold `HardWareKey` naming a present device node's Enum path, and `Problem` |
| PS/2 originals | Exported by Setup from the live Enum and class keys in REGEDIT4 text (the planner's `export_ps2` callback); the saved `RDCHPS.*` files and the per-instance pairs and SMBus set from the install directory |
| Platform | `PLAT.VXD` in the system directory: present, and its file version (`VERSION.DLL`) |
| Platform Setup record | Any subkey of `HKLM\Software\RDC\Platform\Setup` (record 0019 section 4) |
| rdc-winwdm on 95 | `StaticVxD` of the WDMKIT key names `WINWDM.386` by its full path in rdc-winwdm's own folder; that file is there, and `DisplayVersion` of its Add/Remove entry (`Uninstall\WdmKit`) is at least 1.5, for game pads 1.7. The file has no version of its own. (record 0011 section 8) |
| OSR 2.1 USB supplement | `NTKERN.VXD` in `SYSTEM\VMM32` (record 0011 section 8: hosted USB unavailable) |
| Kit | Every file of the folder against the kit root `SHA256.TXT` (record 0019 section 9.1 form); a file that is missing or fails its hash makes the components that need it unavailable, and the refusal names it. The list itself is invalid (the package is refused as incomplete, result 1, nothing written) when any line is malformed, any path is rooted, names a drive or has an empty, `.` or `..` component, any path appears twice (without case, either separator), or an entry of the family folder or `tools/` is anything but one flat 8.3 file name: those are the only paths Setup copies from |
| Serial touch port | `SerialTouch` under `HKLM\Software\RDC\WinHid`: a value that is not blank |
| Device types the driver identified | The `RDCHCTL_LIST_DEVICES` records (section 6.3, fact 3) |
| Owned state | The install record (section 6.2) |

The `RDCHPS.*` snapshots are read from the install directory when any of
`RDCHPS.REG`, `RDCHPS.BAK` or `RDCHPS.PRE` is there, otherwise from the
Windows system directory, where the earlier installers wrote them
(`winsetup.c` works in `SYSTEM`). Before they go to the planner
(`rdchup.h`: the caller screens them), a file is set aside, passed as
missing and logged "Not used (...)" (Draft), when it is not a whole
REGEDIT4 text (the header, a final line end, no NUL: `ps2_read_export`
of `ps2pre.h`), when it holds stand-in values (`"PlatBackup"="stand-in"`
or the legacy `;PLAT: stand-in values, the previous driver was not seen`
line: `ps2_prepare_import` of `winfix.h`), or, for `RDCHPS.PRE` only,
when it is stale: no live Enum instance names a Mouse class key whose
`DevLoader` is `RDCHID.VXD` (`ps2_pre_is_stale` of `winfix.h` with
winhid's loader). A legacy `RDCHPS` file the planner names in
`ps2_backup_name` (its `Driver` added) is rewritten in the folder it was
read from.

## 5. Components

| Component | Folder | Files placed by Setup | Device install | Detected when |
|---|---|---|---|---|
| Pointing devices (PS/2 and SMBus) | both | `RDCHID.VXD`, `RDCMOU.DRV`, `RDCWHL.EXE` through the INFs and the planner's copy list | `RDCMOU.INF` on each PS/2 instance and `RDCSMBD.INF` on each SMBus target the plan names; `RDCSMBD.INF [RDC.StaticInstall]` always | In parts, by the kinds selected (section 5.1); the planner decides full or VxD-only |
| USB touch screens (hosted) | `95/` | `RDCTOUCH.SYS` to `SYSTEM32\DRIVERS`, `RDCTOUCW.INF` to `INF\OTHER` | `RDCTOUCW.INF` on each present device node whose hardware id is one of the INF's models | A present node with such an id and rdc-winwdm present and new enough; unavailable (with the reason) with another mouse driver, on OSR 2.1 USB supplement systems or without rdc-winwdm |
| USB touch screens (native; on Me while `S9X_USB_SCREENS_ME` is 1) | `98-me/` | `RDCTOUCH.SYS` (the legacy image) to `SYSTEM32\DRIVERS`, `RDCTCH9X.INF` to `INF\OTHER` | `RDCTCH9X.INF` on each present device node whose hardware id is one of the INF's models | A present node with such an id |
| USB game pads | `98-me/`, on 98 first edition, 98 SE and Me | `RDCUPAD.SYS` to `SYSTEM32\DRIVERS`, `RDCUPAD9.INF` to `INF\OTHER` | `RDCUPAD9.INF` on each present node of its models | A present node of its models (record 0020 section 4) |
| USB game pads (hosted) | `95/` | `RDCUPAD.SYS` to `SYSTEM32\DRIVERS`, `RDCUPADW.INF` to `INF\OTHER`, `RDCUPAD.VXD` to the system folder | `RDCUPADW.INF` on each present device node with one of its ids; the joystick settings below | A present node with such an id. Needs rdc-winwdm 1.7 and the HID class of rdc-usb-windows 0.2.2.0 or later (`HIDCLASS.SYS` beside the `WINWDM.386` in use: that host reads libraries only from its own folder, and earlier versions put the file in `SYSTEM32\DRIVERS`); not beside the OSR 2.1 USB supplement |
| USB touch pads (hosted) | `95/` | `RDCUTPAD.SYS` to `SYSTEM32\DRIVERS`, `RDCUTPW.INF` to `INF\OTHER` | `RDCUTPW.INF` on each pad found, as in `98-me/` | A present USB node that rdc-usb-windows marked (`RdcUsbHidTouchPad`), with rdc-winwdm 1.7 or later and the HID class of rdc-usb-windows (record 0034 section 4.1) |
| USB touch pads | `98-me/` | `RDCUTPAD.SYS` to `SYSTEM32\DRIVERS`, `RDCUTP9X.INF` to `INF\OTHER` | `RDCUTP9X.INF`, to which Setup adds the exact id of each pad found, on each of them (record 0034 section 4) | A present USB node with a HID child of the kind touch pad (`HID_DEVICE_UP:000D_U:0005`) and no child of another kind than mouse, touch pad configuration and vendor-defined; or one that runs `RDCUTPAD.SYS` already (record 0034 section 4) |
| I2C bus driver | both | `PLAT.VXD` to the system directory, `PLATDEV.INF` to `INF\OTHER` | `PLATDEV.INF` on each present controller node of its models | 98 and Me: a present node whose Enum path is `ACPI\PNP0C50` or `ACPI\ACPI0C50` . Both: a present PCI node of a model of the kit's `PLATDEV.INF` alone tells no device ("I2C controller found", Draft, record 0019) |

### 5.1 The choice by device kind

The user chooses device kinds, not components. `s9xkind.c` fills the
input of the shared resolver `src/core/kinds/rdchkind.c` from the facts
and the record, calls it once, and turns its answer into the components
above. The rules are those of record 0011 section 3.5; this section says
only what this Setup adds.

**Routes.**

| Route | State here |
|---|---|
| PS/2 pointer, SMBus pad, wheel | usable |
| I2C keyboard | absent in the shared table: the I2C client in `RDCHID.VXD` serves pointers and touch only |
| I2C pointer, digitizer | usable with the package's bus driver, or with a bus the platform's Setup manages when its `PLAT.VXD` is the client-free build; missing a prerequisite with an older managed one or when the platform's record cannot be read; absent when the package lacks the bus files |
| Serial touch | usable, with or without a port in `SerialTouch`: the driver reads the value when Windows starts, so it may be set after the installation. Without a port it is left out only while a screen found on another bus waits for a prerequisite and no serial route is on the record. Unless it is on the record it is refused beside another product's mouse driver, with or without a port, because a serial screen needs `RDCMOU.DRV` |
| USB touch | 95: absent without its files; refused with `NTKERN.VXD`; missing a prerequisite without rdc-winwdm. 98 first edition, 98 SE and Me: absent without its files |
| USB game pads | absent without their files |
| USB touch pads | absent without their files |
| Settings program | absent when the package's `RDCHCF32.EXE` is missing or damaged |
| Status program | absent: not in the package yet |

With another product's mouse driver in `SYSTEM.INI` the USB routes and
the settings program are refused; the pointing routes stay usable, and
the planner's VxD-only plan leaves out what they would bind, with its
notice.

**Detection.** A present PS/2 pointing node is possibly a touch pad or a
mouse, and a touch pad when its PnP id says so (section 6.3, fact 1) or
the running driver identified one. A plain mouse the driver reports is no
finding: a pad that `/NOTP` leaves as a mouse answers the same way. An
SMBus controller follows the PS/2 device. A present `PNP0C50` or
`ACPI0C50` node could be any I2C kind; a controller of the platform's
list without one cannot be detected. A PS/2 pointing node hides such a
controller from the pointer kinds; `/add:` with `TOUCHPAD` or `MOUSE` by name
plans the kind on both buses, by the rule of record 0010 section 6.15, and the
record keeps the route. A set port is no evidence: it does not tick the row, and with a screen found
on USB or I2C the serial route is left out unless the record has it.

**The touch row without a port.** With no screen found and no port set the row
stays selectable and says "Not found. For a serial screen, see the guide." (Draft). With a USB screen found that is refused it
gives that reason instead.

**The touch row without a USB route.** On 95 without rdc-winwdm the USB
part of the row cannot be had. With a serial or an I2C screen chosen or
found, and served by this run, the row is finished: nothing is left to do
at the next start, and a later run with rdc-winwdm installs the USB part.
Without such a screen the row stays not installed (exit 4).

**Parts of the pointing component.** What the kinds need of it is
installed and taken out separately: `RDCHID.VXD` with its registration,
`RDCMOU.DRV` with its `SYSTEM.INI` values, `RDCWHL.EXE` with its
`WIN.INI` entry, the PS/2 binding and the SMBus binding. The planner
sees a device of a bus that is not selected as a node whose class key is
in use, and plans the VxD alone when no kind needs the mouse driver
(`vxd_only`). A device on the older platform input still refuses the
whole install. With USB kinds alone none of the parts is installed, except
on 95, where a USB touch screen needs `RDCHID.VXD` and `RDCMOU.DRV`
(record 0040).

**Settings of a kind left out.** `/NOTP` in `Options` and `TouchEnable`=0
are written after the device installs, the I2C bus and the USB rows, so
that a stop leaves the old pointer in effect until the new one is bound,
and the record names them first: `AddedNotp=1` only when Setup added the option,
`PriorTouchEnable` with the value it replaced (`absent` for none).
Serving the kind again, taking out the driver, or the removal puts them
back: the option alone is taken out of `Options`, and a `TouchEnable`
changed since is the user's and stays. An install puts them back before it
takes out what is no longer selected, for the same reason.
`TouchEnable`=0 is not written while the I2C bus of the run is not served
yet: a serial screen may be the only pointer. A later run writes it.

**A difference under the lock** (section 4): a run with its window gives
the lock back, says "The system changed; review the plan again." (Draft)
and shows the Summary with the plan made from the new facts; the Devices
page of record 0011 section 3.5.7 is one step back, with the user's ticks.
Nothing is applied without a new agreement. The fourth difference of one
run ends it with that sentence and result 1, and so does a state no run
can be made of (no record left for a removal, a damaged kit, a refused
plan). `/yes` goes on only where the plan it wrote is, word for word, the
plan there is now; else it ends the same way. An unattended removal, of
the whole or of a part (`/DROP`), restores saved values the plan does not
show and ends that way on any difference section 4 names.

**The Devices page** starts with a row ticked only if it is installed,
if the user asked for it before and it still waits and its device is
found, or if a switch of this run asks for it; "Next" waits for a tick.
The record's `Waiting` names the connections that wait, and `WaitingFor` the
kinds each was asked for (`KIND:ROLE` pairs). A record without them asked for
the kinds of the connection that `Kinds` still lists, or else for the one kind
of the connection that `Declined` leaves; else for none. A connection row with a box that was left
clear when the page was accepted is recorded as left out; it declines no kind
by itself. A row that waits and shows no device starts clear without being
left out, so that the request stays.

**Every row cleared** by switches over an install is its removal: Setup reads the
facts again as `/uninstall` does and the plan says "No items are
selected. This removes RDC WinHID. Continue?" (Draft). On a first
install it is refused, and so is a selection with nothing to install on
this computer. `/purge` with `/DROP:` deletes the driver's settings when
no kind left needs `RDCHID.VXD`; the settings of a USB device are in its
class key and go with its binding.

The touch INF of 98 and Me names `HIDCLASS.SYS` and `HIDPARSE.SYS` in its
`CopyFiles`, which Setup's job does not run. Windows installs both files
itself, before any HID device is there: they are in `SYSTEM32\DRIVERS` on
the disks of a 98 first edition and a 98 SE that never had `HIDUSB.SYS`,
and of a stock Me (read from the disk images).

A device that is plugged in after Setup ran, or moved to another port
without a serial number, is bound by Windows from the staged INF and is not
in the install record. The removal of a USB row looks for such devices
first: a device whose class key was written from that very INF and names
its loaders gets a row with no binding before, and Windows finds it anew at
the next start. Before this rule the removal left such a device with
problem 2, its driver deleted (read on 98 first edition).

The pointing component keeps `[386Enh] mouse=*vmouse, msmouse.vxd`, and
`RDCMOU.DRV` gives VMOUSE the event procedure USER handed it (VMOUSE's API,
function 3, at the end of Enable; 0:0 in Disable), as `MOUSE.DRV` does.
With `*vmd` there, which was written before, 98 SE loads an old VMD with
three services and Me none, and every mouse of Windows' HID stack fails, the
touch screen of this row among them (emulator readings). Without the
registration, USER of 98 and Me asks VMOUSE at each start (function 103h),
writes `*vmd` over the line and restarts, for ever where VMOUSE is loaded by
a second line. Uninstall takes `*vmd` there as Setup's own when the original
is saved.

**The mouse line of a HID pointer alone.** With a USB touch screen or a USB
touch pad and without `RDCMOU.DRV`, Setup on 98 and Me writes no `mouse.drv`. A
line left as exactly `*vmd` (WINUSB's own source says Windows writes it while
WINUSB drives the PS/2 mouse, and the earlier packages of this line of drivers
wrote it themselves) is then put back to `*vmouse, msmouse.vxd`, the plan says "Put Windows' own mouse
line back in SYSTEM.INI", and the line that was there is saved as
`Old386Mouse` if nothing is saved there yet. Every installing run that keeps
such a device does it (not `/verify`, `/list` or `/vxdonly`), so a line written
later is put right by running Setup again, which then asks for a restart. Any other value stays.

This is done only where `mouse.drv` is named `MOUSE.DRV` or `RDCMOU.DRV`,
which register with VMOUSE. Beside another name nothing would keep the line
right; the USB parts are refused there already, with "SYSTEM.INI names another
mouse driver." The name is what is looked at, as everywhere in Setup:
the version of Windows 98's own file (9.01) tells it from no other. A file of
another maker under that name would have Windows write `*vmd` again and
restart, without end where VMOUSE is loaded by a second line too.

On 98 and Me the removal keeps Windows' line, also where the pointing part had saved
`*vmd`, if `mouse.drv` goes back to Windows' own. `*vmd` is no choice of the
user's: beside `MOUSE.DRV` it leaves 98 SE and Me without any working USB
mouse, and the screen goes back to Windows' HID driver. With another product's
`mouse.drv` saved, the saved line goes back with it. A `*vmd` written after
Setup's last run is not Setup's, and a removal without the pointing part leaves
it.

Windows 95 needs none of this: its USB touch screen brings `RDCMOU.DRV` with
the line, and Windows 95 has no HID mouse driver of its own. Its removal puts
back what was saved, `*vmd` too.

Not in this slice: the 95 game pad bridge (task 8.4). The release layout
does not carry its files in these folders yet.
`RDCHCF32.EXE` and its Start menu items are placed as section 6.3
says, and `RDCHMON.EXE` with its Startup item as section 6.5 says.
`RDCHID.CPL` goes from the folder into the Windows SYSTEM folder with the
settings program, as a file of the same component. A different file of
that name that Setup did not place, or one changed since, is left and named;
Setup's own held by an open Control Panel is replaced or deleted at the next start;
removal takes Setup's own. The applet starts `RDCHCF32.EXE` from the folder
the Add or Remove Programs entry names, and on NT, or without one, from
`RDCHID` under the Windows folder.

The collection cleanup of record 0002 section 22 (record 0030 section 9,
item 3) has nothing to do for the hosted row on `95/`: Windows 95 has no HID driver of its own
that could have made collections for the device before `RDCTOUCH.SYS`,
and the row is not offered beside the Windows 95 USB supplement, which
brings one. This follows from the records and has no guest reading.

On 98 SE, where Windows' own HID driver binds the screen first, Setup does
not clean up the `HID` nodes that binding made: the restart Setup asks for
is enough (`docs/testing/touch-t3-guests.md`, "Installed by Setup"). The
node the inbox driver made stays, the driver's collections appear beside
it, and touch works. 98 SE writes no `ParentIdPrefix`; its `HID` instance
ids carry the parent's instance path.

The I2C bus driver row follows record 0019 section 4: the "whose file"
table, never a downgrade, and nothing changed or removed while a
platform Setup record exists. It is offered only when the kit's
`PLAT.VXD` is at least `PLAT_FIRST_CLIENT_FREE_FILE_VERSION` (the
platform's `platid.h`) and every file the kit's `PLATDEV.INF` copies is
in the kit; otherwise it is unavailable with the reason "the package's
I2C bus driver is not the client-free build" (Draft).

The platform Setup record is read again just before every change of
the bus files, on install, on deselection (no I2C kind left)
and on removal alike. A record that cannot be read (the key exists but
its subkeys cannot be listed) is treated as unresolved ownership: the
row is unavailable with "the platform's Setup record cannot be read"
(Draft), nothing of the bus files is changed or removed, they stay in
the install record, and the result is 4 (record 0019 section 4). The
row is done only when a present controller of the kit `PLATDEV.INF`'s
models reads back bound as that INF binds it; staged files with no
such controller leave the row unresolved, result 4: "Setup found no I2C
controller that it supports. The I2C devices were not set up." when none
is present, else "No I2C controller is bound to the bus driver yet: "
(Draft).

A USB row binds a present node of its models only when no other
vendor's driver serves it (record 0011 sections 8 and 10: a device
Windows serves better is not taken over; takeover needs a separate
consent this Setup does not ask for). A node with no `Driver`, or with
no `DevLoader` and no `NTMPDriver`, is unbound; the generic HID
binding Windows makes (`InfPath` `INPUT.INF` or `HIDDEV.INF`, or
`NTMPDriver` `HIDUSB.SYS`) is the usual prior binding and stays
eligible; the row's own minidriver is Setup's. Any other binding is
left alone, is not counted for detection, and is named in the plan and
the result as "Left alone (another driver serves it): " (Draft).

An SMBus controller that Windows bound with an INF and no `DevLoader`
(only `InfPath` and `InfSection`: the usual `MACHINE.INF` or chipset
INF binding of a System-class SMBus controller on 98) is a bound
original: the planner saves it with its INF and section (`RDCHSMB.INI`,
section 6.2) and removal binds it again with that INF and section
through the helper.

**The window's I2C row.** Where a controller is there and nothing lists what
is on its bus, the window has the row "I2C touch pad, mouse or touch screen",
clear unless the run would serve the bus. Ticked, it asks for every I2C kind
these systems have, as `/ADD:TOUCHPAD,MOUSE,TOUCH` does; cleared, the I2C part
goes. The record's routes hold the choice for later runs.

### 5.2 Joystick settings on Windows 95

`s9xjoy.c`: a program reaches the pads through VJOYD, whose joysticks 1 to 4
have to name `RDCUPAD.VXD` (record 0037 section 5). With a joystick device
there, its free joysticks are used: no name, no callout and no
configuration, or "None" of the Control Panel. A configured joystick is
neither taken nor changed, and with no free one the pads stay unfinished
(result 4). Without a device Setup adds a root device under a free number of
the Media class. Windows names a device's settings key after its class key's
number, so everything is written before the restart. A joystick that is
Setup's already keeps its settings on an upgrade, the calibration among
them. `VJOYD.VXD` and `MSJSTICK.DRV` are Windows' own: when one is missing,
Setup asks Windows to copy them (`[RDC.Joystick]` of the INF), which may ask
for the CD, so not with `/yes`; it leaves them at a removal.

### 5.4 The serial touch port

`/serial=COMn[,baud][,controller]` and `/noserial` (record 0011 section
7.6.9) set and remove `SerialTouch` on 95, 98 and Me too. `/serial=` is
judged by the NT Setup's own function (`src/nt/setup/setupargs.c`); the
controller `auto` is the default. Neither goes with `/uninstall`,
`/verify` or `/vxdonly`, nor `/serial=` with `/DROP:TOUCH`. The window of
the rows has the NT window's row: the box "Serial touch screen" and the
port and controller lists.

`/serial=` selects the kind "Touch screens and pens" and its serial route,
also beside a screen found on another bus: the choice is the user's word
that the screen is there. A value found in `SerialTouch` stays what it was,
no evidence.

Before anything is written, the port must be one Windows has: a present
Enum node of the class Ports whose `PortName` is that port. It is refused
("No touch screen can be used on this serial port.") when a present mouse
or modem node names it (`PortName`, a modem's `AttachedTo`, or a `SERENUM`
child of the port), and COM1 when `Options` of RDCHID or of the platform
driver has `/COM1`. Setup never opens or probes a port. With another
product's mouse driver the choice is refused.

The value is written after the devices are bound, with the settings of a
kind left out. The record holds what Setup set (`SerialSet`), what stood
there before (`PriorSerialTouch`) and, until the write is done, what was
there at the write (`SerialFrom`), each as `=text` or `-` for no value. A
value set by hand is neither claimed nor changed without a switch or a
click. Removal, leaving out touch screens and taking out the driver put the
prior value back where the value is still Setup's; a value changed since is
the user's. A port removed by `/noserial` stays removed, touch screens left
out or not, until the product or the driver is removed. An empty
`SerialTouch`, which the INFs seed, counts as no value. A changed value asks for a restart, which is when the driver
reads it.

A serial screen moves no pointer before its calibration, so its Start menu
item "Calibrate touch screen" is made at the installation, not only after
the running driver has identified the screen.

## 6. Apply

### 6.1 Order

Where this record says `INF\OTHER` for Setup's own INFs, the first
Windows 95 (4.00.950) has them in `INF` itself: its device installer
does not look into `INF\OTHER`. `SETUPX.DLL` 4.00.950 does not name that
folder, and a touch pad in another port was not given the driver there
(one emulator run; OSR2 gave it). With the INF in `INF` Windows gave the
pad the driver there by itself (one emulator run). A removal goes by the
paths in the record.

An update of Windows itself (95 to a later 95, to 98 or to Me) with RDC
WinHID installed is not provided for: the INF of the earlier Windows can
stay beside the new one, and class keys keep the loaders of the earlier
package folder. RDC WinHID is removed before such an update and installed
again after it.

Install, after consent:

1. Lock: `RDCHSET.LCK` (Draft) in the install directory, held open
   without sharing for the whole run through the table's `lock`, so a
   running Setup is told apart from a file a stopped one left, which is
   taken over (section 4). A second running Setup refuses with result 1,
   and so does a run while a helper job of an earlier run may still run.
2. Install directory `RDCHID` on the system drive (record 0011 section
   3.2): copy `SETUP.EXE`, `RDCHDI.EXE`, the folder's INFs and driver
   files into `RDCHID\PKG` (Draft) with a hash check. This copy is the
   source path for devices plugged in later, so Windows asks for no
   disk, and the remover's copy.
3. Probe the helper (its `probe` job). A helper that does not load
   leaves the device installs to the Have Disk fallback (section 9).
4. Publish the planner's backups (`RDCHPS.*`, the per-instance pairs,
   the SMBus set, the `[RDCHID]` rollback values; section 6.2), write the
   install record with phase `applying`, and take out what no selected
   kind needs (section 6.4). A stale `RDCHPS.PRE` (section 4) is
   deleted, journalled, with the backups, before any device is bound:
   once a device uses `RDCHID.VXD` again it would read as that device's
   original. Device rows an earlier run wrote ahead of a job and left
   unread (section 6.2) are settled next from the live keys.
5. The planner's copy list, then the `RDCSMBD.INF [RDC.StaticInstall]`
   section job, then the settings of a kind left out (section 5.1), then
   the INI edits, then each PS/2 and SMBus device
   install job, with the class key preparation the plan names
   (`allocate_class`: the target's Enum `Driver` value is removed so
   the device installer writes a fresh class key). With no helper (its
   probe failed or was refused) the static install writes the HKLM
   `AddReg` lines of `RDCSMBD.INF [RDC.StaticInstall]` itself; the
   static registration has no device for Have Disk.
6. I2C bus driver, when selected: the files, then the controller device
   installs. The I2C client of `RDCHID.VXD` needs the bus; both are
   verified together after the restart (record 0019 section 4, Order).
7. USB rows: the files, then the device installs.
8. Add/Remove entry `HKLM\Software\Microsoft\Windows\CurrentVersion\Uninstall\RDCWinHid`
   (Draft key name) with `DisplayName` "RDC WinHID" and
   `UninstallString` naming `RDCHID\SETUP.EXE /uninstall`.
9. Post-install check (section 7), record phase `restart` or `done`,
   result 3 or 0. With that phase the record gets the choice: `Kinds`,
   `Declined` and `Routes`. Until then it holds the choice of the last
   finished install, narrowed by this run's: before anything of the run is
   placed, the rows cleared go into `Off` and a row ticked on the page, with
   its device there, is recorded as waiting; where the choice was made on the
   page, the kinds it leaves out also go from `Kinds`. An earlier record
   keeps its phase; a first install's is written as `applying`.

**A PS/2 or SMBus device that runs takes its new driver at the restart**
on 95, 98 and Me: its install job says `nocm` (`DI_DONOTCALLCONFIGMG`
and `DI_NEEDREBOOT`), as for USB touch screens and touch pads of 98 and Me.
In the emulator readings a PS/2 pad bound without it
was dead during Setup and at the restart question, and with it kept working
([issue 0016](../issues/0016-9x-internal-keyboard-and-pad-stop-during-setup.md),
[readings](../testing/setup9x-input-during-setup.md)). Why is read from the
code and was not traced: without the flag the device installer stops and
re-adds the devnode at once (record 0057 of rdc-usb-windows), Windows' mouse
driver stops with it, and `RDCHID.VXD` does not serve the mouse before the
restart (`pnpin.c`, `mouse_start`). A new SMBus binding is left to the restart
for the same reason and so that CONFIGMG does not load `RDCHID.VXD` for it
while Setup runs; this too is read from the code. The class key, the Enum
values and the `SYSTEM.INI` lines are written as before and read at the next
start.

**A restart owed.** A device job that says `nocm` owes a restart from the
moment it is given, whatever it answers, and so does a binding put back into
the registry. Only an undo that went through whole takes the debt back. The
question at the end and the End line of the log go by the same value.

**When an install asks for the restart.** Only where something waits for it.
A restart asked for in vain is an annoyance, one that is missing leaves a
driver that does not work, so the rule is turned round: every change owes the
restart but the few known to be harmless. All of Setup's changes pass one
table (`in_order`, `s9xrun.c`), and a step added later owes by itself.

- A file written, copied, renamed or deleted owes. Harmless are, by name, the
  record, the saved bindings (`RDCHPS.SET`, `RDCHSMB.INI`), `SETUP.EXE`,
  `RDCHDI.EXE` and `RDCHCF32.EXE` in `RDCHID`, the package's files in
  `RDCHID\PKG`, and the settings program's Start menu
  items: only Setup, the user and Have Disk read them. `RDCHMON.EXE` is not
  among them: Windows starts it from the Startup folder. A file in use waits
  in `WININIT.INI`, and that owes.
- A registry value owes when its type or its bytes change or it goes, and so
  does a key made or deleted. Harmless are the Add/Remove entry and Setup's
  own values under `Run` and `RunOnce`.
- The static install job writes past the table: its two keys are compared
  whole, before and after. Every other job but the probe owes, whatever it
  answers. A device left to Have Disk owes.
- At the end any line in `WININIT.INI` `[rename]`, another program's too, and
  a present device with problem 14 owe. A device that keeps that problem is
  asked about at every run, and the log names it.
- An undo that went through whole takes the debt back, but not where a job
  without `nocm` had run: that one changed what runs. What a job wrote and
  Setup could not list is not undone whole.

The debt stands in the record (`Restart`, section 6.2) from before the first
change until a run or `/verify` ends without one. It is paid when Windows has
started since. A run of Setup that owes one, and every
check at a start, sets a mark, a global atom: Windows 95, 95
OSR2, 98, 98 SE and Me keep it when the program has ended and over a logoff, and
drop it when they start (read in the emulator). A later run that does not
find the mark knows that Windows has started, whatever the clock says. So
`/verify` run by hand or after a logoff pays nothing. Where no mark can be made
the record says `unmarked`, and the next run asks once more. A record with the
phase `applying`, `removing` or `failed` owes, and so does one without the
line. An unchanged run ends with result 0. A removal that ends always asks, and
one that stops half way asks for what it changed.

A failed run is undone, but the choice made on the Devices page stays in the
record: a later run without questions does not bring back what the user
cleared. A first install has no record to keep it in.

The log says on one line of every run why the restart is asked for or not
(`Restart: ...`, Draft).

Setup places every package file itself by the "whose file" rules
(record 0019 section 4) before any helper job, and every device install
job carries `FLAGS nocopy quiet` and every section job `FLAGS nocopy`,
so an INF's `CopyFiles` never replaces a file Setup kept.

A file in use is replaced at the next start through `WININIT.INI`
`[rename]` (record 0011 section 6.1 step 5) and the result is 3; every
other live file goes the same way, finished at once (section 6.2, Live
files). `RDCHID.VXD`, `RDCMOU.DRV` and `RDCWHL.EXE` talk to each other
and are replaced as one set. Both folders carry their own build of the
two pointer files (record 0011 section 4: this `RDCMOU.DRV` works
through `RDCHID.VXD`); record 0019 section 9.1 places the Windows 1.x to
3.x builds. The version form of its section 9.2 holds for these builds
too. Setup keeps a newer copy; it replaces a copy of its own version
with different bytes, since that is a 3.x build, which does not work
here, or a damaged one, and saves the original of one it did not place. On Me
the same `[rename]` section is the startup rename route; the Me guest
leg reads that it ran.

A failed step stops the run. Setup undoes the steps of this run from
its journal (files placed, keys and files a helper job wrote, device
installs whose prior binding it saved), keeps the backups, and returns
2 with the steps left; what could not be undone stays in the record,
phase `failed`, for the retry.

Every helper job is journalled before it is launched: the node's Enum
key and its class key are captured, and the undo entries for what the
job may create (a class key the node did not name, and up to six files
in `INF\OTHER`; in `INF` on the first Windows 95) and the listing of that
folder are allocated first, so
nothing the job does is left unjournalled when memory runs out
afterwards. After the job, on every completion path, Setup reads the
node's `Driver` and lists that folder again without allocating. Of the
files new there only copies of the job's own INF, by hash, and their
PNFs are the job's, and a class key the node names afterwards is the
job's only when there was no such key before and the INF it names has
the job's bytes, and its name or that of a copy Windows numbered
(`OEMn.INF`); one that names no INF, as a job that failed
early leaves, is logged and stays. Undoing it leaves a key another
device names by then or whose driver values have changed since, and a
file whose bytes have changed. The live binding is read once more as
the last thing before the job; when it has changed the job is not run
and the saved keys are dropped, not written back. Windows may have installed another device
while the job
ran; that device's files are neither undone nor claimed. A
refused or "not present" job has its new class key and files removed
at once and its keys restored; any other job's are journalled with the
run, so a failed job is undone with the run. A job that wrote more new
files than the entries, or whose effects cannot be read, fails its
step. The record names the device before its job runs (section 6.2).

An unattended run waits for the helper for a bounded time only (it
cannot answer a Windows dialog the helper may wait on). A job that has
not ended by then (`S9X_PENDING` of `s9xsys.h`) may still be changing
the system, so its outcome is unknown: the table refuses every change
from then on, and every later job and lock while its marker's process
runs. The same holds in any run for a helper that wrote its `END` line
and has not ended a minute later, and for a wait that fails: only the
process handle says a helper has ended. The engine stops at once: it changes nothing more, undoes
nothing, writes no record, keeps the lock file, and reports "A device
installation did not finish in the time allowed and may still be
running. Setup stopped and changed nothing more. Restart Windows, then
run Setup again to finish or undo the installation." (Draft) with
result 2. The record then still names every object of the run, the
device of that job too, so the run after the restart finishes or
removes the work.

Order of registry and file changes: Windows keeps registry changes in
memory and writes them later, so a power cut loses the last ones, while
Setup's file changes are flushed one by one. The engine therefore works
through a layer (`s9xrun.c`) that flushes the registry (`RegFlushKey` on
`HKEY_LOCAL_MACHINE`, as rdc-usb-windows' Setup does on the 98 family),
then writes the disk cache of the Windows volume out, and of the kit
folder's where it is another (INT 21h AX=710Dh, else AH=0Dh, through
VWIN32; a refusal is logged and the run goes on),
before every file change and helper job that follows a registry change,
and once more before Setup reports its result. No file goes, no INI file
names a driver and no record says a thing is done before the registry on
the disk agrees. A flush that fails fails the step. A rename is followed
by a flushed write of the same bytes under the new name, and a new
`WININIT.INI` is made empty and then written by one sector write, so the
queue is on the disk before a live file is overwritten.

Lost originals: a device bound to `RDCHID.VXD` whose saved original is
nowhere to be found (not one that is there and does not match, which is
refused) does not stop Setup or its remover. A PS/2 device's original
becomes Windows' own binding (`*vmouse`, `MSMOUSE.INF`), an SMBus
controller's none, so Windows detects it again. The plan names each:
"Its original settings are lost; removal gives it Windows' standard
mouse driver: " and "Its original settings are lost; after removal
Windows detects it again: " (Draft).

`/vxdonly` applies only the operations of record 0011 section 6.1 step
11: `RDCHID\PKG`, the installed Setup and helper, `RDCHID.VXD`, the
static registration, the planner's rollback bookkeeping and the
Add/Remove entry (kept as it is when it is there). It applies no INI
edit, device install, USB or I2C row, application file or Start menu
item, and deselects nothing; on a retry over a full install the
recorded components and plan, the bindings, files and integrations
stay as they are. The planner's own VxD-only plan (a foreign mouse
driver in `SYSTEM.INI`, record 0011 section 6.1 step 3: install the
VxD, nothing to bind or copy) is recorded as `Plan=vxdonly` too and
places no application file and no Start menu item either. Its USB
routes are refused, with the reason "SYSTEM.INI names another mouse
driver." (Draft): on 9x USB comes only with the full client (record 0011
section 8). The Devices page shows that reason under the greyed I2C
row, which then says neither "Found" nor "Not found" for a bus nobody
saw, under a greyed USB row whose device was found, and under the serial
touch screen box. With a package whose `RDCHCF32.EXE` is missing or damaged a
USB kind waits for the settings program it needs. What an earlier install
bound is left; the I2C row is applied as selected.

`/vxdonly` shows no dialog. Over an install it takes no `/ADD:` or
`/DROP:` and publishes the recorded choice and routes unchanged; a first
VxD-only install records its choice and no route, and the next full run
installs it.

A package file Setup kept rather than placed (the package's bytes, a
newer file, or a foreign bus driver that serves) is noted with its
hash, and the post-install check reads it again. A file of Setup's
someone changed since (record 0011 section 3.3) is kept and named
"Kept (not Setup's): " (Draft), and the row it belongs to is unresolved
work (result 4).

Results (record 0011 section 3.2): requested work still unresolved (a
manual step, a requested row not done, a handback or restore still to
do, a rename still to run at `/verify`) gives 4 whether or not anything
else changed, and the record phase is `pending`; blocked or deferred
work beside changes (a Start menu item that could not be made) gives 4
only with changes.

### 6.2 The install record

`RDCHID\RDCH9X.REC` (Draft), INI text with one `[Setup]` section
(`Version`, `Folder`, `Phase`, `Components`, `Plan`, `Unresolved=1`
when a selected component could not be finished, the choice in `Kinds`,
`Declined` and `Routes` (record 0011 section 3.5.9), and `AddedNotp` and
`PriorTouchEnable` of section 5.1, `Restart`: `none`, `owed` or `unmarked`
(section 6.1), and `Checked=1` between two checks (section 7)) and one
`[ObjectN]` section per owned object (`Kind`, `Path` and the keys
below). Keys a reader does not know are skipped and keys it expects may
be missing, so an older record stays readable:

- a file (`Kind=file`): its full path, the hash (`Sha256`) and version
  Setup installed or is installing, the first original
  (`OriginalAbsent`, or `Original`, the path of its saved copy, and
  `OriginalSha256`), the component, and while Setup's bytes are not in
  place yet the hash of the bytes that are (`LiveSha256`) and the
  staged copy a `WININIT.INI` rename waits on (`Pending`);
- a device install (`Kind=device`): the Enum path, the INF and section
  installed (`Inf`, `Section`), the prior binding (`PriorDriver`,
  `PriorDevLoader`, `PriorInfPath`, `PriorInfSection`,
  `PriorNTMPDriver`, or `PriorNone`), the component, `Planner` for the
  PS/2 and SMBus rows the planner's restores settle, and what the
  install applied as read back after the job: the Enum `Driver` (class
  key) and the class key's `InfPath` and `InfSection` (`AppliedClass`,
  `AppliedInf`, `AppliedSection`). `Pending=manual` is a Have Disk row
  (section 9) and `Pending=job` a row written ahead of its job; both get
  the readback at the `/verify` that finds the device bound, and so does
  a row of an older record without the `Applied*` keys. A device bound
  from another INF is not adopted, also when that INF names the same
  loaders: for these rows Windows' copy of the INF the class key names
  must hold the bytes of the row's INF, and the section must be the
  row's;
- a staged INF in `INF\OTHER`, and each INF or PNF file a helper job
  wrote there (`Kind=inf`), as its own object with its own hash: only
  copies of the job's INF, and their PNFs, that were not in `INF\OTHER`
  before the job are Setup's (an identical copy that was already there
  is not claimed);
- the joystick settings of Windows 95 (`Kind=joystick`): the root device
  (`Root\Media\NNNN`, `AppliedClass`), the controller (`...\OEM\RDCUPAD`)
  and each joystick (`...\CurrentJoystickSettings\JoystickN`, `Original`
  what was there: for the name and the callout `-` absent or `e` empty, then
  the configuration in hexadecimal or `-`; or `OriginalAbsent`). Each row is
  written before what it names. A joystick's name is written first and taken
  back last, so that one a stop left half written is known. A Setup that
  does not know the kind cannot read the record and changes nothing;
- a Start menu item (`Kind=link`, section 6.3).

A file that already holds the kit's bytes is otherwise not claimed (the
package's own bytes are nobody's change), except in the install
directory, where only a run that stopped before its record was written
can have put them.

A record without `Kinds` whose phase is `applying`, `failed` or
`removing` is of a first install that never finished: the next run
starts from the defaults of a first run and takes out what it does not
keep. Any other one is of an earlier test package, or of a stop just
before the end that `/verify` found complete: its device, file and
component rows give the routes, and the I2C client alone gives a kind
only when the driver lists such a device.

**Publication.** Windows 95 cannot rename over a file, so the record
and Setup's own saved sets are published as generations
(`s9x_write_safe` of `s9xlib.c`): the new text, followed by the trailer

    [End]
    Length=<bytes before the trailer>
    Sha256=<their SHA-256>

is written whole to `<name>.NEW` and read back; the old file is renamed
to `<name>.OLD`, the new one to `<name>`, and `<name>.OLD` is deleted
last. A stop at any point leaves a whole generation under one of the
three names. The reader takes the first whole one of `<name>`,
`<name>.NEW` and `<name>.OLD`, and the text before its trailer. When
`<name>` or `<name>.OLD` is there but none is whole the file is
unreadable, never absent (Setup then refuses to plan); a `.NEW` that is
not whole, alone, is a first save that never finished and reads as
absent. The next save, the journal of a run (which captures the record
as the interrupted save left it, made whole first) and removal settle
an interrupted save to one file. The INI readers skip `[End]` and the
pairs reader stops at its `END` line, so the trailer changes nothing
they read.

**Live files.** Windows starts from what is on the disk after a stop,
so no file it loads or reads then (the drivers, `SYSTEM.INI`,
`WIN.INI`) is written unless a whole copy of the new bytes stands
beside it and `WININIT.INI` holds the rename that puts it in place.
Setup:

1. writes each file of the set to a staged copy and checks its hash;
2. adds the `[rename]` lines of the whole set in one save;
3. copies each staged copy over its live file and reads the hash back;
4. takes the lines back in one save, and deletes the staged copies.

A stop before step 2 leaves the old set. A stop from step 2 to step 4
is finished by Windows at the next start, before it loads a driver, and
leaves the new set. After step 4 nothing is queued. A file Windows holds
open in step 3 keeps its line and its `Pending`. Rollback puts the old
bytes back the same way. Files in the install directory, where Windows
loads nothing from at a start, need no rename line: the staged copy is
whole before the old file is deleted, and takes its name; a stop leaves
the old file, the new one or none, and a rerun places it.

Every file is written, and its data flushed, through one handle, before
the next step.

A deleted file can be back after a power cut. Windows 95, 98 and Me write
the freed clusters to the file allocation table before the folder's entry
goes; read from the disk right after a cut, `WININIT.INI`, the staged
copies and an old record generation were all still named, over free
clusters. The next start then ran the lines of that `WININIT.INI` and put
a broken copy over a whole driver. So Setup:

- writes blanks over the lines of `WININIT.INI`, in place and flushed,
  before it deletes the file;
- empties every file, flushed, before it deletes it: one that is back has
  no clusters, and none that another file owns by then;
- takes an empty file at a path of its record for one it deleted, and an
  empty record generation for none.

A power cut while Windows writes the registry can damage the registry's
files. Windows 98 and Me then put a backup of the registry, `SYSTEM.INI`
and `WIN.INI` back at the next start; Setup's files and its record stay.
Setup and the remover, run again, end over that older registry too.
Known limit: when the backup is from a time Setup's driver was installed
and a removal had already deleted the driver, the registry names a file
that is gone. The pointer may then not work until Setup is run again; the
keyboard does. In the readings Windows restarted by itself once and came
up on the older registry after four of six cuts in the middle of a
removal on 98 SE, and Windows 95 OSR2 asked to restore its backup; that is
Windows' own recovery. Keyboard and pointer worked after each, on OSR2
with a registry that named the deleted driver, and the removal run again
ended. A removal flushes every registry change that concerns the
pointing driver before it deletes the first of its files. The Add/Remove
entry and the value under `Run` go after them, so that a stopped removal can
still be started from Add/Remove Programs.

What is forced is the registry's own flush and the write of the disk
cache before the next file change. What stays: after a power cut Windows
95 may start from `SYSTEM.DA0`, its backup from an earlier start,
whatever was written to `SYSTEM.DAT`; the known limit above then
applies.

A file can still be left broken, by a disk that keeps its own cache. When
the record is of a run that did not end (`Phase=applying` or `removing`)
and the file's row still has `Pending` or `LiveSha256`, bytes the record
does not name are most likely what the stop left. They can also be a file
someone put there since. So Setup first copies them to a free name in
`RDCHID\SAVE` and checks the copy, then replaces the file, or removes it,
with "Not finished by a stopped Setup, or changed since: " and "A copy of
it is kept as: " (Draft). Without a copy the file stays and the result is
4: "No copy could be made, so it stays: " (Draft). No row names the copy,
so a removal leaves it, and says "Copies Setup made of files it did not
know stay in: " (Draft). A bus file that reads as newer than the
package's is kept as it is, and so is, at a removal, a file whose saved
original is lost too. On any other row unknown bytes are someone's later
change, and are kept.

Rollback puts a set back as a set: the old bytes staged, then one save
that takes the set's lines out and queues the old bytes, then the live
files. Before a rollback the record names, as `LiveSha256`, the bytes
that come back, so a rerun after a stop knows either side.

`WININIT.INI` also holds other programs' work, and must not be missing
while Setup's own lines stand for files partly replaced. Windows 95 has
no rename that replaces a file; one sector of the disk is the unit a stop
leaves old or new. So text that fits one sector (512 bytes) is written
over the old in place, never cutting the file short: blank lines at the
end first make the file long enough, then one write changes the sector
from the old lines to the new. Setup keeps the file inside that sector
while its own lines stand: it does not begin while other programs' lines
take more than 200 bytes (the restart they wait for makes room), and a
save that would leave the sector then fails its step. Only when none of
Setup's own lines stand is longer text written another way: to
`WININIT.~R1`, read back, renamed to `WININIT.~RD` (which says it is
whole), then the old file deleted and the copy given its name. A stop
between those last two steps leaves no `WININIT.INI` and the whole
`WININIT.~RD`; the next save of Setup takes from it the renames of other
programs whose staged file is still there.

A rollback that cannot put a set back (the disk is failing or full)
leaves the set's lines and staged copies: the next start then finishes
the new set, whole. The first originals saved by that run then stay in
`RDCHID\SAVE`, each named with "The original of a file that could not be
put back stays in: " (Draft).

A run does not plan over work `WININIT.INI` still holds: a replacement
of Setup's own that has not run yet (the rest of its set is in place, so
taking it back would leave half a set for a stop to find), a queued
`SYSTEM.INI` or `WIN.INI`, on an install a package file that a removal
or another program still deletes or replaces at the next start, or more
of other programs' work than the 200 bytes above. Install and removal
then change nothing and say "An earlier change to these files finishes
when Windows restarts. Restart Windows, then run Setup again." (Draft),
result 1.

**Write-ahead.** While a run is applying or removing, the record is
written again before each change it must know of, so a stop between
the two leaves a record a rerun or the remover can act on:

- before a file is copied: its object with `Sha256` (the bytes being
  placed) and `LiveSha256` (the bytes there now), and for a first
  original the name of its saved copy before that copy is made; once
  Setup's bytes are in place `LiveSha256` and `Pending` are cleared
  (also by the post-install check and `/verify` that find a queued
  rename done), so bytes Setup replaced are not taken for Setup's
  later;
- a staged copy for `WININIT.INI` (`NAME.~XT` for `NAME.EXT` first,
  then `NAME.~00` to `NAME.~99`, never a file that is there, created
  exclusively) is named in `Pending` before it is created;
- before each device install job: the device object with its prior
  binding, INF, section and `Pending=job`; after the readback, with the
  files the job wrote, again before the next step; and before the INF
  staging of each USB and I2C row and before each handback and restore
  job.

- an object an install takes out with a cleared kind keeps its row, with
  `Removing=1`, until the install ends: a power cut can bring the deleted
  file back, and the rerun then still knows it;
- a Start menu item: its row before it is made, without `Sha256` until it
  is there, and `Removing=1` before it is deleted, so a rerun does not
  take it for one the user deleted.

A device row the record still holds with `Pending=job` was written by
a run that stopped before its readback. The next install settles it
from the live keys before it plans its device installs: a device whose
loaders are the ones the row's INF writes and whose class key names
that INF (Windows' copy of it holds the same bytes, or its name is the
INF's, with or without a maker's name before it, and Windows had not
copied all of it yet) and the row's section was bound by the job, and the
readback is made now; a row never read back whose device is not bound by it is a job
that never ran, and the row goes. A removal hands such a device back on
the same evidence (section 8).

A stop between the `allocate_class` delete of the Enum `Driver` and its
job (section 6.1 step 5) leaves the PS/2 node with no binding, which
Windows binds again with its standard mouse driver at the next start;
the saved pair still restores the original at removal. Open: copying
the shared class key's values to a fresh key and moving `Driver` to it
in one value write would close that window, if SETUPX installs into a
`Driver` key that already exists.

**Saved files.** The planner's own backups stay where record 0007 and
`docs/using/rdchid-install.md` put them; the record names them.
Setup's own saved files are in the install directory:

- `RDCHPS.SET` (Draft), the per-instance PS/2 pairs: the line
  `RDCHPS-SET 1`, then for each pair `PAIR <instance> <bytes>`, that
  many bytes of REGEDIT4 text and a line end, then `END`; published and
  read as a generation;
- `RDCHSMB.INI` (Draft), one `[SMBusN]` section per saved controller
  with `Instance`, `State` (`bound`, `unbound` or `unknown`), `Inf`,
  `Driver` and `Section`, and for an unbound one its `DeviceDesc` and
  `Class`; published and read as a generation;
- `RDCHID\SAVE` (Draft), the first originals, one file `<n>_<name>` per
  destination path, each copied and checked against its hash.

A legacy `RDCHPS.*` file the planner names in `ps2_backup_name` keeps
its REGEDIT4 form, which the earlier installers and the planner read:
no trailer, and no `.NEW` or `.OLD` (those names belong to
`RDCHPS.SET`, which shares the base name). Its new text goes to a side
copy named by the extension's first two letters after `~`
(`RDCHPS.~RE` for `RDCHPS.REG`) and is read back; only then is the
file deleted and the copy renamed to its name. A stop leaves the old
file whole (a side copy beside it is ignored and written again), or
the side copy whole with no file of the name, which is read in its
place and takes the name before the next rewrite. Removal deletes the
side copy before the file.

### 6.3 Application files and the Start menu

When `SHA256.TXT` lists `tools/RDCHCF32.EXE` and its bytes match, Setup
places it in `RDCHID` by the "whose file" rules (component `app`) and
plans "Install the RDC WinHID settings program" (Draft). In the "RDC
WinHID" group (Draft) of the Start menu Programs folder it creates
"RDC WinHID Settings" whenever `RDCHCF32.EXE` is installed, and each of
the other items only when its facts show the device type, all with the
working folder `RDCHID` (names Draft):

| Item | Command | Device type |
|---|---|---|
| "RDC WinHID Settings" | `RDCHCF32.EXE` | any (the program is installed) |
| "Touchpad settings" | `RDCHCF32.EXE /touchpad` | touch pad |
| "TrackPoint settings" | `RDCHCF32.EXE /trackpoint` | TrackPoint |
| "Calibrate touch screen" | `RDCHCF32.EXE /calibrate` | touch screen |

The device types come from three facts:

1. A present PS/2 pointing node (or ACPI or BIOS node) whose device id,
   `HardwareID` or `CompatibleIDs` entry starts, after the enumerator
   and `*`, with `SYN`, `ETD`, `LEN0`, `DLL` or `HPQ` (the prefixes
   `RDCHID.VXD` routes, `input_kind` of `pnpin.c`): a touch pad.
2. A present node of the kit's USB touch models (95), or a device of a
   recorded USB row that is present: a touch screen.
3. Only at `/verify` or a run over a record whose phase is `done` (the
   installed `RDCHID.VXD` is running), the `RDCHCTL_LIST_DEVICES`
   records of `RDCHID.VXD` whose state is served or fallback: the
   Synaptics, ALPS, ELAN, RMI4 SMBus, ELAN SMBus and I2C touch pad
   protocols are a touch pad; TrackPoint, or the capability
   `STICK_PASSTHROUGH`, a TrackPoint; I2C touch screen, I2C pen, USB
   touch and serial touch a touch screen. The VxD writes no record of
   the devices it identified to the registry (only the Diagnostics
   refusals) and its log is a ring in memory, so these records are the
   driver's evidence. Opening `\\.\RDCHID` loads the VxD when it is
   not running, hence the condition.

`ACPI\PNP0C50` alone and TrackPoints have no PnP id that tells the type
and come from fact 3 only, so `/verify` after the restart adds those
items. An item is made once and recorded (kind `link`, with its
SHA-256); one the user deleted is not put back; a file already at an
item's path is someone else's (named, not recorded). A failed item (no
Programs folder, OLE32 or the shell link failing) is named and gives
result 4; the drivers stay. A failed install removes the group folder
it made when its items were undone.

The items are made through OLE32 (`CoInitialize`, `CoCreateInstance` of
`CLSID_ShellLink`, `IShellLinkA`, `IPersistFile::Save`,
`CoUninitialize`) and SHELL32 (`SHGetSpecialFolderLocation` with
`CSIDL_PROGRAMS`, `SHGetPathFromIDListA`, `SHGetMalloc`; else the
`Programs` value of HKCU `...\Explorer\Shell Folders`), loaded with
`LoadLibraryA` and `GetProcAddress` and never imported: OLE32 is absent
and those SHELL32 names are missing on NT 3.1 and 3.5, where the
subsystem 3.10 image must still start to name the right folder
(section 3.2).

This amends record 0011 section 6 step 6 (Windows 95, and 98 and Me
by reference) and the Start menu item list of its section 3.2 for
Windows 95, 98 and Me: "RDC WinHID Settings" stays, made whenever
`RDCHCF32.EXE` is installed, and the three device-type items join it
in the same group by the facts above.

### 6.4 A kind change

A cleared kind is taken out before anything is installed, in the
removal's order (section 8): the USB rows; the pointing parts no kind
needs (the INI values, then the PS/2 and SMBus bindings, then
`RDCMOU.DRV` and `RDCWHL.EXE`, then the driver's registration and
`RDCHID.VXD`); the I2C bus, after the client that uses it; the settings
program. The pointing parts go by the planner's own removal plan, made
for the devices of those buses alone, and by the removal's own steps.
Bindings are given back before a file they name goes, so Windows starts
with its own mouse driver at any stop.

What tells the parts to take out is what is there (the live bindings,
`SYSTEM.INI`, the registration and the file rows), not the recorded
choice, so a rerun after a stop finds them. The first originals
(`RDCHPS.*`, `RDCHSMB.INI`, the `[RDCHID]` values) stay saved: a kind
that comes back uses them, and the removal deletes them.

Then the facts are read and the install plan is made again, and the
install goes on as in section 6.1. A step that fails undoes the whole
run, with what it took out. A controller that cannot be given back yet
keeps `RDCHID.VXD`, the I2C bus and its route in the record, result 4;
the next run finishes it.

The interruption rule is record 0011 section 3.5.9's: a stop leaves
Windows starting with a keyboard and a pointer, the same run again
completes the change, a run with no choice goes on from the choice of
the last finished install, and the remover brings the originals back.

### 6.5 The status program

`RDCHMON.EXE` of the folder's kit is placed in the install directory
when `SHA256.TXT` lists it, its bytes match and the device-kind choice
asks for it (record 0011 section 3.5): the status row, or a touch pad,
whose policy agent it is. Leaving the status row out while a touch pad
is chosen keeps it. A kit without the file installs none, and another
product's mouse driver or a VxD-only run adds none.

Setup starts it at logon by the link `RDCHMON.LNK` in the Startup
folder of the Start menu (`CSIDL_STARTUP`, else the `Startup` value of
the same Shell Folders key as section 6.3). The record holds the file
and the link under the component `status`, and both follow the rules of
section 6.3: the record names the link before it is made, a link the
user deleted is not made again, and removal deletes a link that is
unchanged and then the program by the "whose file" rules. A link is
known by its bytes without the times and the size of the program in its
header: Windows writes these anew when it starts a program whose size or
date has changed, as after an update (on Windows 95 the times changed
and nothing else). A link taken for the user's for that reason stayed
behind, and Windows 95 then offered another program in its place at the
next start. A link in which anything else was changed stays and is
named. The Start menu items of section 6.3 are known in the same way. The Startup folder itself is never removed. Without a Startup folder the
program is placed and named, and the result is 4.

Setup does not start or stop the program. It runs from the next logon;
a running one holds its file, so an upgrade or a removal finishes that
file at the restart as any file in use (section 6.2). Every string this
adds is Draft.

## 7. The post-install hash check

After each device install job and at `/verify`, Setup reads back what
Windows installed and compares it with the kit:

- each owned file in its destination: SHA-256 equal to the kit's;
- each owned device node: `DevLoader` (and `NTMPDriver` for the WDM
  rows) as the INF writes them, the driver key present, and once Setup
  has read back what an install applied, the same class key, `InfPath`
  and `InfSection`;
- the staged INFs: equal to the kit's;
- after the install, each file Setup kept rather than placed for a
  selected component (section 6.1): still the bytes it decided to use.

After the install a staged copy that matches waits for its rename. At
`/verify` the destination itself must read back as the package's: a
staged copy still there means the rename has not run, the object stays
pending ("Still to be replaced at the next start: ", Draft), the
check stays for the next start, the phase stays `restart` and the
result is 4; a rename that ran clears `Pending` and `LiveSha256`. A
device row with no readback yet (section 6.2) gets it when the device
reads back bound as its INF writes it. A record that cannot be written
at `/verify` gives 2, on the done and on the pending path.

A mismatch after an install job fails that step (section 6.1 last
paragraph). A mismatch at `/verify` returns 2 and names the objects and
two ways on: run Setup again to repair, or remove with `/uninstall`.
With `Unresolved=1` the check of the objects is not the whole answer: a
selected component is not usable yet, so `/verify` says "A selected
component is not installed yet. Run Setup again to finish it, or clear
it there." (Draft), keeps the phase `pending` and gives 4. A deselected
component whose device could not be handed back is open in the same way:
its rows stay in the record, and the next run that is not VxD-only takes
them out. A VxD-only run settles neither: it says the same and gives 4.
A staged copy with no queue line (a run stopped between the two) is named
"Not finished; run Setup again: " (Draft), result 2: no start would put
it in place.
`/verify` runs automatically on the first start after a restart that
Setup asked for, through a value under `Run` that Setup writes in step 9 and
the check removes. The value adds `/nopause`, and a check that finds all well
(result 0) then shows no window. `/verify` neither selects nor plans: it keeps the
recorded components and plan, and only the phase and the objects
change.

**The check of a start runs once in a start.** Release 0.0.1.0 used `RunOnce`.
Windows 95, 95 OSR2, 98, 98 SE and Me work through `RunOnce` again and again
until it is empty, and only then show the desktop: a value the check wrote back
for the next start ran at once (read in the emulator, with a probe on the five
and with 0.0.1.0 on 98 SE and Me). Without a pointer the second check came in the same
start and gave the device back; with a rename still waiting after a logoff the
window came back after each OK and no desktop came, until Windows was restarted.
They go through `Run` once at each logon, after `RunOnce`. So:

- The value stands under `Run`. A check that wants another start leaves it
  there, one that has finished deletes it, after a wait of five seconds: Windows
  can still be going through the values by number, and one that goes meanwhile
  makes it pass over the next program.
- A check that finds the mark of this start (section 6.1) does nothing, says
  nothing and leaves the value: Setup or another check has run in it, and only a
  logoff lies between. Where the mark cannot be made no check runs either, as
  the next one could not know the start.
- A file still to be replaced, or a USB device that Windows waits to start, is
  looked at in two starts at most (`Checked=1` after the first). Then the value
  goes in any case. The two checks without a pointer below count by themselves,
  and a hand-back that fails at the second is tried once more at the third.
  Only a helper job that does not end leaves the value for longer: what that job
  did is not known.
- A check that finds no installation, settings it cannot read (it looks twice)
  or another Windows says so once and deletes the value. One that finds another Setup at
  work leaves it to the next start.
- Safe Mode goes through neither key (98 SE read for `RunOnce`). The value
  stays, and the check runs at the next ordinary start as if it were the first;
  a mark set in Safe Mode is gone by then.
- An installation that asks for the restart, and a removal, delete the value
  0.0.1.0 left under `RunOnce`.

When all of that is well, or only a USB device is still owed to the next start,
`/verify` also asks the running `RDCHID.VXD` for the
devices it serves (as section 6.3 does). A PS/2 device that did not answer the
driver is not among them, and a driver that does not run gives no list. A device
that answers but gives no interrupt leaves the list only once it has sent
something the driver did not get by interrupt: left alone until the check ends,
it passes, and nothing is said. Windows has no pointer then, as Windows' own mouse driver no
longer has the device. The driver can start late, so the check waits up to 15
seconds for a pointer. Without one the user is told, with the way out
(`S9X_TEXT_NO_POINTER`; its sentence about what happens if the restart does not help follows the test below that decides the hand-back), and the result is 4. The install stays, and the
check is registered once more (`Unserved=1` in the record), where the
PS/2 pointer is all that uses the mouse driver. Nothing is said when the driver serves any pointer,
when a mouse of Windows is present without a problem, or when no present PS/2
device is Setup's. A computer whose BIOS names a PS/2 mouse port with nothing on
it gets the wait and the window once, and so does one whose driver starts later
still, where the restart the text names first is all it takes.

Where something else installed uses Setup's mouse driver too (a touch
screen, a pad on a bus, a USB device), nothing is handed back and the check
does not come again. A check run by hand does not count. Otherwise the second check in a row without a pointer hands the PS/2 device back by
itself: the pointing parts `retire` (the PS/2 binding from its saved
originals, `mouse.drv` and the wheel helper's `WIN.INI` entry), as for a
kind that is cleared; `RDCHID.VXD` and the other devices stay, the choice by
kind is not changed, and the user is told to restart
(`S9X_TEXT_HANDED_BACK`). A later run of Setup installs the parts again.
One check is never enough, because a device can be late: after a cold start
a pad that did not answer in time loses nothing when the check at the next
start finds it. No check runs after a resume. A device that is late at both
checks gets Windows' own driver, a working pointer without our features,
until Setup is run again.

Known limit: the interrupt is not tried without the device. A device that
answers and gives no interrupt still passes a check that ends before anyone
touched it. A test byte from the controller (command D3h) was rejected: a
controller that takes the command and raises no interrupt for it would cost a
working pad its pointer, and Windows' own driver needs the same interrupt.

## 8. Removal

`RDCHID\SETUP.EXE /uninstall`, also from Add/Remove Programs. Order:
USB rows, then the planner's uninstall plan, then the I2C bus row (record
0019 section 4: the bus goes after the client in `RDCHID.VXD` that uses
it, and stays while that is held), then the application files and the
Add/Remove entry, then the install directory (deferred through
`WININIT.INI` for the running copy).
Before `RDCHID.VXD` and its registration go, the live devices are read
once more: one that is bound to it and is not Setup's to restore (another
program or the user gave it the driver, or a class key it shares) is
named with "Still used by a device; change its driver in Device Manager,
then remove again: " (Draft), and the driver, the record and the remover
stay, result 4.
After the PS/2 and SMBus restores and that check, the INF and PNF files that the
device installer wrote in `INF\OTHER` (recorded as kind `inf`, each
with its own hash, section 6.2) are removed, each only while its bytes
are the ones recorded; those of the I2C bus files go with their own row,
after the check of the platform's Setup record. After the pointing restores and before the pointing
files, Setup's Start menu items that are unchanged (6.5) are deleted
(changed ones are named and kept), then `RDCHCF32.EXE` goes by the
"whose file" rules, and the status program and its Startup item as
section 6.5 says; the group folder is removed at the very end when
it is empty.

- A file is removed only when the record says Setup placed it and its
  live hash is still the one recorded. A file whose first original
  Setup saved gets that original back. Any other file stays and is
  named.
- A device node is handed back only while its live binding is still the
  one Setup installed: the loaders the installed INF writes, and the
  class key, `InfPath` and `InfSection` read back after the install
  (section 6.2). It goes back with the saved prior INF and section
  through the helper's install job when that INF is still in the INF
  directory, otherwise by the helper's remove job so that Windows
  detects it again at the next start. When that INF is there but the
  install job fails, the device keeps Setup's binding, row and files for
  the next removal, result 2. An unplugged device goes by the remove
  job, so a removal does not wait for every device ever used: Windows
  detects it anew when it is back, with Setup's INF gone by then. An
  SMBus controller that is no longer there keeps no binding for the same
  reason. When
  Setup's INF is gone and the class key names another one, the device is
  out of Setup's hands (a removal that stopped before its record). A changed binding stays and is
  named. A row with `Pending=job` (section 6.2) is handed back when its
  loaders and class key name its INF, the readback taken from the live
  keys. When the installed INF cannot be read, or a Have Disk row or a
  row of an older record was never read back, ownership cannot be
  shown: the row stays in the record, pending, with the instruction
  (run `/verify` first), and the result is 4.
- An SMBus controller's node never goes without `DeviceDesc` and `Class`:
  the device installer leaves a node without `Class` out of its list, so that the job
  for the saved driver, Device Manager and the next Setup do not find it
  ([issue 0017](../issues/0017-9x-smbus-pad-not-set-up-again.md)). A removal
  writes both over Setup's, from the saved set, or as Windows writes them for
  a controller without a driver (`PCI System Management Bus`, `Unknown`) where
  the set has none. It takes `Driver` off the node last, so that a removal
  stopped before that is still known as Setup's and is done again; a class
  key such a stop leaves behind goes with the next removal. An install writes
  the two to a present controller without them before its job. "Not present"
  from the helper counts only when the running system's own list does not have
  the device either: a present one goes to Have Disk at an install, and at a
  removal its hand-back has failed.
- The job that binds an SMBus controller's saved driver
  again says `nocm` too (section 6.1), to leave the running controller with
  `RDCHID.VXD` until the restart; no guest has run this job. The PS/2 restore
  runs no device job; it writes the saved registry values. Both owe the
  restart (section 6.1), also when another part of the removal is left to do.
- A helper job that does not end stops the removal as section 6.1 says:
  nothing more is changed or undone and the record is not written.
- Each removal ends settled (removed, restored, or nothing to do, as an
  absent bus file under record 0019 section 4, which is left without a
  write, or a first original already back in place), foreign (someone
  else's bytes now: named, left, and no longer Setup's), or failed
  (still Setup's but not restored): a failed row stays in the record for
  the retry and the removal returns 2.
- Class keys are checked against the live Enum branch, not the
  planning snapshot: the fresh destinations a PS/2 restore needs are
  reserved before anything changes (the instance's own key counts as
  free when no other node names it), and just before each class key
  cleanup and import Setup reads which nodes name it; a key another
  node names now, or an Enum branch that cannot be read, is left whole
  and named. An SMBus node whose `Driver` is no longer the class key the
  plan read is not touched and fails the step.
- An SMBus controller whose row still says a job may have run, and which
  has only a part of what that job writes (Setup's loader without the INF's
  name, that name without the loader, or neither), is one a power cut
  stopped in its first binding. An installation binds it again as one
  without a driver, with the original saved before that job; a removal takes
  the part off and gives that original back.
- An SMBus controller whose saved original is bound by an INF that is
  still there, when the helper does not run: its live binding is left
  as it is, `RDCHID.VXD`, its registration, the backups, the record and
  the remover stay, and the result is 4 with the ways on in the manual
  steps (run `RDCHID\SETUP.EXE /uninstall` again, or Update Driver and
  Have Disk with that INF's folder). A later removal binds it back.
- Before the removal clears such a controller's binding it writes
  `RdcHandBack` into the controller's Enum key, and deletes it once the
  original is seen bound. A later removal binds the saved original to a
  marked controller that shows no binding or a part of that one; one with
  another loader, INF or section, and an unmarked one that is not Setup's,
  are left as they are. The mark is flushed before anything is cleared, and
  goes only once the controller is read again on the original's driver.
- Narrow cases of an SMBus hand-back that stay, each with the user's way
  out:
  - A controller that had no driver before Setup gets no mark: a power
    cut while the removal clears it can leave part of Setup's binding on
    it. Remove the controller in Device Manager and restart.
  - Where Windows refuses to write its disk cache and the power fails
    during the removal, the mark can be lost and a later removal drops the
    saved original. Give the controller its maker's driver with Update
    Driver in Device Manager.
  - A cut while the helper's job writes a binding with no loader saved can
    leave the INF and section alone, which count as done. Update Driver
    with the maker's INF finishes it.
  - Where Windows records the original's binding otherwise than it was
    saved, the removal ends with "Could not restore the SMBus
    controller". Remove the controller in Device Manager, then run the
    removal again.
  - An original's INF replaced in Windows' INF folders after the plan was
    shown is applied as it is then. Update Driver with the right INF.
  - A refusal value of `RDCTOUCH.SYS` that cannot be deleted after a
    failed hand-back can stay in the screen's key. Nothing reads it.
- The settings Setup changed for a kind left out are put back
  (section 5.1). `/purge` and the settings rules of record 0011 (Q100)
  apply to `HKLM\Software\RDC\WinHid`; `Diagnostics` is always removed.
- Removal with steps it could not finish keeps the record, the
  Add/Remove entry and the backups for a retry, and returns 2.
- After a successful removal the `RDCHPS.*` files and their side copies
  go from both the install directory and the system directory, with
  `RDCHPS.SET` and `RDCHSMB.INI`, each settled first so no `.NEW` or
  `.OLD` generation is left to read as a set later; then the record,
  `RDCHID\SAVE` and its files, `RDCHID\PKG` and, once the lock is
  dropped, `RDCHID` itself are removed. The running `SETUP.EXE` goes at
  the restart, and Windows' `[rename]` deletes files only. So a removal
  run from `RDCHID`, as Add/Remove Programs runs it, writes a `RunOnce`
  value `COMMAND.COM /c rd` for the folder; it runs after the restart and
  leaves a folder with anything in it.

A staging copy (`NAME.~XT`, `NAME.~00` to `NAME.~99`) of `RDCHID.VXD`, `RDCMOU.DRV` or `RDCWHL.EXE` that holds no byte, as a power cut can leave one, goes at the end of a removal; one with bytes stays.

Game pads on Windows 95: the joysticks, the controller, then the device,
then the files. A joystick changed since is kept, and Setup's device with it
when the user set up another joystick there.

## 9. The Have Disk fallback

When the helper cannot run, or its install job reports a refusal other
than "not present", Setup leaves the INF staged, keeps the record of the
other steps, and lists the manual steps for that device (Device Manager,
the device, Update Driver or Change Driver, Have Disk, the install
directory's `PKG` folder) in the plan output and the log, with result 4.
Setup never starts the wizard itself and never asks the user to browse.
`/verify` after the manual install runs the same hash check.

## 10. Dependencies

- rdc-platform-drivers: the client-free `PLAT.VXD` and a `PLATDEV.INF`
  that copies only `PLAT.VXD`, as the tree at `src/platform.commit` has
  them. PLAT serves an I2C controller without `WIN4G.VXD`, which this
  package does not carry, unless the firmware put a needed address above
  4 GiB; such a computer gets no I2C touch pad. `build9x.cmd` copies the
  two files from the
  pinned tree (`PLATDEV.INF` from its source, `PLAT.VXD` from its
  build) to the build output's `platform/9x`, where those rows read
  them.
- rdc-winwdm: the WDMKIT registration, `WINWDM.386` where it says,
  and the version in its Add/Remove entry
  field (record 0011 section 8 release gate).

## 11. Tests

Host (Open Watcom, run by `src/vxd/test/test.cmd`):

- The engine against a fake system (registry, `HKEY_DYN_DATA`, files,
  INIs, helper results): each component row detected and not detected;
  each line of the "whose file" table on install and removal; a newer
  live file kept; the platform Setup record honoured; a kit file
  missing or failing its hash; the wrong folder; the lock held; a
  failed device install undone; a file in use deferred through
  `WININIT.INI`; the post-install check with each kind of mismatch; the
  Have Disk fallback; removal of a changed binding refused; a retry after
  a part-failed removal. Altered copies show that the hash check, the
  ownership check and the newer-version check are each needed.
- Interruptions (the fake system stops every change after a chosen one,
  as a power cut does, and leaves half of the bytes of the stopping
  write or copy, wherever it goes): a stop at each change of a full install, of a USB
  device install, of a PS/2 install on a shared class key, of a USB
  handback, of a removal of a deferred upgrade and of one that brings a
  first original back, of an upgrade of all three pointing files, of a
  save of `WININIT.INI` and of a legacy `RDCHPS.*` rewrite. After each,
  Windows starts with the old or the new driver set whole (each loader,
  mouse driver and startup entry names a file that is there), and Setup
  again and the remover complete and bring the originals back. Also each
  interrupted state of a record and set publication, and a helper job
  that does not end at the probe, the static install, a device install
  and a handback.
- The choice by device kind: the rows and their states, the record of the
  choice, every change among six selections with the parts it must leave
  and take out, the two settings, the locked program, a waiting and a
  held route, the dialog's clicks, every row cleared, `/purge`; and a
  stop at each change of a kind change both ways, with the rerun, a run
  with no choice and the remover after it.
- The helper's pure part (`di_core`), as rdc-usb-windows tests it, plus
  the `section` job with and without `FLAGS nocopy`, and the seven
  editions.
- Which device jobs carry `nocm`: the PS/2 and SMBus binds of an install and
  the SMBus restore of a removal, on both folders.
- Imports: `SETUP.EXE` against the Windows 95 retail export lists of
  `KERNEL32`, `USER32`, `ADVAPI32` and `VERSION`, with `runtime` rows
  in `s9x-imports.allow` for the OLE32 and SHELL32 names of section 6.3
  (Windows 95 retail export tables) and a failure for any import from
  either module. `KERNEL32`'s GetShortPathNameA is a `runtime` row too:
  NT 3.1 does not export it, and Setup has to start there to refuse NT by
  its own message (section 3.2). `RDCHDI.EXE` against
  the Win16 `SETUPX`, `KERNEL` and `USER` exports, as rdc-usb-windows
  checks its helper.

Guest (one batch, emulator readings): install and removal on Windows 95
retail, 95 OSR2, 98 SE and Me with the PS/2 pad, reading the bindings,
files and hashes, the record, the restart and the restored state; the
USB and I2C rows where the rigs have the device models. For the choice:
a picture of the dialog at 640x480, one run without `/yes`, and touch
pads and mice taken out and put back.
