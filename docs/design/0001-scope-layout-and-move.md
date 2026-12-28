# 0001: scope, layout, per-system structure, the move and the staged plan

Status: proposed for acceptance; decision 25 sets the first release at DOS through Windows 7; section 19 (pointing sticks) is an amendment whose questions are decided; the maintainers have decided every question of the earlier draft (section 17). This record changes no code. It plans the work.

Citations of the form `platform:path` are to rdc-platform-drivers after its `wt/platnext` branch has merged into its development branch (the move starts from that code, section 13). `usbwin:` is the read-only USBWIN 1.3 reference tree (rdc-usb-windows, `temp`). "Record 0004" is rdc-platform-drivers' `docs/design/0004-split-by-function.md`.

## 1. What this record decides

1. What rdc-winhid is for and what it leaves alone (section 2).
2. What moves from rdc-platform-drivers, what stays, and what the 9x and NT hosts link (sections 3 and 4).
3. The repository layout (section 5) and names (section 6).
4. How each system loads the input drivers once they leave `PLAT.VXD` and `PLATCORE.BIN` (section 7), and the input paths for keyboards, mice and pads, including I2C HID keyboards and mice (section 8).
5. The dependencies on rdc-platform-drivers (section 9).
6. Windows Precision Touchpad: how the engine reads Precision Touchpads on the older systems (section 10). Windows 8 and later are out of scope for the first release (decision 25).
7. The configuration client (sections 11 and 12).
8. How the code moves with its history (section 13) and what rdc-platform-drivers keeps (section 14).
9. Parity with USBWIN 1.3, row by row (section 15).
10. The staged plan with guest proof per system (section 16), and the questions for the maintainers (section 17).

## 2. Scope

Maintainers' decisions, as given:

- rdc-winhid takes the non-USB keyboard, mouse and touch pad support out of rdc-platform-drivers. The goal was support from DOS through Windows 10; the maintainers decided that the first release is DOS through Windows 7 (decision 25), and Windows 10 is a possible later extension if users ask. The systems: DOS, Windows 1.x to 3.x, 95, 98, ME, NT 3.1 to 4.0, 2000, XP, Vista and 7.
- USB HID stays where it is: the USB class drivers (rdc-usb-function-drivers) and the USB mouse and wheel pieces of rdc-usb-dos. Nothing moves out of them. This repository may later offer them its touch pad engine.
- It is self-contained: it ships its own drivers and installer per system, and has client software to configure the devices.
- The I2C bus controller, GPIO and the ACPI table reader stay in rdc-platform-drivers as shared board support; this repository depends on them.
- It supports I2C HID keyboards and mice as well as touch pads, on every system it targets.
- Its HID features are no fewer than USBWIN 1.3's (section 15).
- The client is comparable to a touch pad maker's control panel (section 11), designed from public feature lists and the USBWIN 1.3 reference only. No vendor binary, package, UI resource or text is used.
- The layout follows rdc-usb-windows (section 5).

Out of scope: USB HID (the rows of section 15 that are USB are listed so the maintainers can check rdc-usb-function-drivers and rdc-usb-dos separately); disks, audio, card readers; the I2C controller, GPIO and ACPI code.

## 3. What moves, what stays, what links it

Inventory of `platform:` after `wt/platnext` (paths on that branch), checked against `build.cmd`, `corent.c`, `hostopt.c`, `pnp.c`, `pnpin.c`, `platvxd.c`, `build.py` (`MODULE_FUNCTIONS`, `INPUT_SOURCES`) and `build_wdm.py`.

### 3.1 Moves

| Group | Paths | Notes |
|---|---|---|
| PS/2, DOS to ME | `src/input/ps2tp` (`ps2tp.c`, `ps2.c`, `kbc.c`, tests, QEMU models) | The 8042 side, Synaptics, ELAN and ALPS v2, the pointing stick, the PS/2 mouse. `ps2.c` is VxD-only (`PLAT.386`, `PLAT.VXD`): IRQ 12 and INT 15h C2h. In DOS the pad is in `platdos.c` |
| PS/2, NT | `src/input/ps2nt` (`ntps2.c`, `wdmps2.c`, `ps2pad.c`, tests, QEMU patches) | The NT 3.1 to 4.0 i8042 service; the 2000 and XP filter |
| SMBus pads | `src/smbus/smbtp`, `src/smbus/smbtpnt` | The Intel i801 and AMD hosts (`smbus.c`, `smbpci.h`) are used only by the pads and move with them. `PLATCORE.BIN` does not link `smbtp` (it builds with `-DNO_SMBUS`, and the build fails if `smbtp_` is in `core.map`); only `PLAT.386` and `PLAT.VXD` do |
| HID over I2C, the HID part | NT: `src/i2c/i2chidnt/i2chid.c` (already a pure client of `I2C_BUS` v1), with `src/host/nt/hidparse.c`, `hidin.c`, `ntinput.c`, `padif.c`, `wdm/wdmhidi.c`. 9x line: the client part of `src/i2c/i2chid/i2c.c`, with `hidmouse.c` | Section 9.3: the NT side is already split; the 9x file is not |
| Engines | `src/common/winusb9x/ptp.c`, `src/common/winusbnt/ptp.c`, `ptp.h`, `src/common/winusbnt/test/tptp.c` | Not shared with USB here; offered later |
| 9x pointer pieces | `src/host/9x/win/` (`winmouse.asm`, `winwheel.c`, `.rc`, `nefix.py`, the cursors), `inf/PLATMOU.INF` | `PLATMOU.DRV`, `PLATMO12.DRV`, `PLATWHL.EXE` |
| 9x host parts, input | `pnpin.c` (the PS/2 devnode; it was `pnpusb.c`); the input code inside `pnp.c` (`pnp_smbus_allowed`, `pnp_smbus_mouse` with `ps2_recover_smbus`, the PS/2 adopt and registry-file events, the SMBus I/O grant window); in `platvxd.c` the mouse delivery, `VKD_Force_Keys` and the PS/2 start and stop dispatch; in `platdos.c` the 8042 queue, the INT 15h C2h tracking, `plat_mouse`, `plat_mouse_abs`, `plat_key`, `plat_aux_*` and the wheel-to-keys code; the input switches of `hostopt.c`; the `PCI\CC_0C05` (SMBus controller) row of `inf/PLATDEV.INF` | Copied with history; the platform's copies are cut in the removal branch (section 14). `hostopt.c` and `pnp.c` are kept whole in the copy and reduced on each side |
| Files that hold both, forked | `src/host/9x/dos/` (`winstor.asm`, `dosent.asm`, `win30x.inc`, `platdos.c`); `src/host/9x/vxd/` (`vxdent.asm`, `platvxd.c`, `pnp.c`); `src/host/9x/core/` (`corent.c`, `hostopt.c`); `src/host/9x/setup/winsetup.c` with `mouseini.h`, `setupini.h`, `winfix.h`; `src/i2c/i2chid/i2c.c` | The maintainers accepted a recorded fork for each (7.3): the file is copied whole with its history, then reduced on each side. `src/host/9x/inc/ps2reg.h` (input) is not a fork: it moves whole. NT `i2chid.c` is a pure client and moves whole (the HID row above) |
| NT host parts, input | `img_ps2.c`, `img_smb.c`, `img_hidi.c`, `wdm/wdmps2.c`, `wdmsmb.c`, `platsmb.c`, `padif.c`, `ntservice.c` (it belongs only to `ps2` and `smb`, so it moves whole), the INFs `PLATPS2`, `PLATSMB`, `PLATHIDI`, `PLATHIDK`, `PLATHIMO`, `PLATSMOU` and their REG and INI files | Plus the shared framework (7.3) |
| Tests, models, records | the tests of the moved folders; QEMU models (`synpad.c`, `alpspad.c`, `alpspad_core.h`, `tp-ps2pad.patch`, the PS/2 keyboard-absent and mouse-BAT patches); `docs/using/plat-input.md`, `platps2-wdm.md`, `platsmb-wdm.md`, `plathidi-wdm.md`; `docs/testing/alps-v2-d800-check.md` and the input rows of the 9x and NT test records | Records are copied, not moved: the platform keeps its history |

### 3.2 Stays in rdc-platform-drivers

`win4g`, `pcirelocnt`; the I2C controller (`dwi2c.c`, `lpssids.h`, `dwi2cids.h`, `i2cctrl.c`), `gpio.c` and its tables, `acpi.c` (both lines), `aml.c`, `pci.c`, `pcibar.h`; the host core that loads modules, scans PCI and relocates (`corent.c`, `platdos.c`, `platvxd.c` reduced); `PLATI2C.*` images and INFs, `platrel.sys`; `platscan.c` and `platclaim.c` (they belong only to `i2c` in `build.py`, so winhid does not need them); `i2cif.c` with the published bus-interface header (it is the `\Device\PlatI2c` transport, used by `i2c` and `hidi`); the development image `platnt.sys` (`img_all.c`) which links every module and which section 14 reduces.

### 3.3 What links the input code today

- `PLATCORE.BIN` links `kbc`, `ps2tp`, `ptp`, `i2c`, `dwi2c`, `gpio`, `hidmouse`, `hostopt`, `corent` and `platdos` (no `smbtp`, no `ps2.c`). `PLAT.386` and `PLAT.VXD` add `smbtp` and `ps2`, and the VxD `pnp.c` and `pnpin.c`. All three link the Watcom library `clib3r.lib`.
- `core_poll` calls `smbtp_poll`, `ps2tp_tick` and `ptp_tick`. `ptp_tick` runs only when the I2C poll runs (`poll_i2c`), and `i2c_poll()` itself calls `ptp_tick()`: the engine tick shares the I2C serialisation (`i2c_busy`, `pointer_poll_busy`). After the split the engine and the controller poll are in different drivers; 7.4 says who serialises what.
- `hostopt.c` parses the options `/NOI2C /NOSMB /NOTP /NOPS2 /NOKBC` (input) and `/NORELOC /ALL4G /D /COM1 /S` (host and PCI). It is split: the input switches move, with the platform keeping `/NOKBC` through the DOS transition of 7.7. `/NOI2C` has two meanings today (no controller, or no HID client); the platform keeps `/NOI2C` as "no controller" (which also ends the HID client, which needs it) and winhid adds `/NOHIDI` for the client alone.
- `platdos.c` holds the 8042 injection queue, the INT 15h C2h tracking, `plat_mouse`, `plat_mouse_abs`, `plat_key`, `plat_aux_irq`, `plat_aux_poll` (the DOS PS/2 pad) and the wheel-to-keys code. `platvxd.c` holds the delivery to `PLATMOU.DRV`, `VKD_Force_Keys` and the PS/2 start and stop dispatch. `winstor.asm` and `dosent.asm` (the DOS loader, INT 2Fh, 1605h hand-over) serve the pointer port as much as the PCI move.
- On NT, `ntmain.c`, `ntos.c`, `platutil.c`, `wdm/wdmmain.c`, `wdmbus.c` and `wdmids.c` are the framework every image links; `ntservice.c` serves `ps2` and `smb` only; `img_*.c` choose the modules per image (`img_ps2.c`, `img_smb.c`, `img_hidi.c` for input; `img_i2c.c`, `img_rel.c` stay; `img_all.c` builds `platnt.sys` with everything). `INPUT_SOURCES` links `common/winusbnt/acpi.c` into the PS/2 image although nothing on the PS/2 side calls it: a commit here drops it, so "PS/2 needs nothing from the platform" is literally true.
- The 9x runtime a winhid VxD needs, linked with the input code (7.3 says which of these are shared, which move and which are forked): `winlib.c`, `core.h`, `winapi.h`, `usb.h`, `vxd.h`, `vxdent.asm`, `vxdsvc.inc`, `fixvxd.py`, `test/linkcheck.py`, `inc/platid.*`, `inc/ps2reg.h`, the DOS loader (`winstor.asm`, `dosent.asm`, `win30x.inc`), `setup/winsetup.c` with its headers, and PCI configuration access (the 9x `smbtp.c` reads PCI config; `pci.c` stays in the platform with the relocation, so the small accessors are referenced from the platform). 7.3 says where each goes: `ps2reg.h` moves, `platid.*` stays and winhid has its own `hidid.*`, and the loader, `vxdent.asm` and `winsetup.c` hold both and are recorded forks.

## 4. How the 9x host loses the input code

`PLAT.VXD`, `PLAT.386` and `PLATCORE.BIN` become the platform's small host (PCI scan and relocation, ACPI tables, the I2C controller and GPIO, the module table, and the bus interface of section 9). Everything on the lines of section 3.3 that is input leaves them: the polls, the pointer delivery, the 8042 queue, the PS/2 and SMBus devnodes, the input switches, `PLATMOU.DRV`. The pointer's way out of the machine is a function of rdc-winhid's host (section 7). Section 14 sets the two removal steps, including when the DOS injection queue leaves; the condition on what the reduced platform host must no longer contain is 7.7.

## 5. Repository layout

It follows rdc-usb-windows: `src/`, `tests/`, `scripts/`, `releases/`, `docs/` with design records, architecture, roadmap, user guides, issues, test records and provenance, `AGENTS.md`, `README.md`, `NOTICE.md`, and a check-script set. `AGENTS.md` has the table. In short:

| Path | Holds |
|---|---|
| `src/include` | The shared headers: the setting keys and defaults (one table, used by drivers and clients), the control interface (section 12.4), the contact interface of the engine |
| `src/engine` | The engines |
| `src/ps2`, `src/smbus`, `src/i2chid` | One function each, with `dos9x/` and `nt/` |
| `src/dos`, `src/vxd`, `src/nt` | The hosts per system line |
| `src/client/dos`, `src/client/win9x`, `src/client/winnt` | The three builds of the configuration client (section 11.2) |
| `src/installer` | The DOS and 9x installer; the NT INF set lives in `src/nt` |
| `tests`, `scripts`, `releases`, `docs` | As above |

The rename into this layout is done at the move (decision 12): the history rewrite renames the paths in the same pass (`git filter-repo --path-rename`), so every commit already shows the final paths. The table of old and new paths and the commit map are kept in `docs/provenance/` as provenance. There is no separate rename stage. The moved build scripts name the old paths until a build-adaptation commit at the tip follows the merge (13.2); commits before the move do not build.

## 6. Names

Binaries that ship are renamed from `PLAT*` to a winhid name when they leave the platform host, because both packages can sit on one machine (the I2C controller from the platform, the pads from here). New shipped names carry the `rdc` prefix (maintainers' standing rule); the names are decided and listed in section 12.6. Records about code that has not moved yet say "the PS/2 image", "the SMBus image" and so on, and the `PLAT*` names continue to mean what they mean in rdc-platform-drivers.

Windows shows provider `Retro Driver Consortium` and the suffix ` (RDC)` in Device Manager names, as in rdc-usb-windows.

## 7. The per-system driver structure

Principle: each function is a driver of its own on each line (record 0004), each system line has a host that loads them, and the host does what the platform host did for the input functions only. Input reaches the system by the path the system already has for keyboards and pointers.

### 7.1 Windows NT 3.1 to 4.0

Already split (record 0004, section 3): `platps2.sys`, `platsmb.sys`, `plathidi.sys`, each built from the shared framework plus its function's modules (`img_*.c`), each a system-start service in group `Pointer Port`, before `kbdclass` and `mouclass` connect.

- PS/2: the driver takes the i8042 in place of a disabled `i8042prt` (`ntps2.c`) and serves keyboard and pointer ports (`\Device\KeyboardPortN`, `\Device\PointerPortN` through `ntinput.c`). That is the route for NT 3.x and 4.0: there is no filter point on those systems, as `i8042prt` is monolithic.
- SMBus pads: the driver finds the Intel and AMD hosts and the pads, and serves a pointer port.
- I2C HID: `plathidi.sys` binds to the platform's I2C controller image through the bus interface (section 9) and serves keyboard and pointer ports. This is the route the NT 3.1 to 4.0 keyboard needs, and it needs more than one port at once: the installer sets `ConnectMultiplePorts` for `kbdclass` and `mouclass` (an archived registry reference, not re-read here, gives it a default of 0, and says NT 3.1 reads only one keyboard input stream, so on NT 3.1 a second keyboard port is read in a guest and, if unsupported, documented as a limit). Proof: the PS/2 and I2C ports active together, keyboard and pointer, on NT 3.51 and 4.0.
- The wheel on NT 3.x has no `WM_MOUSEWHEEL`; back and forward buttons and autoscroll need a user-mode helper (section 15, rows B1 to B4): `rdchmon`, started at logon.

Stand-alone at run time: the framework files are referenced from the pinned platform checkout at build time (section 7.3), so installing the PS/2 or SMBus image needs nothing from rdc-platform-drivers; only I2C HID needs the platform's I2C controller image.

### 7.2 Windows 2000, XP, XP x64 (and Vista, 7)

- PS/2: an upper filter of the `i8042prt` mouse (`wdmps2.c`). Pads get their native protocols and the engine; any other mouse stays `i8042prt`'s. The keyboard stays `i8042prt`'s: the filter does not own it (USBWIN 1.3 disabled `i8042prt` and drove both, `usbwin:MANUAL-NT.md`; the split design does not, and the keyboard rows of section 15 say what that costs).
- SMBus pads: function driver of the SMBus function (`PCI\CC_0C05`) with a `Mouse` child for `mouclass`.
- I2C HID: Stage 2 ships the moved function driver of the `PLATI2C\HID` children with its private `Keyboard` and `Mouse` children for `kbdclass` and `mouclass` (`wdmhidi.c`); Stage 4 replaces it on 2000 to 7 (Vista included) with the HID class minidriver `RDCHIDC.SYS` of 8.3 (decision 5).
- 7: the same WDM images where Windows 7 has no driver for the device (it has no in-box `hidi2c`); x64 images are test-signed in a guest; release signing is a maintainer's.
- Windows 8, 8.1 and 10 are out of scope for the first release (decision 25).

### 7.3 Shared host files: referenced from the platform, not copied

Decided (maintainers, question 3): the framework files both repositories use unchanged stay in rdc-platform-drivers and rdc-winhid references them from there. There is no copy in each repository and no comparison script.

**How.** The way rdc-usb-windows pins rdc-usb-core: `src/platform.commit` holds the platform commit; the build takes `-PlatformDir <checkout>`; `scripts/check-platform-pin.ps1` fails the build when the checkout is not at the pinned commit or a referenced file is missing or differs from the pin, or an untracked or ignored file is present under a referenced file's directory. The recorded interface is `src/include/platform-files.txt`: the path of each referenced file, and the contracts that cross the line (the published bus-interface header with its size and version constants, the package header below, the settings keys the platform's host reads). A change to a shared file is made in the platform; winhid then bumps the pin in a commit of its own, with its tests run. The shipped images need nothing from the platform at run time except for the I2C HID function (section 9); only the build needs the checkout, and `docs/build-and-test.md` says where to put it.

