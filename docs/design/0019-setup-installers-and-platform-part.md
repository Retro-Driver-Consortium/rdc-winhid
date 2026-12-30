<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0019: Setup installers: detect and preselect, the NSIS front end, and the I2C bus driver

Status: Proposed

This record is the "S winhid" slice of record 0018 (section 9, row S) and
the installer decisions of its section 3.5. It amends record 0011 sections
3, 5, 6 and 7 for the Setup front end and the older platform input driver
refusal in section 4. Record 0011 and the NT Setup core (0011 section 7.6)
govern the remaining plans, refusals, saved originals, restore rules and
result codes. "Platform" is rdc-platform-drivers. "Platform Setup" is its
Setup (platform record 0008).

## 1. What this record decides

1. Every winhid installer detects the hardware it supports, preselects those
   components, and lets the user select more (section 2).
2. The installer technology per system: an NSIS front end for Windows 95 to
   Windows 7, x86 and x64; small native installers for DOS, Windows 1.x to 3.x
   and NT 3.1 and 3.5 (section 3).
3. How winhid Setup installs, updates and removes the I2C bus driver itself
   (section 4).
4. Removing the operating system upper bounds in the NT Setup core (section
   5).
5. Slices, tests and the requests to other lanes (sections 6 to 8).

## 2. Detect, preselect, select more

Every installer builds one component list from the facts it already reads
(record 0011 section 7.6 facts on NT, the 9x facts of section 6, the DOS
scan of record 0010): PS/2 pointer and keyboard, SMBus pad, I2C HID device,
USB HID device, serial touch, plus the status and calibration programs.

- A component whose hardware is present and supported is preselected and
  marked "detected". A component whose hardware is absent is listed
  unselected, with the reason "not detected". The user may select any
  component the system can take. A selection without detected hardware is
  allowed; it installs the driver and says that no device was found.
- The I2C component carries the I2C bus driver (section 4). It is
  preselected when an I2C HID device is present on the systems that can see
  one before the bus driver runs (section 4, Detection); elsewhere it is
  listed unticked. A manual selection installs the bus driver too.
- The same list, with the same preselection, is what `/list` prints and what
  an unattended run applies when no component switch is given. Component
  switches (`/I2C`, `/NOI2C` and the others of record 0011 section 3.1)
  override the preselection; omitted choices on upgrade keep the recorded
  ones.
- On NT 3.1 to 4.0 the serial touch component is never preselected:
  Setup does not probe ports, and the component needs an explicit COM
  choice (record 0011 section 7.6.9); an upgrade keeps an installed
  serial selection and its port. The hosted USB touch component is
  listed with its prerequisite state, from the one test of record 0011
  section 7.6.9 (the rdc-winwdm host, its start order and HIDCLASS.SYS).
  While the host starts too late it is not offered, and Setup says that
  it needs rdc-winwdm 1.7 or later with its early start on (Draft) when it finds the panel among
  the host's device records. Otherwise it is listed unticked unless an
  upgrade keeps it recorded: those records cover only devices the host
  has already started. A selection with a missing prerequisite is
  refused with the prerequisite text, and the other selected components
  go ahead.
- Detection only preselects. Safety refusals (section 4, record 0011 and
  the pairing rules of record 0017) apply to manual selections too.

## 3. Installer technology

| System | Installer | Notes |
|---|---|---|
| Windows 95, 98, Me; Windows 2000 to Windows 7, x86 and x64 | NSIS front end (the NSIS 3.11 ANSI build of rdc-winwdm) plus the native engine | Section 3.1 |
| NT 3.51 and NT 4.0 | NSIS front end if the stub qualifies on that system, else the native installer | Guest leg of section 7 decides, per system |
| NT 3.1, 3.5 | Native installer (the NT Setup core) with its own console and window | Unchanged; adds the section 2 list |
| DOS, Windows 1.x to 3.x | `RDCHINST.EXE`, `RDCHUNIN.EXE`, `SETUP.EXE` of `win1-3/` | Unchanged; adds the section 2 list on a text screen and the bus driver (section 4) |

A system whose stub leg fails keeps the native installer.

### 3.1 The NSIS front end

- One `SETUP.EXE` per Windows folder, as record 0011 decision 26 says: it is
  the NSIS front end. It carries the engine of that folder (`RDCHSET.EXE`,
  the NT Setup core or the 9x Setup, built as before) and the
  bus driver files for that folder (section 4).
