# 0011: install and use: how a user installs, uses, upgrades and removes rdc-winhid on each system

Status: Draft with decisions recorded in section 15

This record plans per-system Setup, settings, diagnostics, calibration, upgrade and removal. It covers roadmap tasks 5.2, 5.7, 5.8 and 8.7 and the Setup parts of 3.4 and 8.2. New user-visible wording and names are Draft. Citations: `usbwin:<path>` is the read-only USBWIN 1.3 reference tree, `usbw:<path>` is rdc-usb-windows at release 0.1.9.0, "record NNNN" is a record of this repository (record 0010 is on branch `wt/winhid-dos` and is cited for its Q27 to Q42 and its section 5).

## 1. What this record decides

1. The common Setup rules for every system (section 3) and the release zip (section 4).
2. For each system family, in the order of the release folders: DOS and Windows 1.x to 3.x (section 5), Windows 95, 98 and Me (section 6), Windows NT 3.1 to 4.0 and 2000 to 7 x86 and x64 (section 7): what the user runs, the checks and refusals, what is changed and its saved original, restart needs, settings, diagnostics, upgrade, uninstall with exact restore, unattended use, and the user document. The three NT folders share the NT Setup core in section 7.6.
3. USB (WDM) devices: how Setup treats rdc-winwdm on Windows 95 and NT 3.1 to 4.0 (section 8).
4. Moving from rdc-platform-drivers' input drivers (section 9) and coexistence with rdc-usb-dos and rdc-usb-windows (section 10).
5. The calibration program on every system and the status (tray) program with its state icon (section 11).
6. How this compares with USBWIN 1.3 and with how rdc-usb-windows installs (section 12), the user documents (section 13), the roadmap tasks and tests (section 14), and the questions (section 15).

## 2. Scope, decisions applied and sources

Applied as decided by the maintainers; none is reopened here:

- Release folders (task 8.7): `dos/` (the DOS driver and Windows 1.x to 3.x real and standard mode), `win1-3/` (Windows 3.x enhanced mode), `95/`, `98-me/`, `nt3-4/`, `nt-x86/`, `nt-x64/`, `tools/` (`RDCHCF32.EXE`), and at the root `readme.txt`, `SETTINGS.TXT`, `LICENSE` and `SHA256.TXT`. One `SETUP.EXE` for each Windows level (decision 26 of record 0001), 95 apart from 98 and Me. `dos/` and `win1-3/` ship once their code does.
- No desktop shortcuts; Start menu items, and a Program Manager group on Windows 3.x and NT 3.x. The settings client is the standalone "RDC WinHID Settings" with a Control Panel applet that opens it; there is no Mouse Properties tab.
- Non-USB devices on 95, 98 and Me are served by the winhid VxD; on Windows 3.x enhanced mode by `RDCHID.386`; on NT by the three NT images; on DOS by the DOS resident driver.
- Early Windows uses the documented OEM mouse selection and restore on Windows 1.x and 2.x; Windows 3.0 is checked separately; Windows/386 2.x enhanced mode is unsupported. No binary is patched. Q81 records the I5 exception for qualified real-mode support. Keep the original binding where the documented procedure cannot be used.
- An I2C keyboard without a working 8042 D2h injection is DOS-only; Windows real and standard mode refuse it with a recorded refusal.
- DOS and Windows real and standard mode take a serial touch-screen pointer on one explicitly configured COM port.
- Non-USB DOS and Windows 1.x to 3.x work may proceed now; USB for those systems waits for rdc-usb-dos.
- INT 33h belongs to rdc-usb-dos when both DOS drivers are loaded (decision 18); until its interface is settled winhid detects its DOS driver and declines.
- Windows 8 and later are out of scope.

Read for this record: records 0001 (sections 7, 11.6, 12.2, 15.7, 17, 20), 0002, 0006, 0007, 0008, 0009 and 0010; `docs/using/`; `usbwin:MANUAL.md` (3, 3b), `usbwin:MANUAL-NT.md` ("Installation"), `usbwin:src/bin-layout.txt`; `usbw:releases/0.1.9.0` and `usbw:docs/using/` (install, install-unattended, uninstall, upgrade, install-winwdm, older-systems). The cited manuals and INFs establish precedents. The proposed routes ship only after the corresponding section 14 qualification.

## 3. Common Setup conventions

Run the matching folder's SETUP.EXE from the fully extracted zip. It starts that level's installer and passes its result through. The installed copy serves removal on 9x and NT; section 5.1 governs DOS and Win16. Run dos/RDCHINST.EXE from DOS for DOS and Windows 1.x to 3.x real/standard mode and RDCHUNIN.EXE for removal. The win1-3/ SETUP.EXE is the enhanced-mode entry. See record 0001, decision 26, roadmap 5.7, 5.8 and 8.7, and record 0010, sections 4 and 5.

Before changing files, bindings, settings, shortcuts or boot state, check the OS and architecture, access, sources and prerequisites, concurrent Setup, owners, all targets and required originals. Show the plan and get consent before applying it. Recheck ownership at each bind or restore. Save first originals and evidence of absence once per target. For CONFIG.WNU, SYSTEM.WNU and WIN.WNU, record the backup path, ownership and hash in the install record. Verify them before reuse or restore. A .WNU WinHID did not create, including USBWIN 1.3's, is foreign. Leave it in place, save the current original under a separate unused name (Draft .WNH), and record ownership and hash for that copy. Never restore a foreign backup. Keep first originals across upgrades and retries. A failed apply restores what it safely can and reports residual changes and how to resume. An uninstall with unresolved restores keeps the record and its removal entry for retry. If a loaded driver or boot setting needs a restart, say when and why. Restart only after an explicit answer to a restart question. Unattended runs always leave restart to the caller.

The Draft diagnostic log name is RDCHINST.LOG, appended on the Windows system-drive root or the DOS boot-drive root. Record the Setup version, detected system and owners, selected and unavailable components, backup status, actions and outcomes, pending work and exit code using section 3.4. Show its path and distinguish it from the driver log and the uninstall record. For /list use the output route below, without a file log. On apply, use an explicit /log destination when given, otherwise try the system's temp directory if the default fails where that directory is available. Report a log failure and whether a fallback was used. A refusal or cancelled run makes no installation changes. Its diagnostic log may still be written. Section 7.6.1 defines NT log admission and fallback. See usbw:docs/using/install-log.md and record 0006.

### 3.1 Entry, arguments and result (Q91)

| Entry and environment | Arguments and target | Result route |
|---|---|---|
| Running 9x or NT: family SETUP.EXE | Running system only. Interactive by default. /upgrade or /uninstall requires an existing record. /vxdonly selects the reduced 9x plan and excludes USB. Device kinds and programs are chosen under section 3.5 (/ADD: and /DROP:; /usb, /nousb, /i2c and /noi2c are retired there); /dos or /nodos selects or removes the 95/98 main DOS profile. On NT 3.1 to 4.0 (section 7.6.9) and on 95, 98 and Me (record 0033 section 5.4) /serial=COMn[,baud][,controller] (Draft) selects serial touch on that port and /noserial removes it. Omitted choices retain selections on upgrade. Section 3.5.5 governs initial defaults of the device kinds (amending Q83); Q97 governs the DOS profile. /purge applies to removal, including component deselection. | Plan and result in the UI, or the console route below. |
| Running 9x or NT: console SETUP.EXE where built as console, otherwise family RDCHCMD.EXE (Draft) | Same family arguments, plus /list, /yes or /unattended, /nopause and /log <path>. | Filtered stdout and Setup result, including from its worker. START /W is a wait aid where qualified. |
| Running 3.x: win1-3\SETUP.EXE | Interactive enhanced Setup for the running tree and mode, with separate DOS pairing choice. If supplied, /W:dir and /MODE:ENH must match. | GUI plan and result. Scripts enter from real DOS. |
| Real DOS: dos\RDCHINST.EXE or installed RDCHUNIN.EXE | Install accepts destination and /O options last (otherwise retain loader options). Use /W:dir with /MODE:REAL or /MODE:ENH for an explicit tree and mode. Install /NOWIN or either entry's /MODE:DOS selects DOS alone and excludes /W. Removal requires explicit selection and refuses DOS removal while a dependent binding exists. Removal accepts /K and /PURGE. Both accept /Y, /LIST and /NOPAUSE; /VERIFY resumes the early OEM operation in section 3.2. | Filtered stdout and DOS ERRORLEVEL, including any Win16 worker result. |
| Win16 RDCHWIN.EXE (Draft), called by DOS or Win16 Setup | Internal validated operation, canonical tree, mode and options. Verify actual tree and mode before action. | Return plan and result to the parent; DOS waits for Windows exit before printing. |
| x64 RDCH64.EXE (Draft), called by Setup or Settings | Internal native worker. Setup passes the validated operation and options; Settings requests native device operations through the installed worker (section 4). | Return plan and result to the caller. |

Reject unknown, conflicting or inapplicable switches before writes.
Switches are case-insensitive. /list wins over silent apply and /log,
writes no files or records and shows blocked or manual steps.
Silent switches skip installer questions, pauses and restart on a
determinate plan; takeover still needs section 9 consent. Refuse
unattended OS prompts before writes; an unexpected prompt during
apply triggers recovery and returns 2. /nopause skips the final wait.
/log sets the Windows apply log destination.

Omit unavailable unselected offers. For requested but unavailable USB
under Q87(a), keep the request and apply independent work if possible.
If an installed host is missing, preserve its binding and originals;
retry with /upgrade /usb after restoring the prerequisites. With no
record, retry initial Setup. Offer VxD-only interactively if the full
plan is blocked; apply VxD-only unattended only if explicitly selected.
Reconcile pending operations before retrying. On NT, rerun the same
operation to continue a recorded restart boundary. An unattended
continuation awaiting interactive input verification returns 4
(section 7.6.2).

Held until family installer owners qualify argument and result
handoff and write-free preview (5.8): the scripted worker routes.

### 3.2 Target selection and results (Q91)

Discovery inventories accessible trees and eligible modes. Interactive
DOS install without a selector asks which targets to change, even if
only one is found. Under Q80(a) it can select multiple qualified 3.x
trees and modes. DOS preview and unattended apply require /NOWIN or
/MODE:DOS, or one /W:dir with an explicit Windows mode. A tree without
a mode requires an interactive choice; missing scripted mode returns
1. Windows 95 through Me changes run only in the running family Setup.
USBWIN /ALL applies to all discovered trees without questions; WinHID
has no /ALL, and /Y never turns discovery into selection
(usbwin:MANUAL.md, version history for /ALL; sections 3 and 3b for discovery and /W:dir). Unlike usbw, preview writes no
log even when requested.

For an admitted 1.x/2.x selection or restore, /LIST prints the manual
steps and returns 0 without staging them. /Y may complete independent
DOS work and stage the selected OEM operation. The user changes the
binding in public Windows Setup. Return 4 while OEM work is pending,
even with no installation changes. Keep the pending target and
originals in the install record. After the documented selection or
restore and pointer check, rerun the same entry with the same /W and
/MODE:REAL and /VERIFY (Draft) to verify and resume that recorded
operation. Unverified readback leaves it pending. Keep the resident,
files and originals needed by the binding until verified handback.
Held until the DOS installer owner qualifies this resume for the
exact OEM case under record 0010 Q31/Q39, Q81 of this record and 5.8.

| Code | Result |
|---|---|
| 0 | Done, current or successful preview. |
| 1 | Cancelled, invalid syntax or prerequisite refusal before changes. |
| 2 | Apply failed part-way; follow recovery or retry instructions. |
| 3 | Done, restart needed. |
| 4 | Requested work still pending (manual OEM steps, a USB component kept for a missing host, a real-DOS removal still to run, an NT interactive input check still to run), including another owner's pending work, or independent work applied with requested work deferred or a fallback accepted. List what remains. A successful /LIST preview is 0. |
| 5 | Competing input owner blocked the requested plan before changes. |

Report each target's result. Aggregate apply failure first, then a
staged OEM pending state. Requested work that is still unresolved
(a USB component kept for a missing host under Q87(a), a real-DOS
removal still to run, an OEM step, an NT interactive input check)
returns 4 even when nothing else changed. Otherwise, if anything
changed, use 4 for blocked/deferred work or accepted fallback, then 3
for restart, then 0. With no changes and nothing pending, use 5, then
1, then 3, then 0.

Defaults and Draft display names (existing approved labels retain their wording):

- On 9x, application files, installed Setup and its records go under the system drive's RDCHID directory. On NT these go under the running installation's %SystemRoot%\RDCHID. DOS defaults to RDCHID on the boot drive. Driver files and applets go to their system-defined destinations. Keep the same install directory on upgrade. Keep the extracted release available for repair.
- Draft Add/Remove Programs entry: "RDC WinHID <version>", where Windows provides the list (95 through Me and NT 4.0 through 7). Windows 95 to 2000 show the name only, so the name carries the version. An upgrade renames the entry under its existing key, so one entry stays. From Vista it is under Programs and Features. One entry covers the components of the installed family. Draft Start menu group and Program Manager group: "RDC WinHID". Items are "RDC WinHID Settings", "Read Me" (Draft) and "Uninstall RDC WinHID" (Draft). Windows 3.x and NT 3.x use Program Manager. DOS and Windows 1.x/2.x use the command line and the release guide. No desktop shortcuts.
- Open RDC WinHID Settings from the group or by running RDCHCF32.EXE on supported Win32 clients. The Control Panel applet opens the same program on supported builds. DOS and Windows 1.x/2.x use RDCHCFG.EXE from DOS. Windows 3.x uses RDCHCFGW.EXE from Program Manager or its Win16 applet where supported. For early NT use the supported program group entry or command-line test/calibration and documented registry settings until the full settings build for that version is available. See record 0001, sections 11.2, 11.6 and 12.2, and roadmap 5.7.
- Root readme.txt gives folder selection, prerequisite and restart order, shortcuts, repair and removal. Keep it and SETTINGS.TXT readable without Setup and place copies beside installed tools. SETTINGS.TXT gives each key, storage and precedence by family, range, default, meaning and when it takes effect.
- Under Q100(a), keep settings and calibration on uninstall. Offer the Draft "Remove settings" checkbox and /PURGE for exact restore of owned changes (sections 3.3 and 7.1). New auxiliary touch API and serial COM bindings start off. Resolve a COM port or destructive purge explicitly. The command tables govern component defaults.

### 3.3 Upgrade, restore and recovery

Record each shipped default by key, route and release. On upgrade, seed missing keys and replace existing values only when they equal the recorded old default. Preserve user values, values with unknown old defaults and valid calibration. Adopt the NT touch pad defaults across systems, including DOS and 9x (docs/using/nt-settings.md): TouchpadTapTime=250 ms, MouseSpeed=100%, TouchpadScrollSpeed=100%, TouchpadScroll=2 (traditional) and TouchpadEdgeScroll=2 (automatic for one-finger pads). Pointer speed (MouseSpeed) on 95, 98 and Me is planned, not applied in this release.

For each changed object record the first original (typed data, file,
binding or absence), the value Setup actually installed, the owning
component and any pending restart. Compare current to installed before
restoring. Restore the first original only when Setup still owns that
value or binding. Keep later changes to that same object and report
conflicts that prevent safe handback. In ordered lists remove only
the owned token; restore a displaced original at its recorded position
when ownership and ordering can be resolved, preserving later unrelated
tokens. A pre-existing equivalent startup token remains untouched.
Remove only tokens created or explicitly adopted with consent and an
original recorded. Keep backups through deferred WININIT processing,
restart and verified handback. For files also check shared owners and in-use state. Keep the
record and needed originals for retry when ownership is unresolved.

Restore displaced originals by section and key. A wholly
WinHID-created RDCHID.INI survives ordinary uninstall under Q100(a). In a shared
INI preserve unrelated sections and keys, and retain settings and
profiles still used by another tree or mode. /PURGE deletes unused
owned keys and profiles, and deletes an owned INI only when it has
no other owner or content to keep. /K keeps safe payload files
independently of /PURGE. Remove owned [Diagnostics] refusal slots
on full removal of their owner even when settings are retained.
Sections 6.1, 7.1 and 8 cover Windows diagnostic cleanup.

### 3.4 Privacy

Amended by record 0016, section 8: descriptor bytes are allowed as
validated typed blocks, the snapshot's raw files are re-serialized
from validated blocks, and the report holds the calibration fit's
terms with the store's health, the CRC as valid or not and the
revision as the same as the driver's or not, never their values
(maintainers' answer to record 0016, question 3); the rest of this
section applies unchanged.

This amends record 0006 section 6.4 and record 0007 sections 10.3 to
10.5. Ordinary Save Report, Save Snapshot, Quick save, Driver log window Save, /report,
/snapshot, /quicksave, /log, /settings, the tray report action,
and every stdout route, including Setup previews and worker output,
serialize the same shareable field allow-list, in text or typed
snapshot form. Quick save may package only these filtered artifacts.
Allow schema version, OS version/build/architecture, RDC image and
version, device class and validated hardware model IDs, bus/route,
binding or owner class and known image basename, status/problem and
reason codes with approved reason text, approved typed non-sensitive
settings, counts by diagnostic reason, and approved Setup action and
result fields. Use fixed field and value validators on export;
unknown types, fields and malformed blocks are omitted. Strip every
Enum instance suffix, including USB serials and Windows-generated
suffixes. Export calibration presence, routing class or eligibility
only, without per-device keys or values. Omit raw snapshot blocks,
SET payloads, registry dumps, trace payloads and capture bytes; map
known diagnostic blocks to the listed fields. Apply the same rules
inside any archive and avoid identifiers in member names.

Import Setup text only after its message table is approved. Until then
show "Setup log unavailable." Accept complete allow-listed
records parsed against the approved template with validated typed
arguments; omit wrapped, truncated, unknown or ambiguous records as a
unit, including continuations. Omit paths, machine/user identifiers and
private text even inside otherwise eligible messages.

Level 2 is a separate explicit capture and export workflow with a
warning and affirmative opt-in. Exclude keyboard and mixed reports at every level in the producer,
debug copy and export, even when a pointer collection is present.
Standalone level-2 output and its envelope omit identifying paths,
instance keys and serial keys. Only qualified pointer and touch packet records can enter
that export. Ordinary saves stay filtered even if level 2 is already
active. Calibration samples stay in memory for the active capture;
persist only the accepted fit and mapping. Binary backups and exact undo data, including raw registry backup
copies, stay local. Use controlled screenshots with
identifiers removed.

Exercise GUI Save Report, Save Snapshot, Quick save, each CLI save and
the tray action, Driver log Save, DOS refusal readback and stdout
with level 2 active, unknown fields/blocks, USB serial
suffixes and private data embedded in approved, unknown, wrapped and
truncated Setup text. Inspect each file and archive member; separately
inspect stdout. Verify keyboard and mixed-report exclusion at every
level in the producer, debug copy and export.

### 3.5 Choice of drivers by device kind

Every winhid Setup asks the user which drivers to install, by device
kind: 9x, 2000 to 7, NT 3.1 to 4.0, and DOS and Windows 1.x to 3.x.
This section is shared by all of them. It amends section 3.1
(switches), Q83 (USB defaults) and the component lists of sections 5
to 8 as stated below. User-visible wording is Draft.

#### 3.5.1 Kinds

| Kind | Token | Draft row label | Roles (3.5.2) |
|---|---|---|---|
| Touch pads and pointing sticks | `TOUCHPAD` | Touch pads and pointing sticks | PS2_POINTER, SMB_PAD, I2C_POINTER, USB_TOUCHPAD, WHEEL |
| Mice | `MOUSE` | Mice | PS2_POINTER, I2C_POINTER, WHEEL |
| Keyboards | `KEYBOARD` | Keyboards | I2C_KEYBOARD |
| Touch screens and pens | `TOUCH` | Touch screens and pens | I2C_DIGITIZER, SERIAL_TOUCH, USB_TOUCH |
| Game pads | `GAMEPAD` | Game pads | USB_PAD |
| Settings and calibration program | `SETTINGS` | Settings and calibration program | SETTINGS |
| Status program | `STATUS` | Status program (tray icon) | STATUS |

The first five rows are device kinds; the last two are program rows.
The Mice row covers mice winhid serves: PS/2 mice and I2C mice. USB
mice stay with Windows or the function drivers. A PS/2 keyboard needs
no row: on NT 3.1 to 4.0, when RDCPS2 takes the PS/2 controller for a
pointing kind it also carries the PS/2 keyboard (section 7.1, port
ownership), and on 2000 to 7 the SMBus keyboard child RDCSKBD is part
of the SMB_PAD role (pinch output, section 7.3). Neither is a keyboard
choice.

#### 3.5.2 Roles, routes and components

A role is the part of a Setup that serves one bus and device class.
A kind selects its roles. On each system each role has one route,
which resolves at run time to one of five states:

- **usable**: the kit carries it and every prerequisite is met;
- **missing a prerequisite**: for example rdc-winwdm 1.5 or later for
  a hosted USB route (Q87), or a qualified platform I2C bus;
- **refused**: an owner or refusal rule of sections 5 to 9 applies,
  with its reason (platnt, an I2C keyboard beside a PS/2 keyboard on
  NT 3.1, I2C HID for Windows 3.x on DOS 7 or later, an unqualified
  edition);
- **absent**: no route on this system or in this kit ("none" below);
- **no port**: a serial route that works here but has no eligible COM
  port configured (3.5.5).

A component (a driver image, binding, INF, setting, program or
startup entry) is planned when at least one selected role with a
usable route needs it. Shared components are installed and recorded
once and stay while any selected role needs them. The I2C roles reuse
a qualified platform-managed bus under its existing ownership (record
0019); only without one do they plan the Setup-owned platform bus
files, under record 0019's rules.

The table names what a role can need. These components depend on a
condition that the family's Setup settles where it maps the resolver's
components to its own:

- `i2c-bus`: a qualified platform-managed bus is reused. Setup neither
  writes, records as its own nor retires it. Only without one are the
  Setup-owned bus files planned.
- `vxd` for `usb-touch` on Me: the table names only the driver; the 9x Setup
  adds RDCHID.VXD there, for its guard of VMOUSE.VXD (record 0039).
- `rdcskbd`: left out where the SMBus keyboard child is not qualified.
  The rest of the SMB_PAD route stays.
- `plat-pair`: PLATDRV.SYS and PLATCORE.BIN, with PLAT.386 beside them,
  which PLATDRV.SYS loads when enhanced mode starts; one generation.
- `rdchid386`: only for a target set up for enhanced mode, always beside
  the resident. The DOS-line Setup binds no Windows target without its
  DOS input driver (record 0010 section 6.3), so it makes, records and
  resolves no static-only enhanced install.
- `win-binding`, `win3-tools` and `rdcthlpw`: per selected target and
  mode; none without a Windows target.
- On a DOS that reports version 7 or later, all three I2C roles are
  refused for Windows 3.x targets and stay usable for the DOS profile.
- The DOS line resolves in three steps, because routes differ per
  target. First once for the rows, each route in the best state any
  selected target gives it. Then once per selected target (the DOS
  profile, each tree and mode) with that target's own route states and
  the requested ticks (before any lock) and the kinds the user cleared,
  which gives the target's parts,
  locks and pending work. Last once more as the first, with those
  per-target results joined in place of the call's own plan, and with
  what unselected targets keep. That gives the locks and ticks shown, the
  switch refusals, the shared parts and options and the record pair;
  nothing is planned or locked that no target qualified. The first call
  never decides what is shown as locked, installed or recorded. A route
  pending for any target makes the result 4.
- SETTINGS is usable for a lock of 3.5.3 only when the calibration
  program of that very target (DOS, the Windows version, or the
  bitness) ships and runs there. Otherwise the family reports SETTINGS
  as refused, and the routes that need it wait.

| Role | 95 | 98, 98 SE, Me | 2000 to 7 (x86 and x64) | NT 3.1 to 4.0 | DOS, Windows 1.x to 3.x |
|---|---|---|---|---|---|
| PS2_POINTER | RDCHID.VXD, PS/2 binding (RDCMOU.INF, SYSTEM.INI mouse.drv) | as 95 | RDCPS2 (X86_PS2) | RDCPS2 port owner | RDCHDRV.SYS and core with its PS/2 port; per selected Windows target RDCMOU.DRV or RDCMO12.DRV binding and, in enhanced mode, RDCHID.386 |
| SMB_PAD | RDCHID.VXD, mouse.drv, SMBus binding (RDCSMBD.INF) | as 95 | RDCSMB, RDCSMOU, RDCSKBD where qualified (X86_SMB, X86_SMOU) | RDCSMB | absent (no DOS SMBus route) |
| I2C_POINTER | RDCHID.VXD I2C client, mouse.drv, I2C bus | as 95 | RDCHIDI, RDCHIDM (X86_HIDI, X86_HIDM), I2C bus | RDCHIDI, I2C bus | RDCHDRV.SYS and core, RDCHI2C.MOD, platform pair, and the PS2_POINTER Windows binding per selected target; refused for Windows targets on DOS 7 or later |
| I2C_KEYBOARD | RDCHID.VXD I2C client, I2C bus | as 95 | RDCHIDI, RDCHIDK (X86_HIDI, X86_HIDK), I2C bus | RDCHIDI, I2C bus | absent: RDCHI2C.MOD and RDCHID.386 serve pointers and touch only (roadmap tasks K2 and K3) |
| I2C_DIGITIZER | RDCHID.VXD I2C client, mouse.drv, I2C bus | as 95 | RDCHIDI, I2C bus | RDCHIDI, I2C bus | as I2C_POINTER |
| SERIAL_TOUCH | RDCHID.VXD serial touch, mouse.drv | as 95 | RDCTSER (CMP_SERIAL), RDCHMON agent (COM lease) and the native-view machine store (section 7.5) | RDCTSER (CMP_SERIAL) | RDCHDRV.SYS serial touch, and the PS2_POINTER Windows binding per selected target |
| USB_TOUCH | RDCTOUCH.SYS hosted on rdc-winwdm, RDCTOUCW.INF (component usb), RDCHID.VXD and mouse.drv (record 0040) | RDCTOUCH native (component usb) | RDCTOUCH (CMP_HOSTED) | RDCTOUCH hosted on rdc-winwdm (CMP_HOSTED) | absent (waits for rdc-usb-dos) |
| USB_TOUCHPAD | RDCUTPAD.SYS, RDCUTPW.INF, hosted by rdc-winwdm (component touchpads; record 0034) | RDCUTPAD.SYS, RDCUTP9X.INF (component touchpads) | RDCUTPAD.SYS, RDCUTPAD.INF (SETUP_CMP_TPAD) | RDCUTPAD.SYS hosted by rdc-winwdm, scrolling by the RDCHMON agent (CMP_TOUCHPAD; record 0034) | absent |
| USB_PAD | RDCUPAD.SYS, RDCUPADW.INF and RDCUPAD.VXD, hosted by rdc-winwdm (component pads; record 0037) | RDCUPAD.SYS, RDCUPAD9.INF (component pads) | RDCUPAD.SYS with RDCUPAD2.INF or RDCUPADX.INF (SETUP_CMP_PAD) | RDCUPAD.SYS hosted by rdc-winwdm, with RDCUPJOY.DLL (CMP_PAD; record 0037) | absent (waits for rdc-usb-dos) |
| WHEEL | RDCWHL.EXE and its load= entry | as 95 | RDCHMON agent (Run value RdcHidMon) | RDCHMON agent (Startup group, Q86) | RDCWHL.EXE for Windows targets |
| SETTINGS | RDCHCF32.EXE, RDCHID.CPL, Start menu items (component app) | as 95 | RDCHCF32.EXE, RDCHID.CPL, Start menu items | RDCHCFN.EXE (3.1, 3.5) or RDCHCF32.EXE (3.51, 4.0), RDCHID.CPL from 3.51, group items | RDCHCFG.EXE; with a Windows 3.x target RDCHCFGW.EXE, the Win16 RDCHID.CPL and the Program Manager items (Q98) |
| STATUS | RDCHMON.EXE status view | as 95 | RDCHMON status view | RDCHMON status view | RDCTHLPW.EXE status in enhanced mode; RDCHCFGW status mode in real and standard mode; absent for DOS and Windows 1.x and 2.x targets (RDCHCFG /STATE stays part of RDCHCFG) |

Each family's Setup keeps its own component identifiers in its record
and code. They must agree with this table; the shared table
`src/core/kinds/rdchkind.tsv` (3.5.9) carries it in machine form.

The always-present parts are not choices: the installed Setup, its
record and removal entry, Read Me, SETTINGS.TXT and the uninstall
item. They are installed whenever any row is selected. Q97's DOS
profile on 95 and 98 stays its own option outside the rows.

#### 3.5.3 Programs needed by device kinds

The program rows choose what the user sees. A program's background
work is planned whenever a selected device kind needs it, whatever its
row says:

| Need | Planned for | Effect when its row is cleared |
|---|---|---|
| RDCHMON agent on NT: wheel, back and forward, policy | WHEEL on 2000 to 7 and NT 3.1 to 4.0 | RDCHMON runs without its status view: no status item, no tray or window, no Q92 visibility option. |
| RDCHMON agent on 2000 to 7: serial COM lease | SERIAL_TOUCH | as above |
| RDCHMON on 9x: per-user pad policy, typing and external-mouse detection (section 11.3) | TOUCHPAD on 9x | as above |
| RDCTHLPW in enhanced mode: feedback and serial first use | TOUCH with a Windows 3.x enhanced target | as above |
| Calibration entry for a route that requires a fit (record 0013, 0011 section 11.1) | TOUCH | The Settings and calibration row is shown ticked and cannot be cleared while TOUCH is selected, with the note "Needed to calibrate touch screens" (Draft). |
| Full tool path on 9x (section 11.4: "USB requires this full tool path") | USB_TOUCH, USB_TOUCHPAD and USB_PAD on 9x | The Settings and calibration row is ticked and locked while a 9x USB route is selected. |

When the locked program itself cannot be installed now (its route is
refused, absent or misses a prerequisite), the lock is not dropped: the
routes that need it are not planned. Those that would have been planned
wait as a missing prerequisite (Q87), and other kinds are applied. An
existing binding of such a route stays, with the program as installed.
`/DROP` of the program is refused as for any lock, on the DOS line also
when only one target needs it, selected in this run or not. On the DOS
line the row is then shown locked for the run, but a target that waits
for the program does not force it on the targets that can have it. A
lock also holds for a binding that is only kept (its prerequisite is
missing), not just for a route planned now.

With the Status program row selected, the Q92(a) visibility option
"Show the status icon at startup" (Draft) is offered, unchecked as
decided. Status menu items (Calibrate, the pad toggle) appear only
when their target is installed.

#### 3.5.4 A driver shared by a selected and a cleared kind

When a cleared kind's device would still be served by a component a
selected kind keeps, Setup writes that driver's exclusion setting for
the cleared kind where one exists and has a verified reader on that
route. Otherwise the row shows a coupling note and the device stays
served; that is the shipped behaviour, not a refusal. The note is shown
only when a route of the cleared kind on that kept driver may carry a
device or served the kind until now; evidence on another bus does not
raise it. A kind that is held (greyed or pending with a live binding)
is not cleared: it gets no exclusion, and its driver, wheel helper and
background programs (3.5.3) stay. Holding is per kind and route: a kind
that waits on one route does not keep a route another kind installed. A
held binding makes the result 4, also beside a route of the same kind
that is installed now.

| Cleared kind | Component kept by another kind | Exclusion |
|---|---|---|
| Touch pads and pointing sticks | PS/2 pointer kept for Mice, device kind not identified | NT `Ps2Touchpad`=0 (RDCPS2); 9x `Options` token `/NOTP`; DOS RDCHDRV `/NOTP`. The pad works as a plain PS/2 mouse. |
| Touch pads and pointing sticks | SMBus pad route | none needed: SMB_PAD is a touch-pad-only role and is not planned |
| Touch pads and pointing sticks, or Mice | I2C client kept for another I2C kind | none per collection yet; coupling note. `DisableMouse` is not used (it also silences a kept pad). |
| Keyboards | I2C client kept for another I2C kind | NT `DisableKeyboard`=1 on RDCHIDI only when no kept pad needs a keyboard collection for pinch; otherwise, coupling note |
| Touch screens and pens | I2C client kept for another I2C kind | `TouchEnable`=0 only on a route whose image reads it (verified per family by its lane, src/core/touch/host/touchhost.c reader); otherwise coupling note |
| Touch screens and pens | serial-capable driver kept for another kind | serial stays unconfigured: no COM binding is written (the 9x VxD and NT RDCTSER have serial off until configured) |
| Mice | PS/2 pointer kept for Touch pads | none: the PS/2 port carries one pointing device (3.5.5 PS/2 rule) |

An exclusion follows what the driver serves, not the tick: it is in
effect while the driver is installed and no planned route, live or held
binding or unselected target's pair of the kind uses it. A route that
waits for a prerequisite with no live binding does not count, except on
the DOS line, where the one option line keeps to every recorded pair. So a kind that is
selected but still waits on that driver's route (3.5.6), or is selected
for another bus only, is not served early, and a binding that is live
already stays served. A setting that several drivers read counts them
all: `TouchEnable` under `HKLM\Software\RDC\WinHid` on 9x is read by the
I2C client and by serial touch, so it stays 1 while either serves touch.

Setup records each exclusion as an owned value under section 3.3,
with the value it displaced. Serving the kind again restores that
saved value (the user's own value survives), and removing the last
component of the driver removes the exclusion with it. Per-collection
exclusions for I2C pads, mice and keyboards on every family are
follow-up driver items of roadmap task 5.8; until one ships the
coupling note stands.

#### 3.5.5 Detection and defaults

Detection is per route, from that route's own evidence, and gives each
route one of: **found** (the device is identified), **possibly
present** (a device was found whose kind cannot be told before
installation: it counts for every kind it could be), **not found**,
or **cannot be detected** (never probed, such as a serial screen, or
a bus that is present but whose devices this system cannot list). A
controller alone is not a device: it gives the route "cannot be
detected" with the note "I2C controller found", never "possibly
present". A row's state is the strongest state of its usable routes.

| Family | PS/2 | SMBus | I2C | Serial | USB | Installed driver |
|---|---|---|---|---|---|---|
| 9x | Present pointing nodes the PS/2 binding matches (RDCMOU.INF models, `read_ps2_ids`): a known pad ID (`s9xapp.c` pad_node) is a Touch pad found; any other is Touch pads and Mice possibly present. | Follows the PS/2 pad (same device). | 98 and Me: a present `ACPI\PNP0C50` or `ACPI0C50` node is Touch pads, Mice and Touch screens possibly present. 95: a controller of the platform list makes the I2C routes cannot be detected, with the controller note; otherwise not found. | Cannot be detected. | Present nodes in the shipped touch or pad ID lists that no other owner holds: Touch screens or Game pads found. | `RDCHCTL_LIST_DEVICES` protocols resolve the possible kinds on a later run. |
| 2000 to 7 | The i8042 mouse node: a known pad ID is found, else Touch pads and Mice possibly present. | A qualified RDCSMB parent (record 0012c) is Touch pads found. | A PNP0C50 node: each enumerated HID collection under that parent gives its kind (pointer, keyboard, digitizer); with no collections yet, all four I2C kinds possibly present. | Cannot be detected. | Present USB nodes in the touch and pad ID lists. | The control devices (docs/using/nt-control.md) list served kinds. |
| NT 3.1 to 4.0 | A pointer peripheral under `HARDWARE\DESCRIPTION` or a `PointerPort` device map entry: Touch pads and Mice possibly present. | A qualified SMBus host makes the route cannot be detected; an installed RDCSMB's device list resolves it. | The platform bus's device list where installed; a platform-list controller without it makes the routes cannot be detected; otherwise not found. | Cannot be detected. | Device records of rdc-winwdm 1.5 or later; without it the USB routes miss a prerequisite (Q87). | as 2000 to 7 |
| DOS line | A PS/2 pointing device answered (`facts.ps2`): an identified pad is found, otherwise Touch pads and Mice possibly present. | none | `facts.i2c_ctrl` makes the I2C routes cannot be detected, with the controller note; otherwise not found. | Cannot be detected. | none | The resident's device records resolve kinds on a later run. |

Routes planned for a ticked kind:

- its usable routes that are found, possibly present, or already in
  effect by the record (3.5.9);
- its usable routes the record shows installed for this kind
  (`Routes=`), even when no device was ever seen on them, so an upgrade
  never takes out a package that waits for its device;
- with none found, possible or in effect, its usable plug routes
  (serial, USB: the device may come later) and its internal-bus routes
  that cannot be detected.
  A pointer kind named with `/ADD:` counts as possibly present on an I2C
  bus that cannot be listed when a PS/2 pointing device hides it, on the DOS
  line and on 9x; `ALL` does not.
  An internal bus (PS/2, SMBus, I2C) found empty is not planned. A
  ticked kind with nothing to plan is shown "Nothing to install now"
  (Draft) and kept in the record;
- the wheel helper with any other planned route of the kind.

PS/2 rule: one PS/2 port carries one pointing device. When the device
is identified as a pad and only Mice is selected, or as a mouse and
only Touch pads is selected, PS2_POINTER is not planned. A role planned
for one kind does not count for another kind it could serve: with a
device known as an I2C mouse alone, a ticked Touch pads row leaves it to
Mice and plans the USB touch pad driver; with no route to plan and none
that waits for a prerequisite it shows "Nothing to install now". For the kind
it is not, the port is no route at all, so that kind falls back to its
other routes as if the port were empty.

A shared bus can carry devices of several kinds: the evidence of a route
is two sets of kinds, those identified and those an unidentified device
could be, never a single value.

Serial: TOUCH ticks only on another route's evidence. On 95, 98 and Me the
port is a registry value the driver reads when Windows starts and the user may
set it after the installation, so the route is usable without one and the row
says what to set (record 0033 section 5.1). Elsewhere serial routes are
installed only with an explicitly configured COM port that passes the
owner check (section 7.5, record 0002), whichever route ticked the row.
The port is checked before the resolver runs: without an eligible port
the route is given as "no port": nothing is planned or locked for it,
and it does not keep the row selectable. A row with no other route is
greyed with the reason that a COM port must be set first, so Setup
offers the port (its switch or question) before the rows. A serial
route installed earlier whose port is gone or no longer eligible is
taken out the same way by a full run (a reduced retry reports it,
3.5.8).

Defaults:

1. A device kind is ticked when one of its usable routes, or one that
   only misses a prerequisite, is found or possibly present; the latter
   is then pending work (Q87). Every other kind that is not greyed
   (3.5.6) is unticked but selectable, including kinds that cannot be detected
   and kinds without evidence whose routes only miss a prerequisite.
2. The program rows are ticked when any device kind is ticked, and
   locked on where 3.5.3 says so.
3. On a later run the recorded choice applies first (3.5.8).
4. This amends Q83(a): a found USB touch screen or game pad ticks its
   kind. Q97(a) is not a device kind and stays as decided.

#### 3.5.6 Greyed rows

A row is greyed, never ticked and cannot be selected only when every
route of its kind is absent, refused or without a port. The wheel
helper is not a route of its own and never keeps a row selectable. Its
state line names the reason; with a refusal, the refusal text of
sections 5 to 9. When at least one route is usable, the row is
selectable and the other routes' states are shown as notes. When the
only remaining routes miss a prerequisite, the row stays selectable and
Q87(a) applies: Setup keeps the request as pending work, applies the
rest, keeps any existing binding and returns 4 with the missing part
named. Pending is per route: a route that misses a prerequisite is
pending work even when another route of the same kind is installed
(serial touch usable, USB touch waiting for rdc-winwdm), and its
existing binding is held.

#### 3.5.7 The choice in each family's Setup

All families show the rows in the order of 3.5.1, each with its tick,
label and one state line (3.5.5 state, 3.5.6 reason, 3.5.3 lock or
3.5.4 coupling note). The choice comes before the plan; then Setup
shows the plan and asks for consent (section 3). Under the lock Setup
runs detection and the resolver again with the user's own ticks (never
with the ticks a lock added). If any row's state or the plan differs
from what was shown, it stops before changes and shows the choice and
plan again (the families' existing plan fingerprint comparison covers
the rows). The plan can differ with the same ticks, for example when an
owner or a prerequisite changed; the message says what changed, the
devices found or the plan.

- **9x and 2000 to 7:** a dialog page "Choose what to install" with
  one check box per row and its state line, and Next and Cancel,
  fully usable from the keyboard (Tab, Space, Alt+letter), before the
  plan confirmation.
- **NT 3.1 to 4.0:** the same dialog using only controls NT 3.1
  provides (buttons, check boxes, static text; no common controls).
- **Windows 3.x enhanced (win1-3 SETUP.EXE):** a Win16 dialog with the
  same rows.
- **DOS (RDCHINST.EXE):** a text menu after target selection: numbered
  rows with `[x]`, `[ ]` or `[-]` (greyed, locked rows show `[*]`),
  a digit toggles, Enter continues, Esc cancels.
- **Console and preview (/list, /yes, /unattended, /Y, /LIST):** the
  rows print in the 9x plan form, for example "[x] Touch pads and
  pointing sticks - Found: PS/2 touch pad".

Removal-only runs (/uninstall, RDCHUNIN), /verify and recovery or
resume runs show no choice and accept no /ADD or /DROP: they complete
the recorded plan as before.

#### 3.5.8 Switches

One scheme for all families, case-insensitive:

- `/ADD:<list>` ticks the listed kinds; `/DROP:<list>` clears them.
- `<list>` is tokens of 3.5.1 separated by commas, or `ALL`. An empty
  list, an empty element, an unknown token, a repeated switch, or a
  kind named in both switches is refused before changes with result 1.
- Order: start from the default ticks (3.5.5) or the recorded choice
  (3.5.9); remove the `/DROP` kinds; add the `/ADD` kinds. With `ALL`
  on one side and named kinds on the other, the named kinds win:
  `/DROP:ALL /ADD:TOUCH` gives Touch alone, `/ADD:ALL /DROP:STATUS`
  gives everything but Status. `ALL` on both sides is refused.
- `/ADD` of a greyed kind is skipped with its reason printed and does
  not change the result, so one script runs on every family. `/ADD`
  of a kind whose routes only miss a prerequisite follows Q87(a).
  `/DROP` of a locked program row while its needing kind stays
  selected is refused with result 1.
- Interactive runs open the dialog or menu with the switched ticks.
  `/list` and `/LIST` print the rows and the plan and write nothing.
- `/purge` with a `/DROP` that removes components purges those
  components' retained settings (section 3.1: purge applies to
  component deselection).

Retired switches (refused as unknown with the Draft hint "Use /ADD:
or /DROP: with device kinds"): `/usb` and `/nousb` (9x and NT), `/i2c`
and `/noi2c` (9x), `/I2C` and `/NOI2C` (DOS).

`/vxdonly` (9x) keeps its meaning as a reduced retry: the recorded or
chosen device kinds without USB routes and without either program. The
left-out routes are masked for this run only: they are neither planned
nor pending, and installed parts of them are not removed, whether or
not a device uses them now. On an existing
installation the run asks for no choice, uses the recorded kinds, ticks
nothing newly found,
publishes `Kinds` and `Declined` unchanged and refuses `/ADD` and
`/DROP` with result 1. It takes nothing out: a binding that is held, or
that a full run would take out (a serial route whose port is gone, a
PS/2 port whose device is another kind), stays as it is and makes the
result 4, except on the left-out routes; the next full run settles it.
It changes no exclusion setting that an installed driver reads. A route
of a kind that is not live yet on such a driver may need that change, so
it waits for the full run as pending work. A left-out program satisfies a lock only when it is
installed already, and then stays; otherwise the route that needs it
waits. A later full run restores the left-out routes.

DOS: `/ADD` and `/DROP` come before the destination and `/O`; `/O`
takes the rest of the line as loader options, and a Setup switch found
after `/O` is refused, not passed to the loader. Loader options are
checked against the resolved routes: `/NOTP` with Touch pads selected
on PS/2, `/NOPS2` with a PS/2 role planned, or `/NOHIDI` with an I2C
role planned is refused with result 1. Planned includes what unselected
targets and held kinds keep (3.5.9).

#### 3.5.9 Record of the choice, later runs and interruption

Each family's install record carries, beside its component list (9x
`[Setup]` of RDCH9X.REC, the NT Setup record, the DOS record):

- `Kinds=`: the requested rows (tokens). A program row that only a lock
  ticked is not requested: each run finds the lock again, on the DOS line
  for each target. A program requested before stays requested while a
  lock refuses to clear it;
- `Declined=`: device kinds the user cleared from a ticked state or
  named in `/DROP`, on this or an earlier run, whether or not the
  device is present now. Selecting a kind again removes it from
  `Declined`. A kind left unticked by default is not declined;
- `Routes=`: the roles (3.5.2) whose route is installed, each with the
  kind it was installed for (`KIND:ROLE` pairs), because kinds can share
  a role. Each commit writes the pairs it planned and the pairs whose
  binding it held or left alone; a pair goes only when its binding is
  retired. On the DOS line each target has its own pairs.

A recorded kind whose row is greyed now stays in `Kinds` with its
bindings held, until `/DROP` clears it, by name or with `ALL`; then it
is in `Declined` like any other. No kind is ever in both lists.

The component list stays the effective state. Q87 pending requests
stay in the family's pending work as today, so requested, effective
and pending are told apart.

Later runs:

- **Interactive, or `/yes` without `/upgrade`:** ticks are the recorded
  `Kinds` plus kinds now found or possibly present that are not in
  `Declined`; then the switches.
- **`/upgrade`:** the recorded `Kinds` exactly ("omitted choices retain
  selections on upgrade", section 3.1), then the switches. Kinds now
  found and not recorded are listed as "Found, not installed".
- **A record without `Kinds`** (a test kit made before this section; on
  the DOS line its I2C component gives Touch pads and Mice, record
  0010 section 6.15):
  derive `Kinds` from the bindings and settings actually in effect, a
  kind only where a role binding of that kind is recorded and live
  (for example the PS/2 binding gives Touch pads and Mice, an I2C
  client alone gives neither until its collections are known). An
  exclusion in effect takes its kind off that route only: `/NOTP` or
  `Ps2Touchpad`=0 leaves Mice alone on the PS/2 binding, and an I2C pad
  that is live still gives Touch pads;
  `Declined` starts empty.

Applying a changed choice uses only the family's existing qualified
transaction for those components; there is no new activation path:

- A kind added installs its missing components as the install or
  upgrade of those components; a kind cleared removes components no
  remaining kind needs as the uninstall of those components with
  exact restore (section 3.3), and writes 3.5.4's exclusions.
- Additions and removals are one plan under the family's own journal
  (record 0010 section 6 for the DOS line, record 0033 for 9x, section
  7.6.2 for NT). The old set
  stays loadable until that boundary and its rollback data are kept
  through verified handback.
- **The interruption rule.** It is the Setup interruption standard and
  no more. It applies to a first install, an upgrade, a kind change and a
  removal, and it holds after an interruption at any moment, boot-time
  work included:
  1. The system starts.
  2. The keyboard and a pointer the machine had before the run work,
     through the old driver, the new one or the system's own.
  3. Running Setup again completes the change or cleans it up, and the
     user's own files and settings are kept or restored.
  A boot with part of the change is allowed while these three hold: a
  kind can be active before another one is, and a touch pad can work as a
  plain mouse until Setup runs again.
- What follows from the rule for the order of work: new files are in
  place and flushed before a binding names them; a binding is given back
  before the file it names goes; a keyboard or pointer stream is not
  taken from its present driver before the driver that takes it over can
  load. An operation that cannot keep the rule on a family is held before
  anything is changed, with its reason. An operation is not held because
  a boot can see part of it.
- Each family uses the transaction its own Setup record already has
  (record 0010 section 6 for the DOS line, record 0033 for 9x, section
  7.1 for the port owner on NT) for a kind change too. No second
  activation path, table or journal is added for it.
- `Kinds` and `Declined` are published at the commit point of that
  transaction with the component list. Until then a later run reads the
  old choice and the family's journal.
- A combination of additions and removals that a family's transaction
  cannot carry through one boundary (for example a port-owner change
  together with a handback on NT, sections 7.1 and 9) is held with the
  reason, which names the smaller changes the user can make one at a
  time. Each of those is a run of its own with its own plan, consent,
  boundary and record. Setup never applies such a combination in one
  unqualified step and never splits it by itself.
- Each family's suite plants an interruption after every step of a kind
  change, in both directions, and checks the three points of the rule and
  the rerun. A primitive that makes two disk writes in the shipped
  adapter (delete then rename, truncate then write) is two steps there.

Scope on the DOS line: the rows are installation-wide (one resident and
its modules serve every DOS profile and Windows target), while the
Windows bindings follow section 3.2's target selection. A kind cleared
removes its Windows parts only from the targets selected in this run.
RDCHINST takes every recorded target into each run (record 0010 section
6.7), so there that is all of them, and the rest of this paragraph is for a
Setup that would leave one out.
The record therefore also carries, for the DOS profile and for each
recorded target, its own `Routes=` pairs. What is shared (the resident,
its options, its modules, an INI section, an OEM binding) is computed
from the union of this run's plan and the pairs of every target this
run did not select. An option is left out only for a pair that uses
that very driver: an I2C pad on another tree does not keep `/NOTP` off
the PS/2 port. So clearing Touch pads for one tree adds no `/NOTP` or
`/NOPS2` and takes out no module while another recorded tree uses them.
The finished `DEVICE=` line, `/O` options included, is checked against
that same union, and an `/O` option that contradicts it (`/NOPS2`,
`/NOTP`, `/NOHIDI`) is refused with result 1 before changes. The check
is made for the old line with the old pairs and for the new line with
the new ones. A target counts as using what it used until its handback
is on the disk. A live shared option or part
(`/NOPS2`, a module line) changes only in the run that hands back the
last target that needs it, and never before that handback is on the disk.
Cleanup of files nobody loads waits for the verified handback. While another
target still needs the part, the result is 4 with those targets listed.
Clearing every row on the DOS line is not a removal route: RDCHUNIN
with explicit targets stays the one.

Clearing every row on a later Windows run is the uninstall of that
family's installation and is confirmed as such ("No items are
selected. This removes RDC WinHID. Continue?", Draft); on a first
install it is refused: "Select at least one item to install." (Draft)
When the Q97 DOS profile of 95 or 98 is kept, clearing every row removes
the Windows parts only: the profile, the installed Setup, its record and
removal entry stay, and the confirmation says so. The Q97 option alone
is a valid plan on 95 and 98, on a first install too. When the profile is
all that is installed and `/nodos` clears it, nothing would remain: that
run is the uninstall, confirmed as such. The caller judges this over the
whole plan, because the resolver sees only the rows.

#### 3.5.10 The shared table and its test

`src/core/kinds/rdchkind.tsv` lists the kinds and tokens, kind to
roles, the route of each role per family (components, "absent", or a
fixed refusal key), the 3.5.3 program needs and locks and the 3.5.4
exclusions. `gen_rdchkind.py` writes `rdchkind_tab.h`. `rdchkind.c` is
the shared C89 resolver, built for DOS, Win16 and Win32. It takes the
family, the per-route state, evidence and identities, the record pair,
the kinds in effect and the kinds installed per role, the installed
components, the switches, the routes unselected targets keep, and the
roles a reduced retry leaves out. It returns the row ticks, states,
locks and notes, the planned and the pending roles, the component set,
the set that must stay with what unselected targets and held kinds need,
the kinds no longer requested that an unselected target still uses, the
exclusions, the routes to record and the new record pair. The shared /ADD and /DROP
parser is in the same file. Every family's Setup calls it and maps the
component names to its own identifiers; none copies the table.

The host suite `src/core/kinds/test` checks per-family case fixtures:
defaults, later runs, upgrade, switches, greyed and locked rows,
prerequisites, shared components once, program needs, exclusions, the
PS/2 rule and the record pair, and the rules every result keeps over
many mixed inputs. It also checks the table against
3.5.2's role table, component by component, and that the header is
current. Planted faults (altered copies of the table, the resolver and
the record) must each build and fail the check they name. Each family's own suite adds cases that its plan
and record carry the resolver's components and exclusions, and the
interruption cases of 3.5.9.

## 4. The release zip (roadmap task 8.7)

The first release requires the calibration program and the status program
with its changing tray icon or the system equivalent (section 11). Ship
calibration in RDCHCF32.EXE and the early NT entry in RDCHCFN.EXE. Ship
status in the family RDCHMON.EXE. These payloads gate the release cut.

| Folder or file | Contents and entry |
|---|---|
| Root | readme.txt, SETTINGS.TXT, LICENSE and SHA256.TXT. Start by selecting a family from readme.txt. The individual Windows folders carry the entry points. |
| dos/ | RDCHINST.EXE, RDCHUNIN.EXE, RDCHDRV.SYS, RDCHCORE.BIN, supported I2C .MOD payloads, applicable OEM mouse-selection files for eligible 1.x/2.x, RDCHCFG.EXE, and for 3.x RDCHCFGW.EXE, Win16 RDCHID.CPL and the shared Win16 staging worker (Draft RDCHWIN.EXE). Ships when its code does. |
| win1-3/ | Win16 SETUP.EXE for Windows 3.x enhanced mode, RDCHID.386, the three pointer files RDCMOU.DRV (3.x, all modes), RDCMO12.DRV (1.x and 2.x) and RDCWHL.EXE, RDCHCFGW.EXE, Win16 RDCHID.CPL and RDCHWIN.EXE, RDCHUNIN.EXE (shared standalone remover), RDCTHLPW.EXE (status, applicable feedback and serial first use), optional RDCTAPIW.DLL. Stage the DOS payload when return to DOS needs it. Ships when its code does. |
| 95/ | 9x SETUP.EXE on its Windows 95 route. RDCHID.VXD, RDCMOU.DRV, RDCWHL.EXE, RDCMOU.INF, RDCSMBD.INF, Win32 9x RDCHMON.EXE (section 11.3), RDCHCF32.EXE from tools/, x86 RDCHID.CPL, optional x86 RDCTAPI.DLL and hosted WDM payload per section 8. |
| 98-me/ | 9x SETUP.EXE for 98 first edition, 98 SE and Me, same non-USB VxD family and matching INFs, RDCHCF32.EXE from tools/ and x86 opener, Win32 9x RDCHMON.EXE (section 11.3), optional x86 RDCTAPI.DLL and native WDM payload. |
| nt3-4/ | SETUP.EXE for NT 3.1, 3.5, 3.51 and 4.0. Select the OS-built RDCPS2, RDCSMB and RDCHIDI images and REGINI/.INI or .REG files as applicable. Include RDCTSER.SYS with REG/REGINI, RDCHMON.EXE (wheel/logon and applicable feedback), optional x86 RDCTAPI.DLL and hosted WDM per section 8. Carry nt3-4\RDCHCFN.EXE (Draft) for NT 3.1/3.5 and x86 RDCHID.CPL (Draft) for NT 3.51/4.0 under either shell. |
| nt-x86/ | Modern NT SETUP.EXE, x86 RDCPS2, RDCSMB and RDCHIDI family images and RDCPS2.INF, RDCSMB.INF, RDCSMOU.INF, conditional RDCSKBD.INF, RDCHIDI.INF, RDCHIDK.INF and RDCHIDM.INF as applicable, native WDM payload, RDCHCF32.EXE from tools/ and x86 opener, RDCHMON.EXE and optional x86 RDCTAPI.DLL through Vista. Windows 7 supplies the touch API. |
| nt-x64/ | Modern NT SETUP.EXE for XP x64, Vista and 7 x64. Native worker nt-x64\RDCH64.EXE (Draft), matching x64 drivers, applicable INFs, release catalogs, 32-bit RDCHMON.EXE and optional x64 RDCTAPI.DLL on XP x64 and Vista. Use RDCHCF32.EXE from tools/, the native x64 opener and the AMD64 source layout in section 8. |
| tools/ | tools\RDCHCF32.EXE is one x86 build for all in-scope Win32 systems starting at NT 3.51 and Windows 95, including x64 NT via its x86 environment. |

The five Windows folders from usbw:releases/0.1.9.0 and the tools directory are the layout precedent. usbw uses its release-root INSTALL.BAT to dispatch to its Windows installers, INTEGRATE.TXT for Windows media, USBDRV for class and manufacturer offers, and controller INFs and boot/media payloads for its own scope. Here each Windows family folder has its own entry and its input payload; readme.txt routes the user. The DOS and enhanced folders are additional. USBWIN's bin/DOS held INSTUSB, UNINUSB, resident files and the early mouse driver; bin/WIN3X held OEMSETUP.INF, enhanced VxDs, WINMOUSE.DRV and WINWHEEL.EXE; bin/WIN9X held the 9x VxD, class INFs and helpers. WinHID uses comparable input roles, puts the real/standard files with DOS, splits 95 from 98/Me, and has separate NT payloads. See usbwin:src/bin-layout.txt, usbwin:MANUAL.md, sections 2 and 3, usbw:releases/0.1.9.0/readme.txt, INSTALL.BAT and INTEGRATE.TXT, and records 0007, 0008 and 0010, section 5.

### 4.1 Installed openers and wheel defaults

Install applications and removers in the recorded application directory
(default %SystemDrive%\RDCHID on 9x and %SystemRoot%\RDCHID on NT,
Draft). For a separate 9x or NT console launcher ship RDCHCMD.EXE
(Draft) beside family SETUP.EXE and install it beside installed
SETUP.EXE. Install RDCHCFN.EXE there on NT 3.1/3.5. Install the x64
worker at %SystemRoot%\RDCHID\RDCH64.EXE by default. Installed Setup,
including Add/Remove, and x86 Settings native device operations call
it by its recorded full path. Package Setup uses the full path beside it.
The shell item and matching-bitness applet call the quoted installed
path recorded under the application directory: RDCHCFGW.EXE (Win16)
or the same RDCHCF32.EXE (x86) on x86 and x64, per record 0006 section
14 answer 3. All Settings, /report and /calibrate routes use that
installed copy on supported OSes. Install one matching shell-bitness
RDCHID.CPL (Draft) in the system applet directory: Win16 in the target
Windows SYSTEM directory, x86 on 95 through Me and x86 NT from 3.51,
and native x64 on x64 NT. The opener only launches the client; native
device changes stay in the x64 Setup worker. Qualify each opener. Status, optional feedback and optional API
libraries have their own package and registration rules in section 11.4.

Win16 and 9x RDCWHL read WIN.INI [WinWheel] (src/dos/win/winwheel.c
and src/vxd/build-win.cmd). Decimal integer defaults are Lines=3,
Invert=0, XButtons=1, AutoScroll=1, AutoScrollSpeed=100 and MouseSpeed=0.
The RDCWHL reader uses 0 for no speed override, retaining the
engine speed (default 100%, as described in the source header).
The 95, 98 and Me driver of this release does not apply the value:
RDCWHL reads and passes it, and the platform library's mouse_speed()
scales motion only in its USB build. SETTINGS.TXT therefore does not
list it for those systems.
NoAutoScroll is text, default
Internet Explorer_Server,_WwG,EXCEL7,MozillaWindowClass,OperaWindowClass.
Extend the existing 9x Lines/Invert writes to fill every missing reader
key. Preserve the store and existing values; save originals by key,
separately from the startup token, and apply section 3.3. List in
SETTINGS.TXT and the 3.x and 9x guides the keys those systems apply;
MouseSpeed is not one of them on 95, 98 and Me in this release.

For the NT wheel/logon helper, fill missing HKCU\Software\RDC\WinHid
values in the user's scope at Setup or first agent start using the
following defaults. REG_DWORD: WheelLines=3, WheelTarget=0,
MiddleButton=1, XButtons=1 on NT 3.x/4.0 and 0 on 2000 through 7,
AutoScrollSpeed=100. REG_SZ: BackKeys=Alt+Left, ForwardKeys=Alt+Right,
NoAutoScroll empty. In the matching HKLM key fill missing HelperTimer
(REG_DWORD, 1). See docs/using/rdchmon.md and
docs/using/nt-settings.md. The 9x status helper leaves wheel settings
in WIN.INI.

## 5. The DOS line: DOS, Windows 1.x to 3.x

### 5.1 DOS and Win16 entry points

Use the section 3 matrix. Q80(a) adds enhanced dispatch from DOS
to record 0010's split and requires dos/ and win1-3/ from the same
zip. Install standalone RDCHUNIN.EXE for every installed mode,
including static-only enhanced. Shell removal starts qualified
Windows-side cleanup, then hands off to the exact installed DOS
remover after safe Windows exit. Keep pending work until both
phases verify. Use Program Manager for Settings and removal on
eligible 3.x trees (Q98); otherwise use the installed RDCHCFGW.EXE
and RDCHUNIN.EXE directly.

### 5.2 MS-DOS, FreeDOS and DOS under Windows 95, 98 and Me

1. **Run.** From DOS run `RDCHINST.EXE` in `dos/`. With Windows 95 or
   98 installed, its per-level Windows Setup offers optional DOS startup
   support for DOS 7 before Windows and for Restart in MS-DOS mode (I13).
   It hands off to the DOS installer logic using files from the package's
   `dos/` folder. Me Setup offers no DOS startup component (its Windows components are in section 6.2). For DOS on separate
   boot media, boot that media and install there.

   Windows Setup supports only the main CONFIG.SYS and AUTOEXEC.BAT.
   Apply the CONFIG.SYS DEVICE/module edits below; inspect AUTOEXEC.BAT
   for conflicting startup and leave it unchanged. Default Restart in
   MS-DOS mode qualifies only when it uses the main profile. Inspect
   the custom MS-DOS mode configuration without editing it.
   Held until the 9x/DOS installer owners qualify custom-profile
   discovery, ownership and restore under 5.8/Q97.
   At startup require the live INT 2Fh owner check from real DOS and
   qualify the 1605h handoff and return.
2. **Package.** `RDCHDRV.SYS`, `RDCHCORE.BIN`, the platform-hosted I2C
   HID `.MOD`, `RDCHINST.EXE`, `RDCHUNIN.EXE` and `RDCHCFG.EXE` are in
   `dos/`. Setup writes missing defaults into `RDCHID.INI`.
3. **Preflight.** Check the boot drive, menu blocks, destination, saved
   originals and existing input owners before writing. Detect the
   rdc-usb-dos DOS driver by its INT 2Fh signature and decline the
   second pointer install, giving the reason (Draft). Check for the
   platform DOS core and compatible module/ring services for I2C HID.
   If absent or incompatible, decline the I2C component, explain the
   dependency (Draft), and offer the independent PS/2 path or an
   explicitly configured free serial touch port. Leave platform files
   and startup lines alone on that refusal.
4. **Changes.**

   | Object | Change | Saved original | Restored by |
   |---|---|---|---|
   | `CONFIG.SYS` (I2, I6, I13) | Add `DEVICE=...\RDCHDRV.SYS` after HIMEM and EMM386 where present in each startup block of a menu configuration. Respect inherited lines so each boot choice loads it once. Place RDCHDRV.SYS after the platform line if present and before any RDCUDOS.SYS line (rdc-usb-dos record 0048, 1213(a); section 10). | `CONFIG.WNU` per section 3, once, plus the original state of edited entries | `RDCHUNIN.EXE` removes RDC entries and restores changed entries while preserving later edits outside them. |
   | Driver directory | Stage loader, core and DOS tools. Stage and register the selected I2C `.MOD` with the platform's DOS core using its module-loading interface. | Record prior platform module/options entries and paths, including absence. | `RDCHUNIN.EXE` restores edited platform entries and removes owned installed files unless `/K`. |
   | `RDCHID.INI` beside loader | Write `[RDCHID]` `Name=Value` defaults, device overrides where applicable, and the selected serial touch COM port. | Preserve existing values and record any overwritten values. | `RDCHUNIN.EXE` applies section 3.3 retention and purge by section and key, independently of `/K`. |
   | Windows serial reservation, if paired | The Windows portion records and writes the selected `COMnIrq` reservation as described below. Pure DOS has no Windows INI edit. | Prior value or absence | Windows-targeted DOS uninstall restores it. |

5. **Restart.** Reboot DOS to reload `CONFIG.SYS` after install,
   upgrade or removal. On 95/98 restart through the affected DOS boot
   path and then restart Windows as applicable. Stock Me has no
   CONFIG.SYS real-mode driver startup (record 0001, I13). A Me DOS box gets pointer and keyboard through
   `RDCHID.VXD`, Windows' virtual mouse and VKD. Loading the real-mode
   driver with DEVLOAD in a DOS box is unsupported.
6. **Settings.** Run `RDCHCFG.EXE`. The driver reads `RDCHID.INI` at load.
   The client writes the same file and uses the driver's INT 2Fh set
   call for supported live changes. It identifies changes awaiting restart.
   CONFIG.SYS hardware switches take precedence over the file.
   `/NOHIDI` suppresses the I2C client, `/NOSMB` suppresses SMBus where
   applicable, `/NOTP` selects plain mouse operation, `/NOPS2` leaves the
   PS/2 pointing port alone, `/NOKBC` disables keyboard injection, and
   `/D` enables debug output. `/COM1` and `/S` are arrived debug routing
   switches in `src/dos/core/hostopt.c`. Record 0001, section 12.2 also
   lists `/NOI2C`. Keep `/NOI2C`, `/NORELOC` and `/ALL4G` on the
   platform line under record 0010, slice 2. Migrate the applicable
   input switches and read legacy `[PLATDRV]` settings as a fallback
   for one release. Keep `/SPEED` in the DOS settings work of slice 2.
7. **Diagnostics.** Read devices, refusals and the resident log in
   `RDCHCFG.EXE`, or use `/REPORT [dir]`, `/LOG [file]` or
   `/SETTINGS [file]`. The DOS report defaults to the `RDCHREP` directory
   and uses 8.3 names. An explicit report save persists refusal slots
   in `RDCHID.INI [Diagnostics]` for local readback after restart. Every save and stdout path, including
   settings and refusal readback, exports only section 3.4 fields. On Me use
   the VxD settings client for the Windows path. Keyboard traffic stays
   out of logs and reports (record 0006, section 6.2 and record 0010,
   slices 6 and 10).
8. **Upgrade.** Rerun Setup against the same target. Keep first-save
   originals, existing settings and boot options unless `/O` is
   supplied. Replace the owned payload together, with rollback on
   partial failure. Recheck owners and platform compatibility.
9. **Uninstall.** Run the installed `RDCHUNIN.EXE`. It lists changes and
   asks first (I7). Select the Windows target with `/W:dir` where needed.
   Restore only still-owned entries, including the prior platform
   module configuration. Keep the payload with `/K`. For the 9x
   DOS component, Windows Setup gives the installed remover's full path
   and /MODE:DOS, and directs the user to exit or reboot into the main
   real-DOS profile. Retain the component record and required files
   until Setup verifies DOS handback. For Windows bindings follow `docs/using/rdchid-install.md`, including
   removing winhid before an installed platform input build that still
   needs the documented uninstall ordering.
10. **Unattended.** Use section 3, including preview and retry.
11. **Coexistence.** BIOS retains the physical PS/2 keyboard. An I2C
    keyboard can use the DOS BIOS fallback where D2h injection fails.
    A dual-bus pad uses its PS/2 side in DOS. Serial touch is a plain
    pointer on one explicit free COM port (ELO, MicroTouch, PenMount or
    eGalax). The platform owns the I2C controller and hosts the module.
    The winhid resident consumes its event ring. rdc-usb-dos is the future
    INT 33h owner when both DOS drivers run. Until that contract lands,
    detect and decline competing ownership (record 0001, decisions 18
    and 26, sections 7.5 and 7.7, and record 0010, slices 1 to 3).
    In 95/98/Me the VxD owns its devices while Windows is active. Verify
    the DOS 7 INT 2Fh 1605h handover and return on 95/98, including DOS
    boxes. Reuse the 9x saved-original rules for PS/2 and SMBus devnodes,
    `RDCHPS.*`, the SYSTEM.INI `[RDCHID]` backup section and
    `RDCWHL.EXE` in WIN.INI `load=` (record 0007, sections 4 to 6,
    and `docs/using/rdchid-install.md`).
12. **Guide.** Proposed `docs/using/install-dos.md`, numbered steps with
    screenshots, with separate MS-DOS/FreeDOS, 95/98 DOS startup and Me
    DOS-box instructions.
13. **Comparison.** Carry USBWIN's menu ordering, options tail, first
    backups, uninstall confirmation and 95/98 DOS startup offer.
    Use the VxD for stock Me DOS boxes (I13). The 0.1.9.0 Windows USB
    package supplies its own Windows Setup and `INSTALL.BAT` for
    scripts. This package supplies the separate DOS input installer.
    (usbwin:MANUAL.md, sections 3 and 3b; usbw:releases/0.1.9.0/readme.txt
    and INSTALL.BAT; usbw:docs/using/install-unattended.md.)

#### DOS message wording

The maintainers decided the following wording.

- "Cannot hand over PS/2. Another program is using the pointing device."
- "Cannot hand over PS/2. The driver could not be reached."
- "RDCHDRV.SYS requires a 386 or later."

### 5.3 Windows 1.x and 2.x real mode

1. **Run.** At DOS run `dos\RDCHINST.EXE`, with `/W:dir` to select a
   Windows directory or `/NOWIN` for DOS only. For an eligible mouse
   binding, use that version's Windows Setup, select the documented
   OEM mouse option and point Setup at the supplied OEM files. Record
   the old mouse selection first. Held until the DOS installer owner qualifies the exact release,
   original mouse state and public procedure under record 0010 Q31/Q39 and this record Q81.
2. **Package.** The DOS payload with the qualified OEM selection files comes from
   `dos/` and `RDCMO12.DRV` from the sibling `win1-3/` (record 0019, section 9.1).
3. **Preflight.** Identify the exact Windows release and real-mode path.
   Windows/386 2.x enhanced mode is unsupported. Check the original
   mouse selection, the supported OEM Setup path and its restore media.
   If public Setup cannot safely do the selection and restore, keep
   the existing binding. Apply the DOS ownership and I2C-host checks.
4. **Changes.**

   | Object | Change | Saved original | Restored by |
   |---|---|---|---|
   | DOS boot files and driver directory | Use section 5.2. | First DOS originals | `RDCHUNIN.EXE` |
   | Windows mouse selection (I5) | User selects the RDC OEM mouse with Windows Setup where qualified. | Record the prior mouse and retain the files/media Setup needs to reselect it. Save once any installer-edited original under I6. | User reruns Windows Setup and reselects the original mouse before removing RDC files. |

5. **Restart.** Exit Windows, reboot DOS if its resident or boot files
   changed, and start Windows with the selected mouse.
6. **Settings.** There is no Control Panel or Program Manager. Use
   `RDCHCFG.EXE` at the DOS prompt with the same `[RDCHID]` settings and
   live INT 2Fh path as section 5.2.
7. **Diagnostics.** Exit to DOS and read the device list, log or report
   with `RDCHCFG.EXE`. Check the Windows Setup selection separately.
8. **Upgrade.** Keep the first recorded original selection and DOS
   backups. Repeat OEM selection only where required by that release's
   documented Setup procedure. Preserve an intervening third-party choice.
9. **Uninstall.** Use the recorded release's public Windows Setup
   procedure and matching stock or OEM media to reselect the exact
   original mouse state (stock, OEM or no mouse). Start Windows and
   verify the binding and pointer or intended absence. Exit and resume
   RDCHUNIN for that tree and mode under section 3.2.
10. **Unattended.** Section 3.2 defines preview, pending and resume.
11. **Coexistence.** Keep existing Windows mouse ownership unless the
    documented OEM path can replace and restore it safely. DOS
    ownership and platform requirements carry through. USB work waits
    for rdc-usb-dos (roadmap Order of work and task 8.5).
12. **Guide.** Proposed `docs/using/install-win1-2.md`, numbered steps
    with screenshots for OEM selection and restore on each qualified
    real-mode release.
13. **Comparison.** USBWIN links the mouse module with .WUB/.WUO
    originals only when Windows Setup chose no mouse. A selected
    mouse stays. WinHID does the same on Windows 1.x (Q81 as amended;
    record 0010, section 6.14). Q81 covers public OEM selection and restore
    (usbwin:MANUAL.md, section 3; usbwin:src/bin-layout.txt;
    record 0010, Q31/Q39).

### 5.4 Windows 3.0 and 3.1/3.11 real and standard mode

1. **Run.** Exit Windows, then run `dos\RDCHINST.EXE` for the selected
   installation (`/W:dir`) or use normal DOS discovery (Q80).
2. **Package.** `dos/` supplies the resident, `RDCMOU.DRV`, the
   `RDCWHL.EXE` wheel helper, `RDCHCFGW.EXE`, the DOS tools and a
   Control Panel opener where available (record 0010, slice 10 and
   section 5).
3. **Preflight.** Check eligible mouse ownership, startup files, DOS
   dependencies and originals. Qualify Windows 3.0 separately on its
   own real/standard bootstrap and imports (Q82). Check only modes the
   installed version offers. If I2C keyboard D2h injection fails, refuse
   that keyboard route in real/standard mode and record the refusal.
   Check that the selected serial touch COM port is free and its
   Windows reservation can be restored.
4. **Changes.**

   | Object | Change | Saved original | Restored by |
   |---|---|---|---|
   | `CONFIG.SYS`, DOS payload, `RDCHID.INI` | Apply section 5.2. Write the selected serial touch port in `[RDCHID]`. | `CONFIG.WNU` per section 3 and first per-entry originals | `RDCHUNIN.EXE` |
   | `SYSTEM.INI` (I3, I6) | Select `[boot] mouse.drv=RDCMOU.DRV` for an eligible binding. Reserve the selected COM port with `[386Enh] COMnIrq=-1` where supported. Check reservation in each mode. | `SYSTEM.WNU` per section 3, original mouse line and original COMnIrq or absence. Preserve `Old386Mouse` semantics for any changed enhanced mouse line. | `RDCHUNIN.EXE` restores the owned keys. |
   | `WIN.INI` (I4, I6) | Add `RDCWHL.EXE` to `[windows] load=` where supported and start the status mode per section 11.4. Fill missing `[WinWheel]` keys under section 4.1. | `WIN.WNU` per section 3, prior list and key values or absence | `RDCHUNIN.EXE` removes the owned token and restores owned keys. |
   | Program Manager (I8) and Windows files | Add Settings and removal through the qualified section 5.1 worker (Q98). Pass the exact tree and real/standard mode to the DOS remover. Copy the mouse driver, helper, client and applicable applet. | Record owned entries and files. Preserve existing group items. | `RDCHUNIN.EXE` removes owned items and files unless files are kept with `/K`. |

5. **Restart.** Reboot DOS if its resident files or startup changed.
   Exit and restart Windows for the mouse binding and helpers.
6. **Settings.** Open the standalone RDC WinHID Settings program from
   Program Manager or its Control Panel opener where supported.
   `RDCHCFGW.EXE` uses the DOS resident settings file and control path.
   Use `RDCHCFG.EXE` after returning to DOS. For Windows 3.0 standard
    mode without DPMI, see the Status and calibration exception in
    sections 11.1 and 11.3.
7. **Diagnostics.** Use the Devices view, log and Save Report in the
   Win16 client, or the DOS report commands after exit. Record a
   D2h refusal without logging keyboard bytes (record 0010, slices 6,
   7 and 10).
8. **Upgrade.** Rerun setup for that Windows directory. Retain
   owned backups under section 3, first prior values and user settings. Keep one wheel
   startup token and one of each group item. Check before replacing
   any shared 3.x binary also used by enhanced mode.
9. **Uninstall.** Use the Program Manager item or exit Windows and
   run `RDCHUNIN.EXE /W:dir /MODE:REAL`. List and confirm the changes. Restore
   the saved mouse binding and prior COMnIrq, removing the key if
   originally absent. Keep unrelated startup tokens, INI changes and
   group items. Remove only the files and DOS entries unused by the
   remaining installed modes. Reboot DOS and start Windows.
10. **Unattended.** Use section 3 with the explicit real/standard mode and tree for removal.
11. **Coexistence.** The shared mouse driver reads the DOS mailbox in
    real/standard mode. Leave a foreign pointer binding and an existing
    serial mouse alone. Serial touch supplies plain pointer input on the
    one configured COM port. BIOS keeps the PS/2 keyboard. DOS fallback
    for an I2C keyboard without working D2h stays DOS-only.
12. **Guide.** Proposed `docs/using/install-win3-real-standard.md`,
    numbered steps and screenshots, with Windows 3.0 qualification and
    precise mode limits.
13. **Comparison.** Carry the SYSTEM.INI mouse swap, wheel startup,
    Program Manager group and DOS uninstall handoff from USBWIN.
    Check 3.0 independently. USBWIN documents WIN30FIX.COM for its
    Windows 3.0 standard-mode startup with XMS above 16 MB. That is
    a qualification case, with any WinHID bootstrap change subject to
    Q82. This release supplies its own non-USB input path. The 0.1.9.0 Windows USB package places 3.x outside
    its release. (usbwin:MANUAL.md, section 3;
    usbw:releases/0.1.9.0/readme.txt; record 0010, slices 3 and 10.)

### 5.5 Windows 3.x enhanced mode

1. **Run.** Run `win1-3\SETUP.EXE` in Windows. Select the optional
   feedback and touch API, and the DOS package for return to DOS, if desired.
   Q80 includes enhanced-mode dispatch from DOS. Qualify Windows 3.0 separately under Q82(a); use a documented
   3.0-specific bootstrap if needed and verified for the offered mode.
2. **Package.** `win1-3/` supplies `RDCHID.386`, the same
   `RDCMOU.DRV` as `dos/`, `RDCWHL.EXE`, `RDCHCFGW.EXE`,
   the applet, shared RDCHWIN.EXE and RDCHUNIN.EXE, `RDCTHLPW.EXE`
   and optional `RDCTAPIW.DLL`. Get any paired DOS payload from `dos/`
   (record 0010, section 5).
3. **Preflight.** Check version and documented VMM services, mouse
   ownership, original files and settings path (record 0010 Q33, decided (a)). For I2C require
   compatible platform Windows bus services. Decline that component
   if absent. Apply the DOS host and resident checks for any paired
   install. Validate serial port and IRQ ownership before reserving
   a named port. Record any refusal (record 0010, slices 4 and 9).
   On a mixed-mode tree replace shared [boot] mouse.drv only if the
   verified DOS resident is installed by this plan or already present
   for every affected mode of the tree. Otherwise keep the original
   binding, offer only changes that preserve its delivery, and have
   Setup explain the resident requirement (Draft).
   Held until the Win16 installer owner proves safe mixed-mode input
   under 5.8/8.22: shared mouse replacement without that resident.
4. **Changes.**

   | Object | Change | Saved original | Restored by |
   |---|---|---|---|
   | `SYSTEM.INI` (I3, I6) | Add a static `device=...\RDCHID.386` entry under `[386Enh]`. Select the shared `[boot] mouse.drv=RDCMOU.DRV` only under step 3's mixed-mode gate, edit the enhanced mouse binding as required by the documented mode path, and reserve the configured COM port if serial touch is selected. | `SYSTEM.WNU` per section 3, first original `mouse.drv`, `Old386Mouse` for a changed `[386Enh] mouse=`, and prior `COMnIrq` or absence | enhanced remover removes the static entry and restores still-owned keys when the last user of each edit is removed. |
   | `WIN.INI` (I4, I6) | Add the wheel helper to `[windows] load=` and missing `[WinWheel]` keys under section 4.1. Register `RDCTHLPW.EXE` for status and applicable feedback or serial first use per section 11.4. | `WIN.WNU` per section 3 and prior values or absence | enhanced remover removes owned tokens and restores owned keys. |
   | Windows files and Program Manager (I8) | Stage the static driver, shared mouse front end, client, wheel helper, enhanced remover and RDCTHLPW.EXE. Offer RDCTAPIW.DLL separately. Create Settings and removal items under section 5.1 (Q98). | Ownership of each file and group item | enhanced remover removes owned items and unused files, subject to `/K`. |
   | Settings and optional DOS boot | Supply a bounded explicit path to one canonical `RDCHID.INI` per stack, paired or static-only. Validate it and load settings through a documented startup service before admitting input (record 0010 Q33, decided (a)). Follow record 0013 section 9.1 for a pending canonical INI creation or update without a qualified Win16 writer. Stage or install the DOS package for a usable return to DOS when selected. | Existing values and path, plus section 5.2 originals for paired DOS | enhanced remover restores touched values and removes only the selected mode's dependencies. |

5. **Restart.** Exit and restart Windows to load or remove the static
   image and helpers. If paired DOS files or startup changed, reboot
   DOS before restarting Windows to load the new resident.
6. **Settings.** Open `RDCHCFGW.EXE` from Program Manager or the
   Control Panel opener. Setup resolves the canonical file for both
   static-only and paired use before input starts (record 0010 Q33, decided (a)).
   The client uses the enhanced control path while the VxD owns input.
7. **Diagnostics.** Use the Win16 Devices and log views and Save Report.
   Confirm enhanced image identity rather than interpreting a resident
   report as the VxD report. The planned control discovery uses INT 2Fh
   1684h and the PM/V86 API (record 0010, slices 6 and 10).
8. **Upgrade.** Run the enhanced Setup again. Preserve first originals
   and the canonical settings path, update compatible shared binaries
   together and avoid duplicating static entries, helpers or group
   items. Recheck an optional paired DOS install before changing it.
9. **Uninstall.** Use the independently packaged RDCHUNIN.EXE from
   DOS for the selected enhanced tree, including a static-only install.
   The install record lists the owning and dependent modes for each
   file and edit: DEVICE line, loader/core/modules, RDCMOU.DRV,
   canonical INI, [boot] mouse.drv, [386Enh] device and mouse entries,
   serial COMnIrq, WIN.INI tokens and keys, and shell items. Remove
   only the requested mode and restore shared items after the last
   user under section 3.3. Inspect records and rediscover bindings
   across all trees, including 1.x/2.x. Keep the resident and startup
   while any recorded or detected binding needs them. Retain recovery
   data when ownership is ambiguous. Section 5.1 governs shell
   registration and safe exit before DOS removal.
10. **Unattended.** Use the real-DOS entry in section 3 under Q80(a).
11. **Coexistence.** The shared `RDCMOU.DRV` selects the enhanced
    callback or the DOS mailbox by mode. Keep the existing pointer
    usable on a mixed-mode tree without the mailbox (step 3).
    Suspend paired DOS delivery
    before the static image claims input. On enhanced exit release
    synthetic holds and resume DOS with fresh device state. VKD keeps
    the PS/2 keyboard. Keep the platform bus services, avoid duplicate
    platform input claims and leave conflicting third-party mouse
    or COM ownership alone. The VxD owns the input it supplies to
    enhanced DOS boxes (record 0010, slices 1, 3, 4 and 7 to 9).
12. **Guide.** Proposed `docs/using/install-win3-enhanced.md`, numbered
    steps with screenshots for Setup, optional touch, return to DOS
    and removal.
13. **Comparison.** Carry USBWIN's settings and uninstall access through
    a Program Manager group and its DOS handoff. Use a static
    `[386Enh]` entry and one shared mouse binary for 3.x modes. The
    0.1.9.0 package's per-system layout and Windows Setup entry are
    relevant precedents. Its supported systems start after DOS and
    Windows 3.x. (usbwin:MANUAL.md, section 3 and usbwin:src/bin-layout.txt;
    usbw:releases/0.1.9.0/readme.txt; record 0010, section 5.)

### 5.6 Installer checks before release

Record the first install, repeated install and uninstall on each
advertised path. Compare the owned entries and original bindings after
removal, including absent keys, menu branches, a later unrelated edit
and a missing or incompatible platform host. Check the rdc-usb-dos
signature refusal before writes and the serial COM reservation and
restoration. Qualify MS-DOS and FreeDOS separately, 95 and 98 DOS 7
handover, and Me DOS-box delivery. Check each qualified 1.x/2.x OEM
restore and 3.0 bootstrap separately. For paired 3.x verify real or
standard input, enhanced entry, a DOS box and return to DOS with one
active owner throughout. Record those observations in docs/testing/
before closing the roadmap rows (record 0010, sections 2 and 4).

## 6. Windows 95, 98 and Me

### 6.1 Windows 95 RTM and OSR2 (folder 95)

1. **Run Setup.** Extract the whole package and run 95\SETUP.EXE without arguments from the running copy of Windows 95. Its plan offers the non-USB installation, the opt-in DOS driver for MS-DOS mode, and the Draft component "USB touch screens, touch pads and game pads (WDM)". Section 8 describes USB devices and their installation. See step 10 for unattended switches. (Record 0001, decision 26 and row I13; roadmap 5.8 and 8.7.)

2. **Package.** Use the 95/ manifest in section 4, hosted USB in section 8 and the opt-in DOS payload from dos/. Root readme.txt routes to the family guides.

3. **Before changes.** Identify RTM or OSR2. Held until the 9x serial and installer owners settle VCOMM ownership and debug-port refusal in the T5 design (5t.7), reconciling record 0007 section 3 with record 0002 section 5.2: serial touch selection. Check package files, live owners and all required originals before binding. Compare the SYSTEM.INI [boot] mouse.drv basename without case, path, surrounding blanks or one matching pair of quotes. MOUSE.DRV and RDCMOU.DRV qualify for full install, with valid saved mouse values required for the RDC reinstall. With a foreign driver use the VxD-only plan and the existing mouse-driver notice in docs/using/rdchid-install.md, "Installer messages". Missing, ambiguous or self-referential originals cause a backup error. Apply record 0019, section 4's older platform input refusal on install or retry. (Record 0007, sections 4 to 7; docs/using/rdchid-install.md.)

   The non-USB procedure is shared by retail and OSR2. Retail lacks native USB support. The USB component on both editions requires separately installed rdc-winwdm 1.5 or later. Install the host and required USB bus stack and restart before applying the component. Check the WDMKIT StaticVxD registration and the file it names (WINWDM.386). Section 8 owns the detection and refusal text, following usbw:docs/using/install-winwdm.md, "rdc-winwdm prerequisite for the ordinary installer" and "Limits inherited from rdc-winwdm". The usbw-hosted route is unavailable with the OSR 2.1 USB supplement and NTKERN.VXD; use section 8 and Q87 for the independent non-USB plan. Q87 governs a missing host. Apply selected non-USB changes before the selected USB component. The DOS component uses section 5.2's Windows profile inspection and real-DOS loader admission.

4. **Changes and originals.** This table also applies to 98 and Me where indicated. Reuse the installer rules in docs/using/rdchid-install.md and record 0007, sections 4 to 6.

| Object | Change | Saved original | Restored by |
|---|---|---|---|
| RDCHID.VXD and HKLM\System\CurrentControlSet\Services\VxD\RDCHID | RDCSMBD.INF [RDC.StaticInstall] copies the VxD to the Windows system directory and writes StaticVxD=RDCHID.VXD and Start=0, even without an SMBus devnode | Preserve any existing rollback records | Setup removes the static registration and files after INI and binding restores |
| SYSTEM.INI mouse values and pointer files | Full install writes [boot] mouse.drv=RDCMOU.DRV and [386Enh] mouse=*vmouse, msmouse.vxd (record 0033 section 5). RDCMOU.INF copies RDCMOU.DRV and RDCWHL.EXE when binding PS/2. With no PS/2 instance, Setup copies both into the system directory before editing the INIs | Full original values or absence in [RDCHID] (OldMouse, OldMouseDesc, Old386Mouse). OldMouse is required | Setup restores still-active RDC values while RDCMOU.DRV is selected. See step 9 for platform fallback |
| PS/2 pointing devnodes | RDCMOU.INF sets DevLoader=RDCHID.VXD and IRQ 12 LogConfig. Assign a free class key when the live key is shared | Enum and class pair, including subkeys and Enum Driver, per instance. Use RDCHPS.* (RDCHPS.REG, RDCHPS.BAK, RDCHPS.PRE) and the per-instance pairs. | Setup restores still-owned instances as in step 9 |
| SMBus PCI\CC_0C05 devnodes | RDCSMBD.INF explicitly binds controllers with no DevLoader. Refuse controllers bound to PLAT.VXD. Assign a free class key when shared. The VxD refuses unsupported chips at runtime with reason 40 | Previous INF and driver, or explicit unbound state, by instance | Setup restores still-owned instances as in step 9 |
| WIN.INI [WinWheel] | Write missing RDCWHL settings under section 4.1 | First typed entry or absence per key | Restore or keep settings per section 3.3 |
| WIN.INI [windows] load= and run= | Add RDCWHL.EXE to load= unless either list starts it. Use its bare name if the system directory contains a list separator. | Keep any existing [RDCHID] helper recovery record. Record creation of load= | Setup removes its RDCWHL tokens from the startup lists. Keep unrelated entries in order and copies in other directories. Remove an empty load= created by Setup |
| HKLM\Software\RDC\WinHid | INFs fill missing defaults, including empty Options, DebugLevel 1, Ps2Poll 0 and touch defaults. SerialTouch is seeded off; 9x serial support is pending | INFs preserve existing settings | Setup always removes Diagnostics; apply Q100 to the remaining settings |
| Setup integration | Add/Remove Programs, Start menu item, Control Panel opener and per-user RDCHMON startup (section 11.4) | Setup records its installed entries and files (proposed for tasks 5.7 and 5.8) | Setup removes its entries and files through Add/Remove Programs |
| Main CONFIG.SYS, AUTOEXEC.BAT and DOS payload (95/98 opt-in) | Edit CONFIG.SYS and inspect AUTOEXEC.BAT under section 5.2, using dos\ payload | First main-profile originals | Section 5.2 real-DOS removal handoff |

5. **Restart.** Setup asks for a Windows restart after installing, upgrading or removing the 9x driver stack. Queue in-use replacement and deletion in the Windows WININIT.INI [rename] section (NUL as destination for a deletion), preserving unrelated entries, in an order that keeps the interruption rule of section 3.5.9. Windows completes the queued work at the next start. (src/vxd/installer/winsetup.c, wininit_queue and file staging; record 0007, section 4.)

6. **Open settings.** The Start menu item "RDC WinHID Settings" and the Control Panel applet both open the standalone RDC WinHID Settings program, RDCHCF32.EXE. RDCHID reads its own Options at startup from HKLM\Software\RDC\WinHid. Restart after changing those switches. (Record 0001, decision 26; record 0007, section 10; docs/using/rdchid-options.md.)

7. **Diagnostics.** Use the Devices and Why view and the log viewer in RDCHCF32. Draft export labels and CLI routes follow section 3.4. For 95 RTM and OSR2 qualify START /W on each edition as a wait only; use section 3.1 for a propagated result (docs/using/rdchcf32.md).

8. **Upgrade in place.** Run the new 95\SETUP.EXE inside Windows. Preserve originals and apply section 3.3 to settings. Apply record 0019, section 4 before any retry. Verify the originals for already-owned devices and keep their bindings. Save each newly eligible instance before rebinding it. If a legacy RDCHPS.* export omits Driver, recover it from the sole saved Enum/class pair or a live Driver value naming the saved class section. Stop if ambiguous. A VxD-only retry preserves earlier originals and bindings. Restart for queued files. (docs/using/rdchid-install.md; record 0007, section 4.)

9. **Uninstall and restore.** Use Add/Remove Programs (a clean VxD-only
   install registers the same entry, limited to the VxD and its rollback
   record, so the remover finds its record there). Apply the
   per-object rules in docs/using/rdchid-install.md and section 9's
   mixed handback, including live owner and required-file checks
   before writes. Qualify the commit boundary under section 7.1.
   Restore the Windows PS/2 Enum/class pair from the saved per-instance
   pair or RDCHPS.*. Restore the saved SMBus binding or unbound state,
   except that an obsolete saved PLAT binding is cleared for redetection
   (record 0007, section 4). Restore still-owned mouse settings and helper
   tokens independently. Keep originals through
   WININIT completion and verified pointer delivery. Sections 5.2
   and 8 govern optional component removal.

10. **Unattended.** Use section 3.1, with section 9 for full-plan, retry and takeover refusals.

11. **Coexistence.** VxD-only copies RDCHID.VXD and writes only its static registration, rollback bookkeeping, the Add/Remove Programs entry with the installed remover (kept as it is on a retry over a full install) and the no-clobber WinHid settings defaults of RDCSMBD.INF [RDC.StaticInstall] (record 0007, section 4), which removal keeps under the retention default and deletes with /PURGE, except Diagnostics, which removal always deletes; no mouse, wheel, client, opener, agent, Start, profile cleanup or full-install rows. USB is absent from VxD-only plans, including retries over a full install. Preserve prior full-install bindings, files, integrations and rollback records; test a VxD-only retry over a full install. A foreign mouse driver holds pointer routes unless the RDC client registers. Third-party PS/2 and SMBus owners keep their instances. RDCHID stands down for WINUSB 1.4 (reason 2) and checks platform flags and ownership again at runtime (reason 3 for competing platform input). PS/2 and SMBus can run without the platform. I2C HID is the VxD's direct route through the platform controller and compatible bus table, with no WinHID I2C devnode. Apply section 9 before enabling the WinHID I2C client. On RTM and OSR2, RDCWHL delivers WM_MOUSEWHEEL where USER32 supports mouse_event with MOUSEEVENTF_WHEEL (the wheel update). Otherwise use WM_VSCROLL, also used for Win16 and older Win32 programs. Check both 95 editions. (Record 0007, sections 4 to 7; record 0001, section 20.2.)

12. **User page.** Proposed docs/using/install-95.md, with numbered steps and screenshots for Setup, restart, settings, diagnostics, upgrade and removal. Link to docs/using/rdchid-install.md, docs/using/rdchid-options.md, and the DOS and USB guides.

13. **Precedents.** USBWIN uses INSTUSB from DOS or a DOS box, changes the mouse driver and starts its wheel helper via WIN.INI. Its optional DOS install edits CONFIG.SYS and its locked-file work uses WININIT.INI. WinHID uses the same startup and deferred-file conventions with its Windows Setup and static registry registration. usbw has a 95 folder and a separate hosted prerequisite. WinHID's host decision applies to a selectable USB function component alongside an independent VxD (Q87). (usbwin:MANUAL.md, sections 3 and 3b; usbwin:src/bin-layout.txt; usbw:releases/0.1.9.0/INTEGRATE.TXT; usbw:docs/using/install-winwdm.md and older-systems.md.)

### 6.2 Windows 98 first edition, 98 SE and Me (folder 98-me)

1. **Run Setup.** Extract the whole package and run 98-me\SETUP.EXE without arguments from within Windows. The folder serves all three editions. Offer only shipped and qualified native USB subcomponents (Q83, section 8). Touch requires record 0002 section 5.4's pointer/class qualification before T3 work and the Draft Chicago RDCTOU9X.INF from task 5t.5. Either 98 edition offers the opt-in DOS driver for MS-DOS mode. On Me omit that choice under row I13. See step 10 for switches. (Record 0001, decision 26; record 0002, section 8; roadmap 8.7.)

2. **Package.** Use the non-USB list in Windows 95 step 2, with the level's SETUP.EXE in 98-me\, the settings executable from tools\ and the optional Windows 98 DOS files from dos\. Section 8 owns its WDM payload and edition-specific requirements.

3. **Before changes.** Identify first edition, SE or Me. Apply the non-USB checks, full or VxD-only plan and platform refusals from Windows 95 step 3. Apply section 9 to each full plan and retry, including readiness of the platform I2C export. First edition and SE share the VxD procedure. First edition uses its own native WDM stack and is checked as first edition for USB eligibility. On 98 and Me use native WDM. Establish the USB bus stack first if needed, apply the selected non-USB changes, then apply the selected USB component. See section 8 for detection and refusals. (Record 0007, section 4; record 0002, sections 8 and 14; usbw:docs/using/install.md, "Windows 98 first edition".)

4. **Changes and originals.** Use the table in Windows 95 step 4 for the INFs, devnodes, static registration, mouse driver, helper, INI edits, saved originals, settings and Windows entry points. Apply the CONFIG.SYS row only on 98 if selected. Stock Me has no CONFIG.SYS real-mode driver startup (record 0001, row I13). The USB component applies its own changes.

5. **Restart.** Use the same WININIT.INI [rename] processing, qualification (section 3.5.9) and restart as in Windows 95 step 5. Check the restart and restored pointer separately on first edition, SE and Me.

6. **Open settings.** Use the Start menu item "RDC WinHID Settings" or the Control Panel opener for RDCHCF32.EXE. Use the settings and restart rules in Windows 95 step 6.

7. **Diagnostics.** Use Devices, Why, the log viewer and the saves in Windows 95 step 7. The report identifies the Windows version and build as well as the VxD and device evidence. (Record 0007, section 10.)

8. **Upgrade in place.** Run the new 98-me\SETUP.EXE from Windows and use the original-preserving upgrade in Windows 95 step 8. Keep settings, add originals for new instances before binding, and restart to apply any queued file work.

9. **Uninstall and restore.** Use Add/Remove Programs and the exact restore in Windows 95 step 9, including the platform uninstall order, live DevLoader rechecks, WININIT.INI and restart. On Windows 98 the selected DOS component uses section 5's removal and restore rules.

10. **Unattended.** Use section 3.1 and section 9. On Me the DOS component is unavailable.

11. **Coexistence.** Apply the PS/2 and SMBus ownership checks and platform-controller requirements in Windows 95 step 11. RDCHID.VXD serves I2C HID on first edition, SE and Me (record 0001, section 20.2). RDCWHL uses WM_MOUSEWHEEL for wheel-aware applications and WM_VSCROLL for older ones. Me DOS boxes get pointer and keys through Windows' virtual mouse and VKD. Row I13 excludes loading the DOS driver inside a box with DEVLOAD. (Record 0007, sections 5 to 7.)

12. **User page.** Proposed docs/using/install-98-me.md, with numbered steps and screenshots covering all three editions, including the 98 MS-DOS mode choice and the Me DOS-box path. Link to the shared install and options guides and the DOS and USB guides.

13. **Precedents.** USBWIN uses the same pointer and wheel startup pattern and WININIT.INI deferral. WinHID applies those conventions through Windows Setup and restores its own per-instance bindings. usbw groups 98 and Me in 98-me, uses the first edition's native WDM, and carries an edition-specific controller INF in 98-me\fe. WinHID shares the VxD procedure across 98 and Me and leaves USB controller setup to the USB stack. (usbwin:MANUAL.md, sections 3 and 3b; usbw:releases/0.1.9.0/INTEGRATE.TXT; usbw:docs/using/install.md, "Windows 98 SE and ME" and "Windows 98 first edition".)

## 7. Windows NT: 3.1 to 4.0, 2000 to 7 x86 and x64

### 7.1 NT installation rules shared by all three folders

The following is proposed for task 5.8. The package layouts follow
roadmap task 8.7 and record 0001, decision 26. Driver registration and
branding follow record 0008, sections 2 and 6.4, and the files in
src/nt/inf. Paths beginning with Services below are under
HKLM\SYSTEM\CurrentControlSet.

Before changing a driver or binding, Setup records the original value
or its absence, its type and data, and any device binding, filter
position, or published INF it will need to put back. Keep that
first-install record across in-place upgrades. Record the changes as
they are made so a failed or interrupted operation can be reversed or
retried. Check the install source, administrative access, OS and
architecture, inventory and any required host before making changes.
Use section 3.1 for affected components and independent work.
Review the change plan in interactive Setup.

Platform takeover follows record 0001, section 7.7, and record 0008,
sections 2 and 7.2. If the combined development service platnt is
installed, Setup refuses even if its Start is disabled. Draft message:
"The platform development driver platnt is installed. Remove it using
the platform's instructions, restart Windows, then run Setup again."
Where platnt also supplies the I2C controller, arrange the separate
platform controller before installing I2C HID. No takeover is made of
the combined image. For selected replacements, copy supported settings
from platps2, platsmb and plathidi into the corresponding
Services\<RDC service>\Parameters and disable replaced input services (Start=4), saving their original
Start values. Exclude every owner in the port transaction from this
common disable step; keep platform bus, GPIO and ACPI services enabled. Keep the old Parameters
for handback and apply sections 3.3 and 9. On Plug and Play systems, remove the old platps2 entry
from the i8042prt mouse's UpperFilters at takeover and withdraw the old
competing input INF, notably the one matching PLATI2C\HID, before
binding the replacement. Preserve unrelated filter entries, the old
filter's position, its INF source and the old binding for rollback.
For an SMBus takeover or handback, disable the departing owner and
verify a stand-down boot before enabling the arriving owner. Apply
the same ordering in recovery. For I2C takeover, require evidence that
the platform client has already stood down. For I2C handback, verify
the stand-down boot before restoring the saved platform Start. The
stock PS/2 exception is the qualified S0-S4 skew rule below. An
adapter's related writes may describe an exact projection of the
same ordered service transition. Refuse collateral changes to a
different input owner or its service configuration.

The platform I2C bus, GPIO and ACPI services stay in the platform.
I2C HID needs the platform bus interface. PS/2 and SMBus need no
platform run-time driver, except that the legacy SMBus ACPI ID query
can use the platform where applicable (record 0001, "Dependencies";
record 0008, section 3).

Upgrade runs from the new package over the installed one. Keep existing
machine and per-user settings using section 3.3 default migration,
and keep the original handback record. Update owned bindings and replace loaded files
at restart as needed. On NT 3.1 to 4.0 no replacement at the next start is
qualified, so Setup puts the new RDCPS2.SYS, RDCSMB.SYS or RDCHIDI.SYS at
the name during the run, over a file it recorded as its own, and asks for the
restart that loads it. A file that is not the recorded one stays and holds its
component. The old file is never deleted first:

1. The new file is written under a temporary name in the drivers folder,
   flushed and read back.
2. A second copy is written, and Session Manager is told (MoveFileEx, delayed
   until the next start; the list flushed and read back) to move that copy to
   the driver's name, which it does only where nothing has the name. Where this
   cannot be recorded the old file is not touched and the component is held.
3. One rename replaces the file at the name. Where Windows refuses that, the
   old file is deleted, or renamed aside where it cannot be deleted either,
   and the new one takes the name.
4. The name is flushed and the copy deleted, so the entry moves nothing. Setup
   does this at every end of the step that leaves a file at the name, also a
   refused or failed one. NT 3.x keeps the list as a key with one value for each
   source: there only the move is recorded, and Setup removes its own value.

A power cut can leave no file at the driver's name only on FAT, where the
replacing rename is not one step on the disk, or on the fallback way. What the
user sees then is in the good case one start without the keyboard, while Session
Manager puts the driver in place; switch off and on once more. That is not
certain on FAT: the cut can leave the name with damaged contents, which the
recorded move does not replace, or the power can fail again before the move is
on the disk. The keyboard then stays dead until the driver is copied to the
drivers folder from a DOS disk. A cut can leave a temporary or a
renamed file in the drivers folder that nothing loads. A bus driver that Setup
put there stays through an upgrade. Both releases so far carry the same platform commit. A release whose bus driver
really changes has to replace it the way the other loaded drivers go, at the
next start by the recorded move; this Setup does not do that. The I2C driver
takes the bus driver's table only at its exact version and at no less than its
own size, so a pair that does not fit serves no I2C device. Repeat runs must leave one agent entry and one
copy of each filter. On failure restore the pre-run state or keep
enough of the record and files to finish recovery. On uninstall, stop
the agent, remove its owned logon entry and the package's shell entries,
and remove the new input bindings or disable the new legacy services.
Restore saved platform Start values, INF and binding, and the old
filter position, subject to sections 3.3 and 9 and the port transition.
Under Q100(a), export owned settings and calibration from Parameters for each retired service under HKLM\Software\RDC\WinHid\Retained\<service> (Draft) before removing its service key and image. Keep Type and ImagePath valid until the service is removed. Reinstall registers the service, re-applies retained values using section 3.3 migration, and consumes the export after successful readback. /PURGE removes the retained values and calibration. Always remove the retired service's Diagnostics with its key. An INF device removal alone cannot do this (record 0008, section 6.4). Keep the recovery record until Windows can use the restored input path.

On NT 3.x and 4.0 the calibrations that the calibration program saved are not part of the record: their subkeys can have longer names than the record holds, and Setup does not list what is below the Calibration and CalibrationStatus subkeys of RDCPS2, RDCHIDI and the hosted RDCTOUCH. Before one of these drivers is removed Setup moves them, whole, to HKLM\Software\RDC WinHID calibration\<service>, and copies them back when the driver is installed again. The drivers that were there before a change get their copy back after it, whatever its result; a driver the change adds gets one too unless the change was undone, whatever else its result, so that it reads the fit at its next start; since a key Setup did not create would stop an undo, its calibrations are moved aside again before a change is continued or undone. A copy goes back only into a Parameters key that is there. The moved copy goes only when the change is done. A value saved again in the meantime is kept. /PURGE deletes the moved copy. Setup holds its lock from the move until the fits are back. Limits: a copy that cannot be written back stays there until a later change reaches this step, and a calibration saved while Setup removes its driver, by a program that does not take the lock, can be lost. After a removal that was cut off, a Last Known Good start and a resumed removal, an older fit of the same binding can replace the newer one.

A driver image staged for restart belongs to the installation even
before its service is selected. Removal restores that image without
an owner transition for an absent service. Preserve a qualified
byte-equivalent image that was present before Setup. Retained
settings and calibration remain eligible for explicit purge after
the corresponding service is gone. A Parameters value shared by
multiple installed components stays in place until the last owner
retires.

Record the qualified absence of Diagnostics when staging a new
service. An adapter may attribute a later Diagnostics subtree to
the installed driver only if it can qualify the live service and
the complete driver-authored subtree against record 0008, section
6.4, including the absence of foreign descendants or independent
edits. Preserve unqualified subtrees. Restore any qualified
preexisting original through its exact saved image.

Use the Windows grammar and results in section 3.1, including the
deterministic signing-prompt refusal. Apply section 9 to NT full plans
and retries. For removal compare each object under section 3.3.

#### Port ownership transition

For NT 3.1, 3.5, 3.51 and 4.0, RDCPS2 replaces the controller
owner and serves both PS/2 ports. Stage its image and registry
settings with Start=4. Before changing i8042prt, record which
stock or platform service owns each port and prove on that OS
that RDCPS2 can start, claim the controller, attach both required
class streams and leave a keyboard and pointer usable at logon.
Use record 0001 section 7.1 and record 0008 section 7.2 admission
and class rules. On NT 3.1 the class drivers read every port once
ConnectMultiplePorts is 1, which rdc-usb-windows sets for its USB keyboard
and RDCPS2 sets too, so the PS/2 switch is admitted beside a USB or other
second keyboard port. An I2C keyboard alongside another keyboard is
admitted there in the same way: Setup sets Kbdclass ConnectMultiplePorts for
RDCHIDI and leaves its DisableKeyboard at 0, as on NT 3.5. Where no PS/2
keyboard port is there (a USB keyboard alone, also beside a PS/2 mouse), Setup writes DisableKeyboard 1 as
before: the activation and restart checks count only i8042prt or RDCPS2. NT 3.1's service
manager takes only the service values that differ; Setup never passes the
whole configuration to ChangeServiceConfig there. Each of the group, the
dependencies, the image path and the display name alone completes on NT 3.1;
only the call with every value stops the service manager.
On NT 3.5, 3.51 and 4.0 require per-version proof for any needed
multiple-port attachment and check ConnectMultiplePorts for the
affected class. Refuse the PS/2 switch with a Draft reason wherever
admission or the required multi-port rule cannot be shown. On
2000 through 7 keep i8042prt and its keyboard; verify both paths
with the mouse-only filter or independent class child plan.

Two limits of the NT 3.1 I2C keyboard, both for a PC whose kind of keyboard
is changed between two Setup runs; from the source, not run. Each leaves the
PC starting and typing.

- Installed with a PS/2 keyboard port under i8042prt, the PS/2 keyboard then
  replaced by a USB one: removing the I2C driver is refused before anything
  is written for it (the planner keeps RDCHIDI and its class values and
  blocks it with the recovery reason; other components follow their own
  rules). The USB keyboard keeps serving through Kbdclass as before, and the
  removal is admitted again once the PS/2 keyboard is back.
- Installed where no PS/2 keyboard port was read, a PS/2 keyboard added
  later: it is served from the next start by the driver that serves the PS/2
  keyboard port on that PC: i8042prt as Windows NT set it up, or RDCPS2
  where it is installed (it takes the port whether or not a keyboard
  answered at its start). Setup disables i8042prt only as it enables RDCPS2
  in its place, so it takes this from no PC: a PC that already had no driver
  serving its PS/2 keyboard port before Setup still has none.
  A later run that keeps or changes RDCHIDI's DisableKeyboard affects only
  the I2C keyboard, from the next start, and may not ask for that restart.

Stage files, class settings and the recovery record before either
direction. Save exact typed Start values or absence, control-set
identity, class state and the live owner for RDCPS2, i8042prt and any
displaced platform owner. Setup asks for no second bootable system.
The bar is that after an interruption at any write Windows starts
with the old or the new driver complete, keyboard and pointer work,
and a rerun completes or cleans up. The states S0 to S4 below meet it:
each of them boots with one owner that serves both ports.

The enabled-owner predicate is a recorded original port service
configured to start (Start 0 through 3) in the boot control set.
Treat a missing or unreadable required value as unresolved. For the
stock i8042prt case RDCPS2 enforces this predicate before any
claim even if it starts first: while i8042prt has a Start of 0 to 3,
or its Start cannot be read, RDCPS2 creates no input port and leaves
the class values alone. On NT 3.1 a class driver could otherwise take
a port without input instead of the stock one. Record 0008 section 7.2's live
\Device\PlatPs2 marker alone cannot prove this for platps2.
Held until the NT driver and installer owners qualify a pre-claim
guard or a proven publication-before-claim start order in both
directions (0008 section 7.2 and 5.8): platform-owned legacy ports.

For the stock i8042prt on NT 3.1 to 4.0 Setup reads what admits the
switch from the running system. A value it cannot read refuses, and
the plan says why in a sentence.

| Reading | Admits |
|---|---|
| HARDWARE\DEVICEMAP\KeyboardPort and PointerPort | Both maps read (an absent map means no such port) and a keyboard port of i8042prt. Ports of other drivers, such as hosted HID or Sermouse, are normal on NT 3.1 to 4.0; on NT 3.1 an I2C keyboard beside the PS/2 keyboard is refused. |
| i8042prt, Kbdclass, Mouclass | Start 0 or 1, so that the next boot loads them, and i8042prt and Kbdclass running. Mouclass may be stopped on a PC without a pointer. The images their ImagePath names are present. |
| ConnectMultiplePorts of both class drivers | Absent or a DWORD. Setup records both rows and writes 1 before RDCPS2 would. Removal gives the originals back, except where another driver's port of that class is present, or where rdc-usb-windows's driver host (or its older driver) is installed to start or cannot be read, since its ports are there only while a device is attached: then the row stays 1 and Setup drops its ownership. A 1 left in place does no harm; one taken away can stop a USB keyboard. |
| Ps2, DisableKeyboard, DisableMouse in RDCPS2's Parameters and in the retained settings | Absent, or Ps2 on and both Disable values off. |

After the switch the record decides instead, so that removal works when
RDCPS2 did not start. Immediately before each write Setup reads the other
owner again: i8042prt is disabled only while RDCPS2 is enabled and its
image is present, RDCPS2 changes only while i8042prt is enabled, and
i8042prt can always be enabled.

The check boot needs nobody at the PC. RDCPS2 is accepted when it runs,
i8042prt does not, and RDCPS2 answers that it serves the keyboard port,
and the pointer port if i8042prt had one before the install, each with
its class driver connected (record 0007, section 8.4). i8042prt is
accepted when it runs, RDCPS2 does not, and it published a keyboard port.
A keyboard that misses the start, behind a KVM for example, keeps its
port under RDCPS2 and works from its first key on; only the check boot
asks that it answered.

A device the computer lacks is not offered on NT 3.1 to 4.0, and the plan
says that it was not found; it holds nothing back and leaves the result
at 3 and then 0. HID over I2C needs the platform's bus driver plati2c.
Without that service Setup leaves I2C out unless `/I2C` asks for it, and
then brings the bus driver itself (record 0019, section 4). The bus driver has no answer
for a program about the devices behind it, so with plati2c installed Setup
offers RDCHIDI, which stays idle where it finds none. Only the running RDCPS2
can ask a touch pad whether it has an SMBus side (Synaptics InterTouch,
or an Elan pad with a companion address), so the first install says that
Setup looks later, and a run after the restart adds the SMBus driver to
the selection when RDCPS2 answers yes. NT 3.1 is treated as 3.5 to 4.0
here: RDCSMB adds a pointer port only. RDCSMB may be enabled or disabled at any time: it
borrows the pad from RDCPS2 only after the pad has answered on SMBus,
and RDCPS2 keeps or gets back a pad that did not. Its check boot asks
that RDCSMB runs and answers and that RDCPS2 did not lose the pad on the
way back from SMBus. A removal needs neither the pad nor the bus.

RDCHIDI is registered through SCM like the other two drivers. It has no
DependOnService: SCM refuses a service dependency on a driver that starts
with Windows (error 87), and one written into a disabled registration
that is enabled later is gone from SCM's list after the restart, while
the driver runs (read on NT 3.51 and 4.0). The group order puts plati2c
(Base) before RDCHIDI (Pointer Port). It adds devices and takes none from another driver, because
Setup refuses a PC that still has the platform's old input drivers. Its
check boot asks that RDCHIDI runs and answers while plati2c runs, and
that Kbdclass runs with i8042prt or RDCPS2, so that the keyboard behind
the controller still works. Nobody has to press a key. The typed registry
route and the timed checks of section 7.6.8 apply only to a takeover from
plathidi, which is not offered.

Before arming each state, require valid class attachment and the
required keyboard and pointer stream for the owner that will serve
there. The class settings at S1 and S3 must suit both staged owners,
including ConnectMultiplePorts where required; hold cases that need
incompatible settings at those boundaries.

| Durable state | Next ownership write | Interrupted boot outcome |
|---|---|---|
| S0 original enabled, replacement disabled | Enable RDCPS2 first | Original serves. |
| S1 both enabled | Disable original (Start=4) | RDCPS2 refuses by skew rule; original serves. |
| S2 replacement enabled, original disabled | None on install; verify boot, or start handback by enabling original | RDCPS2 serves. Verify keyboard and pointer. |
| S3 both enabled on handback | Disable RDCPS2 or restore its recorded inactive state | Original serves; replacement refuses. |
| S4 original enabled, replacement inactive | None; verify before retiring files and backups | Original serves. Restore remaining class/configuration state only at boundaries proven safe for the selected owner. |

Qualify recovery and class attachment on each version. NT 3.1
requires the single admitted keyboard stream. Modern NT keeps the
stock port and keyboard throughout its mouse filter or child switch.

Last Known Good is supplemental: select it before a successful logon
can replace the saved working selection, and verify the selected
control set. Each committed Setup generation and each journal plan
records the control set it used. SYSTEM\Select Failed identifies the
previous active set only for the open journal of a plan made in that
set, and only after a new boot (section 7.6.7, "Last Known Good after
service activation"). Setup then finishes that journal's recovery in
the selected set, within the same Windows root and installation
identity. It revalidates the live objects and owners there before
restoring or removing anything. A component's own RDC service
registration that is absent with its whole key counts as undone.
Every other owner, such as the stock port or the platform client,
must hold its recorded state, and each owner transition is verified
after a boot before the journal closes. A missing or changed owner
state holds the journal with REASON_EVIDENCE.

Failed alone never qualifies a committed generation from another set,
because the selected set can predate that generation. Once the
recovery journal closes, Setup refuses the preserved generation with
REASON_RECORD. It keeps the record and makes no target change. To
service that installation, the user follows the uninstall guide's
manual recovery steps for a refused record, using the section 7.1
recovery media and saved hive data. The guide must cover this case:
compare the recorded objects with the selected set, restore or remove
them, then retire the record so a new Setup run starts as a fresh
install. Setup does not rebind the record to the selected set. Doing
so would need a full readback of every inventory entry in that set,
and that route is not qualified.

If RDCPS2 does not serve the keyboard in its first boot, Last Known
Good selects the control set of the last logon, where i8042prt is
enabled. If that set lacks the saved state too, another system that can
open the SYSTEM hive offline is the last resort: identify the active
control set, restore the recorded values and confirm the owner before
the restart.

For manual regedit/REGEDT32 or REGINI use separate staged writes:
save and qualify recovery first, stage RDCPS2 at Start=4, enable
RDCPS2 while stock is enabled, verify the write, then set the stock
Start=4. Handback: restore the original owner's enabled Start first,
verify it, then disable RDCPS2, then boot and verify both streams.
Do not import a combined ownership-changing script. Keep the record
through recovery. Section 14 gates shipment on interruption between
every ownership-changing write in both directions.

Use the same invariant for 9x devnodes and DOS next-boot edits: keep
the old owner loadable while verifying the staged replacement path.
On 9x stage the complete new class key and record the old Enum/class
pair, then switch the live instance only at the verified devnode
commit boundary. Qualify paired mouse INI changes with that binding.
On DOS stage and validate the complete candidate CONFIG.SYS for
every affected menu block with CONFIG.WNU per section 3 and a bootable original
profile available. Qualify the file replacement sequence on the
target filesystem; if it can leave neither profile loadable, hold
that route. Handback stages and verifies the original before the
inverse switch. Verify original files, keyboard-capable alternate boot
and restore before removing either payload; retain saved pairs and
boot backups until verified. Interrupt each devnode, INI or CONFIG.SYS
ownership write in both directions and prove usable input or the
unchanged loadable boot choice.

### 7.2 Windows NT 3.1, 3.5, 3.51 and 4.0 (nt3-4)

#### 7.2.1 What the user runs

After installing Windows, sign in as an administrator, extract the full
package and run nt3-4\SETUP.EXE. Use section 7.1 for port ownership and section 3.1 for scripted updates and removal. Decision 26 specifies the entry point
and the OS level. It leaves the Setup executable's architecture open.
The 16-bit settings program and winsetup.c elsewhere in that decision
serve the DOS and Windows 3.x line. The NT drivers, and record 0009's
NT 3.1-compatible Win32 agent, are separate builds. USBWIN's native
installer and usbw's early Win32 Setup window show a native route
(record 0009, sections 2.1 and 6; usbwin:MANUAL-NT.md, "Installation";
usbw:docs/using/install-winwdm.md, "Installing on Windows NT 3.1 to
4.0"). Build the 32-bit x86 Win32 Setup at the NT 3.1 API level with a checked import list (Q85(a)).

#### 7.2.2 Package

Use the nt3-4 row in section 4. The hosted touch source is
nt3-4\RDCTOUCH.SYS, and Setup writes its host binding itself
(section 7.6.9). Use the matching REGEDIT4 or
REGINI payload for non-USB drivers, including selectable RDCTSER.

#### 7.2.3 Checks before any change

Apply section 7.1. For I2C HID check that the separate plati2c service is
available first and that Base precedes Pointer Port in
Control\ServiceGroupOrder\List. Before the PS/2 switch apply the admission and recovery checks in section 7.1.
For USB touch on NT 3.1 to 4.0, require a host that starts before the
keyboard and pointer class drivers (section 7.6.9, Host start order),
which rdc-winwdm has from 1.7. Check WDMHOST and the file named by
ImagePath. If missing, below minimum,
or unreadable, stop the USB touch install and explain what to install
or check. Restart after installing the host and rerun Setup
(usbw:docs/using/install-winwdm.md, "rdc-winwdm prerequisite for the ordinary installer").

#### 7.2.4 Changes

| Object | Change | Saved original | Restored by |
|---|---|---|---|
| Selected driver files and services | Copy SYS files to %SystemRoot%\System32\Drivers. Stage RDCPS2 disabled per section 7.1. Register RDCSMB and RDCHIDI as selected with Type=1, Start=1, ErrorControl=1 and Group=Pointer Port. RDCHIDI depends on plati2c. Write defaults and migrate settings under Parameters. | Any preexisting file or value Setup replaces | Setup uninstall and rollback |
| Services\i8042prt\Start and port owners | Use the section 7.1 transition for both ports. | Exact Start values and original owner | Reverse the same transition before the handback boot |
| Services\Kbdclass\Parameters and Services\Mouclass\Parameters | Set ConnectMultiplePorts (REG_DWORD) to 1 for classes getting qualified additional ports, at the safe boundaries in section 7.1. | Each original value or absence | Setup when handing back the last additional port for that class |
| RDCHMON.EXE logon entry | Use personal Startup on NT 3.x and Common Startup on NT 4.0 per section 7.2.4.1. Q86 uses machine Run on Windows 2000 through 7. | Scheduled item name or link path | Setup removes the listed item |
| Product group and uninstall entry | Install the group and items per section 7.2.4.1. Register Add/Remove Programs on NT 4.0. | Shell item list and any replaced Add/Remove registry values | Setup uninstall |
| Serial touch (section 7.5) | Stage RDCTSER.SYS inert with its REG/REGINI values. Enable at the qualified start only after the COM check. | Prior port ownership, service and Parameters values | Disable RDCTSER, restart and verify release before handback |
| Platform input services and hosted USB touch | Apply section 7.1 for separate platform services. For USB touch, register the matching hosted-driver entries. | Original platform Start values and any displaced USB touch entries | Setup uninstall and rollback |

For manual installation, save the original values and copy the SYS
files first. Use regedit with the matching REG file on NT 4.0 or
REGINI with the matching INI on NT 3.1 through 3.51 where a compatible
REGINI.EXE is available. On stock NT 3.1 RTM or an NT 3.x system
without it, open REGEDT32 and select HKEY_LOCAL_MACHINE. Follow the REG
and INI paths. Use Edit > Add Key for missing service or Parameters
keys and Edit > Add Value for missing values. Enter dword data as
REG_DWORD in hexadecimal and strings as REG_SZ. Check each
service's Start, Group, Type, ErrorControl, ImagePath and
Parameters. For PS/2 use section 7.1 and its manual admission and recovery steps. See src/nt/inf for the current registration values.

When removal or rollback retains the attributed RDCHIDI service root,
keep its receipt at `%windir%\RDCHID\Record\HIDIROOT.BIN`. If that
file is deleted, Setup treats the leftover tagged key as an ownership
conflict and refuses a later RDCHIDI install. After removal or rollback
has completed, verify that the RDCHIDI service is stopped or absent and
its registration values and driver image are absent. Back up any retained
settings under Parameters and check for foreign values or subkeys before
deleting `HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\RDCHIDI`
in the registry editor. Leave the key in place if it contains foreign
entries. Rerun Setup after deleting the leftover key.

##### 7.2.4.1 First-release NT shell items

The "RDC WinHID" product group contains "RDC WinHID Settings"
(RDCHCFN.EXE on 3.1 and 3.5, RDCHCF32.EXE on 3.51 and 4.0),
"Read Me" (the installed README.TXT opened with the local Windows
Notepad), and "Uninstall RDC WinHID" (SETUP.EXE /uninstall).
Register "RDCHMON" (RDCHMON.EXE) in Startup when enabled.

The group also gets one entry point per device type (names Draft),
created only when the plan installs a component whose device type
Setup's facts establish: "Touchpad settings" (the settings client with
/touchpad) for the SMBus touch pad component, and "Calibrate touch
screen" (the client with /calibrate) for the serial or USB touch
screen components. The client is RDCHCFN.EXE on 3.1 and 3.5 and
RDCHCF32.EXE otherwise, as for the settings item; the switches are
case-insensitive. The client must accept /touchpad and /calibrate,
RDCHCFN.EXE on NT 3.1 and 3.5 included; that handling belongs to the
client. The facts cannot establish a touch pad, pointing stick or
touch screen behind PS/2 or I2C HID: Setup sees only the component,
and the device type is known only to the running driver, whose status
rows (record 0013, section 3.1) name pads, screens and pens but no
pointing stick. "TrackPoint settings" (/trackpoint) is therefore not
created by Setup. The serial and USB touch components are refused on
these versions in this release, so "Calibrate touch screen" appears
once they are offered. The planner has the same items for the later-NT
shortcut route, whose writer leaves every create pending (section
7.2.9), so no link comes of them. Setup on Windows 2000 to 7 makes its
items itself (section 7.6.8, step 9). A requested driver that is held in
an upgrade keeps its earlier installation, and with it its item. An
upgrade whose plan drops the component removes
the item Setup created: the planner's later-NT route retires its owned entry,
and the NT 3.x list schedules the helper again so that the next logon
of the saved account adds or removes the item, while NT 4.0 changes the
links at once. The same entry points in the 9x Start menu belong to
the 9x Setup adapter of roadmap task 5.8 and are not covered here.

**NT 3.1, 3.5 and 3.51.** Before adding the temporary "RDC WinHID
Setup" item (Draft) through DDE to the installing account's personal
Startup, save the account identity, shell route, helper command and
work list in Setup's private installation record. Save the full local
target, arguments and working directory for the helper and each
planned item, with the destination group and item name. Use the
installation directory as the working directory and the full path to
installed SETUP.EXE followed by /shellitems as the helper command. A
Program Manager command quotes a path only where a blank in it needs
that, because NT 3.1 through 3.51 refuse an item whose command holds
doubled quotes. Schedule the helper even when RDCHMON startup is disabled.
The personal Startup item waits for the installing account if another
account logs on first.

Dispatch /shellitems explicitly in setupmain.c before entering the
driver transaction. This entry reads the private record and uses the
saved shell route and work list only in the saved account's session.
It creates the personal product group and its items, and selects
personal Startup for RDCHMON when enabled. After attempting the work
list it reselects personal Startup and removes its recorded temporary
item even if another item operation failed. A cancelled work list
permits removal of the temporary item in the saved account without
creating product items.

**Program Manager port.** Connect to ANSI PROGMAN/PROGMAN and verify
the partner window and PID against the active Program Manager.
Parse CF_TEXT within the returned byte count through the first NUL.
Ignore bytes after that NUL and reject a reply without a NUL. Use the
group and item replies for readback, without requiring a .GRP backing
file check. Single retail guest readings on NT 3.1 and 3.51 returned
CRLF-terminated group names. NT 3.1 appended " (Common)" to the common
probe group's name and NT 3.51 listed the same bare name twice. Both
listed one Startup. NT 3.1 listed it in the current account's registry,
and on 3.51 the Startup reply's final field was 0, matching the
personal probe group. Both common Startup requests returned 0x4009
on both guests.

Use the observed forms `[CreateGroup("group","path",0)]`,
`[ShowGroup("group",1,0)]`, `[AddItem("command","item")]`,
`[DeleteItem("item")]` and `[DeleteGroup("group",0)]` for personal
groups. For CreateGroup pass the absolute local pathname
%SystemRoot%\RDCHID\RDCWHID.GRP with the system root expanded.
Select the intended group with ShowGroup before operating on its
items. Pass the saved command line as AddItem's first argument,
quoting the full executable path and each pathname argument inside
the command line. Append the saved arguments outside the executable
quotes. Pass the item name as the second argument and the saved
working directory as the seventh (DefDir), leaving the intervening
icon and position fields empty. Encode the command line and directory
as DDE string arguments while preserving the command line's embedded
quotes. Use this same form when scheduling the helper. Qualify the
extended AddItem form and its quoting on the supported guests.
With the default system root C:\WINNT, Setup sends these commands, which
the owed NT 3.x legs check byte for byte:

    [CreateGroup("RDC WinHID","C:\WINNT\RDCHID\RDCWHID.GRP",0)]
    [ShowGroup("Startup",1,0)]
    [AddItem("""C:\WINNT\RDCHID\SETUP.EXE"" /shellitems","RDC WinHID Setup",,,,,"C:\WINNT\RDCHID")]
    [ShowGroup("RDC WinHID",1,0)]
    [AddItem("""C:\WINNT\RDCHID\RDCHCF32.EXE""","RDC WinHID Settings",,,,,"C:\WINNT\RDCHID")]
    [AddItem("""C:\WINNT\SYSTEM32\NOTEPAD.EXE"" ""C:\WINNT\RDCHID\README.TXT""","Read Me",,,,,"C:\WINNT\RDCHID")]
    [AddItem("""C:\WINNT\RDCHID\SETUP.EXE"" /uninstall","Uninstall RDC WinHID",,,,,"C:\WINNT\RDCHID")]
    [AddItem("""C:\WINNT\RDCHID\RDCHCF32.EXE"" /touchpad","Touchpad settings",,,,,"C:\WINNT\RDCHID")]
    [AddItem("""C:\WINNT\RDCHID\RDCHCF32.EXE"" /calibrate","Calibrate touch screen",,,,,"C:\WINNT\RDCHID")]
    [AddItem("""C:\WINNT\RDCHID\RDCHMON.EXE""","RDCHMON",,,,,"C:\WINNT\RDCHID")]
    [DeleteItem("RDC WinHID Setup")]
    [DeleteItem("Read Me")]
    [DeleteGroup("RDC WinHID",0)]

The two device-type items are sent only when planned, and their
removal is `[DeleteItem("Touchpad settings")]` or
`[DeleteItem("Calibrate touch screen")]` after ShowGroup. On NT 4.0
they are "Touchpad settings.lnk" and "Calibrate touch screen.lnk" in
Common Programs\RDC WinHID.
RDCHCFN.EXE replaces RDCHCF32.EXE on NT 3.1 and 3.5. The legs also
record how the group reply returns the command field of these items,
since removal compares it with the saved command.

Both probes returned 0x4009 for a missing item and for malformed
AddItem. Neither tested an already missing group. Treat 0x4009 as
failure except when a correctly formed delete targets a saved
entry and shell readback establishes its absence. For DeleteItem,
successful ShowGroup selection of the saved group must precede the
command. If readback already establishes absence, retire the entry
without sending a delete.

Before a delete, compare the item's command field in the group reply
with the saved command, accepting it as sent, quoted as a field, or
quoted with doubled embedded quotes. A same-name item with another
command is the user's: keep it, report a conflict for it and take its
entry off the list. An execute that Program Manager does not
acknowledge as refused (DMLERR_NOTPROCESSED), such as a timeout, may
still land later, so a create sent that way stays on the list as if it
succeeded and is reported as failed. Removal tolerates a listed entry
that readback shows absent.

**Settling an item.** A create that Program Manager did not acknowledge
can still land while the conversation that sent it is open, so the list
marks it unsettled. In that session an absent readback does not take
it off the list: its removal is pending and the product group is kept.
The next session that opens Program Manager, a later helper run or
Setup run, reads it back first. That earlier conversation has ended,
so every execute it sent has been handled: an item found is settled as
created, and an item still absent leaves the list. On NT 4.0 an item
is settled once no staged link of it remains and its published name
reads; removal deletes a staged link that loads as the item, or that a
cut left blank, first. The
shell port's settle answer on NT 3.1 to 4.0 comes from the list by the
same rule.

When Setup creates the product group it saves the backing field of the
group reply. Before DeleteGroup it compares the field in the current
reply with the saved one. A group under the product name with another
field is not the created group: keep it, report a conflict and take it
off the list. On the NT 3.1 and 3.51 readings this field held the group
name rather than a .GRP path, so a group the user recreated under the
same name returns the same field and is deleted only when empty; the
legs owe a reading of the field after such a recreation.

**NT 4.0.** Resolve the Explorer Common Programs and Common Startup
paths. Create the product subfolder in Common Programs and save its
links there. Save RDCHMON.lnk directly in Common Startup when enabled.
Use in-process IShellLinkA and IPersistFile. Pass the full target
pathname to SetPath, the saved arguments to SetArguments with
pathname arguments quoted as needed, and the saved working directory
to SetWorkingDirectory. Reserve a staged name, the item name with
".new", ".ne1" or ".ne2" appended, by creating the file only where
none is, so that a file of another program is neither written nor
deleted and does not keep the item away. Save the new link there, load it back, and publish it with MoveFileA, which
does not replace an existing file. A same-name link that appears
between the absence check and the publication is kept and reported,
and the staged link is deleted. A staged link that an interrupted run
left is deleted first when it loads as the saved item or is blank. Load each
published link for readback and delete
recorded links by their full paths on uninstall, after loading each
one and comparing its target, arguments and working directory with the
saved item. A link that loads with other values is kept, reported and
taken off the list; a link that cannot be loaded stays listed and
holds the uninstall as a failed deletion. The single retail
guest reading saved, loaded and deleted probe links in both common
folders and recovered their targets. Explorer's DDE compatibility
peer listed two Startup entries and returned the account's folder
for a bare Startup request. The NT 4.0 port uses Explorer links.

**Creation and removal list.** Record successful creations separately
from the planned work list. Save the actual group or folder and each
created item or link, including the temporary item, as each creation
succeeds. Skip and report pre-existing names. A pre-existing product
group or folder is skipped along with its proposed items. Startup is
an existing destination and each proposed Startup item is checked
individually.

Uninstall saves cancellation of pending helper work before deleting
anything. It deletes only entries on the creation list. Remove recorded
items first, keeping the Uninstall item while any other listed entry
remains or the product group or folder holds anything else, so that the
installed command stays available for a rerun. Then remove the
Uninstall item and the recorded product group or folder. Always keep
Startup itself.
Remove entries from the list as their absence is confirmed. If
deletion fails or a recorded container remains nonempty, report it
and keep the unresolved entries and the installed Setup and private
record needed for a rerun. On NT 3.x, perform shell cleanup only in
the saved account. In another account report pending shell cleanup
and retain the list for a rerun in the original account. A list that
holds no created entry owes no cleanup in any account: uninstall from
any account erases it, for example when scheduling had failed or when
the helper had already removed itself after a cancellation.

A list that cannot be read because of an I/O or access failure is not
a format error: the shell work fails, the list stays, and uninstall
holds as a failed shell step, keeping Setup and the identity until a
rerun reads the list.

A list that cannot be read as written, or that was saved for another
shell route or installation directory (such as after an in-place
upgrade from NT 3.51 to 4.0), names nothing Setup can delete.
Uninstall reports a shell conflict, erases the list and completes the
driver removal; the items it named, if any remain, are removed by hand
in Program Manager or Explorer. Install and upgrade report a shell
failure for such a list and leave it for uninstall.

The /shellitems helper takes Setup's lock first. When the lock is
abandoned by a Setup that ended while holding it, the helper releases
it and returns pending without work, as the calibration finish does,
and runs again at the next logon.

Program Manager answers no DDE while one of its dialogs is open, which
disables its window. Before the NT 3.x /shellitems run takes the lock,
reads the record or goes on with a waiting change, it waits, for up to two minutes, while that window is disabled; still
disabled, it ends without a window and leaves everything to the next
logon.

Much work lies between that look and the items, so the item run waits
again, the same way, before it opens the conversation and before every
item it adds or deletes: with a dialog open Program Manager can put an
item into another group than the one asked for. Program Manager can also
answer late right after a dialog closes; the readback of a change has its
own time and is repeated. An item still not read back from its group, or
a dialog still open, leaves the work to the next logon: the helper stays,
nothing is shown, and Setup says that it has finished only after a run in
which no item was left. An item that is missing again at a later logon is
reported, and still tried at the next one. A refused command or a missing group is reported
as before. Each request of this run is held back while the dialog is open. Before
the run calls the work done it reads every wanted item from its own group,
and reports an item with Setup's command that sits in the other of the two
groups; it deletes none there, as nothing proves which group a delete would
reach. A removal of the helper that gets no answer is read back, and a
helper that may be gone is reported, as no later logon would run. A dialog
opened between that check and the request is not covered, nor is an item
behind a second row of the same name in the other group.

On NT 3.1 an install writes and flushes its record about 400 times; on a
slow machine the apply takes minutes (556 s in one emulator run, with no
time-out seen).

NT 3.50's Program Manager copies each item's working directory past its
end when it answers a request for a group's items, and dies where the group's
memory ends there (seen in an emulator, with the faulting instruction). Setup
never makes that request on NT 3.50; it asks for the group names alone.
An item is put in with AddItem and taken out with DeleteItem, sent until no
item of the name answers, each judged by the acknowledgement. Nothing is read
back, so: an item of a name a person changed is deleted all the same; a
refused deletion reads as an item already gone; a create without an answer is
sent again and can stand twice; a dialog or a wrong active group is not seen;
a group a person deleted is not made again for a later addition, as on NT 3.1
and 3.51. A group Setup finds already there is taken as it is, nothing in it
is replaced. Program Manager keeps each personal group as one value under
the user's "UNICODE Program Groups" key; Setup only reads it. No add is sent
for a "Read Me" the stored group already has with Setup's command. "Read Me" and
"Touchpad settings", names a person may have used, are removed only where
every item of the name has Setup's command, also from a group found there.
Where the value cannot be read, both stay. The value can trail the live group:
the two names are deleted no more often than it counts them, but which of two
same-named items goes first is not known, and an edit of Setup's own item is
not seen. The group itself always stays: the value can lack an item a person
added since, and deleting the group would take that item with it.

**Planner and result.** Dispatch early-NT OBJ_SHELL install and
removal requests outside the existing exact-write path. On NT 3.x
they schedule the separate first-logon shell helper or clean up its
list. On NT 4.0 they create or remove the listed links and folder.
Log scheduling, completion and failures and report failed or pending
shell work in the Setup result while the driver operation continues
(A4). The first shell step of a plan works the list once. Its
retirement flag selects removal, so an upgrade that retires every
component also removes the list. On removal a kept user item is a
reported conflict that does not hold Setup; removal state that cannot
be established is a failure, and a removal pending in another account
is pending, and both keep Setup and the identity for a rerun.

Shell items and groups have no transaction rollback or ownership
generations. Setup's files and registry keep their existing journal.
The list records the transaction that last worked it, the entries that
plan added and the helper state before it. When a driver install or
upgrade reverses past its shell step, the reverse makes one
best-effort removal of the entries that plan added, the NT 3.x
temporary helper and the NT 4.0 links included, before the reverse
removes SETUP.EXE, and restores the earlier helper state. Entries an
earlier install created stay listed, so a failed upgrade over an
installed list removes nothing. A helper an earlier install scheduled
and still owes is kept. The list work marks its step started before it
begins, so a reverse after an interruption during that work still
reaches the list; an interrupted removal is not undone and is reported
failed. Removed entries leave the list, and a list that plan created
is erased once empty. Entries it cannot remove, for example on NT 3.x when the
reverse runs in another account, are reported as failed or pending
with the list kept; a later install in the installing account resumes
the list, and its uninstall cleans it. Until the reverse reaches the
shell step its items are reported pending. A reversed uninstall does
not recreate removed items.

The list lives in two slots, SHELL0.BIN and SHELL1.BIN, in the record
directory, each ending in a sequence number and a checksum. A write
goes in place to the slot that does not hold the newest valid list, so
an interruption during a write, on NT 3.1 without MoveFileEx as on the
later versions, leaves the earlier list readable and leaves no staged
file; the next write replaces the torn slot. Erasure deletes the older
slot first. The peer census treats both slots as shell list state, not
journal content, so a list left by a reversed install does not fail
another Setup's census.
NT 4.0 Add/Remove Programs remains a registry operation.

**Fixtures and guest legs owed.** Exercise the installed flow on NT
3.1 and 3.51. Cover the actual personal Startup item, a different
account logging on first, first logon by the installing account,
helper self-removal, RDCHMON on a subsequent logon, and uninstall.
Include startup disabled, uninstall before the helper runs,
wrong-account uninstall followed by a rerun in the installing
account, a same-name Startup item, a pre-existing product group,
a failed add and a failed delete.
Check that only successful creations, and creations whose execute
was not acknowledged, enter the deletion list, that a same-name user
item is kept, that a nonempty product group and Startup survive
cleanup with the Uninstall item kept, and the backing field of a
product group the user deleted and recreated. NT 3.5
has no reading and owes the same leg where practical.

On NT 4.0 exercise Setup-created links in both common folders,
including the product subfolder, quoted paths, saved working
directory, uninstall arguments and listed-only removal. Include
pre-existing names and an unlisted item in the product subfolder, and
the staged link published by MoveFileA in both common folders.
Verify that Read Me opens on each supported shell. Record the
installed-flow results separately from the existing primitive
readings.

#### 7.2.5 Restart

Restart to load the system-start drivers and switch the input port
owners. RDCHMON starts at logon once its Startup entry is in place.
On NT 3.x and NT 4.0 before SP3 it provides vertical scrolling via
WM_VSCROLL. NT 4.0 SP3 and
later have native vertical wheel messages (docs/using/rdchmon.md,
version table).

#### 7.2.6 Open settings

Use Program Manager or the NT 4.0 Start menu for Settings and
removal, and the qualified Startup registration for RDCHMON
(Q86, record 0009 section 5). NT 3.51 and NT 4.0 ship the x86
Control Panel opener under either shell. NT 4.0 Add/Remove Programs
calls installed Setup under either shell.

NT 3.1 and 3.5 use documented REGEDT32 settings and the installed
RDCHCFN.EXE (Draft) by its full path for /calibrate and /report
(Draft), without a Control Panel opener. Save affected registry keys
locally before editing. Qualify the test window and filtered report
on both floors (0002 section 15 and section 3.4).

#### 7.2.7 Read diagnostics

Use RDCHCF32 Devices and Save Report on 3.51/4.0. On 3.1/3.5
call the installed RDCHCFN.EXE by full path with /report <file> (Draft).
Export only section 3.4 typed settings and refusal fields.
REGEDT32 Save Key is for local recovery (record 0008 section 6).

#### 7.2.8 Upgrade in place

Run the new nt3-4 Setup over the existing installation. Preserve
Parameters, the first-install i8042prt and class-driver values, the
platform handback record and the logon choice. Replace the images at
restart and update the existing Program Manager or Start menu items.

#### 7.2.9 Uninstall and restore

Use the matching shell removal entry in section 7.2.6 or installed
SETUP.EXE /uninstall. Reverse the port ownership transition in section 7.1 and verify both input paths after restart. Restore other services and settings under sections 3.3 and 7.1. Remove unused images and owned Diagnostics after successful handback.
A shortcut or Startup item whose removal fails or stays pending is
named in the final summary. The drivers are still removed. The item's
ownership entry, the installation identity and the installed SETUP.EXE
stay in place, with a self-removal at restart withdrawn. A removal
entry Setup had already established also stays: the Uninstall RDC
WinHID item and, on NT 4.0, the Add/Remove entry. To retry, run
`%SystemRoot%\RDCHID\SETUP.EXE /uninstall`, or a retained removal
entry. The retry removes the item only while it still holds an image
Setup wrote. An item replaced by the user is kept and reported, and
Setup then drops its ownership entry. A write Setup could not confirm
is kept as an unresolved entry. An unresolved write keeps the image before it and the image it was writing. While it is recorded, Setup touches the item only after the shell port's settle answer guarantees that the earlier write can no longer take effect, on a first attempt and on resume after an interruption, and every readback that decides the record is taken after that answer. An install then repeats that same write, and a new command waits for a later run. A verified write, a verified removal, or a qualified read of a foreign item ends the record. An absent read alone never ends it. A shortcut write interrupted before its readback is settled the same way on resume. On rollback the drivers are restored first; the journal then stays open, and the rollback reported pending, until the port settles each shortcut write of an install or upgrade that may still publish and a qualified readback shows the restored image or a foreign item. An item holding the image Setup wrote is removed first. Every rollback decision on a shortcut that an install or upgrade wrote is made by that cleanup, never by an earlier unqualified read (an interrupted removal is not undone, and the early-NT list reverses its own entries), and a restored image counts only once it is flushed and read back. A failed qualification, an unreadable item, an incomplete removal or a failed flush keeps the rollback pending.

The current retail shell adapter has no exact Program Manager item or
Explorer link image. Its item writes stay pending without publishing
an item, and it reads an existing item as pending. Because those writes
make no shell request, its settle answer confirms that none can publish
later. On retail systems
Setup therefore usually establishes no shortcut or Uninstall RDC WinHID
item, and a pre-existing item is held at removal. Use the installed
SETUP.EXE /uninstall, or Add/Remove on NT 4.0, for removal and retry.
The retention of established items is shown by the exact-image host
fixtures only (docs/testing/nt-setup-host.md, "A4 shell items").
Remove the USB touch hosted registration before removing its image
and leave the shared host installed. For serial removal apply section 7.5.

Setup's record folder, RDCHID\Record, stays after every removal, also with
/purge. Rejected: deleting it at the end of a purge behind a flushed commit
marker that every later run finishes, because that adds a commit point to the
most delicate part of Setup for the sake of a few small files.

#### 7.2.10 Unattended and silent use

Use the Windows grammar in section 3.1 and collect
the log and result. The 32-bit early-NT launcher (Q85(a)) must work
on both NT 3.1 and 3.5 and give the script the worker's result.
REGINI alone does not perform takeover or save the originals.

#### 7.2.11 Takeover and coexistence

Apply section 7.1. Treat an installed platnt as a Setup refusal even on
NT 3.x, where the pinned combined driver lacks the run-time marker
(docs/using/nt-settings.md, "NT installation files"). The legacy
i8042prt path is a port ownership switch. There is no legacy mouse
upper-filter route. Follow record 0008, section 7.2, for duplicate
input driver refusals.

#### 7.2.12 User document

Draft docs/using/install-nt3-4.md. Give numbered steps with screenshots
for Setup, the registry route, restart, settings and diagnostics,
upgrade and handback. Show Add/Remove Programs for NT 4.0 only.

#### 7.2.13 Against USBWIN 1.3 and rdc-usb-windows 0.1.9.0

USBWIN uses instusb /install, changes i8042prt and both class keys,
starts usbmon through Userinit and creates a program group, with
Add/Remove Programs from NT 4.0. Here the split services use Pointer
Port and the helper is RDCHMON. The usbw early Setup and host checks
provide precedents for installation on the oldest NT releases. USB
touch uses the hosted WDM route, and USB storage and controller
installation belong to their own packages (usbwin:MANUAL-NT.md,
"Installation"; usbw:docs/using/install-winwdm.md).

### 7.3 Windows 2000, XP, Vista and 7 32-bit (nt-x86)

#### 7.3.1 What the user runs

After Windows is installed, run nt-x86\SETUP.EXE as administrator.
On 2000 or XP use the machine's already supported keyboard path to
install Windows and sign in, then install the platform I2C controller
if required and run WinHID Setup. Restart and check the I2C keyboard.
The OEM text-mode F6 set is outside the first install. Decision 10
and roadmap Phase 4c require platform I2C controller support in text
mode before an F6 route can ship. Use the switches of section 3.1 for
scripts.

#### 7.3.2 Package

SETUP.EXE, the three x86 SYS images, RDCPS2.INF, RDCSMB.INF,
RDCSMOU.INF, RDCHIDI.INF, RDCHIDK.INF and RDCHIDM.INF. The SMBus
keyboard child uses RDCSKBD.INF where included for pinch (record 0008,
sections 2, 7.3 and 11, draft name). Package RDCHMON.EXE, the
RDCHID.CPL opener and access to the x86 RDCHCF32.EXE in tools.
Place RDCTOUCH.INF beside its x86 RDCTOUCH.SYS in nt-x86 for the
USB touch option, with the native WDM binding from record 0002,
sections 6 to 8 and src/wdm/rdctouch.inf. Each shipped nt-x86 INF
declares its matching CatalogFile in [Version]. The release check
requires that declaration and its catalog. A signed package trusted
by Windows can install unattended on Vista and 7 x86 when preflight
establishes that no prompt is needed. Signing stays with the
maintainers.

Ship RDCSKBD.INF in nt-x86/ for 2000/XP and nt-x64/ for XP x64
only with a qualified RDCSMB keyboard child. Match RDCSMB\Keyboard
only, use the stock class registration, and save the prior child
binding or absence. Restore that binding or remove the created
child on handback; verify the stock keyboard and preserve shared
RDCSMB service and unrelated devices (src/nt/inf/RDCSKBD.INF).

#### 7.3.3 Checks before any change

Apply section 7.1. Select only eligible devices. Check the platform
I2C parent, existing SMBus binding and i8042prt mouse filter list.
Keep a working input route across device rebind. On XP with the
default Warn policy, Windows may show a Software Installation
Windows Logo prompt for each unsigned driver. Only in interactive
Setup can the administrator click "Continue Anyway". Check signing,
source media and all other prompt prerequisites before unattended
writes under section 3.1.
An administrator using the usbw unattended procedure can set Ignore
before Setup. Setup leaves that policy to the administrator
(usbw:docs/using/install.md and install-unattended.md).

#### 7.3.4 Changes

| Object | Change | Saved original | Restored by |
|---|---|---|---|
| Driver store or published OEM INFs | Stage selected parent and child packages before binding. Use PnPUtil on Vista and 7 (pnputil -a for staging) or the SetupAPI path. Use SetupAPI/SetupCopyOEMInf on 2000 and XP, with the NewDev or SetupAPI install route for matching devices. Record each published OEM INF name. | Prior INF, source and binding per affected device | Setup rebinds the prior package and removes unneeded owned OEM INFs |
| i8042prt mouse | RDCPS2.INF adds the RDCPS2 upper filter to that mouse. Keep i8042prt and the keyboard path. Device name PS/2 Pointing Device (RDC). | Original binding and ordered filter entries | Setup removes its filter and restores the affected entries and binding |
| SMBus function and Mouse child | RDCSMB.INF binds the eligible SMBus function and RDCSMOU.INF binds RDCSMB\Mouse for mouclass. Names SMBus Touch Pad Controller (RDC) and SMBus Touch Pad (RDC). | Prior bindings | Setup removes the child binding and hands back the function |
| HID over I2C function and children | RDCHIDI.INF binds PLATI2C\HID. RDCHIDK.INF and RDCHIDM.INF bind RDCHIDI\Keyboard and RDCHIDI\Mouse for kbdclass and mouclass. Names HID over I2C Device (RDC), HID over I2C Keyboard (RDC) and HID over I2C Mouse (RDC). | Prior bindings and platform input INF | Setup removes the children and hands back the function |
| Serial touch (section 7.5) | Setup writes the modern machine store in section 7.5 (native x86 view). The reader starts with the agent at logon. | Prior values or absence | Stop the reader, release the COM handle and restore values under section 3.3 |
| Settings, agent and shell | Write missing driver defaults and migrated driver values under Services\<image>\Parameters; serial uses section 7.5. Add RdcHidMon (REG_SZ) under HKLM\Software\Microsoft\Windows\CurrentVersion\Run with the quoted full RDCHMON.EXE path where needed. Install the Control Panel opener, Start menu item and Add/Remove Programs entry. | Prior values and entries Setup replaces | Setup uninstall and rollback |
| USB touch option | Stage RDCTOUCH.INF for eligible USB touch IDs and apply section 8.1 on 2000, XP, Vista and 7. USB Touch Device (RDC). | Prior binding | Setup uses sections 8 and 8.1 for handback and removes its owned package when unused |

Use Retro Driver Consortium as provider. See record 0008, section 2,
record 0009 and docs/using/rdchmon.md, "Start at logon". For staging
precedent see usbw:src/installer/rdcu_inst_eng.c, "THE ROUTES", and
usbw:releases/0.1.9.0/readme.txt, the PnPUtil removal steps. The installer work
uses the per-version routes and qualification gates in section 7.6.3.

#### 7.3.5 Restart

Ask for a restart to finish any pending filter, device binding or
file changes. The guide steps include that restart before verifying
devices and the next logon, when RDCHMON starts.

#### 7.3.6 Open settings

Choose RDC WinHID Settings from the Start menu or open it through
RDCHID.CPL in Control Panel. Use docs/using/nt-settings.md for
machine values and restart when a change requires a reload.

#### 7.3.7 Read diagnostics

Use Devices and Save Report or RDCHCF32 /report <file>; section 3.4 governs Diagnostics and Setup log inclusion. See docs/using/rdchcf32.md and record 0008 section 6.

#### 7.3.8 Upgrade in place

Run the new nt-x86 Setup. Stage the new INFs first, switch the owned
bindings, keep the settings and recovery records in section 7.1, and
retire old owned INF packages after their devices have moved. Apply section 8.1 to touch takeover and mode changes, and section 7.5 for the serial reader.

#### 7.3.9 Uninstall and restore

Use Add/Remove Programs or SETUP.EXE /uninstall. Remove or rebind
owned children and parent devices, restore the previous mouse filter
and platform services and INFs, and remove Setup's published OEM INFs
once no devices use them. Restart if Windows needs to finish a handback
or release a driver image. Use section 7.1 for cleanup and retry,
including deleting owned Diagnostics. Apply sections 8 and 8.1 to USB touch handback and section 7.5 to release the serial port.

#### 7.3.10 Unattended and silent use

Use section 3.1, including its preflight refusal when signing would prompt.

#### 7.3.11 Takeover and coexistence

Apply section 7.1. Remove the old input INF competing for PLATI2C\HID
before binding RDCHIDI. A second PS/2 pad filter from this driver
family causes a driver refusal. Windows 7 has no in-box HID over I2C,
so RDCHIDI supplies that function with the platform controller.
Record 0001, sections 7.2 and 12.2, describes the later HID class
minidriver stage. A move to it needs a new package with a settings
migration from RDCHIDI to RDCHIDC.

#### 7.3.12 User document

Draft docs/using/install-nt-x86.md with numbered steps and screenshots
for Setup, the XP prompt, restart and Device Manager names, settings,
report, upgrade and uninstall. Show post-install Windows 2000 and XP
steps and the F6 boundary.

#### 7.3.13 Against USBWIN 1.3 and rdc-usb-windows 0.1.9.0

USBWIN documents INF installation and an i8042prt mouse filter on 2000
and XP. WinHID applies that input filter and installs separate SMBus and
HID over I2C function packages. usbw provides the precedent for OEM INF
staging and XP prompts. Its controller, USB keyboard and mouse packages
have their own installer (usbwin:MANUAL-NT.md, "Windows 2000 and XP";
usbw:docs/using/install.md and install-unattended.md).

### 7.4 Windows XP x64, Vista and 7 64-bit (nt-x64)

#### 7.4.1 What the user runs

Run nt-x64\SETUP.EXE as administrator. The 32-bit entry starts a native
64-bit worker from the same package, passes the arguments, waits and
returns its result. The worker owns INF staging, device changes and
native registry and system-directory access. Use section 3.1.

#### 7.4.2 Package

Carry the x64 SYS images, INFs and matching catalogs, 32-bit
SETUP.EXE, native RDCH64.EXE (Draft, section 4), x86 RDCHCF32.EXE, native x64
RDCHID.CPL and 32-bit RDCHMON.EXE. Include the certificate with test
packages. Use the source-disk and catalog layout in section 8.

#### 7.4.3 Checks before any change

Apply sections 7.1, 7.3.3 and 3.1 preflight, including prompt and source-media checks. The release catalogs are produced and signed by the maintainers at the release cut. On Vista and 7 x64 test packages, the administrator
checks that the certificate matches the package and imports it to
Local Computer Trusted Root Certification Authorities and Trusted
Publishers. Use certutil -f -addstore Root and certutil -f -addstore
TrustedPublisher with the package certificate when available. Otherwise
use MMC's Certificates snap-in for the Computer account, open each of
those stores and use All Tasks > Import, then verify the certificate
in both stores; qualify the procedure for the guide. The administrator runs bcdedit /set testsigning on
from an elevated command prompt and restarts. Check the running
desktop's Test Mode indication and confirm bcdedit /enum {current}
shows testsigning Yes. Verify trust and successful driver load after
the Setup restart. A BCD entry alone cannot establish boot readiness.
The usbw Secure Boot gate is for Windows 8 and later, outside these
routes. XP x64 requires no Test Mode. Apply section 3.1 if any signing
prompt would block unattended Setup. Under Q84, Setup stops and explains the prerequisite steps when trust
or Test Mode is missing. The administrator makes those changes.

See usbw:releases/0.1.9.0/readme.txt, "64-BIT WINDOWS", and
usbw:docs/using/install.md for test preparation and the scope of
its Secure Boot gate.

#### 7.4.4 Changes

| Object | Change | Saved original | Restored by |
|---|---|---|---|
| Native packages and devices | Worker performs section 7.3.4 with the x64 INFs, SYS files and applicable catalogs. On XP x64 use the SetupAPI route. On Vista and 7 use PnPUtil or the SetupAPI route. The same device descriptions end in (RDC). | Previous INF and bindings, filter order and platform Start values | Native worker |
| Native settings and shell entries | Install RDCHCF32 and the native x64 CPL, Start menu and Add/Remove Programs entry. Record the same RdcHidMon Run value in the native machine view and install the 32-bit RDCHMON.EXE. | Prior values, files and entries Setup replaces | Native worker |
| USB touch option | Use the native WDM touch package and section 8 handback. | Parent and affected collection bindings, refusal value or absence | Native worker |
| Serial touch | Native worker writes the native 64-bit machine store; the agent and x86 Settings use the same view (section 7.5). | Prior owned values or absence | Native worker after agent release |

#### 7.4.5 Restart

On Vista and 7 restart after the administrator enables Test Mode,
before retrying Setup. After installation follow any restart request
for the input changes. Keep Test Mode enabled on subsequent boots that
use the test-signed drivers. RDCHMON starts at logon.

#### 7.4.6 Open settings

Use the Start menu or native Control Panel opener to run RDC WinHID
Settings through the installed x86 RDCHCF32 and native x64 applet.

#### 7.4.7 Read diagnostics

Use the installed RDCHCF32 Devices page or /report. The shareable
report includes the permitted worker Setup and driver refusal fields
under sections 3.4 and 7.3.7.

#### 7.4.8 Upgrade in place

Run Setup from the new nt-x64 folder. The native worker checks signing
readiness for the incoming package before changing any binding and
performs section 7.3.8.

#### 7.4.9 Uninstall and restore

Use Add/Remove Programs or the installed SETUP.EXE /uninstall.
Installed Setup calls RDCH64.EXE by its recorded full path. The worker
performs section 7.3.9 including platform handback and Diagnostics
removal. The x64 guide tells the administrator to record prior boot
and certificate-store state at preparation, verify driver handback
after restart, then restore prior testsigning and remove only trust
entries added for this package, only when no other package needs
them. Restart after any boot change and verify input, boot state and
trust. XP x64 has no Test Mode step.

#### 7.4.10 Unattended and silent use

Use section 3.1. Establish Vista and 7 test certificate trust and boot readiness in advance. The native worker passes its result to the caller.

#### 7.4.11 Takeover and coexistence

Use the same input bindings and rollback as section 7.3.11 in the
native view. Refuse the combined platnt development image before
disabling any split platform service or changing an INF.

#### 7.4.12 User document

Draft docs/using/install-nt-x64.md. Give numbered steps and
screenshots for XP x64 separately from Vista and 7 test preparation,
then Setup, restart, settings, diagnostics, upgrade and handback.

#### 7.4.13 Against USBWIN 1.3 and rdc-usb-windows 0.1.9.0

USBWIN's 32-bit installer starts a 64-bit installer for XP x64 device
work. usbw selects a native wizard and documents user-applied test
signing for its x64 test certificate, with no such boot step on XP x64.
WinHID uses a native worker and applies that preparation to its own
input packages (usbwin:MANUAL-NT.md, "Windows 2000 and XP";
usbw:releases/0.1.9.0/INSTALL.BAT and readme.txt, "64-BIT WINDOWS").

### 7.5 NT serial touch

Record 0002 sections 8 to 10 specify RDCTSER.SYS over the Windows
serial driver on NT 3.1 to 4.0 and the RDCHMON serial reader on
2000 through 7. Early NT Setup and authorized Settings or floor
tools write Services\RDCTSER\Parameters in the native view.
RDCTSER reads that store and can serve before logon once qualified.

On 2000 through 7 the authoritative machine store is
HKLM\Software\RDC\WinHid\Serial\Parameters (Draft), including the
Calibration subkeys. On x86, Setup, authorized RDCHCF32 and RDCHMON
use the native x86 view. On x64, the native Setup worker uses the 64-bit view. The 32-bit
RDCHMON and RDCHCF32 explicitly read that view. Authorized RDCHCF32 writes that view itself with KEY_WOW64_64KEY under the record 0013 section 7.1 registry gate; the native worker serves Setup only.
Ship only after verifying common readback on XP x64, Vista and 7.
There is no shipped predecessor for modern NT serial and no
migration from the early NT service. Record first originals,
default writes and subsequent owned changes in this store for
section 3.3 handback. Modern serial delivery begins at logon.

Both packages write the missing record 0002 section 9 defaults
and section 15 calibration defaults in the corresponding store.
SerialTouch is off by default; an explicit selection records COMn,
optional baud and controller. Check the named port and refuse an
existing serial mouse or other owner. To change COM, stop capture,
stand down the reader and release the old COM at runtime or at the
legacy restart boundary. Recheck admission of the new COM and use its
own saved fit or offer calibration. If that fails, recover the saved
configuration and prior owner where still safe. For removal, close the
reader or disable RDCTSER and restart before verifying that the port
is free or returned to its recorded owner. Use the system serial
driver throughout; leave its COM resource settings in place. Apply
section 3.3 for restoring serial settings and removing unused files.
The NT guides and SETTINGS.TXT describe both routes and before-logon
behaviour.

Setup on 2000 through 7 takes /serial= and /noserial as on NT 3.1 to 4.0
(section 7.6.9), has the same serial row in its window (the box, the port
and controller lists) and writes SerialTouch only from that explicit choice.
The controller can be left out or be auto: the reader finds it at the
first touch, and a saved fit applies from the next touch.
It never opens the port. It refuses the run, before any change, when
Windows does not list the port exactly once under SERIALCOMM, when the
booted entry (SystemStartOptions) or, before Vista, an entry of boot.ini
runs a debugger on it, or when a serial mouse runs on it or on a port
that cannot be told. On Vista and 7 the other boot entries are not read.
The record holds the value of before Setup and Setup's own; removal and
/noserial restore the former where the latter is still there. Setup also
writes the reader's missing Touch settings under HKLM\Software\RDC\WinHid;
they and the calibration stay unless purged; a purge leaves the
calibration where a serial screen was set up or calibrated before Setup. A later run without the
switch keeps the choice, completes a cut change and leaves a value that
was set by hand. The port is admitted again right before the write. A
recorded write whose port is away is named and the run ends as pending.
/noserial asks for the restart; a purge after it leaves the calibration.
The calibration offer of section 11.1 is not in this
Setup: the Start menu item and the status program lead to it.

### 7.6 The NT Setup core (Q101 to Q103)

#### 7.6.1 Entry and module boundaries

Build one x86 Win32 SETUP.EXE per NT folder from the same source,
using the NT 3.1 API floor and a checked static import list for all
three builds. A build constant or immutable resource identifies the
folder. Compare the running version and native architecture to that
tag before collecting a plan. Use the tag to select a manifest, and
the running version and architecture to validate admission and select
the matching row within the manifest. Refuse a mismatch. Bind package
paths to the extracted package and removal paths to the installed
record in section 4. The current directory supplies neither.

Embed a requireAdministrator execution-level manifest in every Setup,
RDCHCMD and helper executable used by Setup, including the native
worker. Use the pre-SP3 XP-compatible trustInfo form in the
urn:schemas-microsoft-com:asm.v2 namespace. Keep requestedPrivileges
and requestedExecutionLevel in urn:schemas-microsoft-com:asm.v3.
Microsoft's Application Manifests documentation describes
requestedExecutionLevel as a UAC request and shows the asm.v3
trustInfo form for UAC. Windows 2000 ignores the manifest resource.
XP parses application manifests through side-by-side activation.
Use the legacy trustInfo wrapper for that parser and qualify
executable startup on the guests below.
On Vista and 7 the platform adapter requires an elevated token and
refuses a process with virtualization enabled before any target
inventory or PLAN. Settings and the continuation launch manifested
Setup executables through ShellExecuteEx with the runas verb. A
declined elevation prompt cancels the request without changing the
transaction or its targets. Refuse an entry using the
wrong native architecture and direct x64 users to nt-x64. Its x86
launcher uses its own package and log. Delegation of target reads
and writes and the worker's independent admission in the native view
are S6 release requirements in section 7.6.7.

Build GUI SETUP.EXE and console RDCHCMD.EXE from the same entry
source for each family, both with subsystem version 3.10 and the
same manifest and NT 3.1 import allowlist. Check the 1 MiB stack
reserve, 4 KiB initial commit and stack probes in the build. The
console entry uses inherited handles. /list stays available in the
GUI and discards silent and log requests. Silent apply, /log and
/nopause use the console route.

Try RDCHINST.LOG on the Windows drive by default. If admission, seek,
initial write or initial flush fails, try RDCHINST.LOG in the Temp
subdirectory of the detected Windows directory. NT 3.x and 4.0 can be
without that directory; Setup then makes it for Administrators and
SYSTEM alone and leaves an existing one as it is. On a volume
without persistent ACLs, such as FAT, that directory and its log are as
open as every other file there. If the Temp default
name fails the ancestor ACL admission check, try RDCH0001.LOG through
RDCH0099.LOG with CREATE_NEW. On a volume without persistent ACLs,
use fresh creation and try the same numbered slots after a collision
at the Temp default name. Advance to the next slot only on a name
collision. If both the default and fallback fail, report the failure
and advise the user to choose a new file path with RDCHCMD /log.
The drive root of a stock NT on NTFS lets other users write, so it
never admits a log. That is how the system was installed, not a
failure: the Temp log is used and no failed default is reported.
Explicit /log uses CREATE_NEW at the specified path alone.

Require a fixed local volume with a direct device mapping. Open and
hold each ancestor through destination admission and the initial
flush. On NT 5 and later, open ancestors and the destination without
following reparse points. Verify disk type, volume identity and
attributes by handle, reject detected reparse points and require
exactly one destination link. The ancestor handles used for attribute
and security inspection do not block deletion or concurrent renames.

On volumes with persistent ACLs, the append route requires
Administrators or SYSTEM ownership of each ancestor and rejects
effective untrusted destructive rights on those ancestors. Before
appending to an existing default or fallback log, verify its trusted
owner, DACL and Setup header. Fresh creation checks ancestor
attributes without requiring trusted ancestor owners or DACLs. New
log files use an explicit Administrators/SYSTEM security descriptor
and noninheritable handles. The DACL is protected on NT 5 and later.
On volumes with persistent ACLs, verify destination ownership and
DACL before the first write. CREATE_NEW avoids writing to an existing
file even when an ancestor permits untrusted changes. Such changes
can affect the location and continued availability of the log.
Volumes without persistent ACLs provide no ACL confidentiality or
integrity for the log.

A valid-family refusal or cancellation can be logged. Begin the log
with Setup entry version and numeric NT version, build and
architecture. The entry version is 1 until Setup has a stamped
version resource. Include filtered owner fields when inventory is
complete. Backup status is 0 for unavailable, 1 for a pending
transaction, 2 for a validated committed record, 3 for a present
invalid record, and 4 for a confirmed absence of a committed record.
For record and recovery refusals, direct the user to preserve the
record and follow the uninstall guide's manual recovery steps with
the recovery media and saved hive data. A failed run that has undone all
its changes and closed its journal also returns 2, but says instead
that the earlier drivers are back and that Setup can be run again.
The guide must ship before
this route is released. Report when the fallback is used. The console
notice identifies the Windows Temp directory. Show the concrete
diagnostic destination only in the local GUI, separately from the
driver log and the uninstall record.

Initial log failure returns 2 before facts or PLAN. Failure to log the
plan stops APPLY. Final log failure returns 2 and preserves the
displayed transaction result and per-target statuses. Distinguish
dialog dismissal, acceptance and presentation failure. A failed
preview or confirmation display returns 2 with REASON_ACCESS.
A failed final display attempts a minimal failure result and returns 2.

The entry parses section 3.1 and presents a PLAN result before
dispatching APPLY. The console route uses the same parser, plan and
result mapping. On x64 the native worker in section 7.4 inventories,
plans and applies the native operation. The entry presents the
worker's filtered plan and returns the user's decision for that
specific plan in the same worker session. Bind the handoff to the
caller and operation, validate its version, lengths, tag and options,
and reject missing, stale or mismatched decisions. Pass the worker
result through section 3.2. Use the same PLAN and APPLY source in the
worker. Keep later APIs in the platform adapter behind version and
availability checks. Check the worker's imports against its own floor.
The build also checks the list of names the adapter resolves at run
time and the minimum OS version required by each name's gate.

The 9x plan/apply split is the precedent (src/vxd/installer/rdchup.c
and rdchup.h, and docs/testing/rdchid-install-host.md). NT PLAN takes a
complete read-only snapshot. PLAN makes no system calls and leaves
the snapshot unchanged. The adapter gathers facts through the read
ports. Provider PLAN calls the pure read-only validate hook in
section 7.6.6 item 7 before the journal is staged. APPLY is the only
module that executes changes, including rollback. The entry and the worker use these logical types:

| Type | Contents and contract |
|---|---|
| Request | Family tag; install, upgrade or uninstall; selected and previously selected components; retention or purge; preview, interactive or unattended mode. Upgrade deselection uses the same handback steps as uninstall for the selected component. |
| System facts | Running OS, architecture, native view, installation identity and boot/control-set identity; access, elevation, virtualization and shell; manifest and source identities, file/load/share state and signing/prompt readiness; service and class state, owner and platform prerequisites, host and COM evidence; device instances, parents, bindings and ordered filters; installed record, pending work, originals and typed settings. Each queried object has present, absent or unknown status. Unknown evidence required by a rule blocks the dependent steps. |
| Object and snapshot | Kind and canonical target identity: hive/view/control set and value or subtree; full file target; service; package and device instance or collection; shell entry; deferred operation. A snapshot carries presence and exact restorable data or a verified local backup reference. For registry values keep type, length and bytes. For files keep bytes and restorable metadata, including attributes, times and security where applicable. For a binding keep the prior INF/source and section, instance and ordered filter evidence, or explicit unbound state. |
| Plan and step | Operation, source and observed record generation; ordered steps with stable IDs, component and target, expected current state, intended state, dependencies, inverse and readback criteria. Mark ownership and restart boundaries and affected objects for group operations. Include blocked/deferred components and their reason codes. A step with no change needs no mutation. |
| Decision and result | The decision binds the displayed request, ordered step contents and dispositions with a checked digest, and carries any separate section 9 consent. A result gives per-target status and reason, verified changes, unresolved steps and restart state. Only filtered rendering reaches the entry display, stdout and the diagnostic log. |

PLAN selects and orders both forward and inverse work. APPLY checks
the decision, acquires a machine-wide Setup lock shared by all
entries and workers, and revalidates the plan's inputs and record
generation before the first mutation. A changed fact invalidates
the plan if it affects a prerequisite, a target or the result.
Interactive Setup shows a fresh plan. An unattended run with a stale
plan returns a refusal. Recheck expected state immediately before
each write and recheck owners at bind and restore boundaries. A new
conflict after the first write enters recovery. A cooperative Setup
lock does not substitute for live readback. On x64 the native worker
alone holds the lock for the transaction. The Settings caller of the
shared lock and its generation recheck are release requirements in
section 7.6.7. A pending Setup transaction blocks a conflicting write. Use the
Global\ prefix where the OS supports it, including Windows 2000 and
later. Qualify the lock name and scope on earlier systems and use an
unprefixed name on systems without that namespace.

| APPLY port | Operations |
|---|---|
| Registry | Read typed values and enumerate affected keys; create, set, delete or restore explicit targets in the recorded view and control set. A subtree operation enumerates and snapshots all affected data and access information before mutation. |
| Files | Inspect and snapshot; stage verified source bytes, replace, restore or remove an owned file; inspect and manage an exact deferred file operation where supported. Store and flush private journal records and backups. Flush file targets and their containing volumes under section 7.6.2. |
| Services | Read service configuration and live state; register, configure, stop or remove the named service, and verify the requested state. Use the SCM for all service configuration writes and for both configuration and live-state readback. Apply the order in section 7.1 through the SCM. Flush the backing hive under section 7.6.2 before SCM readback. Require the same SCM route for service changes made through an INF's AddService or DelService. Driver Parameters and class or device settings use their own ports. |
| INF and devices | Inspect sources, catalogs, applicable sections, existing publications and affected instances; stage or withdraw a package, bind or restore named instances, remove owned children and read effective bindings. Return assigned published names and pending restart evidence. |
| Shell | On NT 3.1 through 4.0 use the listed shell items in section 7.2.4.1. On later NT attempt shortcuts and the agent Startup item through the shell port. Report a failed or pending item in the Setup result and keep the drivers installed. Remove only exact owned items and accept an absent item or group. Release ownership of an item only when the route qualifies and an exact read shows another image. A refused qualification or a failed read keeps the entry for retry. Record an unresolved write with its expected and intended images. An unresolved write keeps the image before it and the image it was writing. While it is recorded, Setup touches the item only after the shell port's settle answer guarantees that the earlier write can no longer take effect, on a first attempt and on resume after an interruption, and every readback that decides the record is taken after that answer. An install then repeats that same write, and a new command waits for a later run. A verified write, a verified removal, or a qualified read of a foreign item ends the record. An absent read alone never ends it. A shortcut write interrupted before its readback is settled the same way on resume. On rollback the drivers are restored first; the journal then stays open, and the rollback reported pending, until the port settles each shortcut write of an install or upgrade that may still publish and a qualified readback shows the restored image or a foreign item. An item holding the image Setup wrote is removed first. Every rollback decision on a shortcut that an install or upgrade wrote is made by that cleanup, never by an earlier unqualified read (an interrupted removal is not undone, and the early-NT list reverses its own entries), and a restored image counts only once it is flushed and read back. A failed qualification, an unreadable item, an incomplete removal or a failed flush keeps the rollback pending. The port's settle answer gives that guarantee. Use the registry port for Add/Remove and Run registration. |
| Restart and verification | Read boot identity and pending state, and verify the prescribed post-boot owner and input path. Return restart needed separately from a restart request. Request restart only after the explicit answer in section 3. Interactive input verification is timed and must be completed with the device under verification. An explicit failure or expiry starts recovery. Log only the outcome. |

Ports return typed success, no change, pending, conflict or failure
and expose readback of the affected objects. Section 7.2.4.1
defines the separate non-transactional NT 3.1 through 4.0 shell
item route. For transactional operations the adapter supplies
the complete write set of each INF, shell or service operation before
it is admitted. A shell item operation is qualified independently at
its write boundary. Record ownership only after verified write and
readback. An unresolved item on removal is reported and left in place
while driver removal completes, together with the installed command,
its removal entries and the installation identity that a retry needs. For an operation that can change several objects,
record the intent and all originals before the call, and qualify
readback and recovery for partial effects. An assigned identity
such as an OEM INF name needs a pre-call inventory and a qualified,
unambiguous way to identify its publication after interruption.
Use per-instance operations for device changes. Journal package
publication and its inverse. Save both the existing publication
inventory and pre-run bindings for all matching instances before
publication. Until commit, attribute a move to a package published by
this transaction to that transaction, including a Windows-initiated
binding outside the plan. Stop forward progress and reconcile the
move on apply or recovery. Restore the instance from its saved binding
evidence where safe, otherwise report it and retain the package and
undo data for retry. An instance first seen after publication has no
verified pre-run binding. Check for these moves before commit and
again before package withdrawal.

Hold a route if its side effects, attribution, inverse or boot
boundaries cannot be qualified. Use public interfaces and the evidence in sections 7.1
to 7.5 and 8. Preserve the guide settings and defaults from
docs/using/nt-settings.md and rdchidi-touch.md. Setup may read
qualified ownership evidence. The live log controls in
docs/using/nt-control.md belong to the diagnostic client.

##### What Setup shows and what it logs

The plan's numbered steps, masks and reason numbers go to the Setup log
(section 7.6.1) and nowhere else. The window and the console name each
driver that is installed, updated or removed, derived from the components
of the plan, say whether Windows must be restarted, and give one sentence
for a part that is left out. The result says whether Setup finished; a
failure also shows its result and reason numbers for a report. Two callers
keep the numbered text on show: `RDCHCMD /list`, which writes no log,
and the Setups of other products built from this core. On Windows 2000 to
7 the plan names the devices and their present drivers (section 7.6.8).
The window fits 640 by 480, and a long line goes on in the next row.

#### 7.6.2 Transaction and restart

Keep the NT installed record, journal and backups under the running
OS's %SystemRoot%\RDCHID. Bind them to the canonical SystemRoot and
an installation identity created by Setup under that OS's
HKLM\Software\RDC\WinHid. Journal and flush first creation of the
identity before using it for target work. During bootstrap, recover
that step using the canonical root, saved intent and live evidence.
A mismatched record is foreign and cannot be used for recovery or
removal. Stage undo data before the first dependent mutation. The
machine-local record has a versioned committed ownership inventory
and at most one active transaction. The inventory holds the first original and the
last verified installed state for each object and its owning
components, including matching package copies needed for handback.
The journal identifies the transaction, family, operation, source,
boot/control set, base record generation and ordered steps. For each
step record the current pre-step image, its inverse, intended result,
observed result and any deferred operation. The pre-step image is for
reversing an interrupted run; the first original is for uninstall.
Keep both through upgrade and retry. Verify backup identity, length and
integrity before use. Treat unknown schema, damage or missing required
undo data as a recovery refusal. Name the affected targets using
section 3.4 and point to the guide's manual recovery with section
7.1 recovery media and saved hive data. Preserve the journal for that
recovery. Use Q101 for the encoding. Setup refuses a progress slot
with a different version even when the other slot is valid.
On a progress length mismatch, the private store returns any
complete version field so Setup can distinguish that case from a
torn current-format slot.

1. Keep private undo data in `%SystemRoot%\RDCHID\Record`. On NTFS,
   create the directory, fixed header slots and private temporary files
   with Administrators as owner and an explicit ACL granting full
   access only to Administrators and SYSTEM. Verify the owner and ACL
   on existing records and the directory. Require a protected DACL on
   Windows 2000 and later. Reject reparse points along the path or on
   record objects, multiple links on fixed slots and private reads,
   and unknown record filesystem types. On FAT, FAT32 and HPFS the
   private store has no NTFS ACL guarantee and relies on physical access
   control of the system volume. State that in the Setup log and the guide.
   The plan window does not say it: nothing in Setup can change it.

2. Flush removal targets by holding the file open for attributes while
   flushing its containing volume through a writable volume handle.
   Stop dependent work on flush failure. On NTFS, create sibling stage
   files with the private ACL and apply the intended security and
   metadata before flushing the file. Flush the stage name's volume
   before exact readback, including when reusing a stage. The version 2
   file token excludes last access time because ordinary reads can change
   it. Keep the sampled access time in the backup for restore. Earlier
   version 1 file tokens are incompatible. Qualify data and namespace
   persistence on each admitted OS and filesystem.

3. Under the Setup lock, write and verify private SOURCE records before
   publishing a source-bearing plan. Consult them only for an active
   core-validated plan and revalidate the manifest and the required
   files and exact tokens at the bound package path. If evidence is lost,
   refuse a dependent forward write. Keep the path and digest local.

| State | Durable record and next action | Interrupted or failed run |
|---|---|---|
| Planned | No transaction. Show the ordered plan and its refusals. Await the applicable section 3.1 decision and separate section 9 consent. | Rebuild from fresh facts. /list performs no writes, including journal and log writes. |
| Prepared | After consent and revalidation, persist the transaction and its base generation. Before each mutation save and flush its originals and intent, including the full group write set. | Resume by inspecting the latest durable step. Preparation alone leaves all target objects as read. |
| Applying | Execute the recorded step and flush its affected targets even on error. Read back actual effects and make the verification or pending result durable before the next dependent write. | Classify each object against pre-step and intended state. Earlier verified effects and partially applied groups remain in the journal. |
| Awaiting restart | Persist the exact deferred operations, required payloads and boot/owner checks before offering restart. Keep the installed entry and backups. | On the same boot report the pending work. After restart, compare the recorded boot/control-set evidence and verify the effective result before advancing. Continue the planned direction after successful verification. Failed verification or cancellation enters recovery. |
| Recovering | Show the recovery plan on entry. Reverse verified effects in dependency-safe order to the pre-run state, using the actual post-boot effects of any executed boundary (Q102). Journal recovery mutations with the same intent, flush and readback discipline. | If the object matches its pre-step state the step needs no inverse. If it matches a qualified result owned by this transaction, apply the inverse when safe. For a qualified partial group use its recorded recovery steps. If attribution, ownership or safe order is unresolved, preserve the object and report the residual work. |
| Finalizing | After verified apply or handback publish the next committed generation, or a completed removal marker, before releasing its journal. Only retire files, services and packages after verified handback and shared-use checks. Keep a retry entry while work remains. | A valid matching committed generation makes replay unnecessary. After verified handback, retirement runs forward only. Resume only recorded cleanup from the durable handback boundary. Recovery never re-takes the handed-back ports, so there is no new takeover consent to obtain. Keep the removal entry and its worker through the last dependent step; account for any deferred self-removal in the cleanup record. |
| Complete | Report via section 3.2. Successful install or upgrade keeps the first originals. Complete removal retires the undo record after verified cleanup, leaving only the data selected for retention under section 7.1. | A repeated invocation uses the committed result and fresh facts. |

##### Undo with a lost saved copy (NT 3.1 to 4.0, issue 0013)

An undo that cannot read a saved copy would otherwise stay open for
good, and while it is open Setup refuses upgrade and removal. A
version that upgrades an installed one releases it in this one case.

A file step is released when all of this holds:

- the system is NT 3.1 to 4.0 and the transaction has no provider;
- the step replaced a file (saved copy wanted, new file wanted
  present) and the saved copy does not verify;
- the file at the name is the new one, whole, as the step intended;
- the committed record lists the file as Setup's own, with the lost
  copy as its installed state and not as its first original.

Setup journals the step as kept before any further write, and from
then on treats the new file as that step's result of the undo. The
mark stays even if the copy can be read later. The other steps are
undone as usual, boot checks included. Before the journal is closed
Setup publishes the committed record again, under the same
generation number, with the kept files as their installed state.
Without that a later run would refuse them as changed by another.
The saved copy is not deleted.

The undo has then left the earlier settings beside a newer driver
file, which may be the file that failed. So the driver that owns a
kept file is taken out. The published record marks the file's entry
as kept, and as long as the mark stands every Setup run that is not
already a removal of everything plans the removal of that component,
shows the plan and asks as for any removal. The run that undid goes
straight on to it; after a restart, a cut or a refusal the next run
does. The removal gives the port back to Windows' driver (i8042prt
on, RDCPS2 off) and takes the mark with the entry; any later write of
the file clears it too. A file that belongs to no component (the
installed Setup, the readme) is marked but adds no removal. Setup
starts nothing by itself for this: until it is run, the component
stays installed with the newer file.

The kept file is read back again before the record is published; one
changed since the mark leaves the record open. The stored plan is not
rewritten, and the exception covers only the step's undo copy: its
first original and its new file are verified as before. After a cut
between the publication and the close, the rerun finds the journalled
mark, publishes the same content again and closes.

In every other case the record stays open as before: a file that is
not whole, an absent file, and above all a lost original of a file
that was there before Setup came. Nothing of the user's is deleted,
overwritten or given up by this rule.

Host fixtures: the upgrade undone with the copy damaged, unreadable
and gone, on each of NT 3.1, 3.5, 3.51 and 4.0; cut at every step and
run again; the copy made readable after the mark; a changed file at
the name and a lost first original both stay open; the removal that
follows restores Windows' driver. A guest reading needs an upgrade
between two kits that differ in one driver and is owed.

A target write counts as verified after a successful flush and
readback. After each registry write call RegFlushKey on the affected
key before reading it back. For deletion flush the surviving parent.
For SCM changes flush the affected service key or surviving parent
for durability and obtain service configuration and state only
through the SCM. Qualify the backing hive and the amount of the
service change made durable on each adapter. Hold service routes
whose exact inverse or durability cannot be expressed with these
interfaces.

Call FlushFileBuffers on each written, staged or restored file before
its readback, and flush the containing directory entry where the
filesystem allows it. Flush a file scheduled for removal before
unlinking it and flush the namespace change before verifying absence.
For replace, rename and removal, use a qualified volume flush where
a directory flush is unavailable. Flush each ownership-changing state
in section 7.1 before the next ownership write. Before publishing a
committed generation or removal marker, and before retiring any
backup, journal or payload, flush every hive and volume touched by
the transaction. Apply the same flush rules to deferred operations
such as PendingFileRenameOperations and RunOnce before offering
restart. Stage and flush the source of a queued replacement. Treat
PendingFileRenameOperations as a shared append-only queue. Preserve
foreign entries. If recovery encounters its own forward entry still
queued, boot and inspect its effect before scheduling an inverse.
After boot, flush affected targets before verifying deferred work.
An exact outstanding deferred entry requests another boot. A pending
timed input check keeps its own pending result. Report a definitive
mismatch separately from an operational read or verifier failure.
Pending SCM deletion keeps a forward continuation and requests a
restart until both configuration and live absence can be verified. When a required flush fails or cannot be established, keep
the durable intent and undo data and stop dependent writes,
publication and retirement. Qualify the flushes on each admitted OS
and filesystem.

Publish the committed inventory or completed removal marker through
two fixed header slots as in Q101. Place the slots in independently
writable storage so a torn write to either leaves the other intact.
Persist and verify the generation data before writing the inactive
slot in place. Flush its file and volume before treating publication
as complete. Validate both slots,
including their checksums and referenced generation data, and select
the newest valid sequence. A torn publication leaves the previous
valid slot usable. Qualify this on NTFS, FAT and HPFS where supported.
Before reclaiming data a previous valid slot needs, durably replace
that slot with a reference to the current generation or removal
marker at a higher sequence. Retire backups and journal data only
when neither selectable slot can require them and no cleanup step
needs them. Keep durable attribution for non-atomic file replacement
on FAT. Restore or finish a partial or missing target only when
the adapter can tie that intermediate image to the recorded write.
A torn first progress slot with no earlier checkpoint or committed
record leaves a clean start.

Q102 applies to an interruption in Prepared, Applying or Recovering.
A transaction that reached Awaiting restart as planned continues
forward after verified boot. Reverse it if that verification fails
or the user cancels, up to verified handback. For an unplanned boot
during forward ownership or deferred writes, verify only the started
part of that boundary. Recover in reverse after verification, including
an owner mismatch. Hold on a port failure or pending verification.
Compare boot/control-set evidence and observe which deferred operations
took effect before choosing safe inverses.
On Windows NT 3.1 to 4.0 an undo or cancellation gives the ports back
first: the port drivers the plan enabled are disabled and what Setup
disabled is enabled again, flushed, before the ordered reversal touches
a file or another service. A deletion that fails there holds the rest of
the undo for a later run and leaves the ports restored. Removal hands
the ports back and restarts before it deletes anything.
Record the forward boot identity for each restart boundary in progress.
An inverse requests a restart for a boundary only if its forward range
was booted. If the boot occurs during reversal, check the remaining
inverse images and restored input before requesting a restart. A boot
after the inverse is durable can satisfy that boundary even if the
inverse checkpoint did not reach disk. A deferred inverse can require
its own restart to complete. An inverse awaiting its own restart
continues the recorded recovery.

4. Qualify boot evidence separately from device evidence. On NT 3.1
   through NT 5.x, the adapter has no independent kernel boot record.
   It uses the volatile Setup boot nonce of section 7.6.7. Preview only
   reads it and returns PORT_PENDING when it is absent. An APPLY
   invocation establishes it under the Setup lock. An unchanged nonce
   rules out a boot. A changed nonce is not boot evidence by itself,
   because a deleted key is replaced within the same session. A
   restart boundary whose only check is the boot check therefore stays
   pending on these systems, including provider routes. A boundary
   with a separate input check, or with an I2C or SMBus check of the
   loaded state, continues on that check together with its image
   checks. After a verified hand-back, the boundary of deferred file
   retirement completes when every queue entry is consumed and every
   file reads as intended. A consumed entry with an unchanged file
   takes the guarded retry of that file operation. On Vista and 7, qualify the newest System
   Microsoft-Windows-Kernel-General startup event 12 against the UTC
   clock-minus-uptime epoch bracketed by GetTickCount64, within two
   minutes. Derive the 32-bit token from the qualified event timestamp
   and record number. Read SYSTEM\Select Current separately. Missing
   or inconsistent evidence, excessive clock adjustment or a startup
   event outside the bounded scan leaves verification pending. Qualify
   stability across actual restarts. CPU registry timestamps, a clock
   sample alone and Event Log service startup supply no boot evidence.

5. Use the following device evidence after the boot check. A pending
   verification retains the old payloads and undo data. Merged desktop
   keyboard or pointer activity cannot establish which device reported.

| OS | Recorded physical device and owner evidence |
|---|---|
| NT 3.1, 3.5, 3.51 and 4.0 | PS/2 forward switch and stock handback remain pending because CMP_PS2 records neither the physical keyboard nor the pointer identity. A service or named control endpoint cannot distinguish them. Legacy SMBus and I2C active and release paths also stay pending after the service state check. DEVICEMAP names are reusable port ordinals, and the driver-wide controls have no qualified mapping from the ordinal to the recorded bus device. |
| Windows 2000 | Native PnP readback can verify a started exact-instance owner or release when the prescribed owners are absent. Timed physical-device confirmation remains pending because Raw Input is unavailable. |
| XP, including XP x64 | A foreground Raw Input event must have a non-null device handle that resolves through SetupAPI to the exact recorded, started devnode. Check the devnode service, SCM live state and the RDC control endpoint for RDC routes, then recheck ownership after a timed match. Native PnP exact-instance owner and release checks still apply. |
| Vista and 7, x86 and x64 | Use the XP device evidence with the independent kernel boot evidence above. |

6. On XP and later, failed Raw Input registration, missing device
   inventory or interface identity, a HID child resolving to a different
   devnode, and combined or anonymous sources leave the timed check
   pending. Escape, close or expiry of a qualified prompt requests
   recovery. On 2000 and later the CMP_PS2 identity gap holds the PS/2
   forward switch and stock handback in the adapter. NT 3.1 to 4.0 use
   the drivers' own answers of section 7.1 and no timed check.

For interactive Setup, journal, register and flush a one-time
continuation before offering the restart. Choose the trigger by the
detected shell. This transaction continuation is separate from the
first-logon shell helper in section 7.2.4.1. With Program Manager
on NT 3.x or 4.0, register an owned Startup group item only after
qualification in section 7.6.7.
Until then use the manual rerun route. With Explorer on NT 4.0 and later, use
machine RunOnce for a subsequent administrator logon. Both invoke
the installed entry by full path for the recorded transaction and
operation. A continuation started without administrative access or
required elevation reports that an administrator must log on and
leaves the trigger and transaction untouched. After admission,
validate the transaction and operation identity and the boot
boundary. Record consumption or remove any remaining owned trigger
during recovery or completion. A run in the boot that still waits for
the restart makes the continuation again when that logon used it up.
Qualify elevation at continuation
on Vista and 7. Qualify a rerun of the same Setup operation as the
fallback for an unsupported shell or if the trigger was consumed
without completion, logon cannot run it or elevation was declined. An
unattended caller owns restart and reruns the same operation.
When post-boot readback succeeds but the interactive check is still
required, return 4, name the pending check and retain the old
payloads and undo data until interactive verification passes. Report
0 when the interactive continuation completes the requested work.

On NT 4.0, which deletes a RunOnce value before it runs it, an installation or upgrade that waits for a restart also writes `RdcHidFinish` under the machine `Run` key: `SETUP.EXE /shellitems /nopause /unattended` by full path. Such a run waits a minute, so that the RunOnce run of the same logon does the work first, and shows nothing unless it finishes. Each logon tries the finish until a run finds the change closed, or finds nothing recorded, and deletes the value; a run that cannot read the record, has no administrative access or finds another Setup at work shows nothing and leaves it. A removal deletes the value and gets none, as it deletes the program the value would name. The value is not part of the transaction record: it only starts Setup, which decides from the record.

Record 0013 section 9 adds the calibration finish step to the alternating
Setup progress slots and retains its disposition with the committed
inventory. Only Setup writes those slots. The client writes its own
alternating claim and result receipt slots through the common
src/core/store/receipt.c unit (0013 section 9.3 and slices S1d and S9).
Setup reads the same slots through that unit, folds a matching result
into progress and retires the receipt under admission. The finish
step runs after installation publication and required input verification, in the authorized interactive Setup entry. Resume it
through the same continuation entry or manual rerun. Its results do
not reverse verified apply or satisfy a required install check.

Resolve a pending transaction before starting a new install, upgrade
or uninstall. Preview shows the pending state and recovery plan.
Normal failure recovery uses the decision for the original plan and
its displayed inverses. Starting recovery in a later invocation
requires the applicable section 3.1 decision for the displayed
recovery plan. Where its inverse would take over platform input,
display the applicable section 9 consent separately from consent
for the original operation. A pending handback continues forward
without this decision when its verification succeeds.
A crash between an OS write and journal readback is handled from the
saved intent and live observations. Never assume an API failure
means no write, or a successful call means effective ownership.
If an inverse needs a restart, persist and verify it in the same way
as forward work. Use section 7.1's safe order in both directions,
including recovery. For retained settings, default migration and
Diagnostics retirement use sections 3.3 and 7.1.

The invariants for all routes are:

- I1. No installation change before the plan is shown and authorized.
  Section 3.1 controls unattended decisions and write-free preview.
- I2. Every target change, including a recovery write or a deferred
  action, has a durable intent and verified original or evidence of
  absence before it runs. The first original survives all upgrades.
- I3. Uninstall restores owned state exactly, or reports each object
  it could not restore and keeps what is needed for retry. Apply
  section 3.3 to later unrelated edits, ordered lists and retention.
- I4. Interrupted apply and handback preserve a qualified usable input
  path (section 7.1).
  Keep pending state durable through reboot and verified readback.
- I5. Setup and its worker never log key bytes or input data, including
  keyboard, mixed, pointer, pen and touch reports. Use typed events and
  the section 3.4 allow-list for all output. Never log raw registry data,
  backups, input samples, OS diagnostic text or private target IDs.
  Keep exact undo data local and outside reports. Enforce access for
  Administrators and SYSTEM only on NTFS. FAT, FAT32 and HPFS rely on
  physical access control of the system volume as specified above. Use src/win32/setupallow.h and its checker
  for the copied Setup text gate. New message wording is Draft.
- I6. A family, source, admission or ownership change cannot silently
  widen the displayed plan. The x64 worker requires a signed package
  with a matching catalog and successful section 7.4 checks before
  staging or binding.

#### 7.6.3 Family adapters

| Folder | Files and registration | Restart and handback | Shell items |
|---|---|---|---|
| nt3-4 | Copy matching legacy RDCPS2, RDCSMB and RDCHIDI SYS files for the selected services, and optional RDCTSER and hosted RDCTOUCH. Register RDCHIDI through typed service-root and Parameters values from the matching REGINI INI (3.x) or REG (4.0) payload and observe it through SCM. The platform provider uses SCM for its service registration. The scripts remain manual routes. The hosted registration is written directly (section 7.6.9); no INF is used for it. | Use section 7.1 for the PS/2 owner switch, verify keyboard and pointer after restart, and keep valid service paths and both payloads until handback checks pass. Verify the hosted registration and optional COM release. | Program Manager on 3.x and Explorer links on 4.0 per section 7.2.4.1. Add/Remove on 4.0. RDCHCFN on 3.1/3.5 and x86 client and opener on 3.51/4.0. |
| nt-x86 | Stage RDCPS2.INF (mouse filter), RDCSMB.INF and RDCSMOU.INF plus conditional RDCSKBD.INF, and RDCHIDI.INF with RDCHIDK.INF and RDCHIDM.INF for eligible parents and children. Use the matching SYS files, INFs declaring their matching catalogs and applicable USB WDM packages. Apply section 7.3 staging and keep i8042prt and its keyboard. Serial uses the agent and native x86 machine store. | Restart for pending filters, binds or loaded file replacement. Verify handback per instance or collection and retire only unused packages and services. | x86 settings client and opener, Start menu, Add/Remove or Programs and Features, and machine RDCHMON Run registration where needed. |
| nt-x64 | Section 7.4 native worker uses matching AMD64 SYS, INFs and catalogs, native directories and registry view. Apply the x86 row's device roles with signed x64 packages only. Keep the x86 client and RDCHMON, native opener and installed worker. | Verify native readback after restart and use section 7.4's handback checks. Trust and boot preparation stay with the administrator under section 7.4. | Same items as nt-x86 through the native adapter; native applet opens the installed x86 client. |

For nt-x86 the release check requires each INF's matching CatalogFile
in [Version] and the referenced catalog. Use the section 3.1 prompt
policies, including on Vista and 7 x86, where trusted signed packages
can install unattended. Signing stays with the maintainers.

For PnP packages, save the exact selected driver and matching source,
its instance and filters, and any pre-run absence. Re-stage the
recorded prior package if needed and select its driver on the named
instance for handback. Use a qualified per-instance removal for
recorded absence where applicable. Compare effective binding using
SetupAPI device and driver-key evidence for the instance, the
published INF and section, its service, filters and Configuration
Manager devnode status. For restart evidence use DI_NEEDREBOOT and
DI_NEEDRESTART from the device install parameters as applicable,
any restart result returned by the install call, and devnode status.
Verify the effective binding and owner after any required reboot.

| Version | Stage and withdraw | Bind and restore by instance | Qualification or hold |
|---|---|---|---|
| 2000 | Stage with SetupCopyOEMInf. For withdrawal qualify legacy removal of the exact owned oemN.inf and its compiled .pnf, with catalog cleanup through a documented interface if a catalog was installed. | Use SetupDiSetSelectedDriver and SetupDiCallClassInstaller(DIF_INSTALLDEVICE) for the selected or saved driver. | SetupUninstallOEMInf is unavailable. Hold any route without qualified exact withdrawal and shared catalog accounting. |
| XP and XP x64 | Stage with SetupCopyOEMInf. Withdraw with SetupUninstallOEMInf after checking all references. | Use SetupDiSetSelectedDriver and SetupDiCallClassInstaller(DIF_INSTALLDEVICE) for the selected or saved driver. | Hold routes with unresolved package use or an unavailable exact prior binding. |
| Vista and 7, x86 and x64 | Stage with SetupCopyOEMInf and record the published oemN.inf name it returns. Withdraw with SetupUninstallOEMInf after checking all references. | Use DiInstallDevice with the selected driver for the named instance, or the qualified SetupDiSetSelectedDriver and DIF_INSTALLDEVICE route. Use the same per-instance route with the saved driver on handback. | Hold routes with unresolved driver-store use, prior binding or required trust and prompt evidence. |

On Vista and 7, pnputil remains a manual route described in the guide.

On 2000 through 7, admit an I2C keyboard rebind between plathidi
and RDCHIDI only with a tested independent input route. Verify a
second keyboard unaffected by either binding can reach logon and
run recovery, or qualify an independent recovery boot under section
7.1 that can restore both the prior PnP binding and saved service
state on that version. Refuse the rebind before publishing or
changing ownership if neither route qualifies. Use timed
confirmation with the rebound keyboard. On timeout recover from
the journal and retain both packages until handback is verified.

All three rows use section 4 for the application directory, installed
Setup, applicable helpers and removal entry. No desktop shortcuts.
Use sections 9 and 7.1 for takeover, refusal and handback, on every
full plan and retry and at each affected bind or restore. PLAN emits
those rules' blocked targets and required consent. APPLY rechecks the
evidence and refuses a step if it cannot still satisfy the rule. Apply
sections 7.5 and 8 to serial and USB respectively.

#### 7.6.4 Host fixtures to write (8.22)

Run PLAN and APPLY against the same fake system, with observable port
calls, persistent journal storage, injectable write and readback
failures, and simulated restart. Keep volatile and durable target,
journal and backup state separate. Power loss discards every
unflushed write. Assert complete target state, port calls, durable
records and section 3.2 results.

| Fixture | Invariant and expected reading |
|---|---|
| Preview with /log and /yes; cancel; stale decision; concurrent entry; wrong folder/OS/architecture | I1, I6. Zero mutation calls on preview or preflight refusal. A changed plan needs a new decision, with the section 3.1 result. |
| First install, repeated install and upgrade with a foreign backup | I2, I3. Exact type, bytes, file and binding originals or absence survive. No duplicate logon items, filter tokens or publications. Foreign data never supplies an original. A backup flush failure prevents its dependent write. |
| Upgrade defaults, user edits, calibration, deselection, retention, purge and reinstall | I2, I3. Seed missing keys and replace only values equal to recorded old defaults. Preserve user changes and unrelated objects. Verify retained import and Diagnostics cleanup and exact handback where owned. |
| Install, upgrade, uninstall and recovery with power loss before and after each step, including each intent flush, target write, target flush, readback, generation slot write and flush, and retirement | I2, I3, I4. Recover with only durable data. No dependent ownership write, publication or retirement can rely on a volatile target. Exercise volatile file, hive, volume and deferred-operation changes separately. Test missing or corrupt originals and retain recovery evidence on refusal. |
| Partial INF group, publication interrupted before receipt of its name, Windows binding an unplanned instance, and Windows 2000 withdrawal | I2, I3. Recover attributed effects from pre-run evidence. Report an unplanned instance without sufficient evidence, keep its package, and verify exact withdrawal without removing a shared catalog or other package. |
| Planned restart, failed post-boot readback, unattended continuation, and timed input check | I2, I3, I4. Verify forward continuation and trigger ownership, failed verification followed by reversal, result 4 followed by interactive result 0, and a timeout starting recovery. Include I2C rebind refusal without an independent keyboard route. |
| Vista and 7 unelevated or virtualized processes, wrong x86 family entry on x64, and correct nt-x64 launcher | I1, I6. Refuse before target planning with zero mutation calls. The correct launcher leaves target inventory, changes and the Setup lock to the native worker. Check Settings lock and generation revalidation. |
| Two NT installations on one drive and a foreign record | I2, I3. Use each installation's own root and identity. A foreign journal or record supplies no undo data. |
| Torn publication, corrupt slot and retirement on NTFS, FAT and HPFS | I2, I3, I5. The newest valid slot wins. Preserve fallback data until both slots are durable and safe for retirement. Verify NTFS access controls and the plan's FAT and HPFS access limit. |
| SCM service create, configure, restore and delete, including service changes during INF installation | I2, I3. Assert SCM-only service writes and readback across apply and recovery, the backing hive flush before verification, and pending removal while the SCM still holds the service. |
| NT 3.x/4.0 stock PS/2 switch and inverse; held platform port; class or control-set mismatch | I4, I6. Traverse section 7.1's states in the required order. Withhold retirement until post-boot checks; preserve the working owner or recovery route. |
| Missing/incompatible platform, competing owner, missing consent, absent/old/later/removed hosted prerequisite | I1, I3, I6. Apply sections 3.1, 7.1 and 9, preserving required installed paths and originals. Report completed independent work and any requested work still pending. |
| Modern parent, child and composite collection handback with shared service and a later filter edit | I2, I3, I4. Match by instance, preserve sibling and shared objects, and report an unreconstructable binding or ambiguous filter order. |
| Signing prompt, unsigned or mismatched catalog, x64 handoff and native view; loaded file and installed removal without source media | I1, I2, I4, I6. Refuse inadmissible sources before writing; recover an unexpected prompt per section 3.1. Verify native targets, restart state and removal from saved originals. On Vista and 7 x86 exercise unattended staging with a trusted matching catalog and refusal when signing would prompt. |
| Worker, preview, log and failure output with injected private paths, key bytes and input payloads | I5. Only allow-listed fields leave Setup. Raw undo records and raw OS errors never enter output or the shareable report. |

#### 7.6.5 Guest plan

Apply the legacy guest gates in section 7.6.7. Test NT 3.1 to XP SP2. Verify that each applicable manifested
executable starts on NT 3.1, 3.5, 3.51, 4.0, Windows 2000 and
Windows XP RTM, SP1 and SP2. Exercise the Startup continuation on
NT 3.x and NT 4.0 with Program Manager, including a non-administrator
logon followed by an administrator logon. Exercise machine RunOnce
under Explorer. On Vista and 7, exercise elevated launch from
Settings and from the continuation, including a declined prompt
and a rerun of the same operation.

#### 7.6.6 Provider contract of the NT Setup core

1. Platform Setup uses the same NT PLAN, APPLY and recovery core for
   its legacy SCM and WDM controller packages. The trusted entry selects
   the provider route and owner from its build and verified package or
   installed record. PLAN takes the provider manifest and read-only
   inventory and produces guarded core steps. APPLY and recovery
   validate the route, owner and every primary and related effect
   independently. The platform reuses the core's concrete SCM,
   registry, file and INF port adapters delivered in WinHID S4, S5
   and S6. Platform adapters are limited to manifest translation,
   read-only inventory mapping (including pairing evidence, PciReloc
   and client counts) and the item 7 check table. The platform owns
   its section 6 evidence. Production selection of the shared core
   waits for S4c (legacy SCM qualification) and S5/S6 (INF and native worker qualification) to land. The platform contract
   cites record 0008, sections 5.1, 5.2 and 6.
   Sections 3.1, 3.2, 3.4 and 7.6.1 to 7.6.3 govern the common
   entry, result, privacy and transaction rules.

2. Both entries, the native workers and WinHID Settings writers use
   one machine mutex, named Global\RDCNTSetup wherever the Global
   namespace exists (Windows 2000 and later, NT 4.0 Terminal Server
   Edition), and RDCNTSetup otherwise. Create it with a DACL granting
   access only to SYSTEM and Administrators. Use one name per OS to
   serialize writes to shared services and packages. Qualify its
   scope and access for every admitted writer. Under the lock, inspect both
   record namespaces and revalidate the displayed decision, inventory,
   generation, owners and dependencies before writing. Hold the lock
   through each apply or recovery session. Release it at a durable
   boundary before waiting for a restart. After an
   abandoned mutex inspect durable state and live effects before
   admitting any work. An occupied lock or an existing name that
   cannot be opened or acquired returns 1 (REASON_CONCURRENT) with
   the same guidance to close the other Setup or Settings session
   and retry. A valid pending WinHID transaction blocks
   provider APPLY and continuation, and a pending provider transaction
   blocks WinHID APPLY and continuation, regardless of target overlap.
   Apply the same exclusion between providers. Return 4
   (REASON_PENDING) and direct the operator to the entry that owns the
   pending work. Only that entry can continue or recover it. Unreadable,
   foreign or unsupported record evidence returns 1 (REASON_RECORD)
   before changes. Successful /LIST reports the pending state with 0
   and REASON_PENDING, using read-only inspection without the writer
   lock. Recheck after lock acquisition even if preview found no
   pending work.

   Each owner's pending work must always reach idle through that
   owner's own entry (/RECOVER to pre-run state) without any action
   by another owner. PLAN refuses before changes with 5 (REASON_OWNER)
   if completion would require another owner's transaction. For
   example, a provider removal with a WinHID client names WinHID
   removal as the first operation. If a new cross-owner dependency
   appears while work is pending, report the owning entry's exact
   /RECOVER command as the exit.

3. Provider PLAN substitutes its exact family and OS row and platform
   controller, resource, service order, reference and handback checks,
   including provider pairing (platform 0008 section 5.1), for the
   WinHID component, source, host and input preflight. It
   bypasses WinHID's stock PS/2 skew, class edits, settings migration,
   I2C client admission, SMBus pad and input handback planning. Keep
   common checks for running root, native architecture and view,
   administrator, elevation and virtualization, source and manifest
   trust, prompt readiness, filesystem and durability, complete
   inventory, record validity, boot/control set and stale decisions.
   Removal and recovery use qualified local evidence with media absent.

   The platform still owns I2C bus, GPIO and ACPI services. Inventory
   actual platform and WinHID I2C, PS/2 and SMBus owners, including
   platps2, input-bearing platsmb and plathidi services, filters and
   retained or pending bindings. Refuse installed platnt even if
   disabled, an unresolved input owner or an incomplete required
   stand-down with 5 (REASON_OWNER). Provider Setup can verify completed
   external input handback and independent input under platform 0008
   sections 4.2 and 5.2. It cannot perform that handback. Preserve
   qualified coexisting input and refuse withdrawal or disruption of a
   provider with a live, restart-pending or retained client dependency.
   Recheck before disable, unbind, delete and each affected inverse.
   WinHID applies sections 7.1 and 9 to its own install, retry,
   handback and recovery, including the platform I2C owner and
   bus-interface gates and Q89 separate interactive takeover consent
   wherever required. Provider approval and unattended switches
   confer no input takeover authority.

4. On x64 the x86 launcher delegates target inspection, provider PLAN,
   APPLY and continuation to the native platform worker, which alone
   takes the writer lock. Use sections 7.4 and 7.6.1 for native paths
   and registry view, verified AMD64 package and catalog, elevation,
   trust and boot readiness. Bind a versioned, length-checked handoff
   to the caller, owner, family, operation, options and worker session.
   The launcher displays only the filtered plan and returns the
   decision for its exact digest, observation and generation. Return
   the worker's filtered disposition and section 3.2 result. Missing
   or stale decisions, wrong worker or owner and mixed views refuse
   before writes. For /LIST the media launcher may start only the
   same-package native SETUP.EXE in a read-only session bound to /LIST
   to obtain native SetupAPI and registry facts. The child refuses
   any decision token, APPLY or continuation request, takes no writer
   lock, opens no writable log and stages no record. Platform 0008
   sections 2 and 6 require this preview exception.

   The installed native SETUP.EXE is both entry and worker. It shows
   its own plan and takes the decision in-process under section 7.6.1.
   Installed commands use no launcher or handoff, and installed
   /LIST starts no child.


5. Reserve bits 16 through 30 (0x00010000 through 0x40000000,
   mask 0x7FFF0000) in enum setup_component for provider components.
   Keep the reserved mask within positive 32-bit enum values for the
   supported C toolchains. WinHID accepts only its existing request
   component bits and uses CMP_COMMON internally. Each provider
   accepts only its manifest-assigned bits inside the reserved mask.
   A bit has meaning only with its owner ID, so separate providers
   may allocate the same bit. Reject unknown, wrong-owner, unassigned
   or row-inapplicable requested and previous bits with 1
   (REASON_REQUEST), without masking them off. Validate the recorded
   membership as well. Provider registration belongs to the owner
   record and consumes no component bit.

6. The manifest is a versioned immutable table supplied by the
   provider. Use typed rows because PLAN must validate fields and
   dependencies without executing manifest instructions.

   | Record | Required fields and interpretation |
   |---|---|
   | Manifest | Schema version, stable provider ID, component ID to single-bit assignments, and rows. Provider and row IDs are bounded ASCII tokens from A-Z, 0-9, underscore and hyphen. Compare their canonical uppercase form. A provider ID is 1 to 8 characters so it fits an 8.3 directory component on NT 3.1 FAT. Refuse an out-of-range ID or a derived key or record path exceeding SETUP_NAME (96) with 1 (REASON_REQUEST). |
   | OS row | Stable row ID, family, exact running OS version criteria and native architecture, SCM or WDM route, offered component mask, and required capabilities, OS API, trust, resource, boot and verification predicates. Select exactly one matching qualified row. Missing, overlapping or held matches refuse with 1 (REASON_FAMILY or REASON_UNQUALIFIED as applicable). |
   | Object row | Stable row-local ID, owning component bit, canonical object kind and name, operation applicability, typed desired snapshot or verified source reference, dependency IDs, sharing scope, effect declaration and forward and inverse verification criteria. Resolve WDM selectors to exact named instances in the inventory before PLAN. Retain matching hardware IDs, admitted INF section and the exact INF, catalog and binary identities. A selector authorizes inventory and matching only. |
   | Effects | Each operation declares its complete named write set, including related members and their snapshot types, attribution and guards. The inventory supplies exact expected and inverse images. PLAN binds intended images and order to that evidence. Dependencies name rows of the same OS row, form an acyclic order and place undo in a safe reverse order. |

   Use the section 7.6.1 canonical object representation. SCM service
   names are canonical service keys, with an empty value field.
   OBJ_START is the Start projection of that service through SCM
   where the route qualifies a separate transition. Registry names
   identify native HKLM, an explicit control set for SYSTEM targets,
   the exact key and, for OBJ_VALUE, a separate value name.
   OBJ_SUBTREE requires the complete enumerable image and security.
   OBJ_FILE names a canonical SystemRoot-relative target and uses
   verified source or local backup tokens. OBJ_PACKAGE uses the
   verified package identity, translated to the exact published INF
   identity on readback. OBJ_DEVICE names a full canonical PnP
   instance ID, including the enumerator and instance suffix. An
   exact deferred operation can be a generated journal effect of a
   qualified file transition. Reject aliases, traversal, wildcard
   writes, truncation, duplicate or conflicting identities, unknown
   types, excess capacity, missing originals and incomplete write
   sets before admitting work. Resolve case-insensitive names to
   one object. Verify source paths relative to the extracted
   package and bind the manifest identity to its schema, owner,
   selected row and verified manifest bytes. Bind the source identity
   to the exact payload bytes. Record both identities in the plan
   and generation. Source-free removal and recovery use the admitted
   row and local evidence saved in the record.

7. The platform adapter translates the closed SP_VERSION 4 rule
   table described by src/common/setup/setupplan.h into item 6 rows.
   SManifest binds manifest and source identity, OS row, architecture
   and pairing requirements to the rule array. Map each closed rule
   to its typed object and effect declarations. Map SPlan target
   and operation to the selected core row and requested operation,
   bind its manifest, source and inventory identities, and carry its
   ordered effects under the declared component membership. SEffect
   supplies the rule binding, forward and inverse changes, ownership,
   dependencies, reference scope, child effects and readback evidence.
   Fresh inventory supplies exact snapshots. Every admitted row and
   effect requires a matching closed rule.

   Define the provider check table in setupcore.h as a const struct
   of pure, read-only functions. The core calls each hook with a
   fresh inventory snapshot read independently of the manifest and
   saved plan. The hooks take the admitted manifest and relevant
   plan, step or child data and make no system calls.

   | Core call point | Provider hook and required check |
   |---|---|
   | PLAN, before journal staging | Validate, equivalent to sp_validate for SP_VERSION 4, including sp_pairing_check of nt_i2c_candidate for install and upgrade. |
   | Under the writer lock, after revalidation and before the first dependent forward effect | Start check rechecks nt_i2c_candidate for install and upgrade. NT uses this hook in place of sp_start. |
   | Immediately before each effect and each inverse | Guard, equivalent to sp_guard, rechecks the exact scope, state and ownership. |
   | Before each registration child write or child inverse | Guard child, equivalent to sp_guard_child, checks the named child's exact presence, value and owner. |
   | At post-boot Verify after deferred work, before releasing the guarded boundary | Verify, equivalent to sp_verify, checks nt_i2c_live and nt_i2c_transport (legacy IOCTL or WDM child query) when pairing is required. |

   Uninstall and inverse paths run their guards without candidate
   or live pairing evidence. Map SP_SCHEMA to 1 (REASON_REQUEST),
   or 1 (REASON_RECORD) for durable data. Map SP_PREREQUISITE to 1
   (REASON_EVIDENCE) and SP_OWNER to 5 (REASON_OWNER). Refusal
   precedes the guarded write or hold release.

8. Store provider InstallationIdentity under
   HKLM\Software\RDC\Platform\Setup\<provider-id>, in the native view.
   Keep its journal, backups and committed generations under
   %SystemRoot%\RDCPLAT\Setup\<provider-id>. Keep these locations fixed
   per owner so both entries can detect pending work with the source
   absent. Inspect the fixed WinHID root and enumerate registered
   provider identities and provider record directories, including
   bootstrap intent predating the identity value. Classify the
   provider directories as follows.

   - A directory without an identity and with valid bootstrap intent
     is pending for that owner (4/REASON_PENDING). A complete owner-bound
     PLAN in a virgin record is a preparation even before the first
     progress checkpoint. The owner can discard it through /RECOVER
     or persist the initial intent before resuming. This applies to the
     fixed WinHID record and each provider record.
   - A completely enumerated empty directory without an identity or
     bootstrap intent is idle. Leave it in place.
   - Unrecognized content, an identity mismatch or incomplete
     enumeration returns 1 (REASON_RECORD). Name the path and the
     applicable manual recovery steps.

   Bind each record to route, owner, installation identity,
   canonical SystemRoot, record root, family, row, control set and
   base generation. Verify the boot volume and effective control set
   before replay. The core journals and flushes bootstrap identity
   separately under section 7.6.2 before dependent target writes.
   Bootstrap and private stores are core bookkeeping. Each owner
   advances its own generation and holds at most one active
   transaction. Use both namespaces for coordination and reference
   checks. Only the record owner publishes or repairs its generation.

9. Platform registration is a separately owned parent operation in
   the same journal under platform 0008 sections 2 and 5.1, with
   the section 6 interruption and source-free removal gate. It has
   three children, each with exact before and after presence, value
   and owner, guarded inverses and first originals.

   | Registration child | Core representation |
   |---|---|
   | worker | OBJ_FILE for the verified local SETUP.EXE at the fixed name under the item 8 record directory. On x64 use the native executable. |
   | removal_command | SETUP_COMMAND record value whose exact bytes equal the quoted canonical full path of the journaled worker followed by a space and /UNINSTALL. On NT 4.0 and later UninstallString equals that value. On NT 3.x the record value alone supplies the direct command. |
   | add_remove | OBJ_SUBTREE for the exact one-segment provider key HKLM\Software\Microsoft\Windows\CurrentVersion\Uninstall\RDCPlatform-<provider-id> in the native view. On NT 4.0 and later it contains DisplayName and UninstallString. On NT 3.x record this child as absent on both sides. |

   Use Add/Remove on NT 4.0 and later, including Programs and
   Features on Vista and 7. The platform's DisplayName is Draft until
   approved, and the release gate fails while that label is Draft.
   Preserve foreign values in a qualified existing key and refuse
   unqualified collisions or a command byte mismatch. Run the item 7
   guard-child hook before each child write and each child inverse.
   The fixed registration operation is the sole authority for these
   targets. Keep the local worker and command callable without media
   through verification and reversal. Retire them after verified
   removal and any retained-claim cleanup under item 12. Provide a
   qualified independent continuation for deferred self-removal.
   The installed entry supports /UNINSTALL, /LIST, /RESUME, /VERIFY
   and /RECOVER under platform 0008 section 2. Use manual rerun for
   restart, verification and recovery to keep shell writes out of
   provider recovery.

10. Legacy mutations use the SCM for create, configure, Start, stop
    and delete and for configuration and live-state readback. Save
    the exact service configuration or absence, typed provider values
    and file bytes/metadata. Flush against the actual affected hive
    and namespace before readback. Use the registry port only for
    separately declared non-SCM values. Apply platform 0008 section
    5.2 ordering, including Base before Pointer Port, and its
    qualified relocation and boot recovery rules. For loaded legacy
    service replacement or withdrawal stage inverses, disable where
    qualified, restart and verify effective unload before replacing
    bytes or retiring the service. Preserve images still reachable
    from bootable control sets, including Last Known Good. An inverse
    crossing a loaded generation uses the same guarded boot boundary.

11. WDM APPLY dispatches OBJ_PACKAGE primary writes through INF
    publish/withdraw and OBJ_DEVICE primary writes through INF
    bind/restore. The same ports perform inverses, with inspect,
    binding, enumerate and flush for readback and durability.
    Section 7.6.3 selects the OS route: Windows 2000 uses
    SetupCopyOEMInf and qualified exact OEM INF/PNF and catalog
    withdrawal, XP and XP x64 use SetupCopyOEMInf and
    SetupUninstallOEMInf, and Vista and 7 use those publication and
    withdrawal calls with driver-store reference checks. Bind and
    restore per instance with the selected-driver class-installer
    route, or qualified DiInstallDevice on Vista and 7. An API route
    confers no platform OS-row admission. Apply platform 0008 section
    5.2 and section 6 evidence gates for each exact OS, architecture,
    applicable INF section, catalog, prompt policy and removal route,
    including held rows.

    Save pre-publication inventory and pre-run bindings. Journal
    per-instance expected, intended and inverse images, including
    prior driver, package and INF section, ordered filters, service
    and devnode evidence or explicit unbound state. Save local
    prior-package bytes where re-staging is needed. Restore the named
    instance to its exact saved binding or qualified unbound state.
    Attribute an assigned OEM name and any redetection effects from
    durable pre-call evidence. Stop on an unplanned move and reverse
    only attributable effects with safe originals. Preserve the
    package and undo data when attribution or restore is unresolved.
    Flush and verify each primary and related effect, including INF
    AddService or DelService effects through SCM evidence.

12. Enumerate all shared references across provider and WinHID
    records and live, nonpresent, pending and retained consumers,
    including loaded and queued images. Account for package, catalog,
    service, parameters and files. Reuse compatible shared objects
    only when the complete write set leaves them unchanged. Refuse
    replacement, withdrawal or inverse of a shared object while
    another consumer references it. Restore only instance-owned
    effects in that case. Verified removal can release membership
    while preserving an object held by passive sharing. The
    publisher retains the first original, exact installed image,
    cleanup claim and callable removal entry in its committed
    inventory. The cleanup claim is a non-consuming reference,
    never yields REASON_PENDING and never blocks the other owner's
    guarded replacement or withdrawal of its own membership.
    Provider removal still requires verified withdrawal of dependent
    clients under platform 0008 section 5.2.

    With no consumer remaining, the publisher's guarded cleanup
    retires the object only if its image exactly matches the
    recorded installed image. A mismatch drops the claim and
    preserves the object as foreign. A reinstall by the same owner
    adopts the claim and its first original. Verified partial
    uninstall with a retained claim reports 0, names the retained
    object and prints the exact later installed /UNINSTALL command.
    The remaining consumer's verified removal prints that command.

    If an actual started effect cannot be safely reversed, retain
    the active journal and report the affected target. Recheck
    references and exact state under the mutex before forward,
    inverse and deferred work, and before publication and retirement.

13. Use Q101 and section 7.6.2 for independently versioned saved-plan,
    progress and committed generation/header layouts. Before S4p,
    WinHID used saved plan 5, progress 6 and generation and selector
    4. The initial S4p owner-scoped records
    used saved plan 8, progress 6 and generation and selector 7.
    The current formats are SETUP_PLAN_FORMAT 11,
    SETUP_PROGRESS_FORMAT 9 and SETUP_GENERATION_FORMAT 10 (including
    the selector). The saved plan binds the uninstall base generation
    digest. The progress record carries the durable SCM cancel and
    independent retirement continuation state. The committed generation
    carries the dependency membership for each cleanup claim.
    PLAN-only preparation introduces no stored progress state. Validate
    lengths, checksums, sequences, transaction, owner and generation
    references before writes. With no older shipped format, refuse
    a non-current progress slot even when the other slot is valid,
    including a length conflict exposing a complete non-current
    version field. A damaged current-format slot can fall back only
    to a valid current checkpoint under section 7.6.2. Preserve
    unreadable or foreign data and return 1 (REASON_RECORD).
    A recognized shipped older pending format returns 4
    (REASON_PENDING) and names the installed entry's exact
    continuation command. There is no shipped older format, so the
    older-format compatibility fixture is inapplicable. A complete
    zero version is non-current. A short prefix with no complete
    version field may use the damaged-slot fallback. Unknown or
    damaged version evidence returns 1 (REASON_RECORD). Replay uses
    the installed entry that wrote the pending record. Upgrades read committed
    generations of every shipped FORMAT.

    Stage exact backups and flush intent for every mutation and
    inverse. Check live expected state and that the adapter's
    re-enumerated set equals the durable declaration. Classify
    partial effects even after API failure. Require qualified
    attribution before undo, and flush and read back before advancing.
    Q102 governs interrupted apply and restart. Verify effective
    boot/control set, exact loaded or released provider image and
    logical transport, controller start/query/release, running SCM
    state, per-instance PnP binding and consumer state as applicable. A successful
    configuration write, queue result or alternate control-set
    reading cannot satisfy the planned boot check. Keep durable
    pending work, the installed entry and originals until verified
    commit or reversal.

    The saved plan decides which steps and inverses recovery can run.
    PLAN rejects input settings, input services, input bindings,
    shell and agent actions in any manifest row or related effect.
    Examples include ConnectMultiplePorts, i8042prt Start, Pointer
    Port settings, any input filter edit, Run and Startup, and
    RDCHMON. Reject invalid manifest or supplied plan scope with 1
    (REASON_REQUEST) and invalid durable scope with 1 (REASON_RECORD).
    APPLY and recovery reject valid-looking saved or
    supplied steps carrying those objects or any effect outside the
    owner and admitted controller scope. Apply the same check to
    deferred and partial effects. Only the separately declared
    platform registration and core bookkeeping are additional writes.
    Recovery uses the saved route and scope with fresh evidence to
    recheck guards. It does not synthesize WinHID migration, input
    consent, input verification, shell, agent or retention steps.

14. S4p starts with these failing-first host fixtures. Use the
    durable fake system of section 7.6.4 and platform record 0008
    section 6. Run the real planner, APPLY and recovery through the
    ports. Check forbidden calls as well as target and record bytes.

    | No. | Host fixture | Invariant | Expected reading | Test name |
    |---|---|---|---|---|
    | 1 | Provider SCM create, configure, restore and delete | I2, I3 | SCM dispatch and flush precede readback. Exact prior configuration or absence returns after guarded removal. First original survives upgrade, pending delete survives restart, and no input port writes occur. | provider_scm_lifecycle |
    | 2 | WDM package shared by two providers or by provider and WinHID | I2, I3 | Publish once, preserve the other binding, service values, image and package on withdrawal and rollback. Withdraw an unused owned publication only after the last reference and fresh guard. Restore saved driver or unbound state by instance. | provider_shared_package |
    | 3 | Interruption at every cut, including registration and recovery | I2, I3, I4 | Cut both edges of every operation and barrier, with partial effects, torn slots, dropped flushes, assigned INF name loss and reboot after each cut. Reconstruct from durable data only, cut again during reversal, preserve callable removal with media absent and converge to verified state or a stable reported foreign conflict. Refuse unknown progress versions even with a valid peer slot. Route shipped older pending work to its installed entry with code 4 and read shipped older committed generations for upgrade. | provider_durable_cuts |
    | 4 | Effective SCM and WDM readback after restart | I2, I4 | Stale boot, wrong set, loaded old image or wrong binding cannot commit. Correct boot verifies provider start/query/release and dependencies, then advances. Exercise reversal after failed readback. | provider_boot_readback |
    | 5 | Pending cross-record in both directions | I1, I6 | Apply and continuation return 4/REASON_PENDING, successful preview returns 0 with the pending reason, and only the owner can recover. Neither blocked record changes. | provider_cross_record_pending |
    | 6 | Wrong owner bit | I1, I6 | Reject WinHID bits in provider requests, provider bits in WinHID requests and unassigned bits or mismatched owners in either request or saved state. No target writes. | provider_owner_bits |
    | 7 | Input steps in manifest, effects, supplied plan or durable plan | I1, I4, I6 | A realistic controller row with an input, shell or agent effect fails even with otherwise valid identities and checksums. Neither APPLY nor recovery calls a writer or trigger. | provider_forbidden_effects |
    | 8 | x64 worker handoff | I1, I5, I6 | Native PLAN and APPLY alone see native targets, one worker holds exclusion, and filtered results reach x86. Reject stale decisions, wrong owner and mixed views. The media /LIST child refuses a decision token, APPLY and continuation. Catch any child lock acquisition or writable-log attempt. Installed native /LIST starts no child, and installed native /UNINSTALL displays and accepts its own decision in-process. | provider_native_handoff |
    | 9 | Unattended refusal | I1, I4 | A predicted prompt returns 1 before writes, unresolved input handback returns 5, and neither /YES nor /UNATTENDED supplies Q89 consent. An unexpected apply prompt enters recovery and returns 2. | provider_unattended_refusal |
    | 10 | Two-record lock exclusion | I1, I2, I6 | Race two idle records through the common name. One writes, the other returns 1/REASON_CONCURRENT. After release it rechecks both records and sees 4 if the first has pending work. Exercise abandoned-lock inspection, cross-session exclusion on NT 4.0 Terminal Server Edition and a pre-created inaccessible name. Verify the DACL grants access only to SYSTEM and Administrators, and exercise an existing name that cannot be acquired. Both lock refusals return 1/REASON_CONCURRENT with identical guidance and no writes. | provider_machine_lock |
    | 11 | Pairing at PLAN, start check and Verify | I1, I4, I6 | Exercise correct, missing and swapped legacy IOCTL and WDM child query transports. A changed candidate between PLAN and the lock recheck refuses before dependent writes. A post-load transport mismatch holds the boundary and prevents further writes or commit. Uninstall stays callable without pairing evidence after provider start failure. Check that each refusal precedes the guarded write or hold release. | provider_pairing |
    | 12 | Registration children and child guards | I2, I3, I4 | Check each child guard before forward and inverse writes, including the NT 3.x record-only command. Preserve foreign values in an existing qualified RDCPlatform-<id> key. Refuse an unqualified collision and a command byte mismatch before the guarded write. | provider_registration_children |
    | 13 | Owner-only escape | I2, I4, I6 | Refuse provider removal with an existing WinHID client (5/REASON_OWNER, WinHID removal first). With provider uninstall pending, redetect a WinHID client. WinHID APPLY returns 4/REASON_PENDING, and provider continuation names its own /RECOVER command. That command restores pre-run state without a WinHID transaction. WinHID removal and then provider removal succeed. | provider_owner_escape |
    | 14 | Non-consuming cleanup claim | I2, I3, I6 | Publisher removal returns 0 with the retained object and exact cleanup command. Consumer upgrade replaces the image while the claim remains committed. Consumer removal prints the cleanup command. Publisher cleanup drops the stale claim and preserves the replacement as foreign. With the recorded image still present and no consumers, cleanup retires the object. Reinstall by the publisher adopts its first original. | provider_cleanup_claim |
    | 15 | Installed but disabled platnt | I1, I6 | Provider PLAN returns 5/REASON_OWNER before writes even when the installed platnt service is disabled. | provider_disabled_platnt |
    | 16 | Provider record discovery without identity | I1, I4, I6 | Valid bootstrap intent returns 4/REASON_PENDING for the owner. An empty directory is idle. Unrecognized content returns 1/REASON_RECORD with path and manual recovery. No target or record writes. | provider_record_discovery |

    Record each failing reading before the implementation and the
    passing reading after it. Platform 0008 sections 5.1 and 6
    require these end-to-end results before the platform selects the
    shared core for production. Each family still requires its own
    qualified adapters and effective guest evidence.

#### 7.6.7 Legacy adapter guest gates and first-release slices

On NT 3.1 through NT 5.x, Setup reads a nonzero DWORD nonce from a
protected volatile key, `HKLM\HARDWARE\RDCWinHidSetupBoot`. The hardware
hive is rebuilt at boot. Preview only reads and holds when evidence is
missing. An APPLY invocation establishes the nonce under the machine
Setup lock before gathering the facts for its plan or continuation.
Later reads in that invocation use the same token and still check
the active control set. The nonce mixes UTC time, uptime and process ID
with any usable local UUID. On NT 3.x without a network adapter the
local inputs also supply the nonce when UUID creation is unavailable.
A deleted key can mimic a new boot. A changed
token is only one condition at a restart boundary and the existing
service-state, image and input checks remain required where applicable.
A boundary whose only check is the boot check stays pending, because
no reading of the loaded state follows the token. Deferred file
retirement after a verified hand-back is the exception. Consumed queue
entries with the files applied complete it, and a consumed entry with
an unchanged file is retried. The calibration
witness keeps its own key and still requires a usable local UUID.
The boot event reader on NT 6 and later keeps its existing rules.
Host fixtures cover first use, a second read in the same boot, a new
boot, deletion, preview without writes, and failing or missing UUID
creation. A token change with an intact queue and unmoved files must
leave deferred replacement and self-removal awaiting a restart. A token
change at a boundary whose only check is the boot check must hold it
pending, also after a real boot. Deferred retirement after hand-back
must hold on a token change alone, retry a consumed entry with an
unchanged file and complete once the retry is applied. Calibration must have no witness when UUID
creation fails or is unavailable. Guest
readings on NT 4.0 and x86 XP compare tokens before and after a warm
restart. NT 3.x without a network adapter and the nt-x64 token leg
on XP x64 and Server 2003 x64 are owed.

1. Hold the shippable NT 3.1 through 4.0 transaction until the gates
   below pass on their listed OS versions. The host lifecycle gives
   the adapter lower-port capabilities through fixtures.

| Held operation or evidence | NT version | Reason and evidence required |
|---|---|---|
| Boot identity, control set and Last Known Good | 3.1, 3.5, 3.51, 4.0 | The volatile token has host readings and a single NT 4.0 warm restart reading. Setup associates a failed set with an interrupted plan using SYSTEM\Select and the boot token. |
| Last Known Good after service activation | 3.1, 3.5, 3.51, 4.0 | Accept a DWORD Failed from 1 to 999 as the previous set only if it differs from Current, matches the journal plan control set, Select Current agrees with the boot reader, and the boot token differs from the plan token. A missing value, another type or length, 0 and numbers above 999 name no set. The Failed==Current check is defence in depth: matching Failed to the interrupted plan's control set already refuses this case. LastKnownGood can change at logon and does not qualify recovery. The journal and committed record still require the same Windows root and installation identity. Once the journal closes, Failed alone cannot qualify a committed record from a different set; Setup refuses it with REASON_RECORD and section 7.1 manual recovery services the installation. For a plan from that failed set, only the component's own RDC service registration (RDCPS2, RDCSMB or RDCHIDI) absent with its whole key is already undone. Check the whole service key before treating a missing value as a vanished registration. A present foreign value still blocks recovery. Another owner's service, such as i8042prt or plathidi, must hold its recorded original, intended or inverse state; an absent key holds the journal with REASON_EVIDENCE. Any other owner transition in the interval of a vanished registration keeps its restart and inverse input verification, even when the selected set already holds the original. The interrupted forward path, a cut after the activation write before the restart checkpoint, uses the same classification as the armed restart. A pending or failed read in the classification holds it as pending or refused, even when another registration value confirms the absence. Reverse the remaining effects, including returning the platform client after takeover, and retain the image load and exact readback checks. Host cases cover install, takeover and upgrade, stale selections, ordinary reboot and continue and cancel; the SCM install route runs under NT 3.1, 3.5, 3.51 and 4.0 facts, the others under NT 4.0 facts. Guest readings are owed on NT 4.0 and 3.51, and refusal or recovery on NT 3.1 and 3.5. |
| PS/2 takeover and stock handback | 3.1, 3.5, 3.51, 4.0 | The readings, guards and check boot of section 7.1 admit it. A guest reading of install, restart, input, uninstall and stock handback is owed on each version, and on NT 4.0 of a failed RDCPS2 start with Last Known Good and of a power cut after the registry writes. |
| SMBus ownership and handback | 3.1, 3.5, 3.51, 4.0 | The reading and check of section 7.1 admit it. A guest or hardware reading with a pad that has an SMBus side is owed. |
| I2C ownership and handback | 3.5, 3.51, 4.0 | The reading and check of section 7.1 admit it. A guest or hardware reading with the platform's bus driver and an I2C HID device is owed. On NT 3.1 an I2C keyboard is admitted beside a PS/2 or USB keyboard (section 7); the guest reading of that pair is owed. |
| Whole-service creation, reconfiguration, removal and inverse | 3.1, 3.5, 3.51, 4.0 | Qualify the native SCM aggregate for the service key, dependencies, load-order group and related state, with exact attribution and inverse after a partial call. Preserve the SCM-reported spelling when it round-trips through the record encoding. That readback establishes neither raw registry restoration nor package path equivalence. |
| Diagnostics subtree cleanup | 3.1, 3.5, 3.51, 4.0 | Requires a protected exact backup and security restore provider with matching APPLY save and image routes. |
| Shell selection | 3.1, 3.5, 3.51, 4.0 | Qualify the stock bare Winlogon Shell REG_SZ with consistent shell-window evidence on the current desktop. A Progman-class window alone is ambiguous. Custom, alternate spellings and inconsistent or missing evidence leave the shortcut route unqualified. Report the item outcome and continue the driver transition. |
| Shortcut creation and removal | 3.1, 3.5, 3.51 Program Manager; 4.0 Explorer | Use the first-logon and Explorer link routes and guest readings in section 7.2.4.1. Report a failed or pending item in the final Setup summary and continue the driver transition. |
| Shortcut item publication, change and removal | Explorer on later NT through 7 | Require restorable target, arguments, description, working directory, icon, hotkey and other properties, with verified write and inverse. A normalized command is insufficient. Qualify a separate group transition with a complete inverse when the group is absent. Item writes cannot create a group. Report a failed or pending item in the final Setup summary. It does not hold or roll back the driver transition. |
| Program Manager Startup continuation | 3.1, 3.5, 3.51, 4.0 with Program Manager | Use manual rerun until exact item readback and inverse are qualified. Explorer machine RunOnce retains its route. |
| Deferred file writes and deletes | 3.1 | The OS has no deferred file route in this adapter. |
| Deferred file writes and deletes | 3.5, 3.51, 4.0 | Keep disabled in retail facts until exact queue attribution, flush, readback and inverse qualify. A target-only MoveFileEx delete carries no transaction identifier. Leave the shared queue intact. The deferred stage now shares the immediate route's NTFS projection and descriptor, SACL included, and its stage readback. That changes no deferred admission. |
| Final installed Setup retirement | 3.1, 3.5, 3.51, 4.0 | Requires a verified independent continuation image and trigger for the selected shell and qualified removal of the installed image. |
| Agent stop, executable sharing and unknown load state | 3.1, 3.5, 3.51, 4.0 | Wire qualified session and loaded-image observation into facts and the immediate direction-specific guard. NT 3.1 and 3.5 lack a qualified probe. On 3.51 and 4.0, a pre-existing process at the expected path still leaves stop and no-op pending. Module metadata alone cannot establish the full loaded image. Verify file sharing and load state on each row. |
| Immediate file effects on common payloads and the private record | 3.1 through 7, FAT and NTFS | Create absent targets and replace or remove only exact owned images through the file route below. The real port advertises the route only on NT 3.1 to 4.0 and 5.0 to 6.1, on a FAT or NTFS system volume, with the native file setter and, on NTFS, SeSecurityPrivilege enabled. Host fixtures cover the route. Guest qualification is owed on FAT NT 3.x and NTFS NT 4.0 and XP: descriptor and SACL round trip, held ancestors and checked-handle rename and unlink, sharing, delete-pending names, stage and volume flush, interruption recovery and retirement. Outside the private record path, a missing directory parent requires tracked creation and inverse. |
| Legacy RDCHIDI.SYS image placement, replacement and removal | 3.1, 3.5, 3.51, 4.0 | Use the immediate file route, as for common payloads: the native setter is an NT 3.1 export, so the unlink and the no-replace rename act on checked handles. The effect set still requires the separate RDCHIDI evidence of the legacy reader. Guest qualification is owed with the route. |
| Immediate file effects on HPFS | 3.1, 3.5, 3.51 | Held pending until HPFS has its own qualification. The private record keeps its HPFS support. |
| Package and hosted applicability | 3.1, 3.5, 3.51, 4.0 | Verify the manifest digest against the unnamed source bytes. Project file metadata for the destination filesystem and require exact stage readback, including on reuse. OS-specific payload applicability and hosted prerequisites still require qualification. |
| Entry startup and console wait | 3.1, 3.5, 3.51, 4.0 | Verify the manifested GUI and console entries start and the console caller observes completion and the result. |

For immediate file effects, the planner checks the live token against
the committed ownership inventory. Apply passes the expected token to
the file port, which repeats the comparison before mutation. A
present file with a different token, a named stream, more than one
link, a reparse point or junction, or a short name resolving to another
primary name is a conflict. An ambiguous metadata read holds the
route pending. Neither publication nor removal may replace an
unexpected occupant.

Every observation and mutation first opens each ancestor of the
target below the volume root with traverse access and without delete
sharing, and keeps it open until the operation ends. A rename or
removal of a held directory needs delete access and fails on
sharing. Each held directory must report a directory without a
reparse point through its handle, and its entry must carry the
primary name used to reach it. The leaf is then opened with neither
write nor delete sharing and its entry is checked again. Data,
stream evidence and security are read through that one handle.

FAT requests no file security or stream reads. On NTFS the image
token carries the owner, group, DACL and SACL, and on NT 6.x the
mandatory label, read through the checked handle with
GetKernelObjectSecurity. Reading or setting a SACL needs
SeSecurityPrivilege enabled, and without it a SACL cannot be seen
to exist. Setup enables the privilege for its process. Where it
cannot be enabled, the NTFS route is not advertised and every NTFS
observation holds pending. Restoration cannot then be shown exact.
Preserve the installed descriptor on upgrade. For an absent target,
project an explicit Administrators and SYSTEM descriptor with read
and execute access for Builtin Users and no SACL. Write the stage
descriptor through the stage handle with SetKernelObjectSecurity,
SACL included, so that an inherited audit entry the image lacks is
removed. On NT 5 and later, pass the DACL and SACL protection of
the image. Verify the saved descriptor bytes in the image token
using record 0020's length rule. Enumerate streams through the NT
3.1 backup APIs. A nonempty file must report exactly one unnamed
data stream of the size its handle reports, and an empty file at
most one empty one. Hold the operation when enumeration is
inconclusive. NTFS on NT 5 and later gives a file an object ID once
a shell link tracks it, as the Start items do for the settings
client. Accept one unnamed object ID stream of at most 64 bytes as
link-tracking metadata outside the token. It is not carried to a
replacement or restored with a saved image, so a link that tracked
the file by object ID resolves it by path again. Extended
attributes and any other stream remain a conflict.

A read-only file refuses the delete disposition, so its unlink would
fail after the proof is written. A present read-only file holds the
file effect pending before planning, the legacy RDCHIDI.SYS image
included, and the port holds a read-only present or wanted image
before any change.

Flush and verify the private before-image, then write, flush and check
the stage. Before any unlink, open and verify the stage and the target
through checked handles and keep both open. A sharing failure or a
changed stage then leaves the installation intact. Attribute the
interval between unlink and publication with a durable proof. The
proof and the stage are named for one direction of one step of the
saved plan. The name binds the plan's transaction, the journal serial
it was admitted at and its checksum. The forward direction leads from
the expected to the intended image and the inverse from the intended
to the inverse image. The proof records that binding, the target
path and both tokens. A proof or stage of another plan never
qualifies an absent slot. No released Setup wrote the earlier unbound
proofs, so none is accepted.
Unlink through the checked file handle. The name stays until the last
handle closes. An opener that shares delete keeps it pending and the
route returns pending. Publish the checked stage into the held parent
by rename with replacement disabled. A name that appears after the
last check is a collision and stays. FileRenameInformation and
FileDispositionInformation are the public DDK file information
classes used here. Resolve the setter at run time and hold if it is
unavailable. On interruption, the saved intent and observed token
determine the completed effect or the inverse. An absent slot during
replacement requires both the interruption proof and the checked
stage of the same plan, step and direction. Temporaries are named
after their destination and removed before reuse, through a checked
handle that shares neither write nor delete, only while they are
evidently Setup's own. The file must be plain, writable and
single-link, under its plan-bound name. A stage temporary must be no
larger than the image being staged. Its data is not compared, because
a cut can leave the size durable before the data. On NTFS it must
carry the private descriptor it was created with or the image's own,
which is written after the data. A record temporary must carry the
private descriptor on NTFS. On FAT, which has no descriptor, the checks of the private
record directory stand for the file's, and any plain file under the
name of a stage temporary, no larger than the image, counts as Setup's.
Anything else under a
temporary name is a conflict and stays. When the plan closes, by
commit, rollback or cancellation, remove its proofs and any of its
stages still holding their exact image, with the temporaries of its
stages, proofs and saved images. A stage that is not its exact image,
or a temporary that is not evidently Setup's, stays. So does a stage
temporary whose image can no longer be resolved. Each of these names
is bound to the plan and is never reused. Something of the plan that
cannot be removed now fails the plan erase, so the plan, which lists
what to retire, stays and the close is retried on the next run. Do
not change the deferred queue qualification.

The legacy RDCHIDI.SYS takes this route on NT 3.1 to 4.0 as on XP.
The route lifts the PORT_PENDING hold on a present legacy RDCHIDI.SYS
preimage on NT 3.x and 4.0. The image step is described only where
the file route itself is advertised, so HPFS on NT 3.x, or NTFS
without SeSecurityPrivilege, plans nothing for it.

The private record store checks the canonical SystemRoot\RDCHID parent
on every use. Only the write path creates RDCHID. On NTFS, create it
with Administrators as owner and an explicit DACL granting full
access to Administrators and SYSTEM and read and execute access to
Builtin Users. Require a protected DACL on NT 5 and later. An existing
RDCHID must be a directory with no reparse point, a trusted owner and
the exact DACL on NTFS. Hold an unsafe existing parent without
changing its security. A missing SystemRoot or other ancestor above
RDCHID holds the operation. A missing RDCHID on the read path can
establish record absence. Record retains its separate
Administrators/SYSTEM-only ACL. The system ancestor and ACL-free
filesystem qualifications still apply.

For a qualified NT registry value transition, including installation
identity bootstrap, declare each absent key in the path as a related
tracked effect with an absent first original and exact component
membership. Journal the creation intent and attribution before the
call. Open pre-existing keys without claiming them. On inverse,
remove only empty keys still attributable to this transaction's
creation, deepest first. Preserve pre-existing keys, replaced keys
and keys with foreign values or subkeys. Report retained created
paths as residual effects and continue the rest of the inverse. Use
the same recorded membership and inverse after interrupted partial
creation. Create each declared component under an open parent and
write that component's creation identifier as its key class in the
create call. Check the class and empty key counts and delete through
the verified open handle. Use ntdll NtDeleteKey because Win32 has no
handle-based key deletion API. The handle keeps deletion bound to
the opened key if its name is reused. A foreign value written
between the emptiness query and deletion is lost because these
interfaces cannot make the two operations atomic.

Uninstall removes a created key after its last owner and the
values under it are retired. It uses the same class and emptiness
checks, visits descendants before ancestors and reports retained
keys. Perform key cleanup after the committed inventory is durable
so interrupted cleanup can repeat without recreating keys. For a
purge that removes the installation identity Setup created with
its key path, publish an empty removal marker in both selectors
before deleting the identity value and then the keys. Bind a
continuation after identity removal to that marker and its saved
transaction. Keep the identity and its created ancestors eligible
for a later purge when settings are retained. A fresh
Software\RDC\WinHid path qualifies when the rest of the route
qualifies.
Hold direct service-root values using the same case-insensitive
predicate and normalized paths in fact qualification and dispatch.

2. The following slices belong to the first release.

| Slice | First-release work |
|---|---|
| S4c | Complete and qualify the nt3-4 adapter, shared GUI and console entries, and the checked three-family build. Apply the legacy guest gates above. |
| S4p | Qualify the platform provider route for legacy SCM and WDM controller packages under section 7.6.6. |
| S5 | The nt-x86 Setup of section 7.6.8. |
| S6 | The nt-x64 Setup of section 7.6.8 in the native worker, with its launcher and signed package checks. |

The following qualification work remains open.

| Work | Qualification owner |
|---|---|
| Settings-side caller of the shared lock and real cross-session access and abandonment with Settings | owed by 5.7 RDC WinHID Settings slice |
| Loaded image disable, reboot, effective unload, replacement and inverse, including Last Known Good | owed by WinHID S4c under 7.6.7 item 1 and by platform 0008 S3a for the provider |
| Production SP_VERSION 4 translation, closed-rule inventory, independent source-path and WDM selector evidence adapters and negative fixtures, and provider check table | owed by platform 0008 S3a |
| Signed native worker admission, native readback, end-to-end filtered per-target preview and result exchange, and full session-bound APPLY exchange | owed by S6 |
| Production Add/Remove image with exact foreign values and security, and qualified independent continuation for deferred self-removal and first-install reversal | owed by platform 0008 S3a and WinHID S6 |
| Independent provider record ancestry and closed-row admission, real ownership and boot evidence, and installed entry qualification | owed by platform 0008 S3a, with WinHID S4c qualifying legacy SCM |
| Full independent provider and WinHID uninstall closure, consumer upgrade and cleanup, and full guard status and interruption matrices | SCM closure, consumer upgrade and guard/cut matrices owed by WinHID S4c and platform 0008 S3a |
| Retail provider/provider exclusion, abandoned-session revalidation and provider/WinHID owner escape through verified removal | cross-session and abandoned-lock revalidation and verified owner escape owed by WinHID S4c and platform 0008 S3a for SCM |
| Shared package collateral and inverse, partial INF and lost assigned names, repeated recovery cuts and inverse guards for every registration child | full registration child inverse and repeat-cut qualification owed by platform 0008 S3a and WinHID S6 |
| Live, nonpresent, retained and restart-pending ownership and unattended consent across both entries | owed by WinHID S4c for legacy SCM and platform 0008 S3a for provider inventory and admission |

The S4p host preview seam binds a filtered read-only reply to the caller,
session, operation, observation, generation and plan digest. S6 owes
qualification of the transport, native worker session and complete
per-target exchange. Local dialogs can show exact record paths and
commands. The console shows the allowed owner, program and operation
fields. The legacy and native guest gates are required before using
host fixtures as production evidence.

3. Superseded for nt-x86 and nt-x64 by section 7.6.8: their entries run
   the engine of that section, on x64 through the native worker of its
   item 10. A system or a role that section does not offer yet returns 1
   (EXIT_REFUSED, REASON_UNQUALIFIED) before any change and can write
   `Result 1, reason 17, verified 0, unresolved 0` to the diagnostic
   log where enabled. The initial and final logging exceptions in
   section 7.6.1 can return 2. Leave files, registry, services, bindings,
   installed records and restart state untouched apart from the
   diagnostic log. /list creates no log. Both modern entries remain
   held from release until their routes qualify under section 7.6.8.

#### 7.6.8 Windows 2000 to 7, x86 and x64: the Setup that uses Windows' own installer

1. Aim. This section replaces the INF port design for nt-x86 and
   nt-x64: the write-set projections, private images and sources,
   receipts, SetupAPI log ties, before-images of driver store objects
   and byte-exact inverses. After any crash, reset or power cut
   Windows starts, the keyboard and a pointer work, and running Setup
   again completes the operation or cleans up. Files or published
   packages may be left over until then, and Setup reports them.
   PLAN and APPLY (section 7.6.2) stay the design of nt3-4 only. Where
   sections 7.1, 7.3, 7.4, 8 and 9 ask nt-x86 or nt-x64 for an exact
   restore, this section takes precedence.

2. Scope. x86 on 5.0 (2000 SP4), 5.1 (XP SP3), 5.2 (2003 SP2),
   6.0 (Vista SP2) and 6.1 (7 SP1). x64 on 5.2, 6.0 and 6.1, all work
   in the 64-bit worker of item 10. The order of work is the PS/2 pad
   on XP x86, then SMBus and I2C pads and I2C touch screens on x86,
   the same on x64, USB touch, the TrackPoint and the game pads.
   Each role stays REASON_UNQUALIFIED until its guest reading passes.

3. Checks before any change. Administrator, elevation, family and
   system; the installer lock; no pending Setup of another entry; no
   older platform input service (platnt, platps2, platsmb, plathidi).
   The platform drivers were never released with input, so Setup refuses
   and does not take over as sections 7.1, 7.3.11, 7.4.11 and 9 say.
   Every package's CatalogFile, exact SHA-1 members and signature, and
   on Vista and 7 x64 the trust and Test Mode checks of section 7.4.3:
   Setup reads the mode from SystemStartOptions and says what is
   missing, because a filter that Windows does not load takes the
   pointer with it. Vista and 7 x86 load a driver of any signer, so a
   whole package whose signer they do not know only gets their question;
   the predicted Windows prompt; no newer installed version. Device
   selection is by exact present instance: the PS/2 mouse on i8042prt,
   the SMBus function by its class code, the I2C controllers, then the
   children of a parent this Setup serves. A device for which this
   package lacks an INF, its own or that of a device its driver makes,
   stays as it is and the report names the INF. The other devices are
   installed. With none left Setup refuses. An I2C controller is taken
   when PLATI2C.INF names it and no other driver runs it; there can be
   several. Whether ACPI names a HID device on it cannot be seen before:
   Windows lists such a device only once its controller has a driver
   (read on XP SP3). A controller that shows none goes back in the same
   run, and that is only logged. A HID device that shows no keyboard or
   pointer, such as a sensor hub or one that does not answer, is given
   back and is not left on the driver. Without an earlier driver it gets
   what Windows chooses for it, else it keeps its node with no driver: a removed node is found anew at the next
   start and holds the service of our INF with no driver (read on XP).
   Setup records it, and a later run leaves it alone, also with a
   maker's driver on it, without a message and without a restart, until
   a removal forgets it. So a pad that answered too slowly in the first
   run is tried again only after a removal and a new installation. An
   entry with an empty INF name is no earlier driver. Known limit: where
   Windows also refuses the null driver, the node is removed as before,
   and a later run can find it anew, try it again and ask for another
   restart; this was not seen in a guest. The packages that drivers share
   go only after every device of every controller was looked at, and
   stay while a controller was not looked at yet, so that such a device
   takes nothing away from another one. A device that does not answer
   ahead of one that does is for a guest leg (XP); one that answers
   without a keyboard or pointer is host test only. The bus driver serves
   the controllers that have it when it starts, so one that gets it after
   another one runs it shows its devices only after a restart. When such a
   controller shows none, Setup cannot tell whether one is there: that run
   gives no controller back and asks for the restart and another run, also
   when the only device is on the first controller. The run after the
   restart gives an empty controller back and records it, so that no later
   run asks for a restart because of it; such a controller keeps the
   driver until a later run has seen it served. Disable and enable of
   one HID device while another is in use is host test only, not read in a
   guest. A controller
   that already runs plati2c from another installation is left as it is
   and only its HID devices are bound; after a removal they have the
   null driver, because that bus driver goes on showing them. While such an installation, or a
   record of the platform drivers' own Setup, exists, no other
   controller is taken (record 0019, section 4), and a published INF is
   not ours there, even when it is byte for byte the one beside Setup.
   The SMBus function is taken only when
   the mouse has an ID of the driver's list of InterTouch pads
   (src/nt/setup/padnames.h, checked against smbtpdec.c): with its
   default settings RDCSMB leaves every other pad to PS/2. It is not
   taken from another driver. A chipset package that only names the
   function counts as no driver and is recorded like one. More
   than one candidate for a single-device role, or a list that cannot
   be read, holds that role. The keyboard of an I2C device had no driver
   before, so taking it needs no other keyboard. Setup writes no signing policy and no trust store
   and does not use PnPUtil. An attended run lets Windows ask its own
   question about the driver, and a no there ends Setup with the earlier
   driver working and, on a first installation, nothing left behind. An
   unattended run needs a package for which no prompt is predicted. From
   XP on it also runs SetupAPI in non-interactive mode, so that an
   unexpected prompt fails instead of waiting. In that mode Windows takes
   only a package it trusts, even when the policy is Ignore (read on XP
   SP3 for a catalog of an untrusted signer, an unsigned one and none), so
   Setup says before any change that the package needs an attended run.
   Once every device runs on our driver a repeated run has nothing to ask.
   Windows 2000 has no such mode and follows the policy.

4. The record. One key, HKLM\Software\RDC\WinHid\Setup in the native
   view, written and flushed (RegFlushKey) before the first change:
   - Format, State (installing, installed or removing) and the product
     version. The devices and INFs below say what is installed.
   - Per INF: the SHA-256 of every INF this Setup publishes, added
     before the publication, and the oemN.inf names under which it is
     published, with the older ones that are still there.
   - Per device: role, instance ID, whether it had a driver, that
     driver's INF, section, provider and version, and its ordered
     UpperFilters and LowerFilters. The first entry of a device is
     never overwritten, across upgrades as well.
   The published INF is found by comparing the digest of each oemN.inf
   in the INF folder with the recorded ones, so a lost name costs
   nothing. The INF names its version and catalog, so equal bytes are
   this package, whoever published them. The bytes of a published INF
   are flushed at once. A power cut before that leaves the file with its
   size and only zeros in it: such a file is ours when the record holds
   its name, or, before the name was recorded, when it has the size of
   the INF beside Setup. It goes with the older ones. A cut can also
   leave the empty oemN.inf with which SetupAPI takes a name (read on XP
   SP3). Nothing says whose such a file is and it does no harm, so the
   next run names it in the log and leaves it.
   Deleting this key is the last step of a removal.

5. Install, in this order. Each step looks first and does nothing when
   its result is already there, so the same code serves the first run,
   a rerun, a repair and an upgrade.
   1. Write the record.
   2. Flush it. Nothing else changes before that.
   3. For each PS/2, SMBus or I2C driver put the SYS in
      System32\drivers through a flushed temporary file and one rename,
      create its demand-start service and flush the SYSTEM hive. A
      filter token is therefore never on disk before the image and the
      service it names. When Windows cannot replace a loaded image, the
      rename is left to the next start, the later steps of that driver
      wait, and Setup asks for a restart and another run.
   4. SetupCopyOEMInf for each package without a published copy. After
      a cut the INF can be there without its catalog, so a copy counts
      once the record names it, and otherwise the call is made again. When
      our image is there already this comes before step 3: Windows Vista
      and 7 x64 load the new image at any later start and need its
      catalog then. A
      package Windows does not trust or the user refuses is not tried
      again.
   5. Take another product's tokens out of the mouse's UpperFilters
      (item 8) and flush. The mouse then starts as a plain PS/2 mouse
      whatever happens next.
   6. Bind each parent to the exact driver node of the published INF:
      on 5.x SetupDiBuildDriverInfoList limited to that INF,
      SetupDiSetSelectedDriver and the class-installer calls
      DIF_ALLOW_INSTALL, DIF_INSTALLDEVICEFILES,
      DIF_REGISTER_COINSTALLERS, DIF_INSTALLINTERFACES and
      DIF_INSTALLDEVICE; on 6.x DiInstallDevice. For the PS/2 mouse on
      5.x DIF_INSTALLDEVICEFILES is left out and DI_NOFILECOPY is set:
      its stock files are in use and step 3 placed ours. The same holds
      for going back to msmouse.inf, not for another maker's INF. That
      way back runs in SetupAPI's non-interactive mode where there is one:
      XP asks otherwise whether the driver may replace the keyboard's,
      which is the same i8042prt (read on XP SP3).
   7. Read back the INF, service and filters of the device. A device
      that is not as intended goes back as in item 6 at once. The new
      stack is effective after the restart, not before.
   8. The INFs of a parent's children are published before the parent is
      bound. Once it runs, wait up to ten seconds for a child and bind
      it in the same way, before Windows asks about it. When none
      appears, give the parent back and withdraw its packages. A package
      that cannot be withdrawn is named, and the run ends with
      EXIT_PENDING, or asks for its restart first; the drivers that are
      in stay, and a later run withdraws it. When the
      parent waits for the restart, the children come then. An I2C HID
      device is itself the parent of its keyboard and pointer. The
      firmware's own entry of that device (PNP0C50 or ACPI0C50) appears
      beside it and needs no driver. XP asks for one at every start (read
      on XP SP3), so Setup installs none for it, which ends the question.
      A USB touch screen consists of parts that Windows makes from what
      its driver shows, a pointer among them. After a change of the
      driver in either direction Setup does step 1 of record 0002,
      section 22, for that screen alone: it removes the entries of the
      parts, present or not, and lets Windows find them again. Without
      this XP kept the old parts, and taps moved no pointer (read on XP
      SP3). They are removed before the bind as well, so that Windows
      makes them for the driver it starts with after a cut, and a run
      after a cut does it again.
   9. The programs, for either processor type: Setup, its 64-bit
      part with SHA256.TXT, the status program, Settings, readme.txt
      and SETTINGS.TXT in the RDCHID folder and RDCHID.CPL in
      System32. Then the Start menu group RDC WinHID (Touchpad
      settings only with an SMBus pad, Calibrate touch screen only
      with a USB touch screen), the RdcHidMon value under Run and the
      entry in Add or Remove Programs. The pointer works before this
      step, so a program the package lacks is named in the log and
      left out, and a menu item that cannot be made is reported. Then
      State installed. Withdraw older published INFs that no device
      uses any more. Ask for the restart.
   UpdateDriverForPlugAndPlayDevices stays unused. It tries every
   present device with the hardware ID and cannot be limited to one. The
   SMBus and mouse IDs are shared by devices this Setup does not take,
   and the per-device calls exist on every system here.

6. Removal and going back. Write State removing. For each device with
   our INF or our filter token, recorded or bound by Windows later,
   present or not, children first: take our token out and flush, so that
   the mouse is a plain PS/2 mouse from here on; bind the recorded INF
   again when it still exists and offers a matching node; otherwise the
   best node that is not ours. A function that had no driver gets none
   again (the null driver), because Windows would ask about a function
   it detects anew, and is removed only when that fails. A power cut can
   spoil the compiled copy (PNF) of an INF, which hides its drivers from
   Windows as well (read on XP SP3 for msmouse.inf), so when no node is
   found the copy is deleted and the search made once more. Without any
   node a mouse stays on our INF as the plain mouse it is by then, a
   touch screen stays as it is, and the run fails: removing the device
   could leave no pointer at the next start. Then put
   back recorded filter tokens that are missing and whose service
   exists. Only when a new reading finds no device with our INF or our
   token, and the SYSTEM hive is flushed: withdraw the INFs
   (SetupUninstallOEMInf without force; on 2000 delete oemN.inf and its
   PNF and leave the catalog, which the log names). A keyboard or
   pointer that our bus driver made stays in use until the restart, and
   Vista and later then refuse (read on 7 SP1 x86). It is removed, and
   its controller has no driver any more, so it does not come back and
   its INF alone is withdrawn with force. When all are gone
   and a second reading still finds no such device, delete the service
   and the SYS (at the next start when loaded), the shell entries and
   the files, let Windows detect removed devices again, flush the SYSTEM
   hive, and last delete the record. When a device on our I2C bus driver
   runs on an input driver that another installation brought, before or
   during the removal, the bus driver stays with its service, its package
   and its controllers. The record goes, so it is another installation's
   bus driver from then on (item 3). An install before that next start is held, because the
   queued deletion would take the new files, the running SETUP.EXE of a
   removal among them. A device that is not
   present is removed from Windows' list and installed again by Windows
   when it returns. When the earlier driver of a maker cannot be
   installed again, Windows' own driver goes in, the maker's filters
   stay out and the report names the INF. An unattended removal that
   would bring back a maker's driver is held, because that driver's
   installer can ask. Section 7.1 decides what happens to
   settings and calibration. A step that fails is reported, the rest
   goes on where it is safe, and the record stays for the next run.

7. Interruption. Until step 5 Setup has changed no device. From step 4
   on Windows itself may choose our INF for a matching device it finds
   new; that device gets a complete driver, since step 3 came first, and
   removal finds it. In step 6 and in a rebind Windows changes one
   device; after a cut it may start that mouse with the old driver, with
   ours, or install it again from the INFs it knows. No token of an
   absent or a second pad filter is in its list at any point. The keyboard is another device and is never
   touched. After the cut Setup finds State installing or removing and
   offers to continue or to remove. Guest readings cut the power in
   the publication, during the bind, after it and in the removal.

8. A mouse with another product's driver or filter. The touch pad
   software of ordinary laptops (Synaptics, ALPS, Elantech and others)
   binds this same mouse with its own INF and adds its own token to
   UpperFilters. Windows drops both when another driver is installed.
   The earlier design held every such mouse, which would have refused
   most laptops with their maker's touch pad software. The simple
   design does not refuse. The plan names the present driver and its
   maker, says that it stops working while RDC WinHID is installed, and
   asks. The maker's program stays installed and may complain at logon.
   Removal binds the maker's INF again, which brings its filter back,
   and item 6 completes the list. The maker's token leaves the list
   before our bind, since two pad filters cannot share the device. Class filters are never changed. An unattended run gives no
   such consent and refuses with REASON_CONSENT. Asking, and replacing
   the driver after a yes, is the maintainers' decision. The same holds
   for a maker's driver that came after a completed installation of
   ours: a repeated run asks, an unattended one refuses, and after a yes
   the record holds that driver as the one to bring back. When ours then
   cannot be installed, that driver goes back with its filters. Where
   Windows still has the mouse on it, only the filters are written back:
   it is not installed again, which its missing files could refuse. A filter
   whose service has gone stays out. The same
   holds for a filter that a maker's program put beside ours while the
   mouse stayed on our INF. The record gets the filter as well, also
   when a removal is the next run, and it comes back with the earlier
   driver. A run that
   continues an interrupted installation does not ask again about the
   recorded driver. A guest reading
   covers the way back with a real filter driver or a stand-in that
   writes the same INF and UpperFilters, and what the maker's program
   does at logon without its device; errors at every logon would be
   named in the plan text.

9. Reuse and tests. The engine is src/nt/setup/infsetup.c. It keeps the
   selectors (portinf_select.c) and the package, signature and prompt
   checks (portinf_trust.c) and takes the order of its installs, the
   exact-node selection, the retry of SetupCopyOEMInf, the choice of a
   driver that is not ours and the 2000 withdrawal from the installer of
   rdc-usb-windows (src/installer/rdcu_inst_eng.c), with provenance
   rows. The host fixtures run it over the fake PnP and SetupAPI world,
   stop it at every call, run it again and require the finished or the
   original state. The guest reading of each role covers install,
   restart, input, removal, restart and the previous driver, and a
   power cut in the install followed by a rerun.

10. The x64 worker.

   - Worker image admission. The 32-bit entry (SETUP.EXE or
     RDCHCMD.EXE) launches the native worker RDCH64.EXE from its own
     directory only after the worker's SHA-256 digest matches its one
     row, nt-x64/RDCH64.EXE, in SHA256.TXT, and its header is a PE32+
     AMD64 console program. The entry holds the verified file open,
     shared for reading only, until the worker has started. Otherwise
     it refuses with REASON_SOURCE before any lower call. The media
     entry reads SHA256.TXT in the folder above nt-x64. The installed
     entry reads the copy beside itself in the application directory,
     so the x64 payload rows must install SHA256.TXT and RDCH64.EXE.
     An upgrade puts the new inventory there as SHA256.NEW before it
     replaces the two, and deletes it once both are on the disk. The
     installed entry takes it when SHA256.TXT does not fit the worker,
     so a cut between the two copies leaves a Setup that starts. When
     the old worker is in use and waits for the next start, SHA256.TXT
     waits with it. An installed SHA256.TXT that another program keeps
     closed counts as different. When either waits, SHA256.NEW stays until a later run
     or the removal deletes it.
     The entry does not check catalog membership of the worker: the
     release catalogs belong to the driver packages and hold only
     each INF and SYS, and no catalog names RDCH64.EXE. SHA256.TXT is
     not signed, so the digest finds a damaged or mixed package, not
     a deliberate replacement of both files.
   - Windows and console. The worker shows the plan, every question,
     the result, the restart question and the calibration offer
     itself, with the same dialogs and the same code as the other
     families. It is a console program. It shares
     the console and the standard handles of RDCHCMD.EXE, and is
     started without a console by the windowed SETUP.EXE. The worker
     alone holds the installer lock, writes the Setup log and reads
     the target. The entry shows nothing after a valid reply, and
     returns the worker's exit code. It shows a result of its own
     only when no valid reply arrived.
   - Reply frame v2. The worker returns one frame, version 2, that
     generalizes the provider preview framing. It carries its
     length, the session binding, the operation and mode, the final
     result and reason, a summary of the plan that was shown, the
     APPLY result projection with targets count and restart flag, and
     a SHA-256 digest over the frame. The plan rows are not repeated
     in it, because the worker has already printed them. The launcher
     refuses a wrong version, length or digest, a second frame, and
     an exit status that differs from the framed result.
   - Session binding. The launcher passes the parsed request and a
     random 16-byte session nonce to the worker over an anonymous
     pipe. Two inherited pipe handles are the worker's only
     arguments. The worker authenticates the session before any
     target read: the request's version, length and digest, values
     that the argument parser can produce, and a caller that is the
     worker's own parent process. Without a session it ends with
     exit code 1 and shows nothing. The reply carries the caller, the
     worker process, the nonce and the request digest.
   - Protocol version. The request and the reply carry one version
     number, SETUP_X64_VERSION. Version 2 added the choices of the
     untried devices to the request. Version 1 was in trial packages
     only and never given to users (0.0.1.0 is the first release), so
     an upgrade cut between the copies of SETUP.EXE and RDCH64.EXE
     cannot leave a released version 1 worker beside a version 2
     launcher, and no path between the two is kept. After the first
     release a change of either frame has to keep an old launcher and
     a new worker, and a new launcher and an old worker, able to talk,
     because such a cut can leave one of each.
   - Lost worker. A preview without a valid reply is a refusal,
     because a preview writes nothing. For any other mode the worker
     may have changed the system before it was lost, so the entry
     returns 2 with REASON_EVIDENCE. The record is left as it is, and
     the next run reads it.
   - Toolchain. The worker is built with the WinDDK 7.1 amd64
     compiler from the same C89 core sources.
   - x64 import allow list. The worker has its own static import
     allow list, checked by the build as for the x86 images.
     SetupAPI, NewDev, CfgMgr32 and WinTrust names are resolved at
     run time.
11. The record and what the window shows. An entry under Devices says
    that Setup meant to take the device, not that it did. A device whose
    entry is there and whose driver is not ours is not installed where
    State is not installed, or where it is on Windows' own driver or on
    the driver the entry names:
    its row keeps the tick, which can be cleared, and does not say
    "Installed already". The record keeps its form, so a record that
    0.0.1.0 wrote is read by the same rule. The entry itself stays for
    the removal.
12. A maker's driver that could not be put back. Before Setup installs a
    maker's driver again it writes Owed in the device's entry, and takes
    it away when that driver is in. While it is there the record is not
    deleted by a first installation that failed, and a later removal
    tries that driver again, also where State is installed. A record
    without the value is read as before.
13. Two devices with the same name and hardware ID. Their rows on the
    Devices page also show the instance ID, which the plan and the log
    already show. No new text.
14. The ELAN touch screen in one run. Windows lists the panel's ACPI
    node only once its controller has had a driver, so a node that is
    not there yet is also looked for by its _HID string ELAN0001 in the
    DSDT that Windows keeps under HKLM\HARDWARE\ACPI\DSDT. A panel
    named only in an SSDT is not seen this way and is offered by the
    next run, as before. Where no I2C controller runs our bus driver
    yet, I2cProtocolNodes is written after the bus driver's service is
    there and before the first controller gets it, with the earlier value
    in the record first: the bus driver reads the setting when it loads,
    so the panel is bound in the same run and no restart is owed for the
    setting. Where the bus driver already runs, the setting takes effect
    at the next start, as before.

#### 7.6.8a Legacy HID over I2C and the K8 NT 4.0 Setup leg

S4c qualifies the legacy OBJ_KEY, OBJ_VALUE and OBJ_FILE writes and
inverses before the legacy HID over I2C install can proceed. RDCHIDI
registration uses the typed registry route and SCM observation. The
platform provider uses OBJ_SERVICE for its SCM registration. Proving the
bus image and load order does not qualify these writes.

File effects use the immediate route of section 7.6.7 on every row,
including the legacy RDCHIDI replacement and deletion (upgrade,
uninstall and the inverse of a first placement). The native setter
NtSetInformationFile is an NT 3.1 export, so the unlink and the
publication act on checked handles under held ancestors. Publication
is a rename with replacement disabled. No image is moved aside: the
journaled original is the saved image in the private record. A file
that appears in the empty name stays and the write is a conflict. An
interruption with the name empty is proved by the plan-bound proof
and stage, and recovery in either direction publishes with a
no-replace rename. When the plan closes, the port removes its proofs
and the stages it did not publish while they are still their exact
images. No released Setup used the earlier rename-aside route, so no
moved-aside copy is retired. APPLY reports a file write
the port holds before its post-write flush, so a flush error cannot turn
the hold into a failure.

On the tagged RDCHIDI handle, compare the
expected value's presence, type and data before a set or delete. The
handle binds the key identity. The comparison detects drift up to the
query and other registry writers can still race the subsequent call.

Validate the self-relative file security descriptor against the allocated
buffer before using it.
A descriptor with SE_DACL_UNTRUSTED or SE_SERVER_SECURITY is refused,
because these bits only steer a server's access check and are never
stored with a file. When NT 3.1 leaves the length unset, the buffer
bounds the check. NTFS gives a descriptor back in its own order: NT 3.1
and 4.0 place the owner and group first and mark a SACL present where
there is none. So every descriptor, read or made for a new file, is kept
in one order without padding, and without the SACL mark when it holds no
SACL. Only then does the image that was written equal the one read back.

Before offering the first forward or reverse restart, re-read the
activation evidence and hold the journal on drift. The forward re-arm
after a boot mismatch and a retried retirement does the same re-read.
In plans the planner produces, no RDCHIDI activation is in that segment:
the only activation (Start below 4, with ownership) is followed by its
own restart boundary before any retirement step, and STEP_DEFER_FILE
retirements come only from the retirement of a component. The re-read is
kept so that a later plan shape that puts both in one segment is still
checked; such a plan needs its own fixture.

Host fixtures inject a file during staging, drift on the same registry
root and after Start flush, malformed security descriptor headers and
offsets, and, through the real file port over an in-memory volume, a
swap before the checked open, a file in the empty name, an interruption
before publication, a reused and a foreign stage, and a missing native
setter. An APPLY fixture holds a file write whose flush
fails and ends EXIT_PENDING with REASON_PENDING and the image unchanged.

The product does not set this route: its worker registers RDCHIDI
through SCM, and an older platform input driver holds the component
(REASON_OLD_PLATFORM_INPUT) instead of being taken over. The typed
route below runs in the host fixtures only.

The WinHID worker represents RDCHIDI registration as separate typed
registry transitions for Start, Type, ErrorControl, Group, ImagePath,
DependOnService and DisplayName, using the matching manual payload's
names and types. Create a tagged service key with Start disabled,
stage the driver and Parameters, and enable the service only after
the prerequisites and owner checks pass. Record an absent first
original for each new value, key and driver image. Retire the
individual owned values after stand-down, retaining settings through
the existing Parameters route. Check the recorded service key tag on the
handle used to set or delete a service-root value, including the initial
disabled Start after creation. Removing the RDCHIDI root would require
excluding other writers from the emptiness check through key deletion.
The legacy registry port cannot establish that exclusion. Retain and
report the root during retirement and recovery after removing the owned
values. Final retention preserves foreign additions without reopening the
owned value mutations. On continuation, require runtime evidence and
reconcile the durable readback of an in-flight retirement. Apply the
root cleanliness, ownership and exact-write guards to pending forward
writes to the RDCHIDI registration and image. Before a pending image
retirement, require all typed registration values to remain absent and
the root to remain absent or clean and attributed. After an interruption
following image retirement, preserve foreign additions and close the
journal when the remaining retention and publication succeed. Keep the
exact class tag in Setup's private record store when retirement or
rollback retains the attributed root. Reuse the root only with that tag,
absent registration values and absent SCM registration. At the first
disabled Start write, require fresh absence in both SCM configuration
and live state, including after the takeover stand-down reboot. Presence in either observation alone blocks the write.
The host APPLY fixtures require a guard failure in both ordinary install
and takeover continuation when either SCM check is removed independently.
An unattributed or replaced root is foreign. SCM remains
the live-state and post-boot configuration observer for this worker. The separate
platform provider SCM route in section 7.6.6 follows its own rules.

Require a direction-specific file decision for the exact driver
image and its inverse before publishing the plan. The file port
captures the image and metadata, saves the first original and
flushes data and namespace before readback. Placement or retirement
also requires a fresh unloaded-image decision and a fresh decision for
that exact image in the direction being applied at the write boundary.
Before first placement and inverse removal of that placement, require
the attributed root, the exact journaled disabled Start and absence of
the other typed registration values. Host APPLY fixtures change the root
tag or staged registration at each boundary and check that the file and
the foreign evidence are preserved.
Hold when the filesystem, protected ancestors, SCM visibility or
bootable control-set reachability is unqualified. The S4c and
platform runtime gates below apply to this route.

S4c also owes physical input verification and timed confirmation through
VERIFY_RDC_I2C and VERIFY_PLATFORM_I2C on NT 3.x and 4.0. The untimed
VERIFY_RDC_I2C probe checks the SCM configuration, controller, independent
input services and RDC control endpoint. Timed checks can reject a wrong
configuration or endpoint. Positive timed confirmation remains pending
without physical input attribution. The default keyboard setting of RDCHIDI makes every
activation timed, so the production verifier reports `PORT_PENDING` for it and a default
install does not commit until a timed reader exists. The interactive takeover consent
warns of the outage across restarts and asks the user to confirm that
another pointer and keyboard work. The takeover's legacy OBJ_SERVICE routes
must stay held until timed VERIFY_RDC_I2C is available. The warning wording is approved, so that entry gate is met.
Require both timed directions before a takeover or an uninstall that
hands the function back to the formerly enabled platform client. Recheck
the qualification before changing either owner and across continuation.
Recheck forward runtime evidence, absence of the typed RDCHIDI Start
and absence of the RDCHIDI root or a clean, attributed retained root
immediately before disabling plathidi for a fresh takeover. Before enabling
plathidi on handback, recheck the exact root tag and typed disabled RDCHIDI
Start alongside stopped and disabled SCM evidence. The inverse of a fresh
takeover accepts absent Start with an absent or attributed root and fresh
SCM evidence of no enabled or running RDCHIDI. SCM absence alone cannot
rule out a bootable registration. For ordinary removal, check plathidi again before disabling
RDCHIDI and at release verification. Require stopped live state, disabled
SCM configuration and a disabled typed registry Start, or consistent
absence. Release also requires the recorded legacy function token and
RDCHIDI stopped or absent. Each forward or inverse activation of RDCHIDI
requires the same plathidi release evidence. APPLY checks the reboot and
journaled Start before retiring the registration and image.

For an in-place image upgrade, require the committed enabled Start, owned
registration and image, and a released platform client. Journal the disable
and verify release after reboot before replacing the image. Preserve the
first originals and platform handback. Before replacing the image, require
the attributed root and exact disabled registration. Immediately before
a forward or inverse Start write that enables RDCHIDI, compare the exact
image and typed registration in effect on that side of the journal with
the live targets, using committed evidence for unchanged targets. Check
the root tag, root cleanliness and the expected disabled Start at the
write boundary.
If recovery on the original boot finds the inverse enabling Start already
flushed without a restart checkpoint, recheck that Start, the root tag,
root cleanliness, the restored image, the remaining typed registration
and platform release before authorizing the reverse restart. Host APPLY fixtures
interrupt the checkpoint and change the restored image or ImagePath
before retrying on the original boot.
If the activation restart checkpoint is already durable, recheck the
same evidence before offering restart again on that boot, in either
direction. A foreign load-order Tag in the root holds inverse activation
or the pending restart and is preserved with the journal open. Host APPLY
fixtures add Tag before the inverse Start write and after the reverse
checkpoint. Inverse cleanup and final retention still preserve foreign
additions. A mismatch at the restart check leaves the checkpoint open for
continuation.
Re-enable RDCHIDI and verify its start after a second reboot.
On a legacy activation boot, require SCM to report a zero RDCHIDI load-order
tag along with the other configuration and live-state checks. A nonzero tag
on the restored boot holds recovery open and preserves the foreign Tag value.
The restart-port fixture exercises a running RDCHIDI with a nonzero SCM tag
and all other prerequisites met. The host APPLY fixture adds Tag after the
reverse restart is offered and verifies that the restored boot holds recovery.
The legacy exact host run removes the SCM tag check in both fixtures and
requires each to fail its named assertion.
Each legacy activation boot that verifies
RDCHIDI also checks the exact image from the applicable journal step or
committed generation, including activation of a restored image. When a
newer boot follows the inverse Start flush before its restart checkpoint,
verify the image in effect on the inverse side before accepting that boot.
Keep the journal open if the image cannot be verified. An inverse across
the activation boot must disable and verify release before restoring the
previous image. An inverse across the disable boot then restores the
committed Start and verifies it.

S4c also owes the rollback test after a successful RDCHIDI start: RDCHIDI off,
a reboot, and plathidi restored.

Platform record 0008 S3a owes the runtime capability gate for this route.
Require interface version 0122h or later, the bus bit set, and the input
and in-tree client bits clear. This gate is not part of i2c_bus_ready.
The legacy HID over I2C route and the K8 NT 4.0 Setup leg require all
three gates above.

#### 7.6.9 Legacy serial and hosted USB touch on NT 3.1 to 4.0

Setup on NT 3.1, 3.5, 3.51 and 4.0 installs, upgrades and removes the
serial touch component (CMP_SERIAL, RDCTSER) and the hosted USB touch
component (CMP_HOSTED, RDCTOUCH over the rdc-winwdm host) in this
release. The planner no longer blocks either component as unqualified.
The driver facts come from record 0002 (section 26.2 and the hosted NT
section that record adds). Both components only add input. The
i8042, RDCPS2 and RDCHIDI routes stay as they are, and the image
generations below keep a complete old or new set at every durable
step. For NT 3.1 to 4.0 this section is authoritative for the package
contents, the prerequisites and the binding of both components. It
replaces the RDCTOUCW.INF source of section 7.2.2 and the proposed
host version probe of section 8.

Image generations. Each component has two image names: RDCTSER.SYS and
RDCTSERB.SYS, and RDCTOUCH.SYS and RDCTOUCB.SYS (names Draft). The
selector is the single ImagePath value of the registration. A first
install publishes the first name before the registration exists. An
upgrade publishes the new image under the name the selector does not
name, through the file route of section 7.6.7 with no replacement, and
flushes it with its configuration. It then changes ImagePath as one
typed write, which is the commit. Every image deletion, forward or
inverse, on upgrade, removal and rollback, follows one reference rule.
An image stays, with a durable cleanup entry in the journal, while any
bootable control set (Current, Default and LastKnownGood, the sets
the loader can boot; Failed stays set after a Last Known Good boot but
is never booted itself) has a registration that names it
with a Start below 4. A hosted entry that is kept for such a reference
keeps Start 4 until it is removed.

Retained generations. When the journal closes while an older image is
still referenced (typically by LastKnownGood until the next successful
logon), the committed inventory keeps a retained-generation entry with
the image name, its hash and the referencing sets. The entry survives
journal closure and full removal of the component. Every later Setup
run, repair or uninstall first re-reads the references and deletes the
image once no bootable set names it with a Start below 4. An upgrade
that needs the retained name as its staging slot runs that cleanup
first. If the name is still referenced, the upgrade of that component
is held with a Draft message to restart, log on and run Setup again.
Setup never reclaims an image that an enabled registration or a pending
inverse can select. An interruption
at any point leaves a selector that names a complete, flushed image. A
rerun either finishes the commit or removes the unselected stage.

Configuration across generations. Both generations read the same
Parameters, and the hosted generations share one HardwareIds. An upgrade
writes only values that are missing; existing values are kept (section
3.3), and an older image ignores a value it does not know. Any change to
an existing value, and any HardwareIds change, is written after the
selector flip and after the checked boot of the new image, as its own
journaled step. An upgrade that would need an existing value changed
before the flip is held. The inverse is the mirror image. Before a
rollback flips the selector back, it restores the journaled original
values and HardwareIds and flushes them, then flips. A seeded value is
new to both images only when the older image's source does not read
it. Setup's table marks each value with the first image generation
that reads it. A value an older image reads with a different fallback
is held for that upgrade.

Reruns from another control set. The journal records, for each bootable
control set, the registration Setup expects there: absent, inert, the
selector name and Start. On a rerun Setup compares the booted set with
that entry. A whole-key absence, an older owned selector or a disabled
entry is a known state of the journal, and the rerun drives it forward
or back to the plan's end state. That holds also after the inventory
commit and for an unfinished removal. A foreign or unreadable state
holds the component with its key named, and the other components
complete. The committed inventory keeps the same per-set expected
states after the journal closes, and the committed-record admission rule
of section 7.6.2 accepts them for these two components. A rerun, repair
or uninstall in a set that Last Known Good selected after closure
revalidates that set's registration, Parameters, hosted IDs and the
shared class rows, then proceeds from that set's recorded state, as an
upgrade or a removal from it. (Owed: the code still refuses that rerun
with REASON_RECORD; see the implementation choices below.) The
manual REG and INI payloads keep naming the first name. Setup records
which name is live, so a manual update after a Setup upgrade is
detected as drift and held.

Ownership. Setup installs only where it finds no registration, or one
its own record owns. An existing Services\RDCTSER key, an existing
Services\RDCTOUCH key, or a Services\WDMHOST\Drivers\RDCTOUCH entry
that Setup did not record is foreign. It holds that component with a
Draft message that names the key and the tool that installed it, such
as the rdc-usb-windows host tools. Setup does not adopt it. Removal
deletes only the values and subkeys that Setup wrote. Descendants that
the driver or another tool created (Calibration and Diagnostics
subkeys) follow section 3.3 retention, and foreign descendants are
kept.

Registry and service route. RDCTSER is a service, so the shared
contract applies: SCM creates it disabled (Start 4), SCM sets Start for
activation and inverse, and the selector change is a new image-path-only
SCM operation (portscm.c, ChangeServiceConfigA with only
lpBinaryPathName set) with the existing hive flush and exact readback,
qualified at the NT 3.1 floor. The typed registry adapter (portreg.c)
writes only the Services\RDCTSER\Parameters values, and the
Services\WDMHOST\Drivers\RDCTOUCH key with its values and Parameters
subkey, which is not a service. Nothing else under WDMHOST is
writable. The forward and inverse restart
probes read these keys and SCM state through the NT 3.1 floor imports
already in runtime-names.txt. Any probe that needs a new import resolves
it at run time. The deferred-delete route (MoveFileExA) is not used on
NT 3.1 to 4.0, where the file route covers deletion.

Serial touch.

| Item | Value |
|---|---|
| Package and images | nt3-4\RDCTSER.SYS to %SystemRoot%\System32\drivers\RDCTSER.SYS or RDCTSERB.SYS (generations above) |
| Service | Services\RDCTSER: DisplayName "Serial Touch Screen (RDC)", Type 1, Start 1, ErrorControl 1, Group "Pointer Port", ImagePath "System32\drivers\<live name>", observed through SCM as for RDCHIDI. No Tag: RDCTSER loads in Pointer Port before the serial driver, and its reader retries the open until the port device exists. |
| Streams | RDCTSER publishes a pointer port and, unless DisableKeyboard is 1, a keyboard port (ntinput.c). NT 3.1 relies on one keyboard stream only (section 7.1), so Setup writes DisableKeyboard 1 there and sets only Mouclass ConnectMultiplePorts. On 3.5, 3.51 and 4.0 the keyboard stream needs the per-version multi-port proof of section 7.1, read by the guest leg with the physical keyboard in use. Until a version has that reading, Setup writes DisableKeyboard 1 on it too. Gestures that send keys are then not delivered, and Setup says so (Draft). The driver change that goes with this: NtInputCreatePorts (ntinput.c) applies DisableKeyboard before it touches class settings, so a mouse-only RDCTSER never writes Kbdclass ConnectMultiplePorts. Setup's class writes are journaled section 7.1 rows, shared with the other components that need them. |
| Parameters | The defaults of src/nt/inf/RDCTSER.INI (3.1 to 3.51) and RDCTSER.REG (4.0), which carry the same values, apart from the DisableKeyboard rule above. Setup writes only missing values, keeps existing ones and journals the first originals (section 3.3). |
| Selection | SerialTouch REG_SZ "COMn [baud] [controller]", written only from an explicit choice: `/serial=COMn[,baud][,controller]` and `/noserial` (both Draft). A port list in the window is owed. The controller word defaults to auto. Setup never probes a port, and an empty SerialTouch leaves the service idle. |
| Effective device | The device RDCTSER opens is SerialDevice when that value is set, else \DosDevices\COMn. Setup resolves the live target (QueryDosDeviceA for the COM link, the override as given) and requires exactly one HARDWARE\DEVICEMAP\SERIALCOMM entry with that \Device\Serial<n> target. NT 3.1, 3.5, 3.51 and 4.0 name the values Serial0 and Serial1 without \Device\ (guest readings with the system serial driver), so Setup adds it to a name without a leading backslash; a full path is compared as it is. The effective COM name of that entry is the one that every port check below uses. Any other result holds the component, with the value shown. |
| Port checks | Refuse the port when any boot entry that can boot this installation uses its debugger on it. In boot.ini, /DEBUGPORT=COMn reserves that port. /DEBUG or /CRASHDEBUG without /DEBUGPORT reserves both COM1 and COM2, because the loader takes the first of them that exists. /NODEBUG reserves none. An unreadable boot.ini holds the component. Refuse when the serial mouse driver (Services\Sermouse with Start below 4) can claim the port: the hardware description (HARDWARE\DESCRIPTION\System\MultifunctionAdapter or EisaAdapter, SerialController\<n>\PointerController or PointerPeripheral) lists a pointer on that controller. Hold when Sermouse is enabled and the controller for the port, or the pointer ownership on it, cannot be established. These checks run again on a port change, an upgrade and a repair. The check boot after removal or an inverse takes its expectation from the journaled state before the run. When RDCTSER was absent or disabled before the run, Setup checks that it does not run and that the live link resolves to the same SERIALCOMM entry. Where a serial mouse owned the port before, it must run again: SCM reports Sermouse running, with its pointer port in HARDWARE\DEVICEMAP\PointerPort. When RDCTSER was enabled before the run (an upgrade or port change that was rolled back), Setup checks that the restored selector is in place, the service runs, and it serves the original effective port. After a port change, the abandoned port must also be free again. |
| Order (install) | Image, then the service key with Start 4, then Parameters, then SerialTouch, then Start 1 as the commit. A stop before the commit leaves an inert service and the previous input set. |
| Restart and check | A restart is needed. On the next boot Setup reads SCM (running) and asks the running driver for its device entry through \\.\RDCTSER. Reason 55 (the port could not be opened, configured or read, for example because another driver holds it) is reported as a notice with the port name and the component stays installed. Services\RDCTSER\Diagnostics keeps refusals of earlier boots, so Setup does not judge by it. A running service with no reason is waiting for input or idle, which is not a failure. Debugger refusal happens in admission, before any write. |
| Change of port | The service cannot be stopped at run time on these versions. Setup writes the new SerialTouch, restarts and checks again. The saved fit is reused only for the same port, controller and baud, otherwise calibration is offered (section 7.5). |
| Removal and retirement | Start 4 and a restart, then a check that RDCTSER does not run in the booted control set. Then delete the Setup-written values and the service key once it is empty of foreign descendants, and remove both generations through the file route. Parameters move to the retained key under section 3.3 unless purged. |
| Calibration | CAL_STORE_NT under Services\RDCTSER\Parameters, with the native boot witness (record 0013). |
| Last Known Good | The classifier of section 7.6.2 (setupapply.c) gains RDCTSER beside RDCPS2, RDCSMB and RDCHIDI: Start, ImagePath and existence of the key in each control set. A registration missing from the booted control set after a failed boot is the inverse side, and the rerun reverses from the journal. |

Hosted USB touch.

| Item | Value |
|---|---|
| Package and images | nt3-4\RDCTOUCH.SYS, the WDM 1.0 x86 build with the same bytes as 95\RDCTOUCH.SYS, to %SystemRoot%\System32\drivers\RDCTOUCH.SYS or RDCTOUCB.SYS |
| Prerequisites | Section 7.2.3 and section 8 give one test, and record 0019 uses the same test. Services\WDMHOST exists with Start 0 to 3 in the boot control set, and the file its ImagePath names exists (rdc-winwdm 1.5 or later). The host reports WDM 1.10 on every NT and its keys carry no version, so no version is read. This settles the proposed version check of section 8. HIDCLASS.SYS must also be present in System32\Drivers (placed by the rdc-usb-windows installer). A demand-start host (Start 3) passes this test but not the next row. The next row is checked first, so a missing or late host is refused with REASON_HOST_ORDER; an early host without its image or HIDCLASS.SYS is refused with REASON_HOSTED. Both come with the section 7.2.3 text, and the other selected components go ahead. |
| Host start order | Kbdclass and Mouclass look for their ports once, when they start. A host that starts later makes its ports too late, and the pointer does not move. So Setup needs one more sign, read from the host's own service and not from a version: Services\WDMHOST has Start 0 or 1 and a load order group whose last entry in Control\ServiceGroupOrder\List comes before "Keyboard Class" and "Pointer Class". Without it the component is held with REASON_HOST_ORDER, nothing is written for it, and the other selected components go ahead. Setup never writes the host's Start or Group itself; it runs rdc-winwdm's own command for it ("The host's commands" below). rdc-winwdm 1.6 and earlier set no group and have no such command, so they are always held. When the hold applies to a request, or a shipped device is among the host's device records (a subkey of Services\WDMHOST\Devices named by the device ID with # for each backslash, then # and the instance), Setup says what the user has to do; an upgrade leaves a driver that is already bound as it is. A panel that the host has not started yet has no record and is not reported. The per-version activation reading below applies as well, on a host with that order. |
| No own service | Setup never creates Services\RDCTOUCH, because the NT loader would start the image beside the host. |
| Single owner | Setup creates the binding itself on NT 3.1 to 4.0. This takes over item C4 of record 0002 section 7.3 for these versions: the USB installer no longer stages it. An entry the USB installer made is foreign under Ownership above. Before the commit, Setup reads every Services\WDMHOST\Drivers\* entry: another entry whose HardwareIds lists one of the hosted IDs holds the component, and the message names that entry. The keyboard and pointer collections of the translated descriptor reach the classes through the HIDCLASS.SYS stand-in, the path that already serves every USB keyboard and mouse under the host (record 0002 section 7.2). On NT 3.5 to 4.0 Setup sets ConnectMultiplePorts to 1 for Mouclass, with its original recorded and given back, because the host's pointer port is one more beside the controller's. Activation is gated per version on a guest reading of the physical keyboard and pointer with a listed device attached, through activation, rollback and handback, on the qualified host, stand-in and USB stack of record 0002. The same reading shows that Start 4 keeps the entry from loading. NT 3.1, 3.5, 3.51 and 4.0 are each held until their reading exists. NT 3.1 also needs the single keyboard stream of section 7.1 to be shown kept. |
| Binding | Services\WDMHOST\Drivers\RDCTOUCH: ImagePath REG_SZ "\SystemRoot\System32\drivers\<live name>", HardwareIds REG_MULTI_SZ with the shipped ids that src/include/touch-ids.txt tags hosted (record 0030 section 3.3; never another shipped id or a test-only one), Start REG_DWORD 3. For each id, the subkey AddReg\<id, each backslash as #> takes Class REG_SZ "HIDClass", as HOSTCTL install /inf writes it: a host that starts early (rdc-winwdm 1.7) loads the drivers for input with itself and tells them by this class, and without it RDCTOUCH loads after the generic HID minidriver has taken the panel. A host that does not know the value leaves it alone. The check boot reads it back like Start, and a repair that restores it asks for a restart. An entry value that another program changed holds the removal. The Parameters subkey takes the names and defaults of the RDC_Params table in src/wdm/rdctouch.inf, which already sets TouchNative 0. A build check compares Setup's table with that INF table. The host tries hardware IDs before compatible IDs, so this entry wins over the generic HID class binding. The guest leg's QEMU touch IDs come from a test-only fixture key that the leg writes itself. Setup never ships or writes them. |
| Order (install) | Image, then the entry with Start 4, then HardwareIds, Class and Parameters, then Start 3 as the commit. |
| Restart and check | The host reads its Drivers list at start, so a restart is needed. Completion is proved by configuration in the booted control set: the entry's values read back exactly, and the live image's hash matches. Whether a device is attached does not decide completion. This also holds when hosted touch is the only component that changes: it takes no device from another driver, so the changed boot token and this readback complete the step without a check of the loaded driver. Setup reports the component as installed, and the status program shows device use. |
| Removal and retirement | Start 4 and a restart, then a check that the booted control set carries Start 4 (the host loads the entry only at start, so this is the stand-down evidence). Then delete the Setup-written values and subkeys and the entry once it is empty of foreign descendants, and remove both generations. |
| Calibration | CAL_STORE_HOSTED under Services\WDMHOST\Drivers\RDCTOUCH\Parameters. Below NT 5 the boot witness is the driver-published CalibrationStatus\BootNonce (real_calrecord_hosted_boot, record 0013). RDCTOUCH does not publish it yet, and that driver change is owed under record 0002. Until it lands, calibration hand-off for this component waits, and Setup reports it as waiting, not as an error. Offline migration evidence for this driver is the entry's Start 4 in the booted control set, not the state of the shared WDMHOST service. |
| Last Known Good | The classifier gains the Drivers\RDCTOUCH entry: Start, ImagePath and existence of the key in each control set, with the same inverse-side rule as RDCTSER. |

The table of hosted drivers. `setup_hosted[]` (setupplan.c) has one row for
each driver that rdc-winwdm's host loads for Setup: its name, its two
image names, its HardwareIds, its AddReg\<id>\Class rows and what goes
with it. Everything above that names RDCTOUCH holds for each row. The
planner, the fact readers and the registry port take the rows from the
table; the port writes no other Drivers entry.

Hosted game pads (CMP_PAD, `/gamepad` and `/nogamepad`) are the second row
(record 0037): nt3-4\RDCUPAD.SYS to RDCUPAD.SYS or RDCUPADB.SYS, the 302
hardware IDs of rdcupad9.inf (padids.h, written by gen_padids.py and
checked by the build), the driver's settings under the entry's Parameters
subkey, and two more parts:

- RDCUPJOY.DLL in System32 and `joystick=rdcupjoy.dll` under
  SOFTWARE\Microsoft\Windows NT\CurrentVersion\Drivers32. A `joystick`
  value that names another driver, or a RDCUPJOY.DLL that Setup did not
  record, holds the component; Setup replaces neither.
- The IDs are longer than a journal snapshot. The snapshot of that value is
  its SHA-256 (type SETUP_ID_LIST), and Setup writes only a list it holds
  itself, so an inverse can restore it. A release that changes the IDs keeps
  the earlier list for its inverse.

A pad takes nothing from another driver and needs no pointer port, so it
needs the host's early start only because one host serves all rows.

The host's commands. A hosted row needs the host registered and its early
start on. Setup reads both, and looks for HOSTCTL.EXE in the folder that
rdc-winwdm's Setup recorded (Uninstall\WdmKit, InstallLocation) and in
%SystemRoot%\WINWDM, first in HOST\ and then in the folder itself. With
the user's agreement to the plan, which lists them, it runs before any
write of its own:

- `HOSTCTL host register` when Services\WDMHOST is absent. The command
  copies WDMHOST.SYS from its own folder, so Setup runs it only where that
  file is beside it.
- `HOSTCTL early on` when the host has no early start. A PC that starts from
  USB has a boot start host, which is early, so the command is not run there.

An exit code other than 0 ends Setup before it installs anything.

A kit before 1.7 has no early start; Setup knows it by the missing text in
HOSTCTL.EXE. rdc-winwdm 1.7 on NT 3.1 to 3.51 leaves the host unregistered
and its installed folder has no WDMHOST.SYS, so there Setup names the one
command and its folder in the package. After the commands Setup reads the
facts again and plans again; a plan that then differs in what it asks of
the user is shown again. The restart is the one the drivers need.

What Setup runs is noted in the value HostStart of the key
Software\RDC\WinHidHost, written and flushed before the first command and
corrected after the last one. The key is not part of the plan: the commands
change another product's settings, so the journal has no inverse for them,
and a power cut must leave the note whatever the plan does. When a run ends
with no driver of Setup's own in the host's list, whether the last hosted row
was removed or the install did not follow its commands, Setup takes the
change back: `host unregister` when it registered the host, else `early
restore`, or `early off` when the user had turned the early start off
before. It does neither when another driver is with the host in a control
set that can start (Current, Default, LastKnownGood); the USB drivers of
rdc-usb-windows are such drivers. The note goes last, so a stop before that
repeats the hand-back at the next run. It stays, and nothing is taken back,
while such a set can still start a driver of Setup's, while something there
cannot be read, and while another Setup is at the host: a run that installs a
hosted row or runs the commands holds a named object to its end, HOSTCTL
inherits it, and a second Setup says that another one is running. After
taking it, Setup reads the host again before it runs a command. A command that failed counts as run. A failure of the
hand-back is one line for the user, changes no result and keeps the note, so
the next run tries again. One case is left:
power lost in the moment after `host register` answered that another program
had just made the service leaves a note that names it as Setup's.

The window has a box for each of USB touch screens, touch pads and game pads.
A box is greyed while the table has no row for it or the host cannot serve it.

Both touch components take their shell entry point from section 7.2.4.1. The
"Calibrate touch screen" item (Draft; RDCHCFN.EXE /calibrate on 3.1 and
3.5, RDCHCF32.EXE /calibrate on 3.51 and 4.0) is created when the plan
installs either component, and removed with the last of them. Both
components appear in the component list and in `/list` with their
prerequisite state.

Interruption. Every step before a commit write leaves the previous
driver set complete. A commit is a single typed value (Start or
ImagePath). After it, the new set is complete. A rerun completes or
reverses from the journal. An inert service, a Start-4 entry or an
unselected image generation is a reported leftover until the rerun,
rollback or uninstall clears it.

Host fixtures (section 7.6.4) cover install, upgrade, removal and an
interruption at each durable step for both components, including a cut
before the restart checkpoint and a registration lost with a failed
control set. They also cover: the generation flip, and old-generation
retention while any control set names it; the debug port refusal, a
Sermouse pointer on the port, Sermouse with an unknown controller and
an unmappable SerialDevice; DisableKeyboard per version; a missing host,
a host with Start 4, a missing host image and a missing HIDCLASS.SYS;
a foreign Services\RDCTSER, Services\RDCTOUCH and Drivers\RDCTOUCH;
foreign descendants kept on removal; the shell item for each component
on 3.x and 4.0; an upgrade that changes an existing value (held) and one
that only adds values; a rerun after Last Known Good selects the other
control set, with an absent key, an older selector and a disabled entry;
another host entry that claims a shipped ID; every boot.ini entry's
debug port; a rollback that restores configuration before the selector
flips back; a Last Known Good boot right after journal closure. Planted faults remove the commit ordering, the
generation retention, the debug port check, the foreign-entry hold,
the test-only ID filter, the all-set reference rule, the other-entry claim
check and the LKG rows. Each must build and then fail
its named check. In an emulator, hosted USB touch is read through Setup
on NT 3.1 (NTFS) and on 3.5, 3.51 and 4.0 (NTFS and FAT), and serial
touch on NT 4.0 (NTFS). The hosted USB readings read the PS/2 mouse, not
the physical keyboard. Guest legs are owed for the physical keyboard
beside hosted USB touch, for serial touch through Setup on NT 3.1, 3.5
and 3.51, and for the keyboard stream reading
(docs/testing/nt-setup-host.md).

Implementation choices. The code (setupplan.c, setupapply.c,
setupfacts.c, portscm.c, portreg.c, portrestart.c) settles these points
with equivalent or stricter choices:

- A retained generation is the owned image entry left in the committed
  inventory. Its references are re-read on every run rather than stored;
  the rule needs only the current reading. A planned deletion is held by
  the adapter guard while any bootable set names the image or it is
  loaded, which keeps the deletion as the journal's cleanup entry until
  a rerun after the next logon. Removal plans both deletions; other runs
  plan a cleanup only when the reading shows no reference, and a full
  removal with a referenced generation keeps the record pending.
- Neither the end-state generation nor the one this plan's inverse can
  select is deleted in the plan that flips the selector.
- An upgrade that would flip the image and also change an existing value
  (a SerialTouch port change, a HardwareIds change) holds the component
  (REASON_SERIAL, REASON_HOSTED) instead of staging the value after the
  checked boot; a later run applies it. Every release 1 value is read by
  the first generation, so the first-generation column of the value
  table is implicit until a later release adds a value.
- The image-path-only selector change is made by the SCM port when the
  requested configuration differs from the live one only in ImagePath;
  a difference only in Start writes only Start. Both keep the hive flush
  and exact readback.
- Every boot.ini entry's debugger counts, not only entries that boot
  this installation. Nothing tells the loader's boot.ini from an old
  one, so the files of the SystemRoot drive, of C: and of every other
  fixed drive count together. The quoted title of an entry is not read
  for switches. A switch ends at a blank or at the next switch. An
  unreadable file, or none, holds the component. A loader partition
  without a drive letter is not seen.
- A SERIALCOMM entry whose data is no COM name is left out: its port
  cannot be chosen. More than 8 COM ports, or more than 16 buses or
  serial controllers on one bus, leave the port evidence unknown.
- A host without its Drivers key holds hosted touch with REASON_HOSTED.
  Setup writes below that key and never makes it.
- The serial class rows are written after the service key, before
  activation, so a reverse boot precedes the service's deletion.
- The hosted activation hold is decided before any write, so a held
  version leaves no inert entry.
- An existing Services\RDCTSER key that SCM does not list holds the
  component with REASON_OWNER, whatever it contains, and an unreadable
  one with REASON_EVIDENCE.
- SCM deletes the whole service key. Setup lists the immediate names
  under it and holds the removal before any change when one is neither
  SCM's (its value names, Enum and Security), Setup's (Parameters) nor
  the driver's (Diagnostics). The adapter guard repeats the reading at
  the deletion itself, forward and inverse; there the disabled service
  waits in the journal, and the result names the key instead of asking
  for a restart, which would not help. A key that cannot be read then
  gives REASON_EVIDENCE without naming content.
- /serial= accepts only what the driver accepts: a baud above zero, then
  one of its controller words. Anything else is a usage error.
- A held deletion in a rollback (an image a bootable set still names)
  waits in the journal like the forward one, instead of stopping the
  reversal.
- A retained DisableKeyboard 0 is not restored on a version without the
  keyboard stream reading; the rule's 1 is written.
- boot.ini /BAUDRATE= counts as /DEBUG.
- A Sermouse-owned port is never admitted, so no inverse check needs to
  hand a port back to Sermouse.
- A rerun in a control set that Last Known Good selected after the
  journal closed still refuses with REASON_RECORD, as for the other
  components: the per-set expected states in the committed inventory
  and their admission are owed.


## 8. USB (WDM) devices

The component families are RDCTOUCH.SYS for touch screens and pens, game pads (8.3 move of native support, 8.4 hosted bridges), and touch pads (8.5 move, using the WinHID gesture and tap engine). WDM is native on 98 first edition, 98 SE, Me, 2000, XP, Vista and 7. Windows 95 and NT 3.1 through 4.0 host these drivers through rdc-winwdm 1.5 or later. Task 8.4 names the VJOYD bridge on 95 and the joystick bridge on NT 4.0. The hosted payload plan covers nt3-4/, with game-pad exposure on NT 3.x gated on the per-version bridge design and proof. The 8.3 to 8.5 designs decide actual game-pad and touch-pad image names and claims. DOS and Windows 1.x through 3.x get their USB path through rdc-usb-dos. See record 0002, sections 6 to 10 and 18 to 20, and roadmap 8.3 to 8.7.

Offer only components present and qualified in the selected package.
An empty USB group is omitted. On 9x offer USB only with the full
client and required agent tool path of section 11.4.
Held until the 9x and USB installer owners qualify standalone tool
and removal ownership under 5.8 and tasks 8.3 to 8.5: 9x USB-only
and VxD-only plus USB.
Each USB component has its own matches, files and restore record.

| Package | Eligible USB payload |
|---|---|
| 95/ | Hosted touch, eligible hosted touch pads, and hosted game pads with the VJOYD mini-driver RDCUPAD.VXD (record 0037). |
| 98-me/ | Release 1 native USB touch on Windows 98 SE only, as decided by the maintainers, after the unplug fixes and per-edition qualification in 5t.5a (record 0002, sections 5.4 and 25). Windows 98 first edition and Me remain pending. Native game pads and touch pads require their own per-edition qualification. |
| nt3-4/ | Hosted touch, eligible hosted touch pads, and hosted game pads with the joystick driver RDCUPJOY.DLL (record 0037). |
| nt-x86/ and nt-x64/ | Native touch, and matching native game-pad and touch-pad packages as each ships. |
| Applicable native and hosted packages above | Apple USB trackpads (built-in bcm5974 and Magic Trackpad 2 over USB), under touch pad task 8.5 (task 8.17). |
| dos/ and win1-3/ | USB work waits for the rdc-usb-dos interface. |

src/wdm/rdctouch.inf is NT-only: Windows NT signature, NT service
installation and input.inf dependency. The native 9x touch package uses
the Chicago-style RDCTCH9X.INF from record 0002, section 25. It
must copy RDCTOUCH.SYS to the edition's driver directory, match and
bind the supported HID function devnode through native WDM, seed and
preserve settings under the authoritative 9x store of section 11.2,
verify driver readback, and record and restore the prior INF and
binding. Qualify copy, bind, settings and handback on each edition.

For NT x86 place RDCTOUCH.INF, RDCTOUCH.SYS and applicable catalog
together. On x64 put RDCTOUCH.INF and its matching rdctouch.cat in
nt-x64/ and RDCTOUCH.SYS in nt-x64/AMD64/ as required by disk 2 and
SourceDisksFiles.amd64. Respect each other INF's declared source
paths and ensure its catalog covers the shipped INF and SYS.
On Windows 95 the hosted families use Draft RDCTOUCW.INF beside
RDCTOUCH.SYS. NT 3.1 to 4.0 use no INF: section 7.6.9 has their binding.

| Host | Mapping |
|---|---|
| 95 RTM/OSR2 | 95 Setup places RDCTOUCH.SYS and RDCTOUCW.INF with a hash check; uninstall removes them only if ours; reading owed. Stage the INF in Windows INF\OTHER and copy RDCTOUCH.SYS to SYSTEM32\DRIVERS. Bind each eligible USB function devnode with DevLoader=*WDMKIT and NTMPDriver=RDCTOUCH.SYS in its driver key. This selects the image through WINWDM.386. Seed missing settings under Parameters in the function's W4 RegistryPath supplied by the host. Record the exact key and prove readback at DriverEntry and AddDevice. Restart if needed for host or binding changes. |
| NT 3.1, 3.5, 3.51 and 4.0 | Section 7.6.9, hosted USB touch: Setup writes Services\WDMHOST\Drivers\RDCTOUCH itself, from the hosted IDs of src/include/touch-ids.txt and the defaults of src/wdm/rdctouch.inf. RDCTOUCW.INF is not used. |

Use the usbw controller examples as registration precedents
(usbw:releases/0.1.9.0/95/rdcuxhcw.inf, nt3-4/rdcuehcw.inf and
usbw:docs/using/install-winwdm.md). The touch registration, host
key and hardware matching must be qualified with the actual host
before shipping. Use exact supported device IDs from the touch
INF and require the interface-qualified USB ID on composite
devices. The native matches in src/wdm/rdctouch.inf include
USB\VID_04F3&PID_2D4A and USB\VID_0430&PID_056A. Carry each only for its qualified function;
never broaden a match to a whole composite parent, a VID/PID
prefix or all HID. Prove the W1 to W6, F1 to F3 and controller
contracts in record 0002 section 7. Resolve HIDCLASS.SYS from the
95 host folder or NT host dependency loader. Use the WDMKIT
gateway on 95 and the named NT control device on early NT.

Discover the hosted endpoint through the qualified 95 gateway or
early NT named control endpoint. Match the installed rule, exact
function ID and active instance generation to the host-supplied
RegistryPath. Confirm the composite interface ID and associate
Parameters\Calibration\<id> with the same driver instance, per
section 11.2. W4 guarantees read access only. Authorized Setup
seeds defaults; authorized Settings persists a validated complete
fit via the qualified machine registry or Setup-mediated writer.
Check permission and generation before commit, verify readback
through the driver after reload or restart and restore the prior
typed values on failed verification. Hosted Setup and hosted Save
stay hidden until their actual discovery, persistence, readback and
restore paths qualify.

Save each INF, registration, value and binding first. For every
RDCTOUCH route, Setup removes its owned RdcHidRefusal (REG_BINARY
in the device driver key, record 0006 section 4), or restores the
recorded prior value, with retention and purge alike. Hand back the
prior match and verify function before deleting referenced files.
If a host is absent, undo verifiable owned registration and refusal
data from the record; keep unresolved work and originals until the
provider is restored and handback verifies. Preserve shared providers.

- On 95 look for WDMKIT and its StaticVxD pointing at WINWDM.386. On NT 3.1 to 4.0 check HKLM\SYSTEM\CurrentControlSet\Services\WDMHOST, Start 0 to 3, and the ImagePath file. As a proposed addition, verify a readable host version of at least 1.5 from provider-supported version evidence. Confirm the exact version field and host/class registration mechanism with rdc-winwdm as a release gate. An unreadable prerequisite blocks the USB changes. Explain what could not be checked. On native systems check OS, architecture, native HID/USB availability and matches, with no rdc-winwdm dependency. See usbw:docs/using/install-winwdm.md, "rdc-winwdm prerequisite for the ordinary installer".
- On Windows 95 OSR 2.1 USB supplement systems with NTKERN.VXD in SYSTEM\VMM32, the usbw-hosted route is unavailable. Leave the installed provider in place; another provider needs separate qualification. Under Q87(a) the selected non-USB plan can proceed.
- Under Q87, install the selected non-USB components, explain why USB is unavailable and give the install order. Under Q88, rdc-winwdm has its own installer and maintenance. Install the host first (NT3 Setup on NT 3.x and DESKTOP Setup on Windows 95/NT 4.0 per usbw), restart as required, establish a working USB controller and hosted HID provider, then run WinHID Setup and restart as requested.
- Within WinHID, host removal stops the dependent hosted functions.
  The recovery guide lists affected shared USB keyboards, mice,
  other class devices and any USB boot/storage path that depends on
  the same provider. Use the provider's recovery steps before retry.

Before packaging, verify host absent, too old, installed later and
removed after binding, and controller/HID provider loss. Check preview
and refusal results, restart deferral, reinstall with first originals,
and removal with separate providers still in use. Record observed
bindings, image release and restores in docs/testing/.

### 8.1 USB touch collection transition on XP, Vista and 7

Use record 0002 section 22 for install, mode changes and handback.
Save the parent binding, mode, affected instance, pending phase and
prior bindings of affected collections before applying. Admit a
transition only when each prior collection binding survives or can
be reconstructed for handback. Refuse a conflict before writes.
Held until the NT installer owner qualifies another restore path
under 5.8/8.22: collections with an unrecoverable prior binding. Bind the selected INF for takeover,
restart the device into the new TouchNative mode for a mode change (TouchNative lives in the shared service Parameters key, so a mode change is service-wide and is offered only when exactly one instance of the service exists, present or not; with more than one, Setup, the Settings page and the manual route leave the mode as it is and say why, Held until a per-instance mode store exists),
or rebind the saved driver for handback. Wait for pending installs
before enumerating present and nonpresent HID collections, using
the 32-bit RDCHMON agent on x64. Match each collection to the
selected USB device by its ParentIdPrefix. Remove those collections
with DIF_REMOVE, then call CM_Reenumerate_DevNode on each affected
USB device. Keep sibling composite interfaces and unrelated input
working. If scope is ambiguous, stop and retain recovery data.
Identical VID/PID on another port is a separate instance.

Verify the original collection bindings and usable functions at
handback, or expected functions and usable input in the selected
mode. Resume cleanup from the recorded binding and phase after an
interruption. Keep originals through restart and verified input.
Use record 0002 section 22 for the manual route. Windows 2000 uses
normal binding verification.

## 9. Moving from the platform input drivers

The platform provider route through the NT Setup core is section 7.6.6.

Use one predicate, "the platform serves an I2C HID function". It is
true if the installed platform input or interim client serves any
I2C HID device or function, including pad, screen, pen, mouse or
keyboard on a firmware-owned controller. For 9x apply the platform
log and controller checks in record 0007 section 4 and
docs/using/rdchid-install.md. A positive reading blocks a full
takeover. An unreadable required log with a started platform I2C
controller leaves the predicate unresolved and also blocks full
takeover. Missing mandatory version evidence or originals blocks it
independently. On NT use the service, binding and controller inventory
for the same ownership check. An active split plathidi route must
stand down, under the recorded handback plan, before WinHID claims
that function; an installed platnt remains a refusal under section 7.1.

Run these checks on every full plan and retry, interactive or
unattended, and recheck before binding. No /yes or /unattended
authorizes platform takeover. Forward continuation uses the consent
recorded in the interactively authorized plan. Use section 3.1 for
refusal or an explicitly selected VxD-only plan; preserve live
bindings, platform options and earlier originals. For WinHID I2C admission require the reduced
platform, Step B or independent proof the interim client no longer
owns the function, and the compatible bus export. Apply the
0122h minimum and capability checks in record 0007 section 6:
bus bit set, input and in-tree client bits clear. Evidence for one
function cannot waive that runtime gate. On NT retain the separate
I2C bus and prove the old client has stood down before binding.

On 9x handback is mixed per object (record 0007 section 4 and
docs/using/rdchid-install.md). Windows' restored Enum/class pair
serves PS/2. Restore the saved [boot] frontend and [386Enh] mouse
setting, with the documented fallback, and return SMBus to its
saved driver or unbound state. The older platform input drivers
were never released. Setup leaves platform options and PLATWHL
startup entries in place. Verify which
owner actually delivers pointer and wheel input after restart.
Refuse a handback with any required recorded platform file absent;
keep the working binding and originals. Held until the 9x installer
owner qualifies a compatible restore under 5.8/8.22 for that case.

Allow one live PS/2 owner per boot. Stage files and verify the plan; use section 7.1 for interrupted-state ordering in both directions. Keep required bus services, exclude port-transaction owners from the common disable step, and migrate supported settings (record 0001 sections 7.7 and 12.2).

| Family and object | Change and first saved original | Restore |
|---|---|---|
| 9x PLAT.VXD, PLATMOU.DRV | Record 0019, section 4 supersedes takeover of older platform input drivers. Refuse an older installed build, PLATMOU.DRV, or a PS/2 or SMBus binding to PLAT.VXD. | Restore only the recorded WinHID-owned edits, using [RDCHID] and the current ownership checks. |
| 9x PS/2 and SMBus devnodes | Save the live Windows mouse originals in [RDCHID]. Preserve existing RDCHPS.* backups. Save PS/2 Enum/class pairs and SMBus prior binding or unbound state before RDCMOU.INF / RDCSMBD.INF. Leave third-party bindings in place. | Restore only instances still owned by WinHID, including saved PS/2 LogConfig and subkeys. Reallocate the class key where shared, and restore a saved SMBus binding or its unbound state. See docs/using/rdchid-install.md for the full restore and backup-error rules. |
| NT platps2, platsmb, plathidi | Save exact service Start and affected settings/bindings, including position of the old i8042prt mouse filter and platform input INF where applicable. Use section 7.1 for PS/2. For other functions withdraw conflicting filter/INF claims such as PLATI2C\HID before binding. | For PS/2 use the section 7.1 handback order. Under Q90(a), restore other saved owners and bindings only for a compatible installed platform and with no new owner. Preserve later independent edits. |
| NT development platnt | Refuse takeover while installed. Its input and I2C controller share one image, so a blanket Start change could take the bus away. Require a reduced or split platform configuration first. | Leave the development image to the platform's own replacement procedure. |
| DOS PLATDRV.SYS | Check version marker and disable-switch support. Save the first CONFIG.SYS and exact platform DEVICE options for all affected menu blocks. Stage RDCHDRV.SYS and commit both its DEVICE line and platform /NOPS2 /NOSMB /NOTP /NOKBC changes as one qualified boot-profile transition (section 7.1). Keep bus service and unrelated options. | Stage the verified original platform options and WinHID DEVICE removal as the reverse boot-profile transition under Q90(a). Preserve unrelated changes to CONFIG.SYS. |

For a qualified takeover, show the plan and ask once for explicit consent after checking current owners and saved originals (Q89). Record 0019 section 4 supersedes this takeover rule for older platform input drivers. Unattended switches cannot grant that consent. On uninstall, stop WinHID, check current owners and restore compatible platform input in the recorded handback order (Q90). While the platform uninstaller lacks the ownership check, uninstall WinHID first and restart as requested before removing the platform input build. The platform owes checks before any rollback: on 9x inspect the live PS/2 DevLoader and associated class/Enum owner, plus SMBus binding, active mouse and startup values; on NT inspect the active filter/services/devnodes; on DOS inspect the live boot lines and pointer ownership. If WinHID owns an item, skip the platform's old restore for it. Keep WinHID's backups independent. Before removing any platform bus service, explain the effect on the active WinHID I2C client. Qualify the platform NT and DOS uninstaller guards before permitting the reverse removal order.

After task 3.7 Step A, accept the reduced version marker and use WinHID for PS/2/SMBus without the old input-disable edits. Step A can still carry interim I2C pointer delivery. Do not take its I2C device while it owns it. Step B (4.6) completes the I2C handoff. Check the bus-table export and capability/version gates of 0007 section 6 before enabling the WinHID I2C client. The platform owes the release-version boundary and capability markers. With a reduced platform, uninstall WinHID back to the saved OS binding wherever that restore is valid; there is no removed platform input to re-enable. When the owned plathidi stand-down records an absent service and the service is still absent, leave it absent, retire its ownership record, and verify released I2C at the handback boundary before cleanup. For older takeover records naming absent platform files, retain the existing 9x refusal and recovery path until a compatible rollback is designed. With the platform removed, independent PS/2/SMBus support can continue and the I2C path reports its missing dependency. Before removing either package, show which functions and bindings will be lost or restored. Keep the user's settings unless removal is requested and safe.

Check takeover against old and reduced platform builds, missing backups,
changed owners and both removal orders once the platform guard exists.

## 10. Coexistence with the USB packages

Apply record 0001 decision 18 and rdc-usb-dos record 0048 questions 1212 to 1216. RDCUDOS.SYS owns INT 33h. WinHID owns IRQ 12, the PS/2 aux port and INT 15h C2h, and registers as a pointer source after rdc-usb-dos disables its BIOS PS/2 path. Check the live INT 2Fh signature and planned startup entries. Until the versioned probe and mailbox contract qualify, decline the second pointer install before changing the boot or mouse binding, name the owner and return 5. The loader applies the same guard outside Setup.

Setup writes the platform line, then RDCHDRV.SYS, then RDCUDOS.SYS
after the block drivers (1213(a), section 5.2). Preserve the other
packages' entries and qualify either load and removal order.
In 3.x enhanced mode WinHID, RDCUDOS and PLAT chain INT 2Fh 1605h, preserve startup information and honor refusals. Qualify 1606h handback (1215(a)). After the contract, RDCUMOUS.DRV serves 3.x real/standard and enhanced mode (Phase 7, in the first rdc-usb-dos release). Install RDCMO12.DRV only without rdc-usb-dos. On the rdc-usb-dos Windows 95 route, its Windows 95 driver supplies the pointer front end and WinHID is a pointer source only. Follow 1216 for installation order and the Windows 95 USB stack exclusion.

rdc-usb-windows and its function-driver payload keep USB keyboards and mice through the native HID class or hosted HID stand-in. WinHID claims only its supported touch, pen, touch-pad and game-pad functions. The packages can be installed in either order. If WinHID is first, USB devices become usable when the requisite bus and class providers are available and Setup has staged the eligible function. On hosted systems follow section 8 and rerun WinHID Setup if the dependency previously blocked it. Each keeps its own Add/Remove entry, install record and removal. Neither removes the other's class stack or bindings. Removing the USB bus provider can make dependent WinHID USB devices unavailable.

PCI class rows are not shared in the checked examples: WinHID RDCSMBD.INF uses PCI\CC_0C05 for SMBus, while usbw uses USB controller PCI\CC_0C03xx, such as PCI\CC_0C0330 for xHCI. Compare the finished INF hardware/compatible-ID lists before release, including composite interfaces and mouse-like HID collections. Coordinate any game-pad or touch-pad match transferred from rdc-usb-function-drivers: one shipping owner per match, and remove or withdraw the superseded offer through its owning package before rebinding. Refuse an unresolved active overlap and identify its driver. See roadmap 8.3 to 8.5, docs/using/rdchid-install.md, usbw:releases/0.1.9.0/95/rdcuxhcw.inf, and usbw:docs/using/install-winwdm.md.

## 11. Calibration and touch status (tray)

Proposed additions to records 0001 sections 11 and 12, 0002 sections 9, 10, 15 and 20, and 0010 slices 8 to 10. The first release requires baseline calibration, the Setup first-use
handoff and the status program with its changing tray icon or system
equivalent. New entry labels, icon artwork and user-visible wording below
are drafts. The first-release device and OS boundaries still govern which devices appear. A pen is available only when the selected route reports pen input. In particular the DOS serial pointer route is for the four configured serial screen protocols, and does not imply serial pen support. Non-USB DOS and early Windows work can proceed under the current roadmap Order of work and record 0010. Early USB work still waits on the rdc-usb-dos interface and the applicable device work. T6 on 95 and later and NT 3.1 to 4.0 retains its priority (5t.8 and 5t.9a).

### 11.1 Calibration and first use

Use the Touch screen page in RDC WinHID Settings, with a keyboard-accessible Calibrate button and /calibrate in the applicable client (section 7.2.6 for NT 3.1/3.5). The launcher opens the device chooser if it cannot identify the intended live device unambiguously. Use the same entry for re-calibration after replacement, display rotation, changed mounting or drift. The page offers a draw test and reset and says when changes require a restart. Settings compares rotations and offers Calibrate on a mismatch only with authorized Identity access, a readable bound fit and an available display rotation (record 0013 section 6.4). Otherwise it shows no rotation detail. The missing-required-fit detail is independent. Reset calibration removes the correction for the selected device, with orientation and range preserved only in mode 0. Restore defaults retains its broader meaning.

Keep record 0002 section 15's common fit and application order as amended by record 0013: mode 2 replaces correction, orientation and range. Grids, the display chooser, edge stretch and the monitor rectangle are post-release work under record 0014. Release 1 uses four targets and an affine fit for non-shared routes, including optional calibration of factory-aligned HID screens and pens in translate mode, and the COM tuple for shared serial. When a screen exposes both touch and pen, collect with the chosen tool and apply one fit per binding to both collections. Record 0014 defers per-tool fits. A hovering pen indicates range, and only a stable tip-down counts toward a target. Windows 7 native mode directs the user to Tablet PC Settings and leaves Windows in charge of calibration. On touch pads use the Test page for relative motion, taps, gestures and edge checks. Touch pads get no calibration in release 1 (record 0013); any later range or orientation correction for an absolute pad belongs to record 0014.

Run one calibration transaction per device, bound to its current instance and generation. The driver releases held output before opening a bounded calibration capture and suppresses the selected device's normal pointer and gesture delivery while capture owns it. Other input, including the keyboard, remains usable. The client uses raw normalized samples from the selected device transiently for the fit and draw test. Require lift/pen-tip release between targets. Reject concurrent contacts, wrong tool and unstable samples. Use the defaults in 0002 section 15.3 (400 ms hold and 30 seconds per target), and retry an outlying target once. Use a separate bounded inactivity timeout on the verification screen. Accept validates and commits the whole candidate, Retry starts a fresh capture, and Esc, Cancel, close, timeout, disconnect, session loss or a display change during capture drops it before final authorization. Record 0013 section 7 governs later loss. Driver cleanup or a lease watchdog releases capture even if the process dies or the shell stops dispatching. Erase sample and preview state at exit. Failed validation leaves the last committed record effective. Record 0013 section 7 governs flush, readback and deferred delivery. A successful save applies the entire record live where supported and otherwise takes effect on the documented reload or restart. Guard the commit against another writer or a changed live device or display.

For a screen that requires calibration and has no valid fit, interactive
Setup uses record 0013 section 9's Query and Run finish step (8.20,
Q93(a)). Its offer replaces the serial first-use prompt for that install
scope. After Later, cancellation or failure the user can continue with
other input and open the family calibration entry manually. Silent
and unattended Setup leave ordinary first use armed when deferring the
offer. DOS and Win16 continue through the recorded target and mode,
including a return to DOS for Windows 1.x/2.x, Windows 3.0 enhanced
mode and Windows 3.0 standard mode without DPMI.

| System | Start and display |
|---|---|
| DOS | At the DOS prompt run RDCHCFG.EXE /CALIBRATE, or select the calibration action in RDCHCFG.EXE. Keep selection and errors in text mode. Under Q95(a), use a supported BIOS graphics mode, preferably VGA 640 by 480 where available, with a visual draw test and keyboard Accept, Retry and Esc. Save and restore the incoming video state on every exit. On supported text-only adapters draw four targets at cell centers and verify in cell units, explaining the reduced precision. The utility calibrates the full single display and uses the resident driver's control API. |
| Windows 1.x and 2.x | Exit to DOS and run the same command, then restart Windows. The DOS utility is the calibration program for the resident pointer used by these Windows versions. The early Windows guide gives the command. The original OEM mouse binding and any binding refusal follow record 0010 Q39 and the early Windows installer decision. |
| Windows 3.x real and standard | Run RDCHCFGW.EXE from the Program Manager group, then Touch screen and Calibrate. Use a full-screen Win16 window, four targets and a draw test on the single display; derive the resident serial tuple. Use the resident server and the same record as DOS. RDCHCFGW is the normal route in real mode and in standard mode where DPMI exists. In Windows 3.0 standard mode without DPMI, exit Windows and run RDCHCFG /CALIBRATE at the DOS prompt. |
| Windows 3.x enhanced | Same Win16 UI, using the active RDCHID.386 server. Keep four targets. Numeric edge controls are deferred under Display mapping in record 0014. Use the canonical RDCHID.INI path (record 0010 Q33); a static-only install supplies it explicitly. Finish the capture before handing control back to the DOS resident. Win16 qualification and bounded caller buffers follow 0010 Q38 and Q40 and 0013 section 3.2. For Windows 3.0 enhanced, exit to DOS and run RDCHCFG /CALIBRATE where the route is supported in DOS. |
| Windows 95, 98 and Me | RDCHCF32.EXE from Start or the Control Panel opener, then the Touch screen page. Use full-screen targets and draw test for offered routes. Use the primary display. Grids and the display chooser are post-release work under record 0014. |
| NT 3.1, 3.5, 3.51 and 4.0 | Baseline is the NT-floor test window and /calibrate command of record 0002 section 15.2, usable with base Win32 controls on the primary display. Offer the full Settings page on NT 3.51 and 4.0 where RDCHCF32 runs. On NT 3.1 and 3.5 use the installed NT Win32 RDCHCFN.EXE /calibrate and REGEDT32 (section 7.2.6). |
| Windows 2000, XP, Vista and 7 | RDCHCF32.EXE as on 9x, on the primary display. The display chooser and grids are post-release work under record 0014. Use the supported x86 or x64 package on each version (no Windows 2000 x64 release row). On Vista and 7, RDCHCF32.EXE uses ShellExecute with the runas verb to launch RDCHCF32 /CALIBRATE /ELEVATED when elevation is needed, including on x64. A process already elevated or on a system without UAC proceeds directly. The elevated entry never relaunches itself. Settings uses the manifest's asInvoker level. On 7 in native mode, use Tablet PC Settings. |

Baseline uses a qualified display mapping and keyboard-operated
capture, cancel and reset. Machine calibration requires write access
to the owning store. Keep the prior fit on cancel. Use record 0013 section 7 to resolve a failed save.
Extended display mapping and its monitor identity and delivery
qualification are post-release work under record 0014. Keep the fit
separate from display assignment.

### 11.2 Calibration storage and authority

Use the record 0010 tuple in the canonical RDCHID.INI [Calibration COMn] for DOS, real/standard serial and the shared enhanced-mode port, keyed by COM port and protocol. It stores raw axis bounds, swap and inversion. For non-shared bindings, use record 0002 section 15's per-binding affine fit and types in [Calibration <id>] in the INI or its registry equivalent below (Q96(a)). Edge stretch and the normalized rectangle are deferred under Display mapping in record 0014. Preserve orientation and range in mode 0 only. Validate and publish the complete update under record 0013 section 7. Native Windows 7 calibration is owned by Windows. Section 3.4 governs capture and sharing.

| Reader | Location |
|---|---|
| DOS and Windows 1.x to 3.x | The DOS resident, real/standard serial clients and the shared enhanced-mode port use [Calibration COMn] in the canonical RDCHID.INI. Non-shared bindings use the affine record in [Calibration <id>] in the canonical RDCHID.INI. Setup supplies its bounded explicit path for static-only and paired enhanced installs under record 0010 Q33(a). |
| 95, 98, Me | HKLM\Software\RDC\WinHid\Calibration\<id>, for RDCHID.VXD and for RDCTOUCH on 98 and Me (record 0013 section 7.4). Hosted RDCTOUCH on 95 keeps the authoritative record under `Parameters\Calibration\<id>` in the live PDO's software key. RDCHCF32 resolves the Parameters root from the owning endpoint's kind 4 Identity extension. Save and Reset use the store gate with flush and exact readback before Apply (record 0013 sections 7.4 and 7.5). Guest qualification remains part of 8.19. |
| NT 3.1 to 7 | For I2C/native USB use HKLM\SYSTEM\CurrentControlSet\Services\<image>\Parameters\Calibration\<id> under RDCHIDI or RDCTOUCH. Hosted RDCTOUCH uses its W4 RegistryPath. Serial uses Calibration\<id> under the owning Parameters key in section 7.5: RDCTSER on NT 3.x/4.0, the machine agent store on 2000 through 7. The authorized client coordinates capture with the kernel endpoint or the serial agent, and the respective reader reloads the saved fit. Any pad extension uses its own package's store. |

Record 0013 section 7.4 gives the exact binding ID, the one helper that builds and validates it, and the store state rule. A binding depends only on the device's own identity: VID, PID, served interface and a usable serial for USB; the HID over I2C descriptor's vendor and product IDs, 7-bit address and the platform's resolved controller path for I2C (_HID and _CID are evidence only); COM port and protocol for non-shared serial. Replugging, rebooting or moving a device to another port does not change its ID. USB devices without a usable serial, or with equal serials, have the same ID and share a record on a route with one store root; Reset and calibrating again is the remedy when such units need different fits. A device whose identity cannot be read has no binding, and the calibration program prompts for rebinding. Keep identifiers internal and filter them from reports under record 0006. Use the NT write authorization model for capture that suppresses delivery and for changes to machine calibration. Hosted RDCTOUCH on NT 3.1 to 4.0 uses the lease token for capture and the registry ACL on the W4 RegistryPath for persistence. Ordinary users can open the page and see status, with authorized Setup or an administrator required to save machine changes. The rotation comparison and Calibrate offer require authorized Identity access, a readable bound fit and an available display rotation, as in section 11.1. Calibration is shared across logons. Per-user settings such as visibility, hotkey and supported pad preferences follow record 0001 section 12.5.

Release 1 writers, Setup and recovery share record 0013 section 7's
store gate and validated journal. The INI commit point is the rename
RDY to INI. Marking NEW as RDY only makes a candidate eligible for
recovery. Registry stores commit on the canonical value write and use
the same validation, backup and readback rules on native and hosted
routes. A DOS program refuses mutation in every Windows mode. Qualified
enhanced-mode Win16 writers take the RDCHID.386 gate before GAT. Record
0013 sections 3.2 and 9.1 specify the Win16 task-exit requirement and
the RDCHINST /W:<recorded path> /MODE:ENH /VERIFY continuation (DRAFT) for a pending canonical INI step, including first
creation for a static-only tree. A verified image that requires no
mutation allows Setup to continue in Windows.

Setup repair preserves the damaged original and confirms its rebuild
plan even with a verified backup. Use record 0013 section 7.3 for
the binding union, source precedence, automatic backup restore
conditions and family repair entry. Publish a distinguishable
replacement with revisions above the store and live producer.
Use the canonical path supplied under Q33(a), admit input only
from verified settings, and offer the stream check and
recalibration where required by 0013.


### 11.3 Touch status and the logon helper

The release 1 status program is a mode of RDCHMON.EXE (record 0001 sections 11.2 and 12.6, task 5.2). One agent per interactive Win32 session updates the tray icon as state changes on 95, 98, Me, NT 4.0 and 2000 through 7. NT 3.x shows the status equivalent in RDCHMON under Program Manager. Windows 3.x uses RDCTHLPW in enhanced mode and RDCHCFGW in real/standard mode. On Windows without a tray, use a small keyboard-accessible status window that can be minimized and restored (Q94). Under Q99(a), DOS and Windows 1.x/2.x use on-demand text in RDCHCFG from DOS.

The 9x RDCHMON.EXE is an ANSI Win32 build for the Windows 95 API floor, packaged for 95, 98 and Me. It queries the VxD for status and hosts the icon, menu, hotkey, per-user policy and supported typing and external-mouse detection. RDCWHL.EXE continues wheel delivery. The NT build remains the record 0009 32-bit agent on x86 and x64.

Use record 0013 sections 3.3 and 4 for the census and icon-selection
table, including Not ready, Unavailable and the incomplete-census
fallback (Draft). Use its bounded, versioned Status request and
activity clearing rules. Reports follow section 3.4. RDCTOUCH publishes native Windows 7 activity from its native contact state.

| Transport | Status and control route |
|---|---|
| NT | Use DeviceIoControl on \\.\RDCPS2, \\.\RDCSMB and \\.\RDCHIDI as applicable (docs/using/nt-control.md), and the owning RDCTSER or RDCTOUCH control path for screens. RDCTOUCH uses the shared `\\.\RdcTouch` endpoint slots, with the hosted link on NT 3.1 to 4.0 (record 0013 section 3.2 discovery). Record 0014 defers the per-device interface. Discover future USB pads through their negotiated endpoint under roadmap task 8.5. For modern NT serial, query coordinate-free status from the active RDCHMON reader. Keep status access read-only and enforce write access for protected operations. Close stale handles and re-enumerate after last-instance removal. |
| 95, 98, Me | Use DeviceIoControl for RDCHID.VXD. Record 0007 section 8.4 defines the version/diagnostic and touch call families and the protected-mode/V86 entry via INT 2Fh AX=1684h, BX=6D42h. Allocate new status and policy calls in the shared ABI, with no reuse of raw Get snapshot. Use the shared `\\.\RdcTouch` slots on 98/Me and the WDMKIT `WK_GATE_OPEN` route on 95 (record 0013 section 3.2 discovery). Record 0014 defers the per-device interface. |
| DOS and 3.x | Discover the DOS resident multiplex by its signature. Enhanced mode discovers RDCHID.386 with the protected-mode entry obtained via INT 2Fh. Use the mode-appropriate versioned block and bounded caller buffers (0001 sections 7.5 and 12.4, 0010 Q40). Call only the current owner during handover. For Windows 3.0 standard mode without DPMI, follow the Status and post-exit calibration exception in record 0013 sections 2 and 4. |

Use the approved tooltip "Keyboards and Pointing Devices (RDC)" and menu "Settings", "Turn touch pad off", "Turn touch pad on" and "Exit" (record 0001 section 12.6). Calibrate, Diagnostics and About are Draft additions. Settings opens the installed client; Diagnostics uses section 3.4. Exit closes the visible status UI while required session functions continue. Keep commands keyboard accessible, including in RDCHCFG and the early NT tools (section 7.2.6).

On modern NT keep one agent per interactive session and one
machine-wide COM-owner lease per selected port. Only the verified
active interactive session can acquire it and apply current machine
policy or accept capture. Filter status activity by session and keep
device generation in status and requests; reject stale or inactive
requests. On disconnect,
session switch, logoff or agent exit revoke capture, release held
output and close COM before relinquishing the lease. The next active
agent reloads current policy and opens COM only after both the lease
and exclusive port open succeed. A bounded retry recovers abandoned
leases; background agents release promptly and cannot compete.
Qualify fast-user switching and concurrent logons, including stale
policy, interrupted handoff and prompting in the correct session.

Menu and hotkey toggle the same explicit per-pad enable preference. Effective delivery requires a usable binding, manual enable and no current automatic inhibition. Re-enabling clears manual off and keeps typing/external-mouse policy in force. Exclude the pad's own mouse collection when detecting an external mouse, debounce attachment/removal, and release any held gestures/buttons on inhibit. Register a configured hotkey through supported system facilities, report conflicts, and retain keyboard access through Settings as a recovery route. Use only a transient typing activity mark from supported routes. Availability of typing, external-mouse detection and hotkey on each early mode or OS floor is a gate of 5.2. Report unavailable features and keep the manual toggle available where the driver's control permits it. No input logging is introduced by the agent, including by the typing or hotkey path.

Prefer a live user-policy lease applied by the active authorized session. Use the existing NT channel ownership rules (docs/using/rdchmon.md and record 0009 section 4). Read HKCU\Software\RDC\WinHid at logon and on change, overlay permitted user values on the machine policy, then restore the machine policy on switch, logoff, cleanup or expired lease. Gate temporary policy writes on a deliberately narrow active-session interface without granting persistent machine settings writes. Where that interface is unqualified, report the restriction and use machine policy. DOS, early Windows and unprofiled 9x use one local configuration and no HKCU overlay. A disabled status icon leaves the installed wheel, feedback and policy functions running if needed; retain RDCWHL.EXE and its existing 9x startup role under docs/using/rdchid-install.md.

### 11.4 Setup, registration and removal

First-release Setups install the settings client or floor tools,
supported openers and per-user startup for status and required
wheel, feedback and serial functions. Remove only owned entries and unused files,
restore displaced registrations, and apply section 3.3 for retention.

| Family | Baseline registration and removal |
|---|---|
| DOS and Windows 1.x/2.x | Install RDCHCFG.EXE and defaults. Use RDCHUNIN and section 5.3 for OEM restore. |
| 3.x real/standard | Install RDCHCFGW.EXE, start its status mode per user through WIN.INI startup, and add the qualified Program Manager entry (Q98). Use section 5.4 step 9 for removal and section 5.5 for shared ownership. |
| 3.x enhanced | Install RDCHCFGW.EXE and register RDCTHLPW.EXE in the user startup path through WIN.INI load= for status and applicable feedback or serial first use. Use section 5.5 for removal. |
| 95 and 98/Me | On full install, install the client, opener, Start item and required RDCHMON registration. Preserve RDCWHL startup. Qualify per-user Startup registration in 5.2 and follow section 6 for removal. USB requires this full tool path. |
| NT 3.x/4.0 | Apply section 7.2.6 for floor tools or Settings, opener and shell items, and Q86 for startup in each user session. |
| NT 2000 to 7 | Install Settings, opener and shell items. Start RDCHMON in each user session via the machine Run value RdcHidMon (native view on x64, record 0009 section 5). |

The per-user status visibility option starts unchecked. Required agent
functions still start at logon (Q92). Setup offers first-use calibration
through the Query and Run finish step of record 0013 section 9
(8.20, Q93(a)).

### 11.5 User pages and roadmap

At baseline the numbered calibration guides show opening, targets,
test, cancel/reset, diagnostics and recovery for each advertised
route. Show DOS commands in calibrate-dos.md and calibrate-win1-2.md,
Program Manager and Win16 in calibrate-win3.md, and the applicable
Settings or early NT test window in calibrate-9x.md,
calibrate-nt3-4.md and calibrate-nt.md. Include Windows 7 Tablet PC
Settings for native mode. Show release 1 status, startup and
commands and the Setup handoff (8.20), including Later, interrupted
finish and restart, unattended deferral and the manual calibration
entry. In the Windows 3.x guide include the exit-to-DOS calibration step
for Windows 3.0 enhanced mode. Add extended mapping screenshots as
those routes qualify (8.19).
Publish via 5t.10 and document applicable stores and permissions
in SETTINGS.TXT and the family guides.

## 12. Against USBWIN 1.3 and rdc-usb-windows 0.1.9.0

Rows are record 0001, section 15.7. USBWIN evidence is usbwin:MANUAL.md, section 3 and 3b, usbwin:MANUAL-NT.md, "Installation", and usbwin:src/bin-layout.txt. The last column compares usbw 0.1.9.0's controller installer and function offers. See usbw:releases/0.1.9.0/readme.txt, INSTALL.BAT and INTEGRATE.TXT, and usbw:docs/using/install.md, install-unattended.md, install-winwdm.md, uninstall.md, upgrade.md and older-systems.md.

| Row | DOS and Windows 1.x to 3.x | 9x | NT | Difference from usbw and reason |
|---|---|---|---|---|
| I1 | Separate inventory and selection under section 3. No /ALL; silent runs name the target and mode (Q80). | DOS inventory may find the tree; only its running family Setup changes it. | Family Setup on running Windows. | usbw uses its release-root INSTALL.BAT to dispatch. |
| I2 | Carried. Insert DEVICE= after HIMEM/EMM386 in each applicable CONFIG.SYS menu block. | Applies to selected DOS startup on 95/98 per I13. | Inapplicable. | A boot-resident input client needs the DOS ordering; usbw installs Windows controllers. |
| I3 | Carried for 3.x: record original mouse.drv and Old386Mouse and restore them. 1.x/2.x uses I5. | Carried with [RDCHID] and binding-aware restore, including [boot] and [386Enh]. | Inapplicable. | usbw restores controller bindings; WinHID also owns legacy mouse INI edits. |
| I4 | Carried with renamed RDCWHL.EXE and matching settings on supported 3.x builds. | Carried with RDCWHL.EXE in WIN.INI load= and the WinHID settings model. | Changed to the RDCHMON.EXE logon/wheel path where supported. | The WinHID wheel helpers deliver non-USB pointer input; a controller install needs no such legacy wheel configuration. |
| I5 | Q81: public OEM selection and equivalent restore on qualified 1.x/2.x real mode (section 5.3). Keep the original binding elsewhere. | Inapplicable. | Inapplicable. | USBWIN links in the driver and saves originals where Setup chose no mouse; it keeps a selected mouse. WinHID uses public Setup and original media. |
| I6 | First-save .WNU with recorded ownership and hash; save a separate owned backup on a foreign collision (section 3). | Changed to per-object first-save RDCHPS.*, [RDCHID] and per-instance binding state. | Changed to first-save service/filter/INF and settings records. | usbw also tracks originals across updates, for controller and function-driver restore; WinHID saves the objects it changes. |
| I7 | Carried: list and ask, /K, /W:dir, /Y, restore only owned changes. | Changed to installed Setup or /uninstall with confirmation and ownership-aware restore. | Same changed route, with Program Manager on NT 3.x. | Both use preview/consent and records. DOS retains its existing switch forms, and restore concerns pointer and input state. |
| I8 | Carried: Program Manager group with uninstall on 3.x. | Carried Start menu, desktop shortcuts dropped by decision 26. | Program Manager on NT 3.x and Start on NT 4.0 through 7. No desktop shortcuts. | Both offer Windows shell entry points where supported; WinHID adds its own settings opener and early 3.x group. |
| I9 | Inapplicable. | Inapplicable. | Changed to per-image INF or REG/REGINI, saved PS/2 owner state and supported RDCHMON logon entry. Keep the stock port where it is the required path, including I10. | No USBWIN unified boot driver/monitor switch grammar. usbw registers controllers and USB functions; WinHID changes specific input paths. |
| I10 | Inapplicable. | Inapplicable. | Carried for 2000/XP: mouse UpperFilters for the PS/2 mouse, preserving unrelated filters. Later native family follows its matching INFs. | WinHID filters the PS/2 mouse, not the USB controller. |
| I11 | Inapplicable. | Inapplicable. | USB F6 role outside WinHID scope. Decision 10 separately plans I2C keyboard text-mode setup on 2000/XP, after Stage 4 and with the platform I2C controller available there. | usbw ships USB F6 media and integration instructions. This zip's task 8.7 layout covers installed-system HID Setup; I2C text-mode media waits for that dependency. |
| I12 | Inapplicable to DOS/Win16. | Carried: save/restore PS/2 Enum and class state and related INI originals per docs/using/rdchid-install.md. Stock fallback includes *vmouse, msmouse.vxd as documented. | Inapplicable to 9x devnodes; NT uses its own filter/driver rollback. | usbw's PnP targets are USB controller or selected USB function nodes. WinHID also restores the legacy mouse boot path. |
| I13 | Carried in scope: separate DOS startup, with the DOS 7 1605h handoff where planned. | Changed: optional DOS startup for 95/98 MS-DOS mode, separate DOS boot media; on stock Me DOS boxes receive input from RDCHID.VXD through VMOUSE/VKD. No in-box loading of the resident driver in a DOS box. | Inapplicable. | usbw has no DOS resident input installation. A VxD and resident input driver must hand the hardware off without both owning it. |

## 13. User documents

Use numbered steps, each paired with the relevant screenshot from the final UI or the DOS screen. Show actual filenames, the visible owner or prerequisite status, the result and specific recovery action. Keep test coverage in testing records. Write release text that works offline, with readme.txt routing by folder and SETTINGS.TXT as the concise settings reference. Include numbered prerequisite, install, settings, restore and removal steps and command examples in the offline root readme.txt for every shipped family; link to the illustrated repository guides for screenshots. Keep LICENSE and generate SHA256.TXT for the released payload.

| Page under docs/using/ | Numbered steps outline | Screenshots |
|---|---|---|
| install-dos.md | 1. Extract dos/ and, under Q80(a) for enhanced targets, win1-3/ from the same zip. 2. Run RDCHINST and select DOS only or a target. 3. Check boot blocks, owners and serial COM if selected. 4. Confirm, restart when ready and open RDCHCFG. | DOS prompt, CONFIG.SYS plan, ownership refusal, result and settings. |
| install-win1-2.md | 1. Run the DOS Setup for the selected Windows tree. 2. Use the documented OEM mouse selection if offered. 3. Start Windows and verify pointer. 4. Use RDCHCFG from DOS or restore the original selection. | Target selection, OEM mouse selection, running Windows pointer and restore step. |
| install-win3-real-standard.md | 1. Choose the installed tree with RDCHINST. 2. Check resident and mouse/serial plan. 3. Restart and enter the intended mode. 4. Open RDCHCFGW from Program Manager or the opener and test. | Target and plan, mode start, Program Manager, settings and I2C keyboard refusal where applicable. |
| install-win3-enhanced.md | 1. Start win1-3/SETUP.EXE in enhanced mode. 2. Review RDCHID.386, DOS staging choice and selected devices. 3. Restart as asked. 4. Open settings and test pointer or touch. | Setup, DOS staging choice, finish, Program Manager, Touch screen page. |
| install-95.md | 1. Choose 95/SETUP.EXE. 2. Check platform owner and USB availability. 3. Confirm, restart and verify bindings. 4. Open settings. 5. For USB added later, install host and providers and rerun Setup. | Plan, platform transfer/refusal, missing rdc-winwdm, upgrade with USB eligible, applet and Device Manager. |
| install-98-me.md | 1. Choose 98-me/SETUP.EXE. 2. Review VxD and native USB plan and the DOS startup choice where supported. 3. Restart and check binding. 4. Open settings and test touch. | Setup choices, restart prompt, Device Manager, applet and calibration; Me DOS-box check where documented. |
| install-nt3-4.md | 1. Choose nt3-4/SETUP.EXE for the NT version. 2. Check Start/filter changes and hosted USB prerequisite. 3. Confirm and restart when asked. 4. Use Program Manager or the detected NT 4.0 shell and matching opener and the applicable early NT settings route. | Early NT entry and NT 4.0 entry, missing-host and service plan, restart, Program Manager and NT 3.51/4.0 applet under either supported shell. |
| install-nt-x86.md | 1. Extract and run nt-x86/SETUP.EXE. 2. Review INF plan and class/port owners. 3. Complete Windows prompts and restart when asked. 4. Verify devices and open settings/calibration. | Setup plan, actual Windows prompts per family, Device Manager, settings and Windows 7 Tablet PC Settings. |
| install-nt-x64.md | 1. Select nt-x64/. 2. Record prior boot/trust state and follow signing prerequisites; on removal verify driver handback and restore state only as in section 7.4.9. 3. Run Setup and verify architecture and driver plan. 4. Restart when asked, verify devices and open settings. | Prerequisite prompt where applicable, Setup, Device Manager, Programs and Features and settings. |
| install-usb-host.md | 1. Identify the device and choose native Windows or the hosted route. 2. On 95 and NT 3.1 to 4.0 install the compatible rdc-winwdm host (NT3 installer for NT 3.x, DESKTOP for 95/NT 4.0), restart and verify the qualified USB bus and HID-class provider. Show the OSR 2.1 supplement refusal. On 98/Me and 2000 through 7 verify the native USB/HID stack. 3. Run or rerun the family Setup with USB selected after prerequisites are present. 4. Restart and verify input. 5. Remove through family Setup, verify handback and leave shared providers installed. List shared keyboard, mouse, other class and USB boot/storage losses if the provider is removed. Use section 8.1 for supported native touch collection changes. | Prerequisite, provider, independent non-USB result, later USB install, native device and restored function. |
| uninstall.md | 1. Open Add/Remove, Programs and Features, Program Manager or the DOS removal utility. 2. Review exact restore, ownership and platform dependency. 3. Confirm with the desired settings retention. 4. Restart when asked and verify the restored devices. 5. Use the log to retry incomplete removal. For an NT journal refusal, and for a generation Setup preserves after a Last Known Good recovery, follow the manual recovery steps with the section 7.1 recovery media and saved hive data. Explain the local undo data access limit on FAT and HPFS. | Removal entry, DOS plan, restore consent/refusal, restart and restored binding. |
| upgrade.md | 1. Read the new release and extract in a separate folder. 2. Review saved settings, changed defaults, new settings and additional pad families. 3. Apply in place, including newly available hosted USB, and restart when asked. 4. Verify devices/settings or use recorded recovery. | Upgrade plan, eligible USB addition, settings retained and recovery result. |
| unattended.md | 1. Select the family entry and check the local switch guide. 2. Preview with the /list form in section 3. 3. Run /unattended or /yes, or DOS /Y with a definite target. 4. Read log and interpret codes 0 to 5. 5. Restart or finish manual steps when ready. Rerun the same NT operation after restart and complete the interactive input check if result 4 names it. | Console preview, sample invocation and exit output, log excerpt and manual-step result. |

Link the new pages from the [user guide index](../using/README.md). Keep and link the existing [9x install and restore](../using/rdchid-install.md), [9x options](../using/rdchid-options.md), [settings and diagnostics](../using/rdchcf32.md), [NT input settings](../using/nt-settings.md), [NT control devices](../using/nt-control.md), [RDCHMON](../using/rdchmon.md), [9x I2C touch](../using/winhid-touch-i2c.md) and [NT I2C touch](../using/rdchidi-touch.md) from the corresponding steps. Ship the short root readme.txt with numbered extract, choose, install, open settings and remove steps; give SETTINGS.TXT a short index by family and component. SETTINGS.TXT and the upgrade guide list the NT defaults adopted on DOS and 9x, migration of old defaults, drag lock, edge scroll, pinch where a modifier route exists, and additional DOS and 9x pad families with their applicable settings. No testing-status text in those guides.

## 14. Roadmap tasks, tests and order

Tasks 5.7 (settings program and applet), 5.8 (one `SETUP.EXE` per level), 5.2 (disable controls, status ABI, UI and registration), 5t.8 (calibration), 3.4 (installer rows) and 8.7 (layout) are the existing homes. Tasks 8.19 to 8.22 cover calibration, the Setup handoff, guides and fixtures.

| Task | Work |
|---|---|
| 5.8 (NT part) | Build the three tagged entries from one NT 3.1-level Setup source and check static imports and run-time resolutions. S4 builds the legacy NT entry and concrete SCM adapter. S4p owns the shared provider route, including PLAN, journal validation, registration and the common INF port dispatch and host fixtures in section 7.6.6. S5 owns the nt-x86 entry, concrete INF port and qualification in section 7.6.8. S6 owns the nt-x64 entry, native worker and handoff, and qualifies the native INF port routes. The platform reuses the core's concrete SCM, registry, file and INF port adapters from S4, S5 and S6. Its adapters are limited to manifest translation, read-only inventory mapping and the provider check table. Platform production selection waits for S4c (legacy SCM qualification) and S5/S6 (INF and native worker qualification) and the platform's record 0008 section 6 evidence. Qualify the section 3.1 handoff, exact restore, interrupted recovery and restart before shipment using the standing instructions in Q101 to Q103. |
| 8.19 | Baseline calibration on every system: storage per device identity, DOS and Win16 programs, Win32 primary-display mapping, reset, cancel, timeout (sections 11.1 and 11.2 and record 0013) |
| 8.20 | Release 1 Setup calibration handoff (sections 7.6.2, 11.1 and 11.5, Q93(a); record 0013 section 9 and S9). Qualify Query, Run, result, restart continuation and unattended deferral on the applicable family routes. Include the finish steps in the baseline guides published through 5t.10. |
| 8.21 | The install, upgrade, uninstall and unattended guides of section 13, `readme.txt` and `SETTINGS.TXT` |
| 8.22 | Installer host fixtures for each family: first save and foreign backup, repeat install, interrupted install, retention and purge, reinstall with old-default migration, unrelated edits, missing or incompatible platform, rdc-usb-dos refusal, and missing, old, later or removed rdc-winwdm. NT adds the PLAN and APPLY fixtures of section 7.6.4, including power loss at each durability boundary, per-version INF recovery and restart continuation on the fake system. |

The roadmap Order of work retains 95 through 7 and NT 3.1 through
4.0 as release priorities. It permits non-USB DOS and early Windows
builds and readings now, including enhanced serial and I2C where
otherwise admitted. For that work it lifts the waiting clauses of
0001 decision 26 and 0002 sections 19 and 20 items 1 and 3, including
the T7-before-early-work condition. Early USB still waits for the
rdc-usb-dos interface. Record 0002 section 5.4 still gates T3 on the
98 SE in-box HID pointer and descriptor/caps reading and the
recorded route decision, before building T3.

First-release prerequisites for each advertised route include Setup and handback, shareable diagnostics, status and session integration (5.2), baseline calibration where required (8.19), guides (8.21) and installer fixtures (8.22). The Setup calibration handoff (8.20, Q93) and the changing tray icon or system equivalent are also required for the first release. Expanded mapping may follow. T6 and publication remain under 5t.8, 5t.9a and 5t.10.

### 14.1 Fixture matrix

Use host fixtures for file, registry, restore and retry rules.
Gate shipment on interrupting between every ownership-changing
write (install and handback, each NT row, 9x devnode and DOS boot
profile), verifying usable input, correct pending state, retry and
the independently bootable restore on every affected version. Release
readings cover each advertised route and record OS, mode and observed
result in docs/testing/:

- DOS (MS-DOS, FreeDOS and 95/98 real-DOS startup), 1605h and return,
  and Me DOS boxes. Verify main-profile install and DOS removal handoff,
  and that custom profiles stay inspection-only.
- Windows 1.x/2.x real mode where guests exist, including stock, prior OEM and
  no-mouse recovery from original media and /LIST, /Y pending (4)
  and /VERIFY resume in both directions. Windows 3.0 and 3.1/3.11
  real, standard and enhanced as advertised, including standalone
  static, paired and multi-tree Win16, both removal orders, and the
  Program Manager worker and first-use path, including failed launcher, deferred authorization and an enhanced-only install on a mixed-mode tree without a mailbox.
  After that install boot real/standard and verify the original pointer
  still works. Exercise shared INI retention, /K and /PURGE, scripted
  worker wait and result, and interactive multi-target aggregation.
- 95 RTM and OSR2 including the supplement refusal, 98 first edition,
  98 SE and Me: VxD-only, full takeover, old/reduced platform, I2C
  refusal, VxD-only retry after full install, startup tokens, missing
  media and deferred restore. Verify 9x mixed handback delivery and
  absent-file refusal. Exercise VxD-only USB refusal and the 9x serial
  gate. Carry the 0002 section 5.4 reading into T3 qualification and
  check native WDM on each 98/Me edition.
- NT 3.1 and 3.5 where guests exist, plus 3.51 and 4.0: Setup and
  manual path, stock port handback and held platform-owner refusal, interrupted
  transition, serial before logon, filtered diagnostics, test window,
  Startup group with both NT 4.0 shells, applet on 3.51 and both 4.0
  shells, Add/Remove on both 4.0 shells, and multi-port refusal.
- 95 Setup places RDCTOUCH.SYS and RDCTOUCW.INF with a hash check;
  uninstall removes them only if ours; reading owed.
- Hosted 95 and early NT: host absent, too old, installed later or
  removed, compatible providers, W4 readback, restart and handback.
  Use two identical hosted devices and composite siblings; vary
  settings and hand back one while the other's binding, settings and
  delivery remain intact. Verify refusal cleanup with host absent.
- 2000, XP, Vista and 7 x86 and XP x64, Vista and 7 x64: verify the
  applicable INF and signing routes including unattended prompt refusal,
  USB touch cleanup on XP/Vista/7, 7 native/translate change, isolated
  composite handback, a reconstructable collection binding and a
  refused conflicting binding under retention and purge, serial logon
  x64 registry-view readback, installed removal with the original
  package absent, and restart recovery.
- On each applicable calibration route in section 11.5 read save,
  reset, cancel, timeout, first use and keyboard recovery. Read status
  visibility and logon registration independently, with filtered saves.

An emulator reading is recorded as such. This proposal changes no
code and needs no guest run.

## 15. Questions

Question numbers are local to this record, from Q80 onward. Record
0010 uses Q27 to Q42 and record 0012 uses Q60 to Q79. Each question
lists option (a) and its alternatives. Decided answers precede the
options. Audience identifies maintainer and technical questions. Q81 is the
release-specific disposition of record 0010 Q39.

QUESTION Q80: One Windows 3.x installer model or the record 0010 split
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Let RDCHINST find Windows trees and install only the selected 3.x modes. Keep win1-3 SETUP.EXE as the Windows entry and configure 95 through Me from the running Windows installation.

(a) Have RDCHINST inventory accessible Windows installations and apply only the explicitly selected eligible 3.x modes, with win1-3 SETUP.EXE as the in-Windows front end. Amend I1 to configure 95 through Me only from the running family Setup (recommended: preserves I1 discovery and gives paired modes one owner of shared edits and backups).
(b) Keep the record 0010 split. RDCHINST installs DOS and eligible real/standard paths. win1-3 SETUP.EXE installs enhanced mode and offers to stage the DOS package for return to DOS. Inventory eligible 95 through Me trees from DOS and defer their configuration to family Setup in the selected running tree. Record the remaining I1 deviations and qualify exact target handoff.
Applies to: Installer dispatch, multi-target discovery and the 3.x install/uninstall guides.

QUESTION Q81: Windows 1.x and 2.x I5 parity exception
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Ship qualified real-mode support with documented OEM mouse selection and restore through Windows Setup.

Amended by the maintainers for Windows 1.x only: when Windows Setup chose no mouse, RDCHINST links RDCMO12.DRV into WIN100.BIN and WIN100.OVL as USBWIN 1.3 does, keeps both originals and gives them back on removal. A mouse chosen in Windows Setup stays. Windows 2.x keeps (a). Record 0010 section 6.14 has the design.

(a) Ship qualified Windows 1.x and 2.x real-mode support with documented OEM mouse selection and restore through Windows Setup, with no automatic link-in when Windows Setup chose no mouse and no .WUB/.WUO files (recommended: use the exact release, original mouse state and public procedure proved under record 0010 Q31/Q39).
(b) Hold the Windows 1.x and 2.x installer until public Setup demonstrates I5 parity without binary patching. Keep the original mouse binding while it is held.
Applies to: Early Windows installer packaging, per-version instructions and restore qualification.

QUESTION Q82: Windows 3.0 bootstrap if the common 3.x path differs
Audience: technical
Decided: (a), the recommended option
(a) Qualify 3.0 separately. If the bootstrap differs, select a 3.0-specific documented setup path after it passes startup and restore checks in each advertised mode (recommended: keeps verified 3.0 modes in scope without assuming 3.1 behavior).
(b) Enable the common path only on the 3.0 modes that pass it and hold any divergent mode until the maintainers accept its separate path.
Blocks: Windows 3.0 installer admission and the real, standard and enhanced mode instructions.

QUESTION Q83: Default USB selection when 98-me Setup finds a supported USB device
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Leave USB unchecked so the user can choose the additional binding.

(a) Leave the component unticked (recommended: the user explicitly selects an additional device binding).
(b) Tick the component when an eligible USB device from the supported list is present.
Applies to: 98-me component defaults and walkthrough screenshots.

QUESTION Q84: x64 test-signing preparation
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Have Setup stop and explain how to trust the certificate and enable Test Mode. Leave those changes to the user.

(a) Follow rdc-usb-windows' main test-package procedure. Setup stops with steps to trust the certificate and enable Test Mode, and never changes boot options (recommended: keeps the user's boot and trust decisions outside the installer).
(b) Setup offers to import the certificate and enable test signing only with explicit consent. This requires a maintainer amendment to the standing no-policy-change rule before it can be implemented.
Applies to: x64 test-package preflight, installer wording and the unattended procedure.

QUESTION Q85: SETUP.EXE program kind for NT 3.x and 4.0
Audience: technical
Decided: (a), the recommended option
(a) Build a 32-bit x86 Win32 Setup for the NT 3.1 API level, with a native early UI or console worker and a checked import list (recommended: matches native service and registry work and the early-NT USB precedents).
(b) Build a 16-bit entry program that starts a native 32-bit NT worker. Prove the entry, argument handoff and result on NT 3.1 and 3.5.
Blocks: the nt3-4 build, launcher, unattended invocation and stock NT 3.1 and 3.5 acceptance checks.

QUESTION Q86: RDCHMON logon on NT 3.x and 4.0
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Use personal Startup on NT 3.x and Explorer Common Startup on NT 4.0
per section 7.2.4.1. Use machine Run on 2000 through 7. Let users
choose whether to show status.

(a) Keep record 0009's Startup group item on NT 3.x and 4.0 and use its machine Run value on 2000 to 7. Keep required agent dependencies covered across account changes; personal visibility is independent (recommended: follows the WinHID agent record and avoids editing Winlogon's existing command).
(b) Adopt USBWIN's Userinit route on NT 3.x and 4.0 by amending record 0009. Append the owned RDCHMON entry to HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon\Userinit, save its prior value, and remove only the owned command on uninstall if other software has edited the list since installation. Keep the Run route on 2000 to 7.
Applies to: legacy logon registration, exact handback and the logon steps in the early NT guide.

QUESTION Q87: rdc-winwdm absent on Windows 95 and NT 3.1 to 4.0
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Install the selected non-USB components and explain why USB is unavailable and what to install first.

(a) Install the selected non-USB components, show the USB component unavailable, give the reason and the install order (recommended: independent non-USB input remains installable).
(b) Stop before any change, as usbw does.
Applies to: hosted prerequisite presentation, partial-install result and upgrade steps.

QUESTION Q88: Bundle rdc-winwdm
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Keep rdc-winwdm separate under its own installer and maintenance.

(a) Keep it separate, as usbw does (recommended: its provider owns host setup, maintenance and removal).
(b) Bundle the compatible rdc-winwdm kit under its own install entry.
Applies to: 95 and nt3-4 payload manifest, prerequisite instructions and package ownership.

QUESTION Q89: Consent for platform input takeover
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Record 0019 section 4 supersedes this decision for older platform input
drivers only. Setup refuses the affected component and asks for removal of
the older platform input drivers. All other qualified takeovers still
require this separate interactive consent.

Show the takeover plan and ask once for explicit consent after checking current owners and saved originals. General unattended switches cannot grant that consent.

(a) Show the plan and take over after one explicit confirmation. Use the full-plan and retry checks in section 9, including "the platform serves an I2C HID function", the unreadable-log rule and mandatory originals. Neither /yes nor /unattended can grant takeover consent (recommended: keeps supported migrations reversible and applies the recorded ownership checks).
(b) Refuse until the user removes the platform input first.
Applies to: Setup takeover path and migration and refusal screenshots.

QUESTION Q90: Restore platform input on WinHID uninstall
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Restore compatible platform input after stopping WinHID and checking the current owners, using the recorded handback order.

(a) Use the mixed 9x handback in sections 6.1 and 9, the ordered NT handback in 7.1, and restore recorded switches or services elsewhere where the compatible platform is still installed, after standing WinHID down and checking current owners (recommended: reversible takeover with one owner and consistent with the existing rollback rule).
(b) Leave platform input disabled and explain manual recovery. This conflicts with exact restore and requires a maintainer amendment.
Applies to: platform rollback steps and exact uninstall record.

QUESTION Q91: Unattended and exit-code grammar
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Use the proposed Windows switches and result codes, with a distinct ownership refusal, and keep the DOS-style switches for DOS.

(a) Use the proposed tables in section 3, based on the usbw vocabulary with WinHID preview and ownership results, and DOS-style switches on the DOS line (recommended: common script results with a distinct ownership refusal).
(b) Use a separate WinHID grammar and result table.
Applies to: command parsing, result display, script examples and unattended guide.

QUESTION Q92: Status visibility at startup
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Offer a visibility option that starts unchecked. Required agent functions still start at logon.

(a) Offer status at startup, initially unchecked (recommended: users choose whether to show it, independently of required background functions).
(b) Show status at startup by default, with an opt-out during Setup and in Settings.
Applies to: Setup checkbox and visibility defaults.

QUESTION Q93: First-run calibration from Setup
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Offer to start calibration for a screen without a valid fit and let the user continue with other input. Let that offer replace the serial first-use prompt.

(a) Amend record 0002 section 15.2 to let the Setup offer replace the serial first-use prompt. Offer a first-run handoff for a calibration-required screen without a valid record (recommended: the user can get the screen working immediately or continue with other input).
(b) Keep the decided serial first-use prompt. For other screens, Setup points to the calibration entry on request.
Applies to: the release 1 Query and Run handoff, progress and result contract, unattended deferral and finish instructions in record 0013 section 9 and S9 (8.20).

QUESTION Q94: No-tray status presentation
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Use a small keyboard-accessible status window that can be minimized and restored.

(a) Use a small keyboard-accessible status window with minimize and restore (recommended: it shows live state and commands on both Win16 and early NT shells).
(b) Start minimized and show changes through the running program's icon where the shell supports updates, with the full status window on restore.
Applies to: Windows 3.x and early NT status UI.

QUESTION Q95: DOS calibration targets
Audience: technical
Decided: (a), the recommended option
(a) Prefer graphics targets with a text fallback (recommended: graphics gives precise targets and a direct draw test while text remains usable on eligible adapters).
(b) Use text mode for all DOS targets and verification.
Blocks: DOS drawing, restoration and target-accuracy checks.

QUESTION Q96: Calibration identity on legacy systems
Audience: technical
Decided: (a), the recommended option
(a) Extend record 0002 section 15's decided per-device storage to DOS and all early Windows modes (recommended: one machine can retain distinct fits for replacement or multiple devices).
(b) Propose an explicit amendment for a single per-machine calibration on legacy single-screen paths, with manual reset or re-calibration on replacement. Keep the decided per-device storage elsewhere.
Apply (a) to the other legacy routes; the resident serial route keeps the record 0010 tuple (section 11.2).

QUESTION Q97: The DOS driver on Windows 95 and 98 (MS-DOS mode, DOS 7 startup)
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Offer it unchecked using the files in the DOS package folder. Omit the option on Me.

(a) Offer it as an optional component of 95\SETUP.EXE and 98-me\SETUP.EXE, unticked, taking its files from the package's dos\ folder, never present on Me (recommended: it edits CONFIG.SYS, which USBWIN's INSTUSB /DOS also made opt-in; one copy of the DOS files; the Windows drivers do not need it).
(b) Ticked by default where CONFIG.SYS exists, with the same source.
(c) Not offered by the 9x Setups; the user runs dos\RDCHINST.EXE after booting real DOS.
Applies to: the 9x Setup component list, the 95 and 98-me install guides, and the unattended defaults.

QUESTION Q98: Program Manager registration on Windows 3.x
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Require Settings and removal items wherever Program Manager is available.

(a) Require Settings and removal items wherever Program Manager is available (recommended: preserves I8 and gives the user a clear removal route).
(b) Allow an exception for a specified release/mode where the worker cannot qualify; document the direct client and removal commands.
Applies to: Shipment of otherwise eligible Windows 3.x modes without qualified Program Manager registration.

QUESTION Q99: DOS and early Windows status glyph
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Use a text state word in DOS, including when returning there from Windows 1.x or 2.x.

(a) Accept the text state word without a changing glyph in the DOS status view, including the Windows 1.x/2.x recovery route (recommended: supports text-only adapters).
(b) Require a changing glyph in addition to the state word before enabling status on these routes.
Applies to: DOS and Windows 1.x/2.x status presentation.

QUESTION Q100: Should uninstall leave settings and calibration behind?
Audience: maintainers (user-facing or scope)
Decided by the maintainers: (a).

Keep both by default. Let users remove them with the Draft "Remove settings" checkbox or /PURGE.

(a) Keep settings and calibration. Offer the Draft "Remove settings" checkbox and /PURGE (recommended: preserves preferences and fits for reinstall).
(b) Remove them for exact restore.
Applies to: uninstall defaults, retention and purge instructions.

QUESTION Q101: Encoding the local NT Setup record
Audience: technical
Decided (standing instruction): (a), the recommended option.
(a) Use a versioned, length-checked binary journal with sequence numbers and integrity checks, and a separately published committed generation (recommended: keep exact typed data and distinguish a torn final write from a completed generation). Publish through two fixed header slots written in place, each with a sequence number and checksum. Flush each publication and select the newest valid slot without requiring a rename. Flush backups and intent before mutation. Qualify persistence and publication on each supported filesystem before admitting its adapter.
(b) Use two alternating complete record images with validated generations and select the latest complete image on recovery. Qualify the same persistence boundaries.
Blocks: on-disk record, recovery reader and interruption fixtures.

QUESTION Q102: Default action after interrupted NT apply
Audience: technical
Decided (standing instruction): (a), the recommended option.
(a) Recover to the pre-run state after interruption in Prepared, Applying or Recovering. Verify any actual effects of an executed restart boundary before applying inverses. A transaction that reached Awaiting restart as planned continues forward after successful post-boot verification, or reverses after failure or cancellation. When safe reversal is unresolved, keep the pending records and report the affected target (recommended: a repeat invocation does not continue a partly applied request on stale facts).
(b) Resume forward after revalidating all remaining prerequisites, original data and the displayed recovery plan. Use safe inverse recovery if the forward path no longer qualifies.
Blocks: retry dispatch, restart verification and failure results.

QUESTION Q103: NT handback verification when the caller is unattended
Audience: technical
Decided (standing instruction): (a), the recommended option.
(a) Accept qualified, version-specific readback when it establishes the required owner and input path. Where section 7.1 or 7.6 requires an actual input check, keep the record pending, return 4 on an unattended continuation and show the required timed confirmation. Retire old payloads after successful verification (recommended: avoids inferring usable input from Start values alone).
(b) Require interactive input confirmation after every ownership-changing restart, even where qualified readback establishes the required result.
Blocks: post-boot completion, unattended guide and retirement of old payloads.

## 16. What this amends and what remains outside

- Record 0001 section 15.7: I1 dispatch and discovery (Q80), I5 public OEM install/handback (Q81), I8 shell items (Q98), and I9/I11 as in section 12.
- Record 0006 section 6.4: enforce section 3.4's shareable export and approved Setup text gate. Section 14 answer 3 remains the common x86 RDCHCF32 client on x64; add the qualified floor report entry from 7.2.6.
- Record 0007 sections 10.3 to 10.5: replace ordinary raw snapshot/Quick save/CLI exports and tray action with section 3.4; use a separate explicit level-2 capture/export. Section 4 retains per-instance rollback with the section 7.1 interruption gate.
- Record 0009 section 5: use qualified shell-aware Startup and machine Run per Q86, add the Win32 9x RDCHMON.EXE build for 95, 98 and Me and release 1 status mode (record 0001 section 11.2; section 11.3 here). Keep the NT agent 32-bit on x64 and visibility independent of required logon functions.
- Record 0010 section 5 and slice 10: section 5.1 defines shared RDCHUNIN, Win16 worker and unified DOS dispatch (Q80); retain recorded restore rules (Q31/Q39) and the decided canonical INI path (record 0010 Q33(a)); apply Q98 to shell items. Win16 status follows section 11.3.
- Record 0002 section 9: modern NT serial uses the machine store and same-view readers and writers in 7.5. Section 15 gains early calibration storage and client routes. Sections 10 and 15 gain release 1 status and the first-use handoff in section 11. Sections 19 and 20 items 1 and 3 lift the early non-USB build wait as in section 14. Section 5.4's T3 gate remains. The pending 9x serial route requires its own VCOMM ownership record.
- Roadmap: 5.8, 5t.5, 5t.9a and 8.7 align with the Order of work and package gates; 5.2 and 8.19 to 8.22 follow section 14.

- Outside this record: the design of the USB game pad and touch pad packages (tasks 8.3 to 8.5); the joint rdc-usb-dos interface decision (section 10); the platform's own uninstaller checks (section 9); release catalogs produced and signed by the maintainers at the release cut; the code of every installer.