**Which files.**
- NT: `ntos.c`, `ntmain.c`, `platutil.c`, `wdm/wdmmain.c`, `wdmbus.c`, `wdmids.c` and their headers; `i2cif.c` with the published interface header.
- 9x and DOS: `winlib.c`, `core.h`, `winapi.h`, `usb.h`, `vxd.h`, `vxdsvc.inc`, `fixvxd.py`, `test/linkcheck.py`, the small PCI configuration accessors the SMBus pad uses (not the relocation), and the Watcom library routines (`clib3r.lib`) the 9x build links.
- Not shared, because they hold both input and platform code: `platvxd.c`, `corent.c`, `platdos.c`, `pnp.c`, `hostopt.c`, `i2c.c`, and also `setup/winsetup.c` (it installs `PLATMOU.DRV` and `WINWHEEL` as well as the platform's files), `vxdent.asm` (the VxD descriptor block and control dispatch with the input thunks `_thk_keyretry` and the INT 15h and hardware-interrupt thunks) and the DOS loader (`winstor.asm`, `dosent.asm`, `win30x.inc`: the PCI move and the 1605h hand-over together with the 8042 injection queue, the INT 15h C2h tracking, the IRQ 12 hook, the mailbox and the pad parking). Each moves with its history (section 13) as a recorded fork, reduced on each side. Also moved: `inc/ps2reg.h` (input). Not copied: `inc/platid.*` stays with the platform, and winhid writes its own `hidid.*`. `ntservice.c` serves only `ps2` and `smb` and moves whole. `platscan.c` and `platclaim.c` serve only `i2c` and stay.

**Package header.** The shared C files and headers that mention a name, device id or banner take it from a package header chosen at build: the platform keeps `inc/platid.*` and winhid supplies its own `hidid.*` (a `PKG_HID` define), found first on the include path. That is a Stage 0 prerequisite in the platform.

**Recorded forks (decided by the maintainers).** The DOS loader and `vxdent.asm` cannot be built from one source for two packages without keeping winhid's input code behind a `PKG_HID` conditional in the platform's source, which 7.7 and section 14 forbid. So each is a recorded fork: a copy with history, reduced on each side (the platform's keeps the PCI move, the hand-over, ACPI and the I2C controller, with the DOS injection path retained until Step B as in 7.7; winhid's keeps the 8042 queue, IRQ 12, the mailbox and the pointer and pad code). The same applies to every other file listed above as holding both: the maintainers accepted a recorded fork for each of them (the DOS loader, `vxdent.asm`, `winsetup.c`, `platvxd.c`, `corent.c`, `platdos.c`, `pnp.c`, `hostopt.c`, `i2c.c`). `usbinput.h` is a recorded fork whose two copies must stay byte-identical after LF normalisation until the platform's input code is removed.

Risk: a platform change can break winhid's build at a pin bump; the bump commit runs winhid's tests, so it is caught there, not at a release.

### 7.4 Windows 95, 98, ME and Windows 3.x enhanced mode

Today one VxD (`PLAT.VXD`; `PLAT.386` on 3.x) carries all modules. After the move rdc-winhid has its own VxD set:

- **A winhid VxD** (static `device=` on 3.x, the DevLoader of its devnodes on 95/98/ME) with **its own device id**. The renamed mouse driver finds its VxD's protected-mode API by id, and a VxD with an undefined id cannot be found that way. The platform's `PLAT.VXD` (id 6D41h) exports no services today (service table 0); to export the 9x bus interface of section 9 it gets a service table and an `Init_Order` before winhid's. Both are Stage 0 and Stage 3 tasks.
- The VxD holds the pointer port (the source table per pointer device of record 0004 section 5.1), `plat_mouse`, `plat_mouse_abs`, `plat_key` (`VKD_Force_Keys`), the callback into the mouse driver, the INT 2Fh API, and one module per function: PS/2 (`ps2.c` on IRQ 12 through VPICD), SMBus pads (3.x enhanced and 9x only, as USBWIN 1.3), I2C HID (the client, over the platform's bus services).
- **Pointer path.** The path of record 0001 of the platform stays: `PLATMOU.DRV` (renamed) replaces `MOUSE.DRV` and receives the VxD's callback; not a VMOUSE minidriver. Reasons were recorded there: one path for 3.x and 9x, the wheel and buttons 4 and 5 and absolute positions, the path the touch pad code was tested on. The `mouse.drv` slot is shared with rdc-usb-dos's mouse driver: rule in 7.7.
- **PS/2 mouse devnode** (DevLoader of the winhid VxD) takes the IRQ with `VPICD_Virtualize_IRQ`, as `ps2.c` does, with the take-over and restore of Windows' own values the platform's `pnp.c` does (`USBWINPS.REG`-style file, restored on uninstall).
- **Keyboard.** The PS/2 keyboard stays with the BIOS and VKD; the winhid VxD does not drive it. On Windows 95, keys from I2C HID keyboards go in through `VKD_Force_Keys` as set 1 scan codes (8.2); on 98 first edition, 98 SE and ME the system's HID class serves them through the minidriver of 8.3.
- **Across the two VxDs.** The winhid I2C HID client polls from its own timer and reaches the controller through the platform's bus services. The platform serialises per controller and returns not-ready while the controller is stopping, starting or suspended; this replaces `i2c_busy`. The engine tick (`ptp_tick`) is winhid's: the platform's reduced `i2c_poll` no longer calls it, and the engine takes its own lock around its state.

### 7.5 DOS, Windows 1.x to 3.x real and standard mode

The winhid DOS side needs a loader: the device driver, the 32-bit image loader (XMS or VCPI), the INT 08h and 28h poll, the INT 2Fh API, the 1605h and 1606h hand-over, the 8042 injection queue, the mailbox, and IRQ 12 for the pad. Decided (question 2); the options were:

- **A (decided) for PS/2 and SMBus:** rdc-winhid carries its own loader, a recorded fork of the platform's loader sources (7.3, decided) reduced to the pointer and pad code, built as its own driver (`RDCHDRV.SYS` and `RDCHCORE.BIN`) with its own multiplex id and modules for PS/2 and, in 3.x enhanced mode, SMBus. The two loaders coexist with `/NOKBC` on the platform's line, so winhid owns DOS pointer delivery (7.7). This keeps a PS/2-only user independent of rdc-platform-drivers.
- **B:** the platform's loader stays the only loader and loads winhid's `.MOD` modules. Smaller, but a PS/2-only user needs the platform's driver, against the self-contained rule.
- **C:** one combined image. Contradicts the separation.

**DOS I2C HID needs another route.** Each loader enters its own 32-bit core through its own mode switch, with its own descriptor tables and page directory (VCPI or raw mode). A far pointer to a table in the other loader's core cannot be called from this one, and every transfer would be a protected to real mode round trip through INT 2Fh into code that may already be inside its own INT 08h poll. So the DOS I2C HID function does not use option A's cross-loader call. Two ways; A-prime is decided and A-double-prime is the fallback if the spike fails:

- **A-prime:** the DOS I2C HID client is a `.MOD` hosted by the platform's core, and uses the controller code in the same core directly. The module ships in this repository and needs the platform's loader, which it needs anyway.
- **A-double-prime:** a request queue in conventional or upper memory: the winhid side queues transfers and the platform core services the queue from its own poll, with a completion flag.

**The output path of A-prime.** The module's reports (`plat_mouse`, `plat_mouse_abs` and, from Stage 4, `plat_key`) must reach winhid's pointer port, 8042 queue and mailbox, which live in winhid's core. With winhid installed, `/NOKBC` disables the platform's own DOS injection path (7.7). The path is a one-way event ring in conventional or upper memory: the platform-hosted module writes events (kind, source id, deltas or key bytes) and winhid's core drains it at its own INT 08h and 28h poll; no completions, no re-entry. From Step A the platform's in-tree DOS I2C client writes the same ring under `/NOKBC`, with its own source id, until the module replaces it at Step B. The ring's layout (a header with size, version, head and tail, then fixed-size entries) is part of the 9.3 interface and is agreed with the bus interface. A-prime also needs a `.MOD` module loader in the platform's DOS core, which `PLATCORE.BIN` lacks today (record 0004 section 4.1 designs it, nothing implements it): a Stage 0 platform prerequisite.

Decided: A-prime. The spike before Stage 3 must cover this explicitly: load both drivers on DOS and Windows 3.1, run the PS/2 pad on winhid's loader and an I2C pad through the platform-hosted module together, measure upper memory, and exercise the hand-over to Windows with both present. This does not affect 3.x enhanced mode and 95/98/ME, where flat ring-0 service calls between VxDs are fine.

- **Windows 1.x and 2.x:** `PLATMO12.DRV` (renamed) reads the mailbox, as now. No Control Panel exists; the DOS utility is the client.
- **DOS mouse service.** The platform has no INT 33h service of its own (a DOS mouse driver is expected to open the BIOS PS/2 device; the `wheel_ctl` field in `winapi.h` is not set by anything). USBWIN 1.3 provides an INT 33h service with the wheel API: parity row B9 (planned, Stage 3).
- **Keyboard in DOS.** Section 8.2.

### 7.6 Windows 8 and later (out of scope)

Out of scope for the first release (decision 25); Windows 10 is a possible later extension if users ask. Nothing in this record is built for them, and the installer does not offer the drivers there.

### 7.7 Coexistence with the platform's input code, and version skew

The split puts two drivers where one core owned the aux port. These conditions hold, and winhid enforces them.

1. **What the reduced platform host no longer contains (from Step A).** None of `ps2.c`, `kbc.c`, the INT 15h C2h hook (`vxd_int15`), the `kbc_kbd_sink` to VKD, the PS/2 devnode loader (the `*PNP0F..` and `SYN`, `ETD`, `LEN0`, `DLL`, `HPQ` ids of `pnpin.c`), the SMBus devnode (`PCI\CC_0C05`), `PLAT.VXD`'s own `PLATMOU.DRV` delivery, and in DOS none of the pad, IRQ 12 queue or pad parking code. From Step A `PLAT.VXD` keeps `plat_mouse` and `plat_mouse_abs` as RDCHID adapters, and its protected-mode functions 1-4 return FFFFh with carry set. The 3.x enhanced callback and DOS ring follow section 14. The reduced DOS loader never calls the `FN_SHUTDOWN` pad-to-mouse-mode path. Only winhid's loader answers 1605h for the pad. Until Step B the platform's 8042 injection queue, INT 15h C2h tracking and mailbox remain only for systems without winhid, and `/NOKBC` turns them off.
2. **Version skew is the real hazard.** `ps2.c` virtualizes IRQ 12 as shareable (the 3.x VKD keeps a handler there), so VPICD does not stop an unreduced `PLAT.VXD` and the winhid VxD from both owning the aux port, both hooking INT 15h and both reading port 60h. The same holds on NT: old PS/2 or SMBus services next to new ones, or two `i8042prt` mouse upper filters.
   - 9x: Setup compares the file version of `PLAT.VXD` on disk with 0.2.0.0 (`first_reduced` in record 0007, section 4). On a full install over an older build, Setup saves the old values and sets `/NOPS2 /NOSMB /NOTP /NOKBC` if the I2C refusal rule in record 0007 allows the install. From Step A that refusal and those switch edits do not apply. Record 0007, sections 2 and 6, defines the interim I2C pointer route between Steps A and B (section 14).
   - DOS: the installer sets `/NOPS2 /NOSMB /NOTP /NOKBC` on the platform's line only if the build has the disable switches and reports the checked Step A version or later. The installer saves the old values for rollback. Step A is the first build whose in-tree DOS I2C pointer writes to the event ring of 7.5 under `/NOKBC`, with no platform 8042 or aux I/O. Winhid's DOS core drains that ring. For an older marked build, the same gate blocks winhid from taking IRQ 12, the 8042 aux port or the INT 15h C2h answers. The installer leaves the platform switches alone and reports that the platform build is too old for PS/2 aux takeover. Winhid can run without PS/2 aux ownership, with I2C and other devices unaffected by the gate, or the installer stops. Without the marker the installer leaves the switches alone, refuses and says why. The uninstaller restores the saved switches and, until Step B, the platform's DOS injection path.
   - NT: the installer refuses while the development image `platnt` is installed (that one image carries the input modules and the I2C controller together). For the separate old services (`platps2`, `platsmb`) it does not refuse: it disables them with their Start values saved, which the uninstaller restores (rollback), and removes the old `i8042prt` filter entry; the driver refuses to start when another upper filter on the same mouse is a PS/2 pad driver of this family.
3. **The pointer driver is shared with rdc-usb-dos (decision 18).** One pointer driver per machine and one INT 33h owner, rdc-usb-dos, which owns the pointer-source contract. The facts, read in rdc-usb-dos's records: `RDCUMOUS.DRV` (`src/mouse/rdcumous.asm`, its `docs/design/0006-win3-mouse-driver.md`, built from WINUSB 1.2's `winmouse.asm`) is the Windows 3.x real and standard mode mouse driver; it reads a mailbox through its DOS driver's INT 2Fh interface and leaves the PS/2 path out ("Not USB"). The INT 33h provider is inside its DOS driver `RDCUDOS.SYS` (`src/dos/rdcudos.asm`, its record 0002), and the driver also answers the BIOS pointing-device calls and reads a PS/2 mouse through the BIOS into its mailbox. In 3.x enhanced mode and on 9x rdc-usb-dos keeps Windows' own mouse driver until its Phase 7. So the partner differs by mode: in real and standard mode winhid's pad path plugs into `RDCUMOUS.DRV` as a pointer source through the contract and winhid installs no second pointer driver; in enhanced mode and on 9x, where rdc-usb-dos has no `mouse.drv` yet, winhid's own driver (`RDCMOU.DRV`) serves until rdc-usb-dos Phase 7. Windows 1.x and 2.x are a case of their own: with rdc-usb-dos present they reach the pointer through its INT 33h (its D14: no Windows file changed), so winhid installs `RDCMO12.DRV` only when rdc-usb-dos is absent. What the contract adds for winhid is a registration call and a mailbox source id, designed with rdc-usb-dos's maintainers in a record there before Stage 3. Until the contract exists, winhid's installer refuses to replace a `mouse.drv` it did not install and says so.
4. **Polling across VxDs** is as in 7.4: platform-side serialisation per controller with not-ready answers.
5. **Both DOS drivers loaded (main's design decision under decision 18, not a separate maintainer decision).** The same skew hazard as condition 2 holds with rdc-usb-dos's DOS driver, so the roles are fixed. Subject to the platform version gate in rule 2, winhid owns the PS/2 aux hardware: IRQ 12, the 8042 aux port and the INT 15h C2h answers. With `/NOKBC` on its line, the platform does no 8042 or aux I/O and sends its in-tree DOS I2C pointer through the ring from Step A to Step B (rules 1 and 2). rdc-usb-dos owns INT 33h and takes winhid's pointer output, including events from the ring, through the contract, with its own BIOS PS/2 path switched off. That switch-off, and rdc-usb-dos's detection of winhid, are changes on rdc-usb-dos's side and belong to the contract record there (rule 3). winhid's installer and loader detect rdc-usb-dos's DOS driver by its INT 2Fh signature (not by the `RDCUMOUS` file, which is the Windows mouse driver); if it is present, winhid loads no INT 33h service of its own (B9) and registers its pointer source; if it is absent, winhid provides its own. A DOS proof with both loaded is in Stage 3 and in Step A of section 14.

## 8. Input paths

### 8.1 What exists

- PS/2 mouse: wheel (IntelliMouse and Explorer protocols), five buttons; slow resets waited for (NT).
- Pads: Synaptics, ELAN and ALPS v2 in absolute modes with gestures; the pointing stick on a shared port through the engine's relative path; the 9x and DOS pad on IRQ 12; PS/2 to SMBus hand-over.
- SMBus pads: Synaptics RMI4 and ELAN.
- I2C HID, the engine path: pads (`ptp_is_touchpad` recognises the Digitizer page, Touch Pad usage; the engine reads the Input Mode feature, contact identifiers, tip, confidence, X, Y and the pad's units, hybrid and parallel reports and the scan time). Other HID pointers (mouse, tablet, touch screen, pen) go through the descriptor walk of `hidmouse.c` on the 9x line and `hidin.c` on NT, with touch hold as a right click on NT (`TouchHoldTime`).
- I2C HID keyboards: NT only. `hidin.c` reads the boot-layout report (modifiers, six keys), maps usages to set 1 scan codes (`MapUsage`), repeats keys itself, drives the lock LEDs (`LedFn`) and typematic settings, and hands events to the keyboard port (`NtInputPortKbd`; `wdmhidi.c` for the `Keyboard` child). The 9x and DOS line has no keyboard path from I2C HID: `hidmouse.c` is a pointer walk only, `plat_key` has no caller from `i2c.c`.

### 8.2 I2C HID keyboards and mice, per system

The keyboard has to reach the system's own keyboard path; the mouse the pointer path.

| System | Keyboard route | Mouse route |
|---|---|---|
| DOS | A report parser in the I2C HID module (new: `hidkbd.c`, written like `hidmouse.c`: descriptor walk, with the boot layout as the fallback) produces set 1 make and break codes. They go to the BIOS by the existing `plat_key`: the 8042 command D2h, which puts the code in the output buffer and raises IRQ 1, so INT 9 and every keyboard TSR see a real key. Probe at load that an 8042 (or an EC that emulates one) answers. Without one: fill the BIOS keyboard buffer directly (0040h:001Ah and 001Ch, the shift flags at 0040h:0017h and 0018h) from a translation table chosen by the layout setting, and chain INT 16h for extended reads | `plat_mouse` to the 8042 aux injection when a DOS mouse driver has the BIOS device, or winhid's own INT 33h service (planned, B9) |
| Windows 1.x, 2.x | As DOS (the BIOS path is what these systems read) | The mailbox to `PLATMO12.DRV` (existing) |
| Windows 3.x real, standard | As DOS: INT 9 and the BIOS buffer are what `KEYBOARD.DRV` reads | The mailbox to `PLATMOU.DRV` |
| Windows 3.x enhanced | `VKD_Force_Keys` from the VxD (existing call), set 1 codes | The VxD's callback into `PLATMOU.DRV` |
| 95, 98 first edition, 98 SE, ME | `VKD_Force_Keys` from the winhid VxD, software repeat, the lock lights from the focus VM (8.3, "Keyboards on 95, 98 and Me") | 95: callback into `PLATMOU.DRV`; 98 and Me: the HID class through the minidriver of 8.3 |
| NT 3.1 to 4.0 | A private keyboard port served to `kbdclass` (existing: `ntinput.c`) | A private pointer port to `mouclass` (existing) |
| 2000, XP | The HID class through the minidriver of 8.3 (Stage 4); Stage 2 ships the moved `Keyboard` child bound to `kbdclass` (`wdmhidi.c`) | The same, through `mouhid`; Stage 2 the moved `Mouse` child |
| 7 | As 2000 and XP (Windows 7 has no in-box `hidi2c`); guest proof needed | As 2000 and XP |
| 8 and later | Out of scope for the first release (decision 25) | Same |

Pause (the E1 sequence) and PrintScreen (E0 2A E0 37) are produced as USBWIN 1.3's keyboards produce them. Keys that are not scan codes: consumer and system control usages are mapped in the first release (decision 9) on the direct routes (95, NT 3.x and 4.0, DOS, 3.x), wherever the system has a matching key: the extended set 1 codes for volume up and down, mute, play and pause, next and previous track, stop, power, sleep and wake (taken from the public scan code tables, checked in Stage 4). Brightness has no set 1 code and is not mapped on the direct routes. On the HID class routes Windows recognises the usages it supports, which differ by system (for example HID brightness usages are documented from Windows 8 on mobile systems); the first-release guarantee is therefore the keys listed above where the system has a matching key, and the expected keys per tested system are written in the Stage 4 test record. The 102nd key (usage 0x64) and the international keys are in `MapUsage`'s table; the layout itself is the system's (Windows maps a scan code to a key by its own layout).

Hardware has no typematic here: an I2C HID keyboard gives a report when the key set changes and the driver repeats. NT's `hidin.c` already repeats from the delay and rate that `kbdclass` sets (`HidSetTypematic`). On DOS, 3.x and 9x the module repeats from the configuration (keys `KeyboardRepeatDelay`, `KeyboardRepeatRate`, section 12), applying until the key set changes. Lock LEDs: NT drives them (`LedFn`). On 9x and DOS a lock state change must reach the I2C keyboard's output report; the module polls the BIOS shift state (DOS and 3.x) or, on 95, 98 and Me, the lock flags (40:17) of the keyboard focus VM at each poll.

Several keyboards: lock state and modifiers are shared across the PS/2 keyboard and I2C keyboards (as USBWIN 1.3 did across USB keyboards): a modifier held on one is not released by another's release.

HID over I2C has no boot protocol; "boot and report protocol keyboards" in the requirement means: parse the report descriptor, and fall back to the boot layout (eight bytes) when the descriptor is unusable. Report IDs and key bitmaps are handled by the parser; `hidin.c` is checked for both in Stage 2 (a test with a bitmap keyboard descriptor).

### 8.3 I2C HID on the system's own HID class (decided)

Decided (maintainers, question 5): on 98 first edition, 98 SE, Me, 2000, XP, Vista and 7, I2C keyboards, mice and touch pads use the system's own HID class, through a HID minidriver (a transport) that registers with `hidclass.sys`; on 95, NT 3.1 to 4.0, DOS and Windows 3.x, where no usable HID class exists for a non-USB device, the direct routes of 8.2 are used.

**Keyboards on 95, 98 and Me** (maintainers: one route for all three, replacing the minidriver for keyboards on 98 and Me). `RDCHID.VXD` already owns the I2C HID client there and already reaches VKD for the keys read from the PS/2 port and of the touch host, so a keyboard collection is served by the unit DOS will use (`hidkeyboard.c`): set 1 codes through `VKD_Force_Keys` to the keyboard focus VM (Windows applications and DOS boxes), and the lights written to the device's LED output report from the focus VM's lock flags. The PS/2 keyboard's port is neither read nor written by this path. Held keys are released when the device is stopped, suspended, removed or shut down, when it completes a RESET, and after three reads in a row that fail or are no report. Reasons: the 98 and Me HID class and `NTKERN` devnodes for ACPI devices are unread and unbuilt (open items 1 and 2 below), 95 needs the VKD route anyway, and one route is one thing to prove. What is lost against the class: Windows' own repeat delay and rate and its Keyboard panel do not reach the device (the driver repeats at 500 ms and 30 a second until `KeyboardRepeatDelay` and `KeyboardRepeatRate` are read); consumer and system keys are only those of the direct routes' table (none yet on 9x); the device has no Keyboard node of its own in Device Manager. The layout is Windows' as before. Mice on 98 and Me stay as decided above.

**What it is.** One WDM HID minidriver per line, named `RDCHIDC.SYS` (approved name; `RDCHIDI.SYS` stays the renamed `plathidi.sys`, the NT 3.x and 4.0 private-port image and the Stage 2 WDM driver; one source built for the 2000-to-7 stack and for the 98 and Me stack): the platform's controller creates a child devnode per HID device it finds in ACPI (`PLATI2C\HID` on 2000 to 7 (Vista included); devnodes made through the configuration manager by the platform's VxD on 98 and Me); the minidriver registers with the class, fetches the device's report descriptor, input reports and feature reports through the bus interface of section 9, and Windows' own `kbdhid` and `mouhid` (or the HID collections of other devices) sit above it. Layout, repeat, LEDs and the Keyboard and Mouse control panels are then Windows'; consumer and system keys reach Windows as HID usages, so Windows' own mapping applies (8.2).

**Pads and touch screens.** The minidriver hides the pad's real descriptor from the class: it runs the engine on the contacts and presents a synthetic mouse (or absolute pointer) collection with the engine's reports, so `mouhid` serves it and the configuration client's settings apply. A Precision Touchpad on 7 is served this way.

**Version boundary.** `RDCHIDC.SYS` serves 98 first edition through Windows 7, Vista included. Windows 8 and later are out of scope for the first release (decision 25). Decision 5, the installer's scope, the test matrix and the README all say this.

**Open design items for the minidriver (each with its stage).** (1) Stage 0 and 4: how the platform's VxD enumerates a devnode that `NTKERN.VXD` loads on 98 and Me (the WDM minidriver is loaded by NTKERN; the 98 `KBDHID` and `MOUHID` are VxDs, per Microsoft's Windows 98 file inventory, not re-read). (2) Stage 4: how the in-box HID mouse path on 98 and Me coexists with the replacement `mouse.drv` of the PS/2 and SMBus path; candidate: leave `mouse.drv` to the system when only I2C devices are served. (3) Stage 4: the touch screen and pen output contract. `mouclass` is a mouse and touch pad driver and Windows has a separate path for touch screens (public HID documentation, not re-read), so which collections and events survive the switch for P15 and P21 (absolute touch, pen buttons, the TOUCHWIN hook) is decided in a design item before the minidriver is built; until then those rows hold in the Stage 2 images and the direct routes, and Stage 4's proof adds a touch screen and pen model. (4) The minidriver's settings and control path: 12.2 and 12.4.

**Names after Stage 4.** The minidriver's device is shown as `HID over I2C Device (RDC)` (its INF `RDCHIDC.INF`). On 2000 to 7 (Vista included) the keyboard and mouse devices are then Windows' (`kbdhid` and `mouhid`, named by `input.inf`), so `HID over I2C Keyboard (RDC)`, `HID over I2C Mouse (RDC)`, `RDCHIDK.INF` and `RDCHIDM.INF` are used only by the Stage 2 images and are retired when the minidriver replaces the children; `RDCHIDI.INF`, the Stage 2 WDM function driver's INF for the `PLATI2C\HID` children, is retired on 2000 to 7 (Vista included) too (replaced by `RDCHIDC.INF`), and `RDCHIDI.SYS` remains only as the NT 3.x and 4.0 image, installed by the REG and INI files with no INF; on 98 and Me they are never used; NT 3.x and 4.0 keep the private ports, which have no Device Manager names.

**Replaces.** On 2000, XP, Vista and 7 it replaces the private keyboard and pointer children (`wdmhidi.c`: `PLATHIDI\Keyboard`, `PLATHIDI\Mouse`) that Stage 2 moves and ships first, so the moved code has its proof before it is replaced. NT 3.x and 4.0 keep the private ports (`ntinput.c`).

**Costs and risks.** A minidriver on the 98 and Me WDM stack, whose HID class is built for USB, is documented but not read here; whether 98 first edition's class takes the same minidriver as SE is to be read in a guest. A VxD that creates devnodes for ACPI-described devices on 98 and Me is new. The engine is now inside the minidriver (one engine, two hosts to keep: the minidriver and the direct-route cores). Two builds of the minidriver share one source.

**Proof (Stage 4).** A keyboard typing, repeating, with LEDs and shifted keys, and a pad moving the pointer through `mouhid`, on 98 first edition, 98 SE, Me, 2000, XP and 7.

## 9. Dependencies on rdc-platform-drivers

### 9.1 What is needed

| Needed by | From the platform | Why |
|---|---|---|
| I2C HID (all systems) | The I2C bus interface: the device inventory (ACPI id, I2C address, descriptor register, interrupt line), open a target, write, read, write then read, evaluate a device's `_STA`, `_CRS`, `_DSM`, `_PS0`, `_PS3`, `_INI`, its GPIO interrupt and reset lines | The controller, the AML interpreter and GPIO are the platform's (record 0004, sections 5.2 and 5.4) |
| SMBus pads, NT 3.1 to 4.0 only | An id whitelist query (the platform's ACPI table reader), or a manual setting | Only the NT `smbtpnt/smbtp.c` uses ACPI (`AcpiInit`, `AcpiTable`, `AcpiForcePad`, `AcpiWhitelisted`), to decide which pads leave PS/2. See 9.5 |
| Both | The PCI scan result for functions the platform has claimed, so two drivers do not take one function | Record 0004, section 5.5 |

PS/2 needs nothing from the platform (once the unused `acpi.c` link is dropped, 3.3). The 9x SMBus pad needs no ACPI: its gate is the PnP I/O grant (`plat_smbus_allowed`).

### 9.2 The interface, per system

| System | State | How a client gets it |
|---|---|---|
| NT 3.1 to 4.0 | Exists. `I2C_BUS` version 1 (`Inventory`, `Open` returning `I2C_TARGET_INFO`, `Evaluate`, `Gpio`) | `\Device\PlatI2c` with `IoGetDeviceObjectPointer` through `i2cif.c` (`NtI2cOpen`); `i2chid.c` is already a pure client (`I2cHidStart(const I2C_BUS *)`) |
| 2000, XP, 7 | Exists | `IRP_MN_QUERY_INTERFACE` with `PlatI2cInterfaceId` on the child device (`wdmi2c.c`) |
| 95, 98, ME, 3.x enhanced | New: to be designed (9.3) | A service table of the platform VxD (7.4); the controller VxD does not unload while a reference is held. The client is the winhid VxD on 95 and 3.x enhanced, and on 98 and Me the WDM minidriver of 8.3, a ring-0 WDM driver calling the platform VxD's services |
| DOS, 3.x real and standard | New: not a far pointer; see 7.5 | A `.MOD` hosted by the platform core (A-prime, decided); a request queue (A-double-prime) only if the spike fails |

NT needs no new interface and the record no longer adds a device list there: `Inventory` is the device list. The NT additions are the published header and `i2cif.c`, referenced from the pinned platform checkout (7.3), and the pin check.

### 9.3 The 9x and DOS bus interface is new design work

On NT the controller (`i2cctrl.c`) and the client (`i2chid.c`) are separate. On the 9x line they are not: `i2c.c` holds the HID client plus the ACPI device discovery (`acpi_hid_i2c` and `acpi_hid_i2c_owner`), the PnP owner bookkeeping and the legacy LPSS address probing, and it calls the controller by direct C functions (`i2c_xfer`, `i2c_bus_get`, `i2c_bus_pci`, `gpio_get`, `i2c_resolve`, `i2c_bus_owner`, `i2c_bus_off_one`) and `ptp_tick` from `i2c_poll`. Splitting it is not a file cut. It is the design of a 9x and DOS bus interface equivalent to `I2C_BUS` v1: about the seven entry points above grouped as inventory, open, transfer, evaluate and GPIO, a discovery step that stays with the controller, ownership by the controller, and the polling rule of 7.4. It becomes a platform design record (the next number there) written and agreed first, then the adaptation commits, then the platform's own tests of the interface alone. This is the work of Stage 0 that sets the pace for Stage 3 and Stage 4; decided (question 4): it is designed in the platform first.

### 9.4 Without the platform

PS/2 and SMBus pads work without any rdc-platform-drivers file. I2C HID does not start without the platform's controller and says so in the log and in the client. Nothing in rdc-winhid starts or stops a platform driver.

### 9.5 SMBus pad ids

- **2000, XP, Vista, 7:** the ids are already in the PnP tree. ACPI.sys enumerates the pad's PS/2 node with `SYN...`, `LEN...` and `PNP0F13`; the WDM SMBus driver reads hardware and compatible ids and needs no table reader and no platform dependency.
- **NT 3.1 to 4.0:** there is no ACPI.sys, so the id whitelist needs the platform's table reader (through the interface) or a manual setting (`Smbus` 2, or `SmbusTouchpad` with the address). Requiring the platform's controller image only for a whitelist is heavy, so the documented fallback is that without it `Smbus` 1 leaves Synaptics pads on PS/2: degraded, not broken. This is stated in `docs/using/`.
- **9x:** nothing is needed.


## 10. Windows Precision Touchpad

### 10.1 The engine reads Precision Touchpads (98 to 7)

A pad that reports as a Precision Touchpad (HID Digitizer page, usage Touch Pad, over I2C HID, or USB in the USB repositories) is read by the engine and driven with its own gestures, configured by the client. Already in the engine (`platform:src/common/winusb*/ptp.c`): recognition of the Touch Pad collection; the Input Mode feature report set to touch pad mode (3), and the surface and button reporting switch; contact identifiers, tip, confidence (a contact with confidence 0 is a palm and is ignored), X and Y with the pad's units; hybrid reporting (the contact count only in a frame's first report) and parallel reporting; the scan time for tap timing; the pad's own buttons (clickpad, or separate buttons below it). Gaps to check in Stage 2, each a test with a descriptor fixture: Contact Count Maximum above five, a pad with no Scan Time, button usages 2 and 3 as separate fields, latency-mode features, the pad's physical size missing (the engine assumes 100 by 60 mm).

### 10.2 Windows 8 and later: out of scope (decision 25)

The maintainers decided that the first release is DOS through Windows 7. Windows 8, 8.1 and 10 are out of scope; Windows 10 is a possible later extension if users ask.

History, kept short. The earlier plan had winhid leave a real Precision Touchpad on 8.1 and 10 to Windows, put a filter above `hidi2c` for Windows 8.0 (Stage 4b, `RDCHID8.SYS`, shown as "Touch Pad Filter (RDC)"), and run a bounded Windows 10 research spike on presenting PS/2 and SMBus pads as Precision Touchpads (Stage 6, two spike cases, no certification blob). All three are withdrawn, and decisions 6, 14 and 21 are superseded by decision 25. The reasoning those items carried is in this record's git history.

## 11. The configuration client

### 11.1 Aim

A client comparable to the control panels that touch pad makers ship: a property-sheet style interface per device, from detection to a test area. It is designed from the public feature lists of such panels and from USBWIN 1.3 (its manuals and settings) only. No vendor binary, package, UI resource or text is looked at or copied, and the wording below is ours. Where a feature has no engine support yet, the table says so: the client is also the reason for engine work (section 11.4).

### 11.2 Three builds

One source, three builds:

| Build | Systems | Form |
|---|---|---|
| DOS and Windows 3.x (`src/dos`) | DOS, Windows 1.x and 2.x (through the DOS program), Windows 3.x | A DOS text-mode program and a 16-bit Windows program from one settings library; both edit the driver's settings file and call the driver's INT 2Fh interface |
| 9x (`src/win32`) | 95, 98, ME | A Control Panel applet (`.CPL`), with a Mouse property-sheet page where the shell supports it. One source with the NT build, built for the Windows 95 API level (ANSI, the common controls of 95); talks to the VxD |
| NT 4.0 to 7 (`src/win32`) | NT 4.0, 2000, XP, Vista, 7, x86 and x64 | The same applet, Unicode, with an x64 build and an x64 build of the Mouse Properties tab library; talks to the driver's control device. NT 3.1 to 3.51 get it where the API level allows (read in Stage 2), else the registry values are edited by hand as the install guide says |

If the 9x and NT builds turn out to be one x86 binary (the transport chosen at run time), the roadmap merges them; the source is shared either way.


Each Windows build is a family: the applet, and a user-mode agent `rdchmon` started at logon (tray icon, hotkey, per-user settings, typing and external-mouse detection; the NT 3.x wheel, back and forward and autoscroll work of section 15 lives there too).

### 11.3 Pages (a property sheet per device)

A device list across the top (every keyboard, mouse, pad and stick winhid serves: kind, connection PS/2, SMBus or I2C, name, state), and the pages below for the device chosen.

| Page | Contents |
|---|---|
| Devices | Detection result (what was found and how: protocol, model, finger count, size, firmware ids); enable or disable the device; devices another driver serves are listed with the message of 12.6 and no page is opened for them (decision 24) |
| Pointer | Pointer speed, acceleration on or off, swap buttons, per class (mouse, pad, stick) |
| Tapping | Tap to click, tap time, tap and drag, drag lock, double tap, the action of a one, two and three finger tap |
| Scrolling | Two-finger vertical and horizontal, direction (natural or classic), speed, edge scrolling (right, bottom), circular scrolling, pinch zoom, three-finger swipes (an action each), wheel lines |
| Buttons | Button mapping for the pad's, mouse's and stick's buttons (left, right, middle, back, forward, double click, none), corner taps and edge taps (an action per zone), clickpad areas |
| Palm and typing | Palm rejection sensitivity (width or area threshold), disable while typing (with delay), disable when an external mouse is present |
| Stick | Sensitivity, speed, inertia, press to select, pointer gain, scrolling with the middle button, stick on or off; an Advanced group of the remaining TrackPoint registers (19.7) |
| Test | A pad-shaped area showing contacts and the engine's decisions as they arrive, a scroll area, a drag target, a button and click log; the same page works with plain mouse messages where raw contacts are not available |
| Extras | Hotkey and tray icon (on or off); per user or machine settings; restore defaults; the log level |

### 11.4 Features against the engine, and what each system can do

"Today" is `ptp.c` as it arrives (section 3). "New" is engine or driver work this plan schedules (section 16), written from the public feature list and USBWIN 1.3's behaviour.

| Feature | Today | DOS, 3.x | 9x | NT 4.0 to 7 |
|---|---|---|---|---|
| Detection and device list | Probe results in the logs only | New: INT 2Fh query, text list | New: control call, list | New: control call, list; shows Windows-handled pads |
| Pointer speed, acceleration | `TouchpadSpeed`, `TouchpadAccel`, `MouseSpeed`, `MouseAccel` (NT); the `mouse_speed()` hook on the 9x line, "wired later" | Yes | Yes | Yes |
| Scroll speed, direction | `TouchpadScrollSpeed`, `TouchpadScroll` | Yes | Yes | Yes |
| Tap, tap time, tap and drag | `TouchpadTap`, `TouchpadTapTime`, `TouchpadTapDrag` | Yes | Yes | Yes |
| Drag lock | Gap (USBWIN 1.3 has `TouchpadDragLock`) | After the engine commit | Same | Same |
| Two-finger scroll, edge scroll (right, bottom) | Yes, `TouchpadEdgeScroll` | Yes | Yes | Yes |
| Circular scrolling | New: a ring zone, angle to wheel notches | Yes | Yes | Yes |
| Pinch zoom | Gap (USBWIN 1.3 has `TouchpadPinch`) | Yes | Yes | Yes |
| Corner taps and edge taps | New: a tap in a zone gives its action | Yes | Yes | Yes |
| Button mapping, tap and swipe actions | New: an action table `Button1` to `Button5`, `Tap1` to `Tap3`, `Swipe3Left`, `Swipe3Right` | Yes | Yes | Yes |
| Palm rejection sensitivity | Confidence 0 is ignored (Precision Touchpads); a width or area threshold for Synaptics W and ELAN pads is new | Yes | Yes | Yes |
| Stick sensitivity, speed, inertia, press to select | The relative path exists; for a TrackPoint the settings are device registers (19.3, 19.7); software gain and middle-button scrolling exist for pad sticks | Yes | Yes | Yes |
| Disable while typing | New; needs a key-activity signal | Yes: the DOS driver sees INT 9 | A VKD hook or the agent (Stage 5 spike) | The agent's low-level keyboard hook (2000, XP and later) and the drivers' own keyboard ports; NT 4.0 and earlier only the drivers' ports |
| Disable with an external mouse | New; needs a pointer-count signal | Not available: shown disabled with the reason | The agent, by device-change messages | The agent, by device-interface arrival (2000 and later); at start only on NT 4.0 |
| Pad on or off, hotkey, tray | Switches exist (`DisableMouse`); hotkey and tray are new | The driver's own hotkey chord (INT 9); no tray | The agent: tray, `RegisterHotKey` | The agent: tray (NT 4.0 and later), `RegisterHotKey` |
| Per-user settings | New | No: one user; a settings file | The agent applies the user's profile at logon | Same |
| Test area | New | Mouse events only | Contacts by the control interface | Contacts by the control interface |

### 11.5 Mouse property sheet and Control Panel

Superseded by decision 26 (the settings client is a standalone program, with a Control Panel applet that opens it, and no Mouse Properties tab). The paragraph below is kept for the reasoning only.

Both forms share the page code. The standalone applet works wherever Control Panel loads `.CPL` files. A Mouse property-sheet extension (the shell's property-sheet handler for the Mouse control, which is what makers' panels use) puts the same pages in "Mouse Properties" on the systems that load such handlers, which Stage 2 and Stage 3 read per system (95, 98, ME, NT 4.0, 2000, XP, Vista, 7). Decided (question 8): ship the applet first; add the Mouse Properties tab per Windows version once it is verified there, opening the same UI; an x64 build of the tab library serves 64-bit Windows, because a 32-bit library cannot load into a 64-bit shell. On Windows 3.x the same pages are the 16-bit program's; Control Panel extensions on 3.x are not relied on.

### 11.6 The shipped form (decision 26)

The settings client ships as a standalone program, "RDC WinHID Settings", in the Start menu group (a Program Manager group on Windows NT 3.x), and a small Control Panel applet (`.CPL`) whose only job is to open that program. There is no Mouse Properties tab and no tab library, so the x64 tab build of decision 8 is dropped. The pages of 11.3 are the program's pages. Calibration (record 0002, section 15) is reached from the program's Touch screen page. The 11.2 table keeps its builds; the applet column now means the small opener, and the property-sheet code is the standalone program's own.

## 12. Settings model and storage

### 12.1 One model

One table of names, ranges and defaults in `src/include`, used by the drivers, the installers, the clients and the settings check. The names that exist today are kept: `TouchpadTap`, `TouchpadTapTime`, `TouchpadTapDrag`, `TouchpadScroll`, `TouchpadSpeed`, `TouchpadScrollSpeed`, `TouchpadAccel`, `TouchpadEdgeScroll`, `TouchpadSwipe`, `TouchpadGestures`, `MouseSpeed`, `MouseAccel`, `MouseInvertWheel`, `MouseSwapButtons`, `ReportWheel`, `TouchHoldTime`, `Ps2`, `Ps2Touchpad`, `Ps2MouseRate`, `Ps2MouseResolution`, `Smbus`, `SmbusTouchpad`, `DisableMouse`, `DisableKeyboard`, `DebugLevel`. New names come from USBWIN 1.3's list and the client's needs:

| Group | New names |
|---|---|
| From USBWIN 1.3 | `TouchpadDragLock`, `TouchpadPinch`, `I2cHid` (0, 1, 2), `WheelMode`, the wheel program's `Lines`, `Invert`, `XButtons`, `AutoScroll`, `AutoScrollSpeed`, `NoAutoScroll`, `MiddleButton`, `BackKeys`, `ForwardKeys`, `WheelLines`, `WheelTarget` |
| Pad | `TouchpadEnable`, `TouchpadScrollCircular`, `TouchpadCornerTap` (a mask of the four corners) with `TouchpadCornerAction1` to `4`, `TouchpadEdgeTap`, `TouchpadPalm` (0 off, 1 to 5 sensitivity), `Tap1`, `Tap2`, `Tap3` (action codes), `Swipe3Left`, `Swipe3Right` |
| Buttons | `Button1` to `Button5` (what each physical button does) |
| Stick | `StickEnable`, `StickGain`, `StickPressSelect`, `StickMiddleScroll`, and the TrackPoint register settings of 19.7 (`StickSensitivity`, `StickSpeed`, `StickInertia` and the Advanced names) |
| Typing | `TouchpadDisableTyping` (0 off, else the delay in ms), `TouchpadDisableWithMouse` |
| Keyboard | `KeyboardRepeatDelay`, `KeyboardRepeatRate` (where the driver repeats), `KeyboardLayout` (the DOS buffer fallback only), `KeyboardNumLock` (state at start) |
| Client | `Hotkey` (a chord), `TrayIcon` |

A setting a system cannot honour is accepted, ignored and listed on that system's `docs/using/` page. A per-device override is a subkey or section `Device<n>` with the same names, `n` in detection order; the global value applies where there is none.

### 12.2 Where each system keeps it, and who reads it

| System | Machine settings (the drivers read) | Per user (the agent applies) | Live change |
|---|---|---|---|
| NT 3.1 to 4.0, 2000, XP, Vista, 7 | `HKLM\SYSTEM\CurrentControlSet\Services\<image>\Parameters`, as today, one set per image; the installer writes every value | `HKCU\Software\RDC\WinHid` | The control device's set and reload calls; without them, at the next boot (the client says which) |
| 95, 98, ME | `HKLM\Software\RDC\WinHid`, read by the VxD at start; on 98 and Me the I2C settings are read by the minidriver from the VxD's key; `Options` as in USBWIN | `HKCU\Software\RDC\WinHid` | The VxD's control calls |
| Windows 3.x, 1.x, 2.x, DOS | `RDCHID.INI` beside the driver (a `[RDCHID]` section of `Name=Value` lines), parsed by the DOS driver at load; the boot switches (`/NOI2C`, `/NOHIDI`, `/NOSMB`, `/NOTP`, `/NOPS2`, `/NOKBC`, `/D`) stay on the CONFIG.SYS line and win over the file | None | The driver's INT 2Fh set call; the utility also writes the file |

The `[PLATDRV]` section of `SYSTEM.INI` and the `Options` value of the platform host are read for one release as a fallback so an earlier install keeps working. Subject to 7.7 rule 2, the installer migrates the input switches (`/NOPS2`, `/NOSMB`, `/NOTP`, `/NOKBC`) from the platform's line to winhid's and leaves `/NOI2C`, `/NORELOC` and `/ALL4G` with the platform (question 19). Switch changes on the platform's line and rollback follow 7.7 rule 2. On DOS the same gate controls PS/2 aux takeover and leaves the platform switches unchanged with an older build.

**The minidriver's settings.** `RDCHIDC.SYS` reads `Services\RDCHIDC\Parameters` on NT (and the winhid VxD's registry key on 98 and Me) with the names of 12.1 and `Device<n>` subkeys. The Stage 2 images read `Services\RDCHIDI\Parameters`; the installer that replaces them copies the values across and keeps the old key for rollback, so settings survive the replacement.