- The front end owns only the dialogs: welcome, the component list of
  section 2, plan and consent, progress, result, restart question. It
  contains no install logic. It first runs the engine with `/list /machine`
  and shows the detected defaults. Once the user chooses components, the
  front end runs `/list /machine` again with the selected component switches.
  It shows that plan, including any refusals and ownership changes, and asks
  for confirmation and any separate ownership consent required by Q89.
  After confirmation it sends the same switches and the selected plan's
  `/plan:<hex>` digest to the engine. Any Q89 consent is a separate decision
  bound to that digest. The digest identifies the selected apply plan using
  the request for apply, so the read-only preview mode does not itself alter
  the digest. The engine refuses with "the system changed; review again" if
  its fresh plan differs. General `/yes` can confirm the plan where permitted,
  and cannot supply Q89 consent. Changing a selection after preview requires
  a fresh preview and confirmation.
- Engine results use the result codes of record 0011 section 3.2; the front
  end shows them and passes the code through as its own exit code, so
  scripted runs (`SETUP.EXE /unattended`) behave as before. Unattended and
  `/list` runs show no dialog.
- Restart is asked only through the engine's restart question; the front end
  never restarts on its own.
- The Add/Remove entry and the installed removal copy are written by the
  engine, not the NSIS uninstaller stub; the installed removal command is
  the engine's `/uninstall`, which also removes the bus driver
  (section 4). No desktop shortcuts.
- `/list /machine` is the one machine-readable output: one line per
  component with its id, detected flag, availability and the refusal reason
  if any. It includes the selected plan and any consent it requires, followed
  by `PLAN digest=`. It writes no files and takes no lock, like `/list`.
- The NSIS script, the stub and its provenance and licence notices are
  added to `NOTICE.md` and `docs/legal-provenance.md`; the stub build is the
  rdc-winwdm NSIS 3.11 ANSI build, not rebuilt here.

## 4. The I2C bus driver

winhid Setup installs, updates and removes the I2C bus driver itself, from its own package. It calls no other installer. The files come unchanged from the pinned rdc-platform-drivers build:

| System | Files |
|---|---|
| DOS, Windows 1.x to 3.x | PLATDRV.SYS, PLATCORE.BIN; PLAT.386 on 3.x enhanced mode |
| Windows 95, 98, Me | PLAT.VXD, PLATDEV.INF |
| Windows NT 3.1 to 4.0 | plati2c.sys as a system start service in group Base |
| Windows 2000 to 7, x86 and x64 | plati2c.sys, PLATI2C.INF and its catalog |

**When.** The bus driver belongs to the I2C component and follows its selection (section 2). PS/2, SMBus, serial and USB components never install it.

**Detection.** On Windows 2000 and later, and on Windows 98 and Me with ACPI, the I2C component is preselected when a device node with PNP0C50 or ACPI0C50 is present. On Windows 95, Windows NT 3.1 to 4.0, and DOS and Windows 1.x to 3.x, no such node exists before the bus driver runs. There Setup lists the I2C component unticked, with the line "I2C controller found" when a controller of the supported list is present. The user ticks it to install. The wording of that line is a draft.

**Windows NT 3.1 to 4.0.** Setup can look for neither the device nor the controller there. The plan window always has one check box for the I2C drivers: not ticked on a first installation, ticked when Setup installed them. A click plans again. Clearing it on an installed system removes them. `/I2C` and `/NOI2C` preset the box and serve unattended runs; an upgrade keeps the recorded choice. The check box changes the same selected component that the choice by device kind (record 0011, section 3.5) will set, and gives way to its rows. The nt3-4 Setup writes `plati2c.sys` first, then registers the service (Type 1, Start 1, ErrorControl 1, group Base) disabled, and enables it just before RDCHIDI. One restart starts both. The removal disables RDCHIDI, then the bus driver, restarts, and deletes services and files in that order. Setup writes no Parameters: the driver's own defaults are those of PLATI2C.REG except BootWaitMs, which adds up to 1.5 s to the start of Windows. A bus driver file that is already there is never replaced: when the package differs, that upgrade refuses the I2C component, which stays as it was, and a removal and a new installation bring the new file. On NT 3.1 Setup writes DisableKeyboard 1 for RDCHIDI, because a second keyboard port beside the PS/2 keyboard is not read there, so an I2C keyboard is not served.

**Order.** The bus driver is written before winhid's I2C driver and removed after it, in one plan with one journal and one restart. A bus planned in the same run satisfies the bus requirement. After the restart Setup verifies the bus and the I2C driver together.