### 12.3 Precedence

Built-in default, then the machine setting, then the per-user setting applied by the agent, then a CONFIG.SYS switch (DOS only, and only for the hardware enable switches).

### 12.4 The control interface

One request block (version, function, device index, a settings block, a result) with the same layout on every system. It is carried by `DeviceIoControl`. On NT 3.x and 4.0 each image creates its own control device (named after the image, not one shared name, because several independent images can be loaded). On Plug and Play systems each minidriver or function-driver instance registers a device interface, and the client enumerates the instances and sends the request to the right one. On 95, 98 and Me it goes to the winhid VxD (the same codes), which forwards to a minidriver instance through a private service; the 98 and Me endpoint for the minidriver is an open item decided with the devnode item of 8.3 (Stage 4). On DOS and 3.x it is carried by INT 2Fh (a multiplex id found by its answer, as USBWIN's API). Functions: get version, list devices, get and set settings (global and per device), reload, enable or disable a device, get a contact snapshot for the test area, set the keyboard-activity mark for disable-while-typing. Because the layout is the same, the clients' page code is one source; only the transport differs.

### 12.5 Per user without per-user drivers

A driver cannot read `HKCU`. The agent reads it at logon and on change and sends the user's values through the control interface; at logoff it restores the machine values. Without the agent (before logon, text-mode screens, DOS) the machine values apply. With fast user switching on XP the agent of the active session applies; the control interface keeps the last writer and the agent re-applies on a session change.

### 12.6 User-visible text (approved)

The maintainers approved this list (the device names without a duplicate RDC); nothing outside it is built into a binary until approved (`AGENTS.md`).

- Applet title in Control Panel: `Keyboards and Pointing Devices (RDC)`. Description line: `Keyboards, mice, touch pads and pointing sticks served by the RDC human interface drivers`.
- Mouse Properties page title: `Touch Pad (RDC)`.
- DOS and Windows 3.x utility: `RDCHCFG.EXE` (DOS), `RDCHCFGW.EXE` (Windows 3.x); window title `Keyboards and Pointing Devices (RDC)`.
- Agent: `RDCHMON.EXE`; tray tooltip `Keyboards and Pointing Devices (RDC)`; tray menu `Settings`, `Turn touch pad off`, `Turn touch pad on`, `Exit`.
- Page names: `Devices`, `Pointer`, `Tapping`, `Scrolling`, `Buttons`, `Palm and typing`, `Stick`, `Test`, `Extras`.
- A device another driver serves (decision 24; approved): `This device is served by another driver. Change its settings with that driver.`
- A device the driver does not serve: `Not served by the RDC drivers.`
- A setting the system cannot honour: `Not available on this version of Windows.` (DOS: `Not available in DOS.`)
- A disabled option with a reason, external mouse on DOS: `Needs Windows.`
- Driver names Windows shows (approved): `PS/2 Pointing Device (RDC)` (the NT driver and the 9x devnode), `SMBus Touch Pad Controller (RDC)` (the PCI device on 9x and on 2000 and XP), `SMBus Touch Pad (RDC)` (the pointer: the 2000 and XP mouse child and the NT 3.x and 4.0 pointer), `HID over I2C Device (RDC)`, `HID over I2C Keyboard (RDC)`, `HID over I2C Mouse (RDC)` (the suffix rule of `AGENTS.md`).
- Approved with them: `RDCHID.386`; the INFs `RDCPS2.INF`, `RDCSMB.INF`, `RDCHIDI.INF`, `RDCHIDK.INF`, `RDCHIDM.INF`, `RDCSMOU.INF`, `RDCMOU.INF`; `RDCHMON.EXE` (8.3); `Keyboards and Pointing Devices (RDC)`.
- Approved (last round): the 9x INF that carries the SMBus controller devnode, `RDCSMBD.INF` (the row that leaves `PLATDEV.INF`); the NT registration files `RDCPS2.REG` and `RDCPS2.INI`, `RDCSMB.REG` and `RDCSMB.INI`, `RDCHIDI.REG` and `RDCHIDI.INI` (REG for NT 4.0, REGINI for NT 3.x); the Windows 8.0 filter `RDCHID8.SYS` named `Touch Pad Filter (RDC)` (approved, now withdrawn: decision 25); the Mouse Properties tab library `RDCHIDPS.DLL` (x86 and x64 builds in separate folders under the same name); `platform.commit` (the pin file, not user-visible).
- Approved (this round): the HID class minidriver `RDCHIDC.SYS` and its INF `RDCHIDC.INF` (8.3); its device keeps the approved name `HID over I2C Device (RDC)`. No name awaits approval.
- Binary names (approved, question 1): `RDCPS2.SYS`, `RDCSMB.SYS`, `RDCHIDI.SYS`, `RDCHID.VXD`, `RDCMOU.DRV`, `RDCMO12.DRV`, `RDCWHL.EXE`, `RDCHDRV.SYS` and `RDCHCORE.BIN` (the DOS loader), `RDCHID.386` (Windows 3.x enhanced mode), and `RDCHIDC.SYS` (the HID class minidriver of 8.3) with `RDCHIDC.INF` (approved), `RDCHID.CPL`, `RDCHMON.EXE`, `RDCHINST.EXE`, `RDCHUNIN.EXE`.

## 13. The move: copy with history

### 13.1 Rules

rdc-platform-drivers is never rewritten, its branches never changed, nothing pushed. All history work happens in a scratch clone. The move starts from platform code after `wt/platnext` (ALPS v2, the NT SD strip) has merged into the platform's development branch, so the copied tree contains the ALPS v2 work and the platnext lane's guest legs are not disturbed; the lane that owns `wt/platnext` tells main when the merge is done and the move waits for it.

### 13.2 Method

1. Clone the platform repository into a scratch folder (`git clone --no-local`) at the merged commit. Record that commit.
2. Rewrite the clone's history to keep only the paths of section 3.1 (the files of 7.3 are referenced, not moved) and the commits that touched them, with the paths renamed to the final layout in the same pass (`--path-rename`; the old-to-new table is kept in `docs/provenance/`), and pass every earlier name of each file as well (collected with `git log --follow --name-status` per file: `pnpin.c` was `pnpusb.c`), because a path filter drops the history from before a rename: `git filter-repo --path ... --path ...` where `git-filter-repo` is available (it is not installed on the maintainers' build machine today; a copy of the script in the scratch folder is enough), otherwise `git filter-branch --index-filter`. `git subtree split` handles one folder at a time; the move has about a dozen, and single files inside shared folders (`src/common/winusb9x/ptp.c`), so the multi-path rewrite is the method; `git subtree split` is the fallback only for a folder that moves whole. The files that hold both are exactly the set of 7.3 and the "forked" row of 3.1 (`winstor.asm`, `dosent.asm`, `win30x.inc`, `vxdent.asm`, `winsetup.c` with its headers, `platvxd.c`, `corent.c`, `platdos.c`, `pnp.c`, `hostopt.c`, `i2c.c`); they are kept whole with their full history, and the reduction that leaves each side its half is a commit of its own on each side. `ps2reg.h` and NT `i2chid.c` move whole.
3. Verify in the clone: the file list equals section 3.1, and `git log --follow` on a sample shows the history. The clone is not built: after the rename the moved build scripts name the old paths, so the build check is step 4a.
4. In rdc-winhid, on a branch, fetch the clone's rewritten branch and merge it with `--allow-unrelated-histories`, keeping this repository's `README.md`, `LICENSE`, `AGENTS.md` and `.gitattributes`. The merge commit names the platform commit it was made from.
   4a. After the merge, a build-adaptation commit at the tip changes the moved build scripts' old paths (`build.cmd` uses `%ROOT%\src\common\winusb9x` and so on) to the final ones, adds the pin and `-PlatformDir`, so they find the referenced files in the platform checkout. Then the moved tests are built and run: that is the check that the move kept what it needs. Commits from before the move do not build.