**Whose file.** Setup compares the live file with its own install record.

| Live file | Install | Removal |
|---|---|---|
| Absent | Install, record the absence | Nothing |
| Hash as winhid recorded it | Replace if the package differs and is not older | Restore the recorded state |
| Same bytes as the package, not recorded | Use it, do not claim it | Leave it |
| Anything else | Leave it. Use it if its version and capabilities suffice; otherwise refuse the I2C component only | Leave it |

A newer version is never replaced. The checks are repeated under the Setup lock just before each write.

**Platform Setup.** A Setup of rdc-platform-drivers may be released later. If its record exists, winhid Setup neither changes nor removes the bus files. The record is any subkey of HKLM\Software\RDC\Platform\Setup on Windows 95 and later and on Windows NT, and PLATI2C.INI in the root of the boot drive on DOS and Windows 1.x to 3.x. winhid never writes either.

**Record on DOS and 3.x.** RDCHOWN.INI in the root of the boot drive has one section per installed file with Owner=rdchid, Path, Version and Sha256. Paths are relative to that root. A file that cannot be read by these rules means that no file is claimed.

**Older platform input drivers.** platps2, platsmb, plathidi, platnt, PLATMOU.DRV, PLATMO12.DRV and platform builds that still handle input were never released. If one is installed, including a disabled installation, Setup changes nothing for the affected component and asks the user to remove it first. This supersedes Q89 of record 0011 for older platform input drivers only. Qualified takeover in every other case still requires separate interactive consent under Q89. Existing recovery and recorded handback follow record 0011. No released kit ever wrote OldPlatOptions, so there is no Options handback to keep.

The 9x planner follows this rule. A PLATMOU.DRV mouse slot, a platform
file version below PLAT_FIRST_REDUCED_FILE_VERSION, or a PS/2 mouse or SMBus
controller bound to PLAT.VXD produces an empty plan and the message
"Remove the older platform input drivers first." The DOS and Windows
1.x to 3.x installer alignment is owed in slice D. That
installer has not been built for this change.

**Legacy NT, RDCHIDI.** On legacy NT, WinHID's RDCHIDI registration and activation checks follow
the legacy HID over I2C rules in record 0011. The takeover and stand-down code
of that record is held and not offered; the rules below stay for it and for ordinary
install and update. These include checking SCM
configuration and live state at staging during ordinary install and after
takeover stand-down and checking the attributed root, exact disabled
Start and absence of other typed registration at first image placement
and its inverse. WinHID checks the exact image, typed registration and
root cleanliness before forward and inverse activation. On the original
boot after an uncheckpointed inverse activation, WinHID rechecks the
restored image, registration including Start, root tag, root cleanliness
and platform release before authorizing restart. A durable forward or
inverse activation checkpoint requires those checks again before WinHID
offers restart on the original boot. A foreign root value is preserved
with the journal open when it holds inverse activation or restart.
On a newer boot, WinHID requires a zero SCM load-order tag to verify
RDCHIDI activation. A nonzero SCM tag on the restored boot keeps the
recovery journal open and preserves the foreign Tag value. The legacy exact
host run checks that omitting the SCM tag check fails both the restart-port
conflict assertion and the APPLY journal-retention assertion.
WinHID also resumes its recorded
retirement after handback. Before pending image retirement it checks that
the typed registration is still absent and the root is absent or attributed.
Once the owned values and image have been retired, continuation preserves
foreign additions to the retained service root while closing its journal.

## 5. Newer Windows is never blocked

The maintainers decided that Setup does not refuse to install because Windows is newer than 7. The `SETUP.EXE` of the top folder starts `nt-x86` or `nt-x64` on every later NT version. Windows 8 and later stay outside what the release supports.

On Windows 8, 8.1, 10 and 11 these rules are meant to keep a keyboard and a pointer. They do not guarantee it: a driver that fails only at a later start is not seen, and the PS/2 driver holds the keyboard off while it probes the mouse, when keys beyond the keyboard's own buffer can be lost (issue 0009).