5. Add the provenance: the `NOTICE.md` rows for the moved files (copied from the platform's, with the platform commit noted), the file hashes at arrival in `docs/provenance/source-files.tsv`, a table of platform commit, old path and new path, and the rewrite's commit map (old hash to new hash), kept in `docs/provenance/`. Imported commit messages stay verbatim and are exempt from this repository's commit-message checks: rewriting them would contradict "arrived code stays as it arrived".
6. Records are copied, not moved: the platform keeps its design and test records, which say what was true there; winhid's copies sit under `docs/from-platform/` with the platform path and commit, and new records are numbered from 0001 here.
7. Then, and only then, the platform branch of section 14.

### 13.3 What the copy does not do

It deletes nothing in rdc-platform-drivers. Both repositories hold the code between the move and the platform's removal branch; the platform's input work is frozen for that period (decision 13) so no fix lands in one copy only; with the shared files referenced rather than copied (7.3), only the moved input code is in two places. Recorded critical fixes land in both copies; other fixes go to rdc-winhid and are not ported back.

## 14. What rdc-platform-drivers keeps, and how `PLAT.VXD` loses the input code

After Stage 2 (NT) and Stage 3 (DOS and 9x) have their guest proof here, a platform branch removes the input code: the input images and INFs leave `src/host/nt`, and the development image `platnt.sys` (`img_all.c`) is reduced to the platform's modules or retired in favour of the platform images; `ps2tp_tick`, `smbtp_poll`, `ptp_tick`, `plat_aux_*`, the pointer delivery, the DOS 8042 injection queue, `hidmouse.c` and the PS/2 devnode leave `corent.c`, `platdos.c`, `platvxd.c` and `pnp*.c` over the two steps below; the `build.cmd` lists shrink; the input rows of `PLATMOU.INF` and `PLATDEV.INF` go; the README table and `docs/using/` lose the input rows and point here. What is left builds `PLAT.VXD` and `PLATCORE.BIN` with PCI, ACPI, the I2C controller, GPIO and the module table, and exports the bus interface of section 9. The removal branch is the platform maintainers' to merge; it is written after, never before, the proof here, so no user is left with neither copy. The platform's I2C HID host tests that move are replaced there by tests of the bus interface alone.

**The gate (explicit).** Removal is in two steps, each with its own proof list, run against the reduced platform build with winhid installed and with the rollback check below; the reduced build replaces the current one, and the roadmap task is ticked, only when its list has passed.

- **Step A** (PS/2, SMBus, the pad, the DOS IRQ 12 queue and the pointer delivery subject to the paths below) waits for Stage 2 and Stage 3 proof and for this list: DOS (MS-DOS and FreeDOS: PS/2 mouse, pad, INT 33h, and the run with rdc-usb-dos's DOS driver loaded as well, 7.7); Windows 3.0 and 3.1 in real, standard and enhanced mode (mailbox, VxD callback, the SMBus pad and continued I2C pointer delivery in enhanced mode); in DOS and Windows real and standard mode, the platform's I2C pointer, relative and absolute with wheel, delivered by winhid from the ring while winhid's PS/2 pad is active, with zero platform 8042 accesses under `/NOKBC`; on uninstall, the platform's DOS injection path with the saved switches restored; 95 RTM and OSR2; 98 first edition; 98 SE; Me (PS/2 pointer, pad, wheel, SMBus pad, install, take-over and uninstall with restore). The DOS installer proof checks that the installer sets `/NOKBC` when the platform reports the checked Step A version or later with the required switches. With an older marked build, the proof checks that the platform switches stay unchanged, the installer reports why takeover is refused, and winhid claims neither IRQ 12 nor the 8042 aux port nor the INT 15h C2h answers. It checks that I2C and other devices remain unaffected if winhid runs, or that the installer stops.
- **Step B** (9x and DOS I2C HID input) waits for Stage 4 proof. On 95, 98 first edition, 98 SE, Me and Windows 3.x enhanced mode, verify the direct winhid VxD route of section 20.2 as a client of the retained platform bus interface (section 9.3). On DOS, verify the platform-hosted module and the resident event ring (section 7.5). NT is not affected.

On 9x, Step A `PLAT.VXD` is 0.2.0.0 (`first_reduced`) and reports 80000012h. Run the Step A service index 2 and upgrade matrix on Windows 95 RTM and OSR2, Windows 98 first edition (FE), Windows 98 SE and Windows Me. The positive I2C pointer and upgrade checks are in record 0007, section 11. The interim route is defined in record 0007, sections 2 and 6. The in-tree I2C client uses `plat_mouse` and `plat_mouse_abs` as adapters to `HID_Pointer_Deliver`, and pointer output needs RDCHID and an active RDC mouse driver. Step B `PLAT.VXD` is 0.3.0.0 and reports 80000002h. It is the first build without the in-tree I2C client. On DOS, Step A removes the platform's pad and IRQ 12 queue code. The DOS installer sets `/NOKBC` only when the platform reports the checked Step A version or later and has the disable switches (7.7 rule 2). Under `/NOKBC` the in-tree DOS I2C pointer writes to the event ring (7.5). For an older build the gate blocks PS/2 aux takeover and preserves the platform switches as in 7.7 rule 2. On Step A builds the platform's 8042 injection path remains available until Step B when winhid is absent. In 3.x enhanced mode the `PLATMOU` callback in `PLAT.386` stays until Step B.

## 15. Parity with USBWIN 1.3

The requirement: rdc-winhid's HID features are no fewer than USBWIN 1.3's. Sources: `usbwin:MANUAL.md` (DOS, Windows 1.x to ME) and `usbwin:MANUAL-NT.md` (the NT line), checked against the platform code. Each row is carried (already in the platform code that moves), planned (in this plan) or a gap with the step that closes it. No row is dropped; candidates are questions in section 17.

### 15.1 Licence and reuse

- This repository is GPL-2.0-or-later (`README.md`, `NOTICE.md` and the SPDX line of every new source file say so; `LICENSE` is the GPL version 2 text). The maintainers' statement on WINUSB 1.4, from which the platform code came, is recorded in rdc-platform-drivers and rdc-usb-core, and the carried files arrive under it.
- USBWIN 1.3 is by ages2001. Its `LICENSE` is the GNU GPL version 2 only, and its documents say it contains code derived from GPL-2.0-only Linux drivers. The maintainers report the author's approval to use it. The record states that as given: the carried 1.3 files are recorded in `NOTICE.md` and `docs/provenance/source-files.tsv` as "used with the author's approval, per the maintainers", with the file in `usbwin:src`, its SHA-256 and the commit here, and with the 1.3 file's own notices unchanged. No terms are invented and no legal conclusion is written.
- USBWIN 1.3 is a user-provided read-only reference. The maintainers decided question 7: drag lock and pinch are carried from `nt/src/ptp.c` (that source may be read for those two features); the DOS and 9x engine gets the same two features by porting them from the carried NT code (the 1.3 counterpart `src/core/ptp.c` is not read unless the maintainers extend the decision); the helper is written anew; everything else is written from the manuals.
- Linux-derived protocol code (Synaptics, ELAN, ALPS, the SMBus hosts, the GPIO tables) keeps its GPL-2.0 statement and row.

### 15.2 Protocols and pad families

| Row | USBWIN 1.3 | Systems | Status |
|---|---|---|---|
| P1 | PS/2 mouse, IntelliMouse Explorer: wheel, buttons 4 and 5 | DOS (BIOS INT 15h C2h), 3.x, 9x, NT | Carried (`ps2tp`, `ntps2`) |
| P2 | Slow resets and late answers waited for (self test over one second) | NT | Carried (`ntps2`, with the QEMU mouse-BAT patch) |
| P3 | PS/2 mouse rate and resolution (`Ps2MouseRate`, `Ps2MouseResolution`) | NT | Carried. DOS and 9x: gap, Stage 3 (values from the settings file or registry) |
| P4 | Synaptics PS/2 absolute mode: identify, sliced queries, capabilities, clickpad, extended buttons, finger count from W | DOS to NT | Carried |
| P5 | ELAN PS/2 hardware versions 2, 3 and 4, clickpads | DOS to NT | Carried |
| P6 | ALPS: mouse mode only on the 9x line of 1.3; on NT v3, v5 and v7 | NT, 9x | Carried: v2, v3, v5 and v7 on NT (`ps2pad.c`, record 0008, 7.1) and ALPS v2 on the 9x line (beyond 1.3). Other generations are not in 1.3 |
| P7 | TrackPoint through the pad's pass-through port, middle-button scrolling, middle click | DOS to NT | Carried (`PtpRelative` and the pass-through) for sticks behind pads; the pad-family matrix and the hardware registers are in 19.4 |
| P8 | The pad goes back to mouse mode when Windows 3.x standard mode starts, or after three seconds with no mailbox reader | 3.x | Carried |
| P9 | DOS: bytes collected on IRQ 12, decoded, given as PS/2 packets to the BIOS callback; the pad reprogrammed after the mouse driver resets it | DOS | Carried (`platdos.c`, `aux_*`) |
| P10 | SMBus Synaptics InterTouch and RMI4 (F01, F11 or F12, F30 or F3A, F03 trackpoint), ELAN | 3.x enhanced, 9x, NT | Carried (`smbtp`, `smbtpnt`); DOS and standard mode stay on PS/2 as in 1.3 |
| P11 | SMBus hosts: Intel ICH/PCH (i801), AMD SB800, Hudson, FCH | NT both; 9x Intel | Carried |
| P12 | PS/2 to SMBus hand-over; a pad that does not answer stays on PS/2; `/NOSMB` | 9x, NT | Carried |
| P13 | HID over I2C touch pads: ACPI `PNP0C50`, `ACPI0C50`, I2cSerialBus, `_DSM` descriptor address, `GpioInt`; Intel LPSS and AMD controllers | all | The controller, AML and GPIO stay in the platform (section 9). The HID client is carried and moves |
| P14 | `I2cHid` 0, 1, 2; `I2cHidAml`; `I2cHidGpio` | NT | `I2cHidAml` and `I2cHidGpio` carried (they stay with the controller); `I2cHid`: gap, Stage 2 |
| P15 | I2C touch screens and pens (absolute; tip is button 1, barrel and eraser button 2) | all | Carried (`hidmouse.c`, `hidin.c`) |
| P16 | `TouchHoldTime`: a held touch is a right click | NT | Carried on NT; DOS and 9x line: gap, Stage 4 |
| P17 | I2C keyboards | NT | Carried on NT; DOS and 9x line: gap, Stage 4 (section 8.2) |
| P18 | I2C mice | all | Carried |
| P19 | Windows Precision Touchpads over I2C: touch pad mode (Input Mode 3), palm by Confidence, hybrid reporting, Scan Time, the pad's own buttons | all | Carried; the checks of 10.1 in Stage 2 |
| P20 | USB Precision Touchpads and USB HID (keyboard, mouse, tablet, touch screen) | all | Not here (USB). Main to check rdc-usb-function-drivers and rdc-usb-dos |
| P22 | Standalone TrackPoint on the aux port with no pad: detection by the TrackPoint read-ID command (variants IBM, ALPS, ELAN, NXP, JYT Synaptics, Synaptics, JYT NDT) | all with an 8042 | Gap, beyond 1.3 (1.3 treats it as a plain mouse). 19.2; Stages 2 and 3 |
| P23 | TrackPoint registers: sensitivity, speed, inertia, press to select, middle-button toggle | all with an 8042 | Gap, beyond 1.3. 19.3; Stages 2 and 3 |
| P24 | Other aux sticks (stick-only ALPS and others): the TrackPoint variants of P22; a stick with no read-ID answer is a plain mouse with the engine's software stick path | all with an 8042 | Gap, beyond 1.3. 19.1 and 19.2 |
| P21 | The TOUCHWIN hook: I2C HID touch screens and pens offered to a registered client (VxD services 31 and 32, `wb_tap_attach` and `wb_tap_feature`, on 9x, 3.x and DOS; client interface v6 `TapRegister`, `TapFeature`, `TapPointer`, `TapKey` on NT) | all | Gap. NT: Stage 2 (the interface with the control device); 9x line: Stage 4. Behaviour from the 1.3 changelog and manual only; no source read. On 98 and Me the hook's home is the minidriver of 8.3; on 95, 3.x and DOS it is the winhid VxD or core |

### 15.3 Gestures, taps, scrolling, palm

| Row | USBWIN 1.3 | Status |
|---|---|---|
| G1 | One finger moves the pointer, 8 counts per millimetre, acceleration | Carried |
| G2 | Two fingers: vertical wheel, and horizontal wheel (one notch per 2.5 mm) | Vertical carried (`TouchpadScroll`, `TouchpadScrollSpeed`). Horizontal on NT: gap. `ntinput.c` drops the horizontal wheel everywhere (no consumer); USBWIN's `usbmon` turns it into `WM_HSCROLL` on every NT version because no horizontal wheel message exists before Vista. The helper (B3) and a wheel channel in the control device close it, Stage 2. On 9x and 3.x `PLATWHL` carries it |
| G3 | Tap is left; two fingers right; three middle; the tap time (300 ms in 1.3; `TouchpadTapTime` here) | Carried |
| G4 | Two taps are a double click | Carried |
| G5 | Tap and drag | Carried (`TouchpadTapDrag`) |
| G6 | Drag lock (`TouchpadDragLock`) | Gap. Stage 2 for the NT engine (carried from `nt/src/ptp.c`, with a test); Stage 3 for the DOS and 9x engine (ported from the carried NT code) |
| G7 | Pinch zoom as Ctrl plus wheel, one notch per 5 mm (`TouchpadPinch`) | Gap. Same stages as G6 |
| G8 | Three-finger swipe left or right is back or forward | Carried (`TouchpadSwipe`) |
| G9 | Right-edge scroll on pads that never reported two fingers (`TouchpadEdgeScroll`) | Carried |
| G10 | Clickpad: left click; right click with two fingers or in the bottom right corner; a moving finger while pressed moves the pointer | Carried |
| G11 | Separate pad buttons click as pressed | Carried |
| G12 | Palm: contacts with Confidence 0 are ignored | Carried. A threshold for pads without Confidence is new (11.4), Stage 5 |
| G13 | Touch pad in mouse mode: `TouchpadGestures` 0; `/NOTP`, `/NOI2C`, `/NOHIDI`, `/NOSMB`, `/NOPS2` | Carried (`/NOHIDI` is new, decision 19); the client's on and off is `TouchpadEnable` |
| G14 | A finger that may still be a tap does not move the pointer (a double tap stays inside the double-click rectangle) | Probably carried in the engine; a test row, Stage 2 |

### 15.4 Buttons, wheel and stick

| Row | USBWIN 1.3 | Status |
|---|---|---|
| B1 | Wheel and horizontal wheel to programs on Windows 3.x and 9x (`WINWHEEL.EXE`) | Carried (`PLATWHL`) |
| B2 | NT 4.0 SP3 and later, 2000, XP: native `WM_MOUSEWHEEL` | Nothing to do |
| B3 | NT 3.1 to 3.51 (and NT 4.0 before SP3): the wheel as `WM_VSCROLL` by `usbmon`; horizontal scrolling as `WM_HSCROLL` on every NT; `WheelMode`, `WheelLines`, `WheelTarget` | Gap: a user-mode helper, `rdchmon`, written anew, with the driver-side wheel channel and button capture through the control device; Stage 2 |
| B4 | Back and forward as Alt+Left and Alt+Right, with `BackKeys`, `ForwardKeys`, `XButtons`, on NT 3.x and 4.0 | Gap: the same helper, Stage 2. On 9x and 3.x `PLATWHL` carries `XButtons`; configurable keys: gap, Stage 3 |
| B5 | Autoscroll with the wheel button; `MiddleButton` 0, 1, 2; `AutoScrollSpeed`; `NoAutoScroll` | 9x and 3.x carried (`PLATWHL`). NT: gap, the helper, Stage 2 |
| B6 | The wheel as cursor keys on 1.x, 2.x and 3.x real | Carried (`PLATMO12.DRV`, the wheel-to-keys code). The INT 33h wheel API is B9 |
| B7 | `MouseSpeed` (25 to 400 percent on 9x, 10 to 1000 on NT), `MouseAccel`, `MouseInvertWheel`, `MouseSwapButtons`, `/SPEED:n` | NT carried. 9x and DOS: the `mouse_speed()` hook exists and is "wired later": gap, Stage 3 |
| B8 | PS/2 pointing stick behaviour as in P7 (sticks behind pads) | Carried; standalone sticks are P22 to P24 and B12 |
| B9 | USBWIN's own DOS INT 33h mouse service (pads and the I2C and PS/2 pointers work "with USBWIN's INT 33h service") with the CuteMouse-style wheel API (function 11h) | Gap, not carried: the platform has no INT 33h hook, and `wheel_ctl` in `winapi.h` is set by nothing. Stage 3, in the DOS loader |
| B11 | `usbmon`'s 1 ms system timer on NT 3.x and 4.0 (`TimerResolution`), which polled pads need | Gap: part of the helper, Stage 2 |
| B12 | Middle-button scrolling and middle click for a standalone stick, in software | Gap, beyond 1.3. 19.3; Stages 2 and 3 |

### 15.5 Settings and their interface

| Row | USBWIN 1.3 | Status |
|---|---|---|
| U1 | The NT registry values (`Touchpad*`, `Mouse*`, `Ps2*`, `Smbus*`, `I2cHid*`, `ReportWheel`) | Carried, with the gaps G6, G7, P14; the table of section 12 |
| U2 | DOS and 9x options `/NOI2C`, `/NOSMB`, `/NOTP`, `/NOPS2`, `/NOKBC`, `/D`; the `Options` and `[USBWIN]` values | Carried as switches; `/SPEED` and the file and registry forms: gap, Stage 3 |
| U3 | USBTREE "Mouse speed" slider (25 to 400, live; registry on 9x, `[WinWheel] MouseSpeed` on 3.x) | Replaced by the client (Stage 5); USBTREE itself is a USB tool, not here |
| U4 | `[WinWheel]` keys `Lines`, `Invert`, `XButtons`, `AutoScroll`, `AutoScrollSpeed`, `NoAutoScroll` | Carried (`winwheel.c`); exposed by the client, Stage 5 |
| U5 | Device lists (`WININFO /T`, USBTREE) that show touch pads and the ACPI I2C devices | The USB part is not here; the Devices page replaces the input part, Stage 5 |
| U6 | The NT `HKCU` values of `usbmon` | Per-user settings of 12.5, Stage 5 |
| U7 | `WHEELTST.EXE`, the wheel test program | The client's Test page, Stage 5 |

### 15.6 DOS and Windows 3.x helpers

| Row | USBWIN 1.3 | Status |
|---|---|---|
| D1 | Keystrokes by 8042 command D2h (DOS, standard mode) and `VKD_Force_Keys` (enhanced) | Carried (`plat_key`) |
| D2 | `WINMOUSE.DRV` for real, standard and 386 enhanced mode, 95, 98, ME; `WINMOU12.DRV` for 1.x and 2.x, linked into `WIN100.BIN`, `WIN200.BIN` | Carried |
| D3 | `WIN30FIX.COM` (a Windows 3.0 fix) | The platform's `win30x.inc` and `winstor.asm` carry what the DOS loader needs on 3.0; whether a separate fix is needed is read in Stage 3 |
| D4 | The PS/2 keyboard stays with the BIOS and VKD; its LEDs follow USB keyboards' locks in DOS | The first half carried; the second is USB, not here |
| D5 | Several keyboards share locks and modifiers | Planned for PS/2 plus I2C keyboards, Stage 4 |
| D6 | Autoscroll cursors | Carried (`PLATWHL`) |
| D7 | The keys of 1.3's keyboards: Pause (the E1 sequence) and PrintScreen (E0 2A E0 37) | I2C keyboards on the 9x and DOS line: planned, Stage 4 (NT `MapUsage` to be checked) |

### 15.7 Installer behaviour

| Row | USBWIN 1.3 | Status |
|---|---|---|
| I1 | One installer finds every Windows installation (1.x to ME) and sets each up for its version; `/W:dir`, `/NOWIN`, `/O` | Carried (`winsetup.c`); renamed, Stage 3 |
| I2 | The `DEVICE=` line after HIMEM and EMM386, in each block of a menu CONFIG.SYS | Carried |
| I3 | `mouse.drv=` set and the old one saved (`Old386Mouse`); restored by the uninstaller | Carried |
| I4 | `WINWHEEL` in `load=` and the `[WinWheel]` keys | Carried |
| I5 | Windows 1.x and 2.x: the mouse module linked into `WIN100.BIN` and `WIN200.BIN`, the files kept as `.WUB` and `.WUO` | Carried |
| I6 | Originals saved once as `.WNU`; installing again is safe | Gap: the platform's setup saves originals by its own rule; make the rule match, Stage 3 |
| I7 | The uninstaller lists the changes and asks; `/K`, `/W:dir`, `/Y` | Carried in part; checked in Stage 3 |
| I8 | A Program Manager group with an uninstall item on 3.x; Start menu items on 9x; desktop shortcuts on 9x | Desktop shortcuts: the maintainers' standing decision is none (a decided drop; decision 26). Program Manager group on 3.x (deferred) and Start menu item on 95 and later: planned, from the per-level `SETUP.EXE` |
| I9 | NT: `usbinst` disables `i8042prt`, appends `usbmon` to the logon, `/keepi8042`, `/nomon` | Replaced by INFs, REG and REGINI files (record 0004); the PS/2 service switch and the helper's logon entry planned, Stage 2 |
| I10 | NT 2000 and XP: the PS/2 mouse filter as the mouse's `UpperFilters` | Carried (`wdmps2`) |
| I11 | NT text-mode setup (`TXTSETUP.OEM`, F6) for USB keyboards | USB, not here. An I2C keyboard in text-mode setup: an OEM text-mode set, Stage 4c (decision 10); it needs the platform's I2C controller in text mode too |
| I12 | 9x: the PS/2 mouse devnode is turned into the driver's, Windows' values saved in a registry file, and the uninstaller restores them and `[386Enh] mouse=*vmouse, msmouse.vxd` | Probably carried (`pnp_ps2_regfile` in `pnp.c`); a test row in Stage 3 |
| I13 | `INSTUSB /DOS` on 95, 98 and ME: the DOS driver in CONFIG.SYS for MS-DOS mode and DOS boxes, the DOS 7 1605h path | Carried in part (`winstor.asm`, `winsetup.c`); a row and a guest reading in Stage 3. On 95 and 98 the driver goes into CONFIG.SYS. Stock Me removed the normal real-mode startup (Microsoft KB 269524, not re-read here), so the real-mode driver is not loaded from CONFIG.SYS there. On Me, pointer and keys in a DOS box come from the winhid VxD through Windows' own virtual mouse and VKD. Loading the DOS driver inside a box (DEVLOAD) is not supported: a real-mode driver in a box does not see the hardware the VxD owns. DOS boot media (a DOS floppy or install) is the separate DOS-install case covered by the DOS proofs |

## 16. The staged plan with guest proof

Order: the move (with the rename), NT stand-alone, the DOS and 9x line, the HID class and keyboard work, the text-mode set, the client. Stage 0 is this record. Guest proof uses the QEMU models (the PS/2 pads, ALPS, the SMBus pad, the I2C HID pad, and a keyboard model new in Stage 4) and the guests the platform's lanes use; main submits each machine job. Real hardware confirms; it is not the gate.

| Stage | Work | Proof (guest) |
|---|---|---|
| 0 | This record agreed. Platform prerequisites, all in rdc-platform-drivers: `wt/platnext` merged; the 9x and DOS bus interface designed and agreed first (9.3); a service table and `Init_Order` for `PLAT.VXD` (7.4); the platform version marker and information call for the skew rule (7.7); the `.MOD` module loader in the platform's DOS core, which `PLATCORE.BIN` lacks today (7.5, A-prime), and the output ring layout of 7.5; the package header that lets the shared files build a second package (7.3); the devnode-creating VxD for 98 and Me (8.3; it may be timed with Stage 4) | None |
| 1 | The move (section 13), with the rename into the final layout done by the rewrite (old-to-new path table in `docs/provenance/`): scratch clone, rewrite with the old path names, merge, provenance and commit map; `src/platform.commit` and the pin check; host tests green under the moved scripts; check scripts adapted from rdc-usb-windows's set; records copied | Host tests only |
| 2 | NT stand-alone: the PS/2, SMBus and HID over I2C images build here against the pinned platform files (PS/2 without `acpi.c`); INFs, REG and REGINI that refuse while the development image `platnt` is installed and disable the old input services with their Start values saved for rollback (7.7), and that set `ConnectMultiplePorts` (7.1); the settings table and the settings check; engine gaps G6 and G7 (carried from USBWIN 1.3), P14, P6 (ALPS v7), G2 on NT; the Precision Touchpad checks of 10.1; the helper `rdchmon` (B3 to B5, B11); the NT client skeleton and the control device; the TOUCHWIN hook on NT (P21) | NT 3.1, 3.51 and 4.0: PS/2 pad (Synaptics and ALPS models), keyboard and pointer ports, wheel, horizontal scroll, autoscroll, and the PS/2 and I2C ports active together on 3.51 and 4.0; Vista x86 and x64: the images load and a pad works; 2000 and XP x86: the `i8042prt` filter with the pad models, the SMBus pad, the I2C HID pad over the platform's controller image; XP x64: filter loads and a pad works; 7: a reading of the same images; x64 images are test-signed in the guest, and release signing is a maintainer's |
| 3 | The DOS and 9x line: the spike of 7.5 first, including the DOS I2C HID route (platform-hosted module and event ring) and the ring reader for the platform's in-tree client at Step A; winhid's own loader (a recorded fork of the platform's loader sources, decided; 7.3); the winhid VxD with its own id, the pointer port and modules; the coexistence rules (7.7) including the `mouse.drv` contract; `PLATMOU.DRV` renamed; the installer made to match I6, I7, I12 and I13; settings from the file and the registry (P3, B7, U2); `PLATWHL` keys configurable (B4); the INT 33h service and wheel API (B9); drag lock and pinch for the DOS and 9x engine (G6, G7: ported from the carried NT code); the DOS and 3.x client; the 9x applet; then the platform's removal branch, Step A only (section 14: its gate holds) | DOS (MS-DOS and FreeDOS): PS/2 mouse and winhid's pad on IRQ 12, INT 33h; Windows 3.0 and 3.1 in real, standard and enhanced mode: mailbox and VxD callback, the SMBus pad in enhanced mode; 1.x and 2.x if guests exist; 95 RTM and OSR2, 98 first edition and SE, and Me: PS/2 pointer, pad, wheel, SMBus pad, install, take-over and uninstall with restore; on Me, in a DOS box, the pointer moves and clicks with the pad and a typed key arrives (through the VxD, not the DOS driver); DOS with winhid's and rdc-usb-dos's drivers both loaded (7.7 rules 3 and 5) |
| 4 | Keyboards and mice: the HID class minidriver on 98 first edition, 98 SE, Me, 2000, XP, Vista and 7 (8.3), with the devnode-creating VxD on 98 and Me; the direct routes on 95, DOS and 3.x with `hidkbd.c` (8.2) and on NT 3.x and 4.0 (existing); consumer and system keys on the direct routes (8.2); Pause and PrintScreen; lock sharing (D5); `TouchHoldTime` and the TOUCHWIN hook on the 9x line (P16, P21); a QEMU I2C HID keyboard model | A keyboard typing, repeating, LEDs, shifted keys, Pause, PrintScreen and the media keys on DOS, 3.1 enhanced, 95, 98 first edition, 98 SE, Me, NT 4.0, 2000, XP, Vista and 7; a pad through `mouhid` on 98 first edition, 98 SE, Me, 2000, XP, Vista and 7; a touch screen and a pen model on the same systems (the output contract of 8.3 item 3) |
| 4c | The OEM text-mode (F6) set for I2C keyboards in the 2000 and XP setup (decision 10); it needs the platform's I2C controller in text mode too, so it waits for that | Text-mode setup typing in a 2000 and an XP guest |
| 5 | The client in full: all pages and the engine features of 11.4 (circular scroll, corner and edge taps, button mapping, palm threshold, stick sensitivity and press to select, disable while typing, with a mouse, hotkey, tray, per user, test area, with `wheeltst`'s function in the Test page), the Mouse Properties tab per Windows version once verified, with an x64 tab build, the control interface on every system | Each page driven in a guest on DOS, 3.1, 98 SE, Me, 2000, XP and 7 with the pad models; a setting changed, read back and seen in the engine's output; per-user settings on XP and 7 with two accounts |
| 7 | The engine offered to the USB repositories (an interface header and a statement of what it needs, and of the position of the carried 1.3 parts); the first release cut | The roadmap's release gate |

A system is not run for a change it cannot show (`AGENTS.md`). The proof column is copied into `docs/roadmap.md` as tasks. The pointing-stick work of section 19 is part of Stages 1 to 5 (19.9); its proof rows are in 19.8.

## 17. Decisions

The maintainers have answered every question of the earlier draft. Each is recorded as decided, with what changed in this record.

1. **Names:** the `rdc` prefix on every shipped file, as listed in 12.6.
2. **The DOS, 3.x and 9x host:** winhid's own loader (a recorded fork of the platform's loader sources, 7.3; the maintainers accepted forks for every file that holds both), coexisting with the platform's, for PS/2 and SMBus. For DOS I2C HID, option A-prime: a module hosted by the platform core (7.5).
3. **The shared framework files:** they stay in rdc-platform-drivers and winhid references them from a pinned platform checkout (7.3). No copy in each repository, and the comparison script is dropped. A platform change reaches winhid by a pin bump.
4. **The 9x and DOS I2C bus interface** is designed in the platform first (9.3).
5. **I2C keyboards and mice:** Windows' own HID class through a HID minidriver on 98 first edition, 98 SE, Me, 2000, XP, Vista and 7 (8.3); direct routes on 95, NT 3.x and 4.0, DOS and 3.x (8.2). This is a maintainer choice that differs from the earlier recommendation (direct routes first, with a spike deciding later).
6. **Windows 8.0 (superseded by decision 25):** a filter above `hidi2c` was decided and is withdrawn with Windows 8 and later. Windows 7 has no in-box `hidi2c`; there the minidriver of 8.3 serves the pad.
7. **USBWIN 1.3 gaps:** drag lock and pinch are carried from `nt/src/ptp.c` with notices and provenance rows, used with the author's approval as the maintainers report it; the helper `rdchmon` is written anew. For the DOS and 9x engine (`winusb9x/ptp.c`), which needs both features too, the plan is to port them from the carried NT code, so no further 1.3 file is read; USBWIN 1.3 has a counterpart at `src/core/ptp.c` (seen by listing only), and if the port proves difficult the maintainers are asked to extend the carry decision to it. Carried 1.3 code may bear on how the engine is later offered to the USB repositories (Stage 7); the maintainers decide that then.
8. **The Control Panel form:** the applet first; the Mouse Properties tab added per Windows version once verified, opening the same UI; an x64 tab build for 64-bit Windows (11.5).
9. **Consumer and system keys** (volume, media, sleep, power) from I2C keyboards are mapped in the first release, wherever the system has a matching key (8.2).
10. **An I2C keyboard in the 2000 and XP text-mode setup (F6):** an OEM text-mode set is planned after Stage 4 (Stage 4c). It needs the platform's I2C controller in text mode too.
11. **Parity:** keep all rows of section 15.
12. **The rename into the final layout** is done at the move (Stage 1), by the rewrite (section 5, 13.2).
13. **The platform's input work during the move:** frozen from the merge of the move until the removal branch, with recorded critical fixes landing in both copies. With decision 3 the shared files are not copied, so only the moved input code is frozen. Which fix is critical is the maintainers' call at the time; the lane that owns the fix lands it in both copies.
14. **A Precision Touchpad presentation on Windows 10 (superseded by decision 25):** none, and the bounded spike is withdrawn with Windows 10.
15. **Names:** the SMBus PCI device is `SMBus Touch Pad Controller (RDC)` on both 9x and 2000 and XP, and the pointer is `SMBus Touch Pad (RDC)` (replacing `SMBus Touch Pad Mouse (RDC)`). Approved with them: `HID over I2C Keyboard (RDC)`, `HID over I2C Mouse (RDC)`, `PS/2 Pointing Device (RDC)` for the 9x devnode, `RDCHID.386`, the INF names, `RDCHMON.EXE`, `Keyboards and Pointing Devices (RDC)`. All names of 12.6 are approved, including `RDCHIDC.SYS` and `RDCHIDC.INF`.
16. **The DOS and 3.x client:** one settings library, a DOS text program and a 16-bit Windows program (11.2).
17. **SMBus pad ids:** the platform interface plus the manual fallback on NT 3.1 and 4.0, the PnP ids on 2000 and later, nothing on 9x (9.5).
18. **The pointer driver and INT 33h:** one pointer driver per machine, with rdc-usb-dos owning the pointer-source contract and, when both DOS drivers are loaded, INT 33h (7.7 rules 3 and 5; the role split for IRQ 12, the 8042 aux port and the INT 15h C2h answers is main's design clarification of this decision). rdc-usb-dos's facts are cited in 7.7.
19. **`/NOI2C`** stays the platform's ("no controller"); winhid adds `/NOHIDI` for the client alone. Both are in the DOS row of 12.2 and in row G13.
20. **Critical fixes** are a process note under 13: see decision 13.

21. **The spike cases (superseded by decision 25):** the Windows 10 spike is withdrawn.

22. **TrackPoint registers (19.11):** all of them in the first release, with the variant limits; the Stick page gets an Advanced group.
23. **When TrackPoint settings are written (19.11):** only what the user set, again after reset and resume; the IBM safety toggles are forced to their defaults at detection.
24. **A stick or TrackPoint whose driver another party owns (19.11):** winhid leaves it alone.

25. **The upper cutoff (maintainers):** the first release is DOS through Windows 7. Windows 8, 8.1 and 10 are out of scope; Windows 10 is a possible later extension if users ask. The Windows 8.0 `hidi2c` filter (Stage 4b, `RDCHID8.SYS`, "Touch Pad Filter (RDC)") and the Windows 10 Precision Touchpad research spike (Stage 6) are dropped. Decisions 6, 14 and 21 are superseded.

26. **Setup and the settings client (maintainers):** rdc-winhid ships its own Setup, one top-level `SETUP.EXE` for each Windows level, which starts the installer for that level (Windows 95, 98 and Me; Windows 2000 to 7; Windows NT 3.1 to 4.0). It makes no desktop shortcuts and puts its items in the Start menu only (a Program Manager group on NT 3.x). Windows 1.x to 3.x keeps `winsetup.c` and is deferred with DOS. The settings client is the standalone program "RDC WinHID Settings" with a Control Panel applet that opens it; there is no Mouse Properties tab (this replaces decision 8 and the tab part of 11.5; row 5.4 of the roadmap is dropped). Calibration is reached from its Touch screen page. DOS and Windows 1.x to 3.x are deferred until rdc-usb-dos is ready. Row I8 of 15.7 follows: a Start menu item and, on 3.x, a Program Manager group, no desktop shortcuts.

## 18. Records this one relies on

Platform records 0001 (the 9x host), 0002 (the NT host) and 0004 (one driver per function), copied under `docs/from-platform/`. They say what was true where they were written; this record amends them for what moves: the input functions become this repository's and the platform host loses them.

## 19. Pointing sticks (amendment)

The maintainers asked that pointing-stick drivers be fully supported. Section 3 to 15 covered only sticks that share a pad's port (P7, B8, the SMBus F03 function, the Stick page). This section adds the standalone TrackPoint and the other aux sticks, makes the pad-family matrix explicit, says which route serves SMBus and I2C sticks, and gives per-system rows, the client mapping, a model and proof rows. It amends the rows named; nothing else of the record changes.

Sources: the TrackPoint command and register names and values below are from Linux's `drivers/input/mouse/trackpoint.h` and the detection and register sequence from `trackpoint.c`, both public and allowed as references; they were read for this amendment. Each byte sequence is re-checked against the QEMU model and, where there is one, hardware before it is built (19.8). No vendor code or document is used. Code that follows Linux keeps that statement in its file and its `NOTICE.md` row.

### 19.1 Kinds of stick

| Kind | What it is | Today |
|---|---|---|
| A. Pad pass-through stick | The stick sits behind a Synaptics, ALPS v2 or ELAN pad and reaches the host through the pad's packets or its pass-through port | Carried (P7) |
| B. Standalone TrackPoint | A TrackPoint on the 8042 aux port with no pad (many ThinkPads have no touch pad) | Works as a plain PS/2 mouse; no detection, no registers, no press to select, no middle-button scrolling: gap |
| C. Stick-only aux devices with the TrackPoint protocol | Sticks from other makers that answer the TrackPoint read-ID command with their own variant (below), including stick-only ALPS parts | Same as B: gap |
| D. Other aux sticks | Sticks that answer nothing beyond the plain PS/2 mouse protocol | A plain PS/2 mouse; the engine's software stick path applies (gain, middle-button scrolling) where the stick shows its buttons |
| E. SMBus stick (RMI4 F03) | The Synaptics stick behind the SMBus pad | Carried (P10) |
| F. I2C HID stick | A stick presented as a HID mouse or pointer collection on an I2C HID device | Carried as a HID mouse (P18); no stick settings |

### 19.2 Detection of kinds B and C

The order follows Linux's `psmouse_extensions` (`psmouse-base.c`), which was read for this amendment: the pad probes first (Synaptics, ALPS after a disable-and-reset, ELAN), then the TrackPoint read-ID, and only then a full reset and the IntelliMouse and Explorer knock sequences. Linux puts TrackPoint before TouchKit and FSP, and its comment says of the FSP probe that it upsets TrackPoint devices (the read-ID then times out). So: (1) after the pad probes find nothing, the driver sends the TrackPoint read-ID command (0xE1) and reads two bytes, the variant and the firmware id, before any knock sequence of winhid's own. (2) If a TrackPoint answers, the knocks are skipped: it reports three-byte packets with no wheel, and the middle-button scroll is software. (3) If 0xE1 is rejected (0xFE or 0xFC) or times out, the driver waits a bounded time, then does a disable-and-reset and a full reset before the knocks, as Linux does for a device that the earlier probes confused; a plain mouse that answers a variant outside the list is left a plain mouse (kind D). No probe known to upset TrackPoints runs before 0xE1. The 9x route and the NT 3.x and 4.0 driver still send the knocks first ([issue 0008](../issues/0008-trackpoint-read-id-after-the-wheel-knocks.md)). The variants from Linux v6.12 `trackpoint.h`: 0x01 IBM, 0x02 ALPS, 0x03 ELAN, 0x04 NXP, 0x05 JYT Synaptics, 0x06 Synaptics. Variant 0x07 JYT NDT comes from Linux commit `ce8010f1` (no release tag yet). So the stick-only ALPS parts and the other makers' sticks of kind C are detected by the read-ID answer, not by their pad protocol. The probe runs once per start and after a reset, in the same order on every line: on NT 3.x and 4.0 the driver owns the aux port; on 2000 and later the filter sees the packets and sends the commands through the routine the pad probes use; in DOS and on 9x the aux code of the DOS core or `ps2.c` does, and in DOS the probe does not run while a DOS mouse driver is mid-sequence through the BIOS (the pad code's existing guard applies).

### 19.3 What a TrackPoint offers, and what is software

Hardware (through the device's registers, from `trackpoint.h`; the maintainers decided that every register of that header comes in the first release, question 22): command prefix 0xE2; write register 0x81; the read register command is named 0x80 in the header (framing below); toggle 0x47; power-on reset 0x7F. Registers holding a value, with the header's power-on default in brackets: sensitivity 0x4A (0x80), negative inertia 0x4D (0x06), speed 0x60 (0x61), reach 0x57 (0x0A, the Z-axis press backup), drag hysteresis 0x58 (0xFF), minimum drag 0x59 (0x14, the minimum force that starts a drag), threshold 0x5C (0x08, the minimum Z press), up threshold 0x5A (0xFF, the Z press that generates a click), press sharpness 0x5E (0x26), Jenks curvature 0x5D (0x87, the minimum curvature for a double click), drift time 0x5F (0x05, hands-off time before drift correction). Toggles (register, mask): press to select 0x2C, 0x01; packet source tag 0x20, 0x80 (`TP_TOGGLE_SOURCE_TAG`, used only by the safety step below); middle button disable 0x23, 0x01; external pointing device disable 0x23, 0x02; two-handed mode 0x2D, 0x01; skip back (suppress movement after a drag release) 0x2D, 0x08. The header has further toggles that are protocol internals and not settings (burst mode, the alternate hard transparency method, sticky two-handed mode, the packet source tags, drift correction): they are not exposed. The variants other than IBM have a limited feature set: sensitivity and press to select only (Linux applies only those two to them); the client shows the rest disabled for them. The IBM variant exposes all of the above.

Software (in our engine, as the pad pass-through sticks already have it): middle-button scrolling (the stick moved with the middle button held scrolls, one wheel detent per `STICK_STEP` counts; a middle button pressed and released with no motion is a middle click), software gain, the stick's own buttons mapped by the button table, and on or off. The TrackPoint's own packets are standard three-byte PS/2 packets, so they enter the same relative path (`PtpRelative`).

The register read and write framing (the byte order after 0xE2, and the acknowledgement of each byte) is taken from `trackpoint.c` when the module is written and checked against the model before it is trusted, not fixed here from memory. Two points of that file are recorded now: the header marks `TP_READ_MEM` 0x80 as not used by Linux's driver, whose read sends the location after the 0xE2 prefix and reads one byte back, so the first line above that calls 0x80 a read register is the header's name only; and the toggle routine accepts only locations 0x20 to 0x2E.

**Write rule and the safety step (main's design decision under decision 23).** The rule the maintainers decided stays: only the settings the user set are written, and again after every reset, resume and mode change that resets the aux port (DOS and Windows 3.x re-apply them after the BIOS or the mouse driver resets the device, as the pad code already reprograms a pad); a setting never set leaves the device's own value. Linux does not work that way and the earlier text of this section was wrong to say so: `trackpoint.c` runs a power-on reset (0x7F) on the IBM variant at detection, and when the variant is not IBM or the reset failed it writes every available value, and on IBM when the device is not in its power-on state it first forces three toggles, two-handed, source tag and middle-button disable, to their defaults, because they can make the device unusable with the driver (the source tag changes bit 3 of the first packet byte, the PS/2 sync bit). A TrackPoint whose toggles were changed before winhid starts (a warm boot from another system, the maker's driver, firmware) could produce packets the decoder rejects. So winhid adds one step at detection, without the power-on reset so that the stick's own values otherwise stay: on the IBM variant it forces those three toggles to their defaults, then applies the user's settings. Linux forces them only on the IBM variant, because only the IBM variant has those attributes available; winhid does the same and forces nothing on the other variants. If a user then sets two-handed mode or disables the stick's middle button, that choice is applied after the forced default, by design; `Restore defaults` or `StickEnable` undoes it, and if packet decoding loses sync after such a setting is applied, the driver falls back to the defaults for that session and logs it.

### 19.4 Kind A: the pad-family matrix

| Pad family | How the stick arrives | Carried | Stick hardware registers |
|---|---|---|---|
| Synaptics (PS/2) | Pass-through packets (the W = 3 packets, `StickPacket`), or stick buttons wired to the pad | Yes (P7) | Through the pad's pass-through port with the pad's framing, as Linux's `synaptics.c` does; the variant of the TrackPoint behind it is read through the pass-through, and its registers follow that variant (older ThinkPad sticks behind a Synaptics pad may be the IBM variant, newer ones other variants: not assumed). Gap, Stage 2 and 3 |
| ALPS v2 | The DualPoint stick as z = 127 packets, bare PS/2 packets and interleaved PS/2; the pass-through port (`AlpsPassthrough`); a shared button state for pad and stick | Yes (ALPS v2 work) | None. The pass-through mode does not lead to the stick: Linux's `alps.c` enters it to send the glidepad's tapping and absolute mode commands, and it has no command route to the stick. The stick keeps its own values; software settings only |
| ELAN (Elantech) | The TrackPoint packets the protocol carries | Yes (P7) | Through the pad where the protocol passes commands, as Linux's `elantech.c` does; not assumed here: read in Stage 2 |
| Synaptics, ELAN over SMBus | RMI4 F03 (Synaptics) and ELAN's report | Yes (P10) | Not carried by the platform's `smbtp`; in Linux the RMI4 F03 function is a PS/2 pass-through behind which the TrackPoint probe can bind, so register access is possible later (a later-work item); software settings only until then |
| Other ALPS generations | Not carried | No | Not claimed |

### 19.5 Kinds E and F: SMBus and I2C HID sticks, per system

- **SMBus F03 (kind E).** Served by winhid's SMBus driver on every system that has it: Windows 3.x enhanced mode, 95, 98, Me and NT 3.1 to 7. In DOS and in 3.x real and standard mode the pad stays on PS/2 and its stick comes through the PS/2 pass-through as kind A.
- **I2C HID sticks (kind F).** Served by the HID class transport (the `RDCHIDC.SYS` minidriver) on 98 first edition, 98 SE, Me, 2000, XP, Vista and 7; by the direct routes (the HID mouse walk) on 95, NT 3.x and 4.0, DOS and 3.x. Windows 8 and later are out of scope (decision 25). A stick is a HID mouse collection to the engine; the software settings apply on the minidriver route only if `RDCHIDC.SYS` rewrites a stick's mouse reports through the engine, which is part of the output-contract item 3 of 8.3 (Stage 4); until it does, only Windows' own settings apply on that route. There is no standard register access, so hardware settings apply only if the device exposes them through HID feature reports (the descriptor says so); otherwise the software settings apply.

### 19.6 Per-system rows

| System | A: pad pass-through | B, C: standalone TrackPoint (detection, registers, press to select) | Middle-button scrolling and click | E: SMBus F03 | F: I2C HID stick |
|---|---|---|---|---|---|
| DOS | Yes, in the DOS core's aux code | Planned: detected at load; registers applied at load and after resets; press to select | Planned: as the wheel API and cursor keys, through the core | No (PS/2 pass-through only) | Direct route, software settings |
| Windows 1.x, 2.x, 3.x real and standard | As DOS, through the mailbox | As DOS | As DOS | No | Direct route, software settings |
| Windows 3.x enhanced | Yes (`ps2.c` on IRQ 12) | Planned, as `ps2.c` | Planned | Yes | Direct route (the winhid VxD client) |
| 95 | Yes | Planned | Planned | Yes | Direct route |
| 98 first edition, 98 SE, Me | Yes | Planned | Planned | Yes | The minidriver (8.3) |
| NT 3.1 to 4.0 | Yes (`ntps2.c`) | Planned in `ntps2.c` | Planned | Yes | Direct route (private ports) |
| 2000, XP | Yes (the `i8042prt` filter) | Planned in the filter | Planned | Yes | The minidriver (Stage 4); the moved children before |
| Vista, 7 | Yes | Planned | Planned | Yes | The minidriver |

### 19.7 The client's Stick page against each kind

The Stick page keeps its settings and shows, per device, which are available and where each lives. The columns are keyed on the variant read from the device (as Linux keys on `variant_id`), for any kind: a stick behind a pad or standalone gets the column of its variant; a device with no read-ID answer, or one on SMBus or I2C, gets the last column. The page has a main group and an "Advanced" group (collapsed by default) so the page stays usable with the full register set.

| Setting (name) | Group | Variant other than IBM (ALPS, ELAN, NXP, JYT, Synaptics) | IBM variant | No read-ID answer (kind D), SMBus, I2C |
|---|---|---|---|---|
| Sensitivity (`StickSensitivity`, 0 to 255) | Main | Hardware register 0x4A | Register 0x4A | Not available: shown disabled with the reason |
| Press to select (`StickPressSelect`) | Main | Toggle 0x2C | Toggle 0x2C | Not available (no pressure data) |
| Speed (`StickSpeed`) | Main | Not available (limited variant) | Register 0x60 | Not available |
| Inertia (`StickInertia`) | Main | Not available | Register 0x4D | Not available |
| Pointer gain (`StickGain`, percent) | Main | Software | Software | Software |
| Scroll with the middle button (`StickMiddleScroll`) | Main | Software | Software | Software |
| Stick on or off (`StickEnable`) | Main | Software gate | Software gate | Software gate |
| Reach (`StickReach`) | Advanced | Not available | Register 0x57 | Not available |
| Drag hysteresis (`StickDragHyst`) | Advanced | Not available | Register 0x58 | Not available |
| Minimum drag (`StickMinDrag`) | Advanced | Not available | Register 0x59 | Not available |
| Threshold (`StickThresh`) | Advanced | Not available | Register 0x5C | Not available |
| Up threshold (`StickUpThresh`) | Advanced | Not available | Register 0x5A | Not available |
| Press sharpness (`StickZTime`) | Advanced | Not available | Register 0x5E | Not available |
| Double click curvature (`StickJenks`) | Advanced | Not available | Register 0x5D | Not available |
| Drift time (`StickDriftTime`) | Advanced | Not available | Register 0x5F | Not available |
| Stick's own middle button (`StickMiddleButton`) | Advanced | Not available | Toggle 0x23, 0x01 | Not available |
| Two-handed mode (`StickTwoHand`) | Advanced | Not available | Toggle 0x2D, 0x01 | Not available |
| Skip back (`StickSkipBack`) | Advanced | Not available | Toggle 0x2D, 0x08 | Not available |
| External pointing device (`StickExtDevice`) | Advanced | Not available | Toggle 0x23, 0x02 | Not available |

Each hardware setting has its power-on default (19.3) as the value "Restore" returns to. The names above are new setting names; `StickEnable`, `StickGain`, `StickPressSelect` and `StickMiddleScroll` exist (12.1). A value not set means "leave the device as it is". Where hardware and software meet (a variant other than IBM has no speed register), the page shows the software gain only.

User-visible text. Approved (maintainers): the page name `Stick`; the labels `Sensitivity`, `Speed`, `Inertia`, `Press to select`, `Scroll with the middle button`, `Pointer gain`, `Stick on`; the messages `Not available for this stick.` and `Set in the stick itself.` Approved (maintainers): the group name `Advanced`; the labels `Reach`, `Drag hysteresis`, `Minimum drag`, `Threshold`, `Up threshold`, `Press sharpness`, `Double click curvature`, `Drift time`, `Stick's own middle button`, `Two-handed mode`, `Skip back`, `External pointing device`, and the button `Restore defaults` (shown on the Advanced group, returning the registers to the values of 19.3).

### 19.8 The model, and proof rows

A QEMU PS/2 TrackPoint model, planned like the ALPS model (`alpspad`): a device that answers the plain mouse protocol, the read-ID command with a variant and a firmware id (IBM, and ALPS as a limited variant, selectable), the register write and read commands with a small register file that holds every register and toggle of 19.3 with the header's defaults, power-on reset, and a middle button and motion. The model lets the host tests and the guests check every byte sequence of 19.2 and 19.3 and that settings are written only when set and again after a reset. A model of a stick behind a pad is the existing pad models' pass-through. Hardware (a ThinkPad with a TrackPoint and no pad, and one with a pad and a stick) confirms; it is not the gate.

The model treats `FF` as a PS/2 protocol reset. It discards queued aux
output before replying and keeps the TrackPoint registers. `E2 7F` and
machine reset restore the register defaults. All three preserve the
write counters. On host `FE`, the model replays the last data payload
or a standalone response such as a bare ACK. Plain PS/2 commands clear
pending motion except for Read Data, which consumes it, and Resend,
which preserves it. The QMP button mask represents physically held
buttons and is cleared only by machine reset. The model applies 2:1
scaling only to streaming packets in plain-mouse fallback. This is a
model choice made without a reference because no IBM TrackPoint
specification was available. Set Sample Rate accepts
the PS/2 rates and Set Resolution accepts values 0 through 3. Both
answer an invalid byte with `FE`, then `FC` if the retry is also invalid.
After `FC` the model returns to command mode with the previous value.
Snapshots retain the resend payload and either pending retry and reject
impossible command phases. Versions 1 through 3 restore an invalid
rate as the default of 100. Version 4 and later reject invalid rates.

The headless QMP proof reads the reset replies and registers, resets
with unread stream packets, reads the resend payload and both retry
sequences, and checks motion and button state after standard commands.
It saves and restores pending remote motion, a TrackPoint command
argument, the resend payload and each retry phase.

Proof rows (added to the stages of section 16):

| Where | What is read |
|---|---|
| Host tests (Stage 1 and 2) | The detection, the register framing and the "write only what is set" rule against the model, for the IBM and the ALPS variants; middle-button scrolling and click; a plain mouse that rejects 0xE1, and one that times out on it, stays a plain mouse and is reset before the knocks; the safety toggles forced at detection on the IBM variant and the write rule of 19.3 |
| NT 3.51, 4.0 (Stage 2) | A stick-only TrackPoint moves the pointer; sensitivity changed and read back; press to select toggled; middle-button scroll |
| 2000, XP, Vista, 7 (Stage 2) | The same through the `i8042prt` filter; a pad with a stick (model) keeps its stick through the filter |
| DOS, Windows 3.x real, standard, enhanced (Stage 3) | The same through the DOS core; the registers re-applied after the BIOS or the mouse driver resets the device |
| 95, 98 first edition, 98 SE, Me (Stage 3) | The same through `ps2.c`; install, take-over and uninstall leave the device as found |
| 98 first edition to 7 (Stage 4) | An I2C HID stick model through the minidriver: moves, buttons; software settings |

### 19.9 Stages

- **Stage 1:** the TrackPoint module is written new from `trackpoint.c` and `trackpoint.h` as references (it is not part of the move). Both Linux files are GPL-2.0-only, so a module that follows them keeps that statement: its SPDX line is `GPL-2.0-only`, not the repository's `GPL-2.0-or-later`, with its `NOTICE.md` rows (`AGENTS.md`); with its host tests and the QEMU model; `NOTICE.md` rows for the Linux-derived parts. The QEMU TrackPoint model (`qemu-models/hw/input/tpstick.c`) and its QMP reading script (`qemu-models/tests/tpstick_qmp.py`) follow the same rule.
- **Stage 2:** the module in `ntps2.c` and the `i8042prt` filter; the Stick page's hardware settings and the NT proof rows; the pass-through register access for Synaptics pads (19.4).
- **Stage 3:** the module in the DOS core, `ps2.c` and the winhid VxD; the DOS and 9x proof rows.
- **Stage 4:** the I2C HID stick proof through the minidriver.
- **Stage 5:** the Stick page in full (19.7), with its text approved.

### 19.10 Parity rows this adds or changes

P7 and B8 stay as carried for kind A; the new rows are in 15.2 and 15.4 (P22 to P24, B12). USBWIN 1.3 handles a standalone TrackPoint only as a plain PS/2 mouse (it waits for slow resets), so P22 to P24 and B12 go beyond 1.3 and are not parity gaps.

### 19.11 Decisions (maintainers)

22. **How much of the TrackPoint's register set.** Decided: all of it, in the first release (19.3 and 19.7): sensitivity, speed, inertia, reach, drag hysteresis, minimum drag, threshold, up threshold, press sharpness, Jenks curvature, drift time, press to select, middle button, and the other user-meaningful toggles of the header (two-handed, skip back, external device). Variant limits stay: a stick of a variant other than IBM exposes only what it supports. The client shows the extra controls in an "Advanced" group.
23. **When hardware settings are written.** Decided: only the settings the user set are written, and again after a reset or resume (19.3). Main's design decision under it: at detection the IBM variant's three safety toggles (two-handed, source tag, middle-button disable) are forced to their defaults, without a power-on reset, so the packet sync bit holds.
24. **A TrackPoint or a stick behind a pad that another driver owns** (Windows' own driver, or the maker's, for a pad or a standalone TrackPoint). Decided: winhid leaves it alone.

## 20. Amendment: the layout and the driver model (maintainers)

Two decisions of the maintainers, made after this record was accepted. Where they differ from an earlier section, this section governs, and the earlier text is left as history.

### 20.1 The layout

All OS-independent code is in `src/core`; each platform has one folder holding all its code (DOS and the 9x VxDs are separate folders, `src/dos` and `src/vxd`); protocol code that is compiled into both the DOS core and the VxD is in `src/core`; tests sit in a `test/` folder beside the code they test.

| Path | Holds |
|---|---|
| `src/core` | The gesture engines (`ptp.c`), the HID parsers, the touch core and the descriptor builder (record 0002), the settings tables, the PS/2, SMBus and I2C protocol decoders; one subfolder per subject, each with its `test/` |
| `src/dos` | The DOS resident driver (loader, INT 33h, the `.MOD` modules, the 8042 queue) and the Windows 1.x to 3.x real and standard mode pointer pieces, which run through it; the DOS and Windows 3.x client and helpers; the installer of the DOS line |
| `src/vxd` | Windows 3.x enhanced mode and 95, 98 and Me: the VxDs, the VMOUSE and `mouse.drv` glue, the wheel program, the installer of the 9x line |
| `src/nt` | The NT 3.1 to 7 kernel drivers, with their INFs, REG and REGINI files and build files |
| `src/wdm` | `RDCTOUCH.SYS` only (record 0002) and its INF |
| `src/win32` | The Win32 clients and helpers: the 9x and NT builds of the configuration client, the agent, the touch API library |
| `src/include` | The interfaces shared by the folders above |
| `qemu-models` | The QEMU 11.x device models for the HID tests: added source files, build patches and a README (maintainers); the older `test/qemu` copies beside the code stay where they are |
| `tests`, `scripts`, `releases`, `docs` | As in section 5; guest scripts and rigs stay in `tests/guests` |

This replaces the table of section 5; `src/dos` and `src/vxd` keep their names but now hold what this table says. The old-to-new path of every moved file is in `docs/provenance/path-map.txt`. The existing `ps2`, `smbus` and `i2chid` code, the engines and the touch files move with their history kept: a pure move commit made with `git mv`, with no content change, then a fix-up commit for build scripts and include paths, with the host tests green after each (slice T1b of record 0002). The decoders are then taken out of the mixed files into `src/core`, one commit per function (PS/2, SMBus, HID over I2C), each with its host tests (slice T1c, before any touch driver slice). A file that today holds both a protocol decoder and OS code moves whole into its platform folder; taking the decoder out into `src/core` is a content change and is slice T1c, one commit per function, so the move itself stays a move. The provenance tables (`source-files.tsv`, `path-map.txt`) and the paths in `NOTICE.md` follow in the same slice.

T1b made the layout move and recorded the old and new paths in `docs/provenance/path-map.txt`.

### 20.2 The driver model: VxD and NT kernel drivers, WDM for USB touch only

The DOS resident driver (`src/dos`), the VxDs (`src/vxd`) and the NT drivers (`src/nt`) serve every bus (PS/2, SMBus, HID over I2C, serial touch), as the code does today. The one WDM HID minidriver of this repository is `RDCTOUCH.SYS`, for USB touch devices (record 0002). Consequences for this record:

- Section 8.3 and decision 5 (a HID class minidriver `RDCHIDC.SYS` for I2C keyboards, mice, pads and touch screens on 98 first edition to 7) are superseded. `RDCHIDC.SYS` and `RDCHIDC.INF` are not built. The approved names stay approved but unused.
- I2C HID on 95, 98, Me and Windows 3.x enhanced mode is served by the winhid VxD, by the direct routes of 8.2 (the 95 row applies to 98 and Me as well). On NT 3.1 to 4.0 it is `RDCHIDI.SYS` with its private ports. On 2000, XP, Vista and 7 it is the moved NT function driver of Stage 2 with its `Keyboard` and `Mouse` children bound to `kbdclass` and `mouclass` (`wdmhidi.c`); it is not replaced in Stage 4.
- The open items of 8.3 (the devnode-creating VxD for 98 and Me, the `mouse.drv` coexistence through the HID class, the touch screen and pen output contract of the minidriver) are moot. The `mouse.drv` contract of 7.7 applies to 98 and Me as to 95. The Stage 0 item "the devnode-creating VxD for 98 and Me" is dropped.
- Stage 4 (section 16) is read as: keyboards and mice by the direct routes and the NT drivers, with no minidriver; its proof rows for 98 and Me are those of 95; roadmap tasks 4.4 and the I2C stick row through the minidriver (4.7) are amended to the VxD and NT routes.
- Touch screens and pens over I2C (P15, P16, P21) are served by the engine of record 0002 inside the VxD and the NT drivers, which give absolute pointer events through the pointer path of each system (`MOUSE_MOVE_ABSOLUTE` on `mouclass`, the VxD's pointer service).

## 21. Scheduling note (maintainers)

Scheduling (maintainers): Windows 95, 98, Me, 2000, XP, Vista and 7, and Windows NT 3.1, 3.5, 3.51 and 4.0, come first across the whole repository. DOS and Windows 1.x to 3.x (real, standard and 386 enhanced mode) are deferred until rdc-usb-dos is ready. This changes the order of the work only; the scope of this record and of record 0001 is unchanged. In section 16, the Stage 3 items for DOS, Windows 1.x to 3.x and the 3.x enhanced mode VxD, and the DOS and 3.x client of Stage 5, move behind the 95 to 7 and NT 3.1 to 4.0 work; the 95, 98 and Me items of Stage 3 do not.

## 22. Amendment: LPSS I2C functions of class 1180h

Intel's LPSS I2C controllers are PCI class 0C80h on Bay Trail and Braswell and class 1180h on Broxton, Gemini Lake, Sunrise Point and later; class 1180h also covers thermal, UART and SPI functions that no driver here may claim or write. The I2C route (DOS, 3.x enhanced mode, 95, 98 and Me, the PLAT VxD, its INF and its Device Manager name) therefore takes a function as an I2C controller by one rule, `i2c_pci_class` of the platform's `dwi2c.c`:

- class 0Ch, subclass 80h: as before;
- Intel, class 11h, subclass 80h, and a device id on the NT driver's list (`lpssids.h`, from Linux intel-lpss-pci): an I2C controller;
- no register of a function is read or written before that test.

The Windows 9x INF binds by `PCI\VEN_8086&DEV_xxxx` for each listed id (a `PCI\VEN_8086&CC_1180` entry would also bind the thermal, UART and SPI functions of class 1180h, which the 9x enumerator reports). The NT route already matches by device id. The platform's 9x host record (`docs/from-platform/design/0001-9x-host.md`, section 13) carries the same rule. This amendment takes effect with the pin bump that brings `i2c_pci_class`.


## 23. Amendment: the pin follows the platform's Stage 0 interfaces

The platform's Stage 0 (its record 0006) and its I2C 1180h work changed the controller and client interfaces that the 9x and DOS copies here are built from. The pin moves to a platform commit that has both, and the copies follow the platform's lifecycle contract, not a reduced form of it:

- **Controller and client calls.** `i2c_stop_owner` returns whether the stop completed or was deferred behind in-flight transfers, `i2c_bus_off(int hw)`, `i2c_suspend_owner`, `i2c_suspend`, revoked grants and the busy transfer result `I2C_XFER_BUSY` (a busy controller issued no part of the transfer, so the poll leaves the read due). The client, the owner start and stop paths, the Plug and Play batch and the DOS core call them as the platform's do (platform record 0006, sections 2.2 and 2.2.1; its 9x host record). The lifecycle layer `i2cif.c` is referenced from the platform, not copied.
- **VxD start and stop.** The quiet start, the start gate and admission close at shutdown, suspend and stop as separate paths (`pnp_park_owners(suspend)`), deferred stops that finish at a later start, the guarded VMM state query, and the service table with the capability marker are the platform's, with this repository's touch additions kept.
- **DOS core at this stage.** Record 0018 section 3.4 later retired the local mixed-image build. The capability marker, the event ring and the module loader are built into the move-check DOS core from the platform's files (`evring.c`, `modload.c`), referenced; the loader fork carries the platform's version literal and capability word, and `capcheck.py` here compares them with the pinned `winapi.h` and `platid.inc`.
- **Tests.** The module tests stage the platform's `i2cif.c`, its header and its two test files; the stub bus header that used to shadow `i2cbus.h` is gone. The VxD life test is the platform's, but its I2C part (`tvxdi2c.inc`, a fork kept in step) builds this repository's `i2c.c` and `corent.c`, with a counting stub for the touch host, and adds touch cases: a stop between polls, a revoked bus, and APM suspend and resume, each with a touch screen attached. The cases include a stop that arrives while the poll reads the device (deferred until the poll returns, the platform's in-tree hold), a stop during touch_start's registry read (the start is cancelled and every touch host created is reset), a busy mode write at start in owner and in legacy mode, and a device model that answers only a valid RESET and accepts only the exact mode packet. The DOS event ring tests, the module loader tests and the loader's ring and extension layout check run from the platform's test sources against this repository's loader fork (`ringcheck.py` now reads the pinned platform loader after the R5 retirement), and the LPSS id list check runs on this repository's `PLATDEV.INF`. A touch mode write that meets a busy bus is not a failure: the owner start is retried (in legacy mode the mouse path stays), and after a RESET or a mouse report in touch mode the write is kept and sent again.

The copies are still the platform's own VxD identity (`PLAT`, id 6D41h, init order 015000000h) and still carry the controller. Becoming the winhid VxD proper (id 6D42h, name `RDCHID  `, init order 015000001h, `HID_Plat_Arrived`, the client of the platform's table through `register_client`, no controller of its own, the I2C client as a `.MOD` over the event ring) is Stage 3 and Stage 4 work (sections 7.4 and 16), not part of this pin bump.