- The PS/2 mouse or touch pad is offered, unticked in the window. Only its own node takes the driver; the PS/2 keyboard's node keeps Windows'. A start that fails during the installation, a blocked driver (problem 48) included, gives the device back. Test Mode switched off later stops the mouse; in the one reading (Windows 10 x64) the keyboard worked and a removal repaired it: accepted.
- Setup installs and updates no SMBus or I2C driver, on which the computer's own keyboard can rest: a driver Windows refuses at a later start has no way back yet. One already there from before an upgrade of Windows stays as it is, its row says that it is installed already, and removal gives it back. A compatibility mode does not lift this: Setup asks `RtlGetVersion`.
- After an upgrade or a large update of Windows, a PS/2 driver that stayed is found as installed and the run changes nothing. A mouse that was set back to Windows' driver is shown as installed already, ticked, and the run installs the driver again.
- Right after a bind, every problem code counts as "did not start" but those that ask for a restart (14, 21, 38). A device node that cannot be read is not said to have started and loses nothing for that alone: the run asks for a restart. `/restore` and the status program take only problems 10, 31, 37, 39, 48 and 52, and the status program does not see a failed `RDCPS2` filter: a failure first at a later start stays a limit.
- A rebind of a recorded mouse that fails puts back the driver that was there directly before the run, not the older one of the record. Where the maker's driver is there to install but does not go in, and Windows chooses another, the record stays, names that choice and Setup says so; a later removal tries again, or finishes once another driver of the maker is on the device. Where the maker's INF is gone, or offers no driver for the device, the removal finishes with Windows' driver, as before.
- A recorded entry that holds a maker's driver or a filter is never written anew by a later install: the removal gives back that first one. A lookup that fails leaves it unknown whether the maker's driver can still be installed, and the record stays.
- A recorded game pad on a composite device is not bound again; the removal gives it back.
- A policy value that cannot be read refuses nothing, and the log says that it was not read.
- A driver is installed only where Windows would load it. Secure Boot (`Control\SecureBoot\State`, `UEFISecureBootEnabled`) refuses a driver Microsoft did not sign, on x86 and x64. On 64-bit Windows, Setup also refuses while memory integrity is switched on (`Control\DeviceGuard\Scenarios\HypervisorEnforcedCodeIntegrity`, `Enabled`): no guest has shown these images to load under it. Their `INIT` section is writable and executable, which by Microsoft's compatibility page Windows 10 tolerates by removing the write permission; the refusal goes if a guest shows the drivers loading. It is doubtful for that reason. A guest reading of Driver Verifier's code integrity check on `RDCPS2.SYS` (Windows 10 x64) stopped Windows at the next start with `DRIVER_VERIFIER_DETECTED_VIOLATION`; that shows the image does not meet Microsoft's compatibility rules, not that loading is refused. A value that cannot be read refuses nothing. 64-bit Windows also needs Test Mode, as Vista and 7 do. Removal asks none of this.
- USB touch screens and pens stay with Windows: the `6.2` sections of `RDCTOUCH.INF` name no model, so there is no box for them and `/USB` takes none, and the untried touch panels are not offered.
- The ELAN I2C tick row is not offered: no I2C controller can be chosen.
- On an ARM64 processor no driver of the package loads. The top `SETUP.EXE` and the NT Setup ask `IsWow64Process2`, since the other calls show an x86 or x64 view, and refuse.

A driver that loads and then does not start is handled only as on earlier Windows: a touch screen, touch pad or game pad goes back to Windows' driver.

On 64-bit Vista and later, a plan that installs a driver says that Test Mode must stay on, on the plan page and again on the last page after a successful run, or after one that failed part way and left one of the drivers installed.

The status program's check for a USB driver that did not start runs on Windows 8 and later too.

A game pad driver is not put on a composite device, whose VID and PID name all its functions.

The NT Setup core has no upper Windows version. A system that reports a version above 6.1 uses the Windows 7 route of the INF port. Setup prints the notice "RDC WinHID is not tested much on this version of Windows. If a device stops working, remove RDC WinHID." once, on the plan page, and the log records it.

The manifest names no `supportedOS` entries, so Windows 8.1, 10 and 11 report version 6.2 to `GetVersion`. Setup treats any reported version above 6.1 as newer, and reads the real version through `RtlGetVersion` (run-time resolved, listed in `runtime-names.txt`) for the notice and the log, and for the rules of Windows 8 and later where the reported version is lower, as in a compatibility mode.

The x86 and x64 version-match and INF route fixtures cover 6.2, 6.3,
10.0 build 19045, 10.0 build 26100 and an invented 11.0; the routes for
6.0 and 6.1 do not change. The x86 entry fixture checks the plan page and
log, including reported 6.2 and 6.3 and native builds 19045 and 26100.
The engine fixture installs and removes on 6.2, 6.3 and 10.0, x86 and
x64: the PS/2 mouse and a USB touch pad are served, SMBus and I2C stay, and
nothing is changed under Secure Boot, memory integrity or, on x64, without
Test Mode. The launcher test covers the same versions and ARM64.
The shipping x64 entries remain unqualified in `setupreal.c`. The simulated
x64 launcher exercises preview forwarding only.

## 6. Slices and order

| Slice | Content |
|---|---|
| A | Section 5, and this record. |
| B | NT 3.1 to 4.0: the plati2c row and the planned-bus check, then the NT 4.0 leg. |
| C | Windows 2000 to 7 x86 and x64: the evidence adapter, winhid's package rows, PLATI2C.INF, then the x64 launcher and worker. |
| D | DOS and Windows 1.x to 3.x installer; waits for the I2C module and the 3.x driver. |
| E | Windows 95, 98, Me adapter; waits for the client-free PLAT.VXD. |
| F | Component list with detection, `/list` and `/list /machine`, in each engine. |
| G | NSIS front end, release layout rows for the bus files, notices, user pages. |
| H | Guest legs of section 7 and the Setup guest-leg stager. |

B, C, D and E run side by side after A. F needs its engine; G needs C, E and F.

## 7. Tests

- Host: the section 5 fixtures; the component list fixtures cover every detected and undetected combination, a manual selection without hardware, `/list /machine` equal to the unattended default, and refusal when a default digest is presented for a changed selection. The selected preview fixture confirms the new plan before applying its switches and digest. The bus driver rows get fixtures for each line of the "whose file" table, a refusal while an older platform input driver is installed, a qualified takeover that still needs Q89 consent, and the platform Setup record check on update and removal. Mutation checks reject a replacement of a foreign or newer file and a removal of an unrecorded file.
- Guest legs (only where host tests cannot show the behaviour): the NSIS stub starting and returning exit codes on Windows 95, NT 4.0 and one of Windows 98 SE, XP and 7; one I2C install and removal through the front end; a run on a Windows 10 or 11 guest showing the notice and no refusal.

## 8. Open points

- The shipping x64 Setup entries stay unqualified in `setupreal.c` pending
  qualification.

- The client-free PLAT.VXD (version 0.3.0.0 image) must be built and pinned before slice E. The platform's `plati2c.sys` needs a CatalogFile line and catalogs for x86 and x64.
- Owed readings: the description of the linked `MOUSE` module in `WIN100.BIN` and `WIN200.BIN` after the platform's link (9.2).

## 9. Where the pointer files ship

### 9.1 One folder for the pointer files

`RDCMOU.DRV`, `RDCMO12.DRV` and `RDCWHL.EXE` ship in `win1-3/` only. This
amends record 0011 (section 4 layout table and its item 2 of the Windows 1.x
and 2.x route), which put them in `dos/`, and agrees with record 0018 section
6.2. `dos/` holds the DOS resident, the I2C module, the DOS installers and
the OEM mouse-selection files. `RDCHINST.EXE` reads the three files from the
sibling `win1-3/` of the same fully extracted kit (record 0011 section 3
already requires it); it refuses with a plain message if the sibling folder or
a file is missing or fails its hash.

The kit root `SHA256.TXT` lists every shipped file, one per line: lowercase hex, two spaces, the `/`-separated path
relative to the kit root, CRLF. Comparisons of paths are case-insensitive on
8.3 media.

### 9.2 File identity

Each of the three is a New Executable image with module name `RDCMOU`,
`RDCMO12` or `RDCWHL`. The only version is the four-part `a.b.c.d` at the end
of the module description (the first nonresident-name entry), which must read
exactly `RDC WinHID mouse driver a.b.c.d` for the two drivers and
`RDC WinHID wheel helper a.b.c.d` for the helper, and is compared field by
field as numbers. A description that does not match is foreign. The NE header
has no file-version field, and its expected-Windows-version word is identity,
not version, so neither is used. Neither Setup replaces a copy that is not
older than its own.

For 1.x and 2.x the platform's link of `RDCMO12.DRV` into `WIN100.BIN` or
`WIN200.BIN` must keep the module's description unchanged. If the retail link
format drops it, the link is identified by the SHA-256 of the linked module
image, recorded as an optional `LinkSha256=` key in the `[RDCMO12]` section of `RDCHOWN.INI`
(owed reading, section 8).
