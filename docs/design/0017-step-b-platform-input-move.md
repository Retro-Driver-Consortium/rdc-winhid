<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0017: Step B - the remaining platform input moves to rdc-winhid

Status: Proposed

## 0. Changes in this revision

| Finding | Change | Sections |
|---|---|---|
| H1 pairings with winhid images that predate Step B | A Step B floor per winhid image, checked by platform Setup with the shared classifier; P1 and P2 keep `/NOKBC`, `/NOPS2`, `/NOSMB` and `/NOTP` as no-op tokens and the `/NOKBC` A20 order; a pairing matrix with both install orders, both uninstall orders and platform downgrade | 4.3, 4.5, 5 (P1, P2, P4) |
| H2 module location | `RDCHI2C.MOD` lives in winhid's own directory, named to the loader by a path entry in `/M:`; the token is added on every loader that takes path entries; a missing or refused module is logged and skipped; amendments to platform 0008 sections 1 and 4.1 requested | 3.2, 4.4, 8 |
| H3 removal rows shared sources | Each row retires an image variant by link map; a source is deleted only when no shipped variant links it; the DOS and 3.x rows retire the shared mouse driver and wheel helper together | 6 |
| H4 DOS module channels | DOS module interface 1.1: a capability import, a peer block published by winhid's resident for settings and calibration, and an evidence and snapshot area written back by the module | 3.3, 5 (P1, W2) |
| H5 release 1 lanes | W1 split into W1a (new files only, starts now) and per-caller wiring after each owning lane merges; W3, W4 and W5 start after their owning lanes merge or go to them as requests; W3 reduced to admission and binding; dependency lists corrected | 5 |
| M1 keyboard inventory | Corrected: the platform has no I2C keyboard on DOS, 3.x or 9x. The maintainers decided that I2C keyboards on DOS and Windows 1.x to 3.x are in Step B as new function, designed here | 2.1, 2.3, 3.4, 5 (K1 to K3) |
| M2 DOS pairing guard | The client-free DOS pair uses WIN_VERSION 0123h, so the loader's offset 72 check keeps the pair matched | 4.1, 7.1 |
| M3 3.x Setup rows | Platform Setup does a stock or OEM handback only where it owns `mouse.drv` and no winhid image at the floor is staged, otherwise warns and refuses unattended; winhid's binding is winhid's own pending continuation; P1 fails the mailbox cleanly and P2 fails PM functions 1 to 4; the load order is by Init_Order | 4.4, 5 |
| M4 NT detection | Named detection per image and system, fail-closed configuration check on NT 3.x; W5 legs on NT 3.51, 4.0 (3.1 where it boots), XP x86 and XP x64 | 4.2, 5 |
| M5 SMBus host sources | The platform's SMBus host and pad sources retire; `plat_smb_bus.c` stays platform-owned and pinned; amendments to platform 0008 section 2.1 and 0007 question 30 requested | 2.7, 6, 8 |
| M6 legs | W3's leg runs on the P1 pair with the module loaded; a Windows 3.1 standard-mode leg in W2; "zero 8042 accesses" is a link-map fact, not a guest leg | 5 |
| M7 3.x enhanced with an INPUT PLAT.386 | Switch-based takeover of PS/2 and SMBus when the platform serves no I2C function; RDCHID.386 reads PLAT's effective option word | 4.2, 4.4 |
| L1 | No DOS development marker; Setup decides by manifest and hash, the runtime by the word | 4.1 |
| L2 | Evidence source named per system; unknown bits; suffix words listed | 4.1 |
| L3 | P3 legs read the upgrades from 0.1.0.0 and 0.2.0.0 | 5 |
| L4 | `platnt.sys` stays as a reduced legacy I2C development provider | 6 |
| L5 | A FreeDOS boot-profile leg in W4 | 5 |
| L6 | The DOS INTERIM row says what waits for the platform upgrade (exit 4, next step named) | 4.4 |
| L7 | Detection of platform input services does not depend on the NT version | 4.2, 7.10 |
| L8 | P3 reaches users only with P4's 9x row | 5 |
| Questions | 7.1 uses 0123h; 7.6 and 7.11 changed; the others carry the conditions stated in review | 7 |

Second round:

| Finding | Change | Sections |
|---|---|---|
| R1 older winhid against a CLIENT_FREE platform | Slice W0, for release 1 on 0.0.1.0: `RDCHID.386` declines input only for an INPUT or unreadable word, the DOS resident's 8042 gate admits a valid word at 0122h or later with INPUT clear or with `/NOKBC`, with fixtures for 0123h/8000000Eh and 0.3.0.0/80000002h. Until a winhid with W0 is installed, P4 refuses the CLIENT_FREE upgrade wherever winhid owns the pointer route. The matrix has a W0 column and corrected cells | 4.3, 4.5, 5 (W0, P4) |
| R2 downgrade on 3.x and the runtime rule | winhid writes the no-op `/NOPS2 /NOTP /NOKBC /NOSMB` on every generation; the runtime rule reads only the effective switches | 4.2, 4.4, 4.5 |
| R3 undefined bits | Undefined bits are ignored; the platform is asked to change ownership only through bits 0, 1 and 4 and the version, with new bits append-only facts | 4.1, 8 |
| R4 keyboard unit | K1 is record 0012's split: `src/core/hid/hidkeyboard.c` from `hidparse.c` and `hidin.c` and `src/core/hid/hidwalk.c` as the one walker, under 0012's method and decisions D-HID-15 to D-HID-17; `hid_mouse_*` kept as a wrapper over `hidwalk`; D-I2C-15 lands before LED output | 3.4, 3.5, 5 (K1) |
| R5 physical keys and rdc-usb-dos | The observer is specified: INT 15h AH=4Fh on DOS, `VKD_Filter_Keyboard_Input` on 3.x enhanced, with the modifier hold-back rule; K2 declines its 8042 route while `RDCUDOS.SYS` is resident; request to rdc-usb-dos | 3.4, 5 (K2, K3), 8 |
| R6 lock LEDs in Windows real and standard mode | LED verdict in K2's standard-mode leg; the Win16 helper supplies the lock state when the BIOS flags do not track Windows | 3.3, 3.4, 5 |
| R7 peer slot | The resident retries the publication from its poll | 3.3 |
| R8 PrintScreen framing | The unit has one ring output mode that emits the whole framed sequence as one group; the resident only queues bytes | 3.4, 8 |
| R9 MODPATH in the INPUT cell | Dropped | 4.5 |

Third round:

| Finding | Change | Sections |
|---|---|---|
| T1 hold-back placement on DOS | The resident keeps per-source set 1 state parsed from the groups and the physical modifier set, and makes both hold-back decisions; resets queue break groups for held keys; the unit's writer-failure rule loses no break; one rule table `kbdhold.tsv` for the resident and `RDCHID.386`, tested from K1's fixtures | 3.4, 5 (K1, K2, K3) |
| T2 AH=4Fh availability | AH=C0h feature byte 1 bit 4 probed at init; without it the limit applies with an evidence line | 3.4, 5 (K2) |
| T3 own bytes | Matched by order; a mismatch counts as physical; the race stated | 3.4, 5 (K2) |
| T4 3.x observer | `VKD_Filter_Keyboard_Input` is not a 3.x service; the observer is a `VPICD_Virtualize_IRQ` hook that wraps VKD's IRQ 1 procedure where it qualifies; otherwise the stated limit with its DRAFT `docs/using/` line | 3.4, 5 (K3) |
| T5 lock-state staleness | The helper's source expires after three helper periods | 3.4 |
| T6 W0 and the release | Question 7.12 records the maintainers' decision: W0 is in release 1 | 7.12 |
| T7 W0 DOS gate | Spelled out with its grouping; 0121h and unmarked pairs refuse with `/NOKBC`, with fixtures | 4.2, 5 (W0) |

Fourth round:

| Finding | Change | Sections |
|---|---|---|
| U1 the 3.x IRQ 1 wrapper | Port 60h read only while an I2C keyboard is attached; the `KeyboardObserver` setting (DRAFT name) turns it off; default is question 7.13; 3.0 falls to the limit, confirmed by K3; the hook needs VKD to virtualize IRQ 1 in `Device_Init` | 3.4, 5 (K3), 7.13 |
| U2 expiry of an injected byte | Ends by observation (byte seen, or status bit 0 clear without the hook seeing it); a late equal byte counts as the resident's | 3.4 |
| U3 3.x lock state | System VM from `RDCWHL.EXE`'s `GetKeyState` source with the staleness rule; BIOS flags for DOS boxes; LED verdict in K3's leg | 3.4, 5 (K3) |
| U4 hook effect | Decided at the end of `Device_Init`, written as an evidence line | 3.4, 5 (K3) |

Fifth round: V1, question 7.13 is a recorded decision with the default 1 in
3.4 and the settings table, the bench reading owed but not a gate, and a
DRAFT `docs/using/` line; V2, W0's `/NOKBC` branch stays closed until the
ring reader opens it, the order line, the W2 row, the pairing matrix per
system and the W0+ring guest leg (4.1, 4.2, 4.5, 5). After the fifth
round, the W0 row names the function 20h and `PLAT_Get_Version` read and
its fixtures (5).

Maintainers' decisions after the fourth round: the DOS ring reader of
record 0010 slice 2 is in release 1 (4.3, 4.5, 5, and the reader rule in
3.4); `KeyboardObserver` defaults to on (3.4, 7.13).

## 1. What this record decides

Record 0001 section 14 removes the input code from rdc-platform-drivers in
two steps. Step A (PS/2, SMBus and the pad on 95, 98 and Me) is merged in
both repositories: the reduced `PLAT.VXD` 0.2.0.0 reports 80000012h, and
`RDCHID.VXD` serves the PS/2 and SMBus devices and, through its own client
over the platform's bus table, the I2C HID devices once the platform has no
I2C client of its own.

This record is Step B. It moves the input that is still in the platform
for DOS, Windows 1.x to 3.x (real, standard and 386 enhanced mode) and
Windows NT 3.1 and later into this repository, and it finishes the 9x line
by retiring the platform's interim I2C client. By the maintainers'
decision it also adds I2C HID keyboards on DOS and Windows 1.x to 3.x,
which the platform never had: new function, not a move (section 3.4). It
decides:

- what the platform serves today on each system, and what this repository
  already has for it (section 2);
- which winhid binary serves each device class, how it reaches the bus
  without platform input code, the DOS module interface it needs, the
  keyboard routes, and how the shared core is reused (section 3);
- the coexistence rules, the Step B floors, what each Setup refuses or
  migrates, and the pairing matrix (section 4);
- the slices, what host tests and the full gate prove, and the behaviour
  that needs a guest reading (section 5);
- the per-system retirement of the platform's input code and what proves
  it safe (section 6);
- the open questions with recommended answers (section 7), and the
  amendments it asks of other records (section 8).

Maintainers' decisions this record applies:

- Step B starts now, in parallel with the first winhid release, and does
  not change the work of the release 1 lanes. A Step B slice that touches a
  file a release 1 lane owns starts after that lane merges, or goes to that
  lane as a request (section 5).
- The platform's input code is frozen: real defect fixes only. It is
  retired per system once winhid covers that system and passes its
  readings.
- I2C HID keyboards on DOS and Windows 1.x to 3.x are in Step B.
- USB input on DOS and Windows 1.x to 3.x stays out of scope until
  rdc-usb-dos settles its interface. Only non-USB input is in scope.
- Proper over deferring; a limit only where it is technically impossible.
  One shared mechanism over duplicate fallbacks.

Records this one relies on: winhid 0001 (sections 7, 8.2, 9 and 14,
amended by 20.2), 0002 (touch), 0006 (diagnostics), 0007 (`RDCHID.VXD`),
0008 (NT images), 0010 (DOS and 3.x slices), 0011 (Setup), 0012 with its
supplements (common core), 0013 (calibration); platform 0006 (sections 3,
4 and 7), 0007 (sections 8.4 and 12 step 1c, question 30), 0008 (platform
Setup) and 0009 (public bindings).

## 2. Inventory

Paths are the platform's at its dev branch unless they start with `src/`
in this repository, which is said each time. "Word" is the capability word
of platform record 0006 sections 3 and 4.1: bit 0 INPUT, bit 1 BUS, bit 2
RING, bit 3 EXT, bit 4 INTREE_I2C, bit 5 I2C_SUFFIX, bit 31 VALID.

### 2.1 DOS

| | Today in the platform | Already in winhid |
|---|---|---|
| Binaries | `PLATDRV.SYS` with `PLATCORE.BIN` (DOS Step A draft merged), WIN_VERSION 0122h, word 8000001Fh (VALID, INPUT, BUS, RING, EXT, INTREE_I2C). | `RDCHDRV.SYS` and `RDCHCORE.BIN`: the resident PS/2 mouse, pad and stick path with its own multiplex id (record 0010 slices 0 and 2, host readings in `docs/testing/s2-dos-ps2.md`; guest reading 3.1-R owed). |
| Devices | I2C HID pointers only: mice, pads (the engine in `ptp.c`), screens and pens as a plain pointer. No I2C keyboard: `i2c.c` calls only `ptp_*` and `hid_mouse_*`, and `plat_key` is reached only from `wheel_to_keys` (`platdos.c`). Built with `-DNO_SMBUS -DPLAT_DOS_CORE`; no SMBus, no PS/2 pad. | PS/2 aux, pads (Synaptics, ELAN, ALPS v2) and sticks. No I2C client yet; no SMBus (record 0001 P10: SMBus is enhanced-mode only). |
| Interfaces | Without `/NOKBC`: the 8042 injection queue (D3h aux packets, D2h wheel keys), INT 15h C2h tracking (`src/host/9x/dos/winstor.asm`), `plat_mouse` in `platdos.c`. With `/NOKBC`: the event ring (`src/host/9x/core/evring.c`, INT 2Fh AL=08h) at source 10h. No INT 33h of its own. | The ring reader of record 0010 slice 1 (designed). The hosted `.MOD` client is designed in record 0010 slice 1 (A-prime of record 0001 section 7.5) and not built. |
| Source files | `src/i2c/i2chid/i2c.c` (client and controller in one core), `src/host/9x/core/hidmouse.c`, `src/common/winusb9x/ptp.c`, `src/host/9x/core/corent.c`, the loader `winstor.asm`, `dosent.asm`, `win30x.inc`, `platdos.c`, the module loader `src/host/9x/core/modload.c`. | Recorded forks in `src/dos` (loader, `platdos.c`, `core/corent.c`, `core/hidmouse.c`), the client fork `src/core/i2chid/dos9x/i2c.c`, the engine `src/core/engine/dos9x/ptp.c`. |

### 2.2 Windows 1.x, 2.x and 3.x real and standard mode

| | Today in the platform | Already in winhid |
|---|---|---|
| Binaries | `PLATMO12.DRV` (`win/winmouse.asm` with `-DOLDWIN`, linked into `WIN100.BIN` or `WIN200.BIN` by PLATINST), `PLATMOU.DRV` as `[boot] mouse.drv`, `PLATWHL.EXE`. Platform 0008 section 2 keeps them out of the Step A packages and leaves an installed route in place. | `src/dos/win`: the forked `winmouse.asm` and wheel helper, to be built as `RDCMO12.DRV`, `RDCMOU.DRV` and `RDCWHL.EXE` (record 0010 slice 3 and section 5). |
| Devices | Those of the DOS core (2.1). No keyboard of its own; the PS/2 keyboard is Windows' `KEYBOARD.DRV`. | Those of `RDCHDRV.SYS`. |
| Interfaces | The resident mailbox (`CBF_MBOX`, INT 2Fh AL=03h). | The resident mailbox of `RDCHDRV.SYS`; with rdc-usb-dos present, `RDCUMOUS.DRV` and the pointer-source contract (record 0001 section 7.7 rule 3, record 0011 section 10). |

### 2.3 Windows 3.x 386 enhanced mode

| | Today in the platform | Already in winhid |
|---|---|---|
| Binaries | `PLAT.386` 0.1.0.0, word 80000013h (VALID, INPUT, BUS, INTREE_I2C), loaded by `PLATDRV.SYS`'s 1605h startup information; Setup writes `[386Enh] mouse=*vmd`. No Step A `PLAT.386` exists or is planned (platform 0008 section 3). | `RDCHID.386`, the static image of record 0010 slice 4: id 6D42h, init order 0A0000001h, the PS/2 path, the INI writer gate (task 8.19). It declines input when a PLAT or WINUSB V86 entry exists (`src/vxd/rdch386host.c`, `platform_present`). |
| Devices | PS/2 mouse, Synaptics, ELAN and ALPS PS/2 pads (`src/input/ps2tp/ps2.c`, `ps2tp.c`, `kbc.c`); SMBus pads on i801 (`src/smbus/smbtp/smbtp.c`); I2C HID pointers. No I2C keyboard: the `VKD_Force_Keys` sink (`vxd_kbd_sink`, `platvxd.c`) forwards PS/2 keyboard bytes that the aux code read, nothing else. | PS/2 mouse, pads and sticks. SMBus, I2C pointer and I2C touch are record 0010 slices 4 and 8, designed and not built. |
| Interfaces | PM API 1 to 4 callback to `PLATMOU.DRV` (non-WIN9X branch of `platvxd.c`), VPICD IRQ 12, the INT 15h V86 hook (`vxd_int15`). The bus table through INT 2Fh AX=1684h BX=6D41h and V86 function 20h (system VM only). | The same pointer PM API on 6D42h, shared with `RDCHID.VXD`. The V86 function 20h lookup at `Init_Complete` is designed (record 0010 slice 4). |

### 2.4 Windows 95, 98 and Me (Step A done; the remainder)

| | Today in the platform | Already in winhid |
|---|---|---|
| Binaries | `PLAT.VXD` 0.2.0.0, word 80000012h, with the interim I2C client (`i2c.c`, `ptp.c`, `hidmouse.c`) forwarding to `RDCHID` service index 2. The client-free build 0.3.0.0, word 80000002h, is reserved: `PLAT_NO_INTREE_I2C` exists only in `platver.rc`, `platvxd.c`, `vxdent.asm` and a test fixture, and no such image is built. V86 functions 3, 4 and 21h and the PS/2 backups stay until Step B (platform 0006 section 7.1). | `RDCHID.VXD` with PS/2, SMBus (`RDCSMBD.INF`, the host in-image) and its own I2C client and touch engine over `PLAT_Get_Bus_Interface`. `src/vxd/coexist.c` holds the client while INTREE_I2C is set and admits it when it is clear. |

The approved I2C touch guide names `PLAT.VXD` 0.3.0.0 as the first build
without an I2C client. Step B includes building and shipping it (slice P3).

### 2.5 Windows NT 3.1 to 4.0

| | Today in the platform | Already in winhid |
|---|---|---|
| Binaries | `platps2.sys` (replaces `i8042prt`, keyboard and pointer ports, pad peer `\Device\PlatPs2`), `platsmb.sys` (SMBus host and pads, peer `\Device\PlatSmb`), `plati2c.sys` (controller, Base group), `plathidi.sys` (HID over I2C pads, screens, pens and keyboards, no named device); `platnt.sys`, the combined development image, not shipped. All 0.1.0.0, installed by hand from REG and INI files. | `RDCPS2.SYS`, `RDCSMB.SYS`, `RDCHIDI.SYS` (record 0008), the skew rule (record 0008 section 7.2) and the NT Setup takeover of `platps2`, `platsmb` and `plathidi` (record 0011 sections 7.1 and 9, slices S4 to S6). |
| Interfaces | `\Device\KeyboardPortN` and `\Device\PointerPortN` with `CONNECT_DATA` to `kbdclass` and `mouclass`. I2C through `\Device\PlatI2c` and `IOCTL_PLAT_I2C_QUERY` (0x801). | The same ports; `RDCHIDI.SYS` opens `\Device\PlatI2c` through the pinned `i2cif.c`. |

### 2.6 Windows 2000 and later

| | Today in the platform | Already in winhid |
|---|---|---|
| Binaries | WDM builds for XP x86 and XP x64 only: `platps2.sys` (upper filter of the `i8042prt` mouse), `platsmb.sys` (function driver of `PCI\CC_0C05` with a `PLATSMB\Mouse` child), `plati2c.sys` (controller and bus driver of `PLATI2C\HID` children), `plathidi.sys` (on those children, with `PLATHIDI\Keyboard` and `PLATHIDI\Mouse`). The XP images can be installed by hand on 2000 or 7. Windows 8 and later are out of scope (decision 25). | WDM `RDCPS2`, `RDCSMB` and `RDCHIDI` with their INFs, for 2000 to 7 x86 and x64. |
| Interfaces | `IRP_MN_QUERY_INTERFACE` with `PlatI2cInterfaceId` on the `PLATI2C\HID` child. | The same query from `wdmhidi.c`. |

The platform's Step A NT packages are already provider-only (platform 0008
section 2). On NT, Step B moves no function: it retires the platform's
input sources and images, and it moves installed machines off the 0.1.0.0
input images.

### 2.7 What the platform keeps

| Service | DOS | 3.x enhanced | 9x | NT |
|---|---|---|---|---|
| I2C controller, GPIO, ACPI, the bus table | `PLATCORE.BIN`, `.MOD` import `PLAT_SVC_BUS_IF` | `PLAT.386`, V86 function 20h | `PLAT.VXD` service 1 | `plati2c.sys`: `\Device\PlatI2c` query, WDM interface |
| Event ring, `.MOD` loader, peer slot (3.3) | `PLATDRV.SYS` resident | not used | not used | not used |
| SMBus host access | none | the source binding `plat_smb_bus.c`, platform-owned and pinned, linked into the winhid image (platform 0009 section 2.5) | the same, in `RDCHID.VXD` | the same, in `RDCSMB.SYS` |
| PS/2 controller | none (the loader's A20 switch only, platform 0006 section 7.2) | none | none | none |
| PCI relocation | `pci-4g` | `pci-4g` | `pci-4g` | `platrel.sys` |

The platform has no runtime SMBus host and no 8042 service on any system
after Step B. Its SMBus host and pad sources retire (section 6); the claim
adapter `plat_smb_bus.c` stays with the platform as the one source of SMBus
access, referenced by winhid's images.

## 3. Target design

### 3.1 Which binary serves each device class

| System | PS/2 mouse, pad, stick | SMBus pad | I2C HID mouse and pad | I2C HID screen and pen | I2C HID keyboard (new) |
|---|---|---|---|---|---|
| DOS | `RDCHDRV.SYS` | not served (P10) | `RDCHI2C.MOD` hosted by `PLATCORE.BIN`, delivered by `RDCHDRV.SYS` | `RDCHI2C.MOD`, plain absolute pointer (P15) | `RDCHI2C.MOD`, delivered by `RDCHDRV.SYS` (3.4) |
| Windows 1.x and 2.x | `RDCMO12.DRV` over the `RDCHDRV.SYS` mailbox, or rdc-usb-dos's INT 33h | not served | as DOS | as DOS | as DOS |
| Windows 3.x real and standard | `RDCMOU.DRV` over the mailbox, or `RDCUMOUS.DRV` through the pointer-source contract | not served | as DOS | as DOS | as DOS, D2h only (3.4) |
| Windows 3.x enhanced | `RDCHID.386` | `RDCHID.386` | `RDCHID.386` over `PLAT.386`'s table | `RDCHID.386` with the touch engine (record 0010 slice 8) | `RDCHID.386`, `VKD_Force_Keys` (3.4) |
| 95, 98, Me | `RDCHID.VXD` | `RDCHID.VXD` | `RDCHID.VXD` | `RDCHID.VXD` | outside Step B |
| NT 3.1 to 4.0 | `RDCPS2.SYS` | `RDCSMB.SYS` | `RDCHIDI.SYS` | `RDCHIDI.SYS` | `RDCHIDI.SYS` (existing) |
| 2000 to 7 | `RDCPS2.SYS` filter | `RDCSMB.SYS` | `RDCHIDI.SYS` | `RDCHIDI.SYS` | `RDCHIDI.SYS` (existing) |

`RDCHI2C.MOD` is the name of the DOS I2C client that record 0010 section 5
lists as ".MOD" (question 7.5, decided by the maintainers).

### 3.2 Bus access without platform input code

Each winhid client binds the published platform interface of its system,
as `RDCHID.VXD` binds `PLAT_Get_Bus_Interface` at Step A, and none calls a
platform input function.

- **DOS.** `PLATDRV.SYS` loads `RDCHI2C.MOD` from a path entry on its `/M:`
  list, for example `/M:C:\RDCHID\RDCHI2C` (question 7.6). The module stays
  in winhid's own directory, beside `RDCHDRV.SYS`, and is verified by
  winhid's manifest only. The platform loader takes an entry with a drive
  or a backslash as a path stem and appends `.MOD`; a bare name still
  resolves beside `PLATDRV.SYS`. A loader that takes path entries sets a
  new capability bit, MODPATH (bit 6, proposed; the platform assigns it).
  The loader already logs a missing or refused module and goes on with the
  next one (`load_modules` in `winstor.asm`, `refuse` in `modload.c`); P1
  keeps that and adds its fixture. The module imports interface 1.1 of
  section 3.3, registers as a bus client after `init`, and writes pointer,
  absolute and key entries to the ring with its own source ids. Winhid's
  resident drains the ring in its INT 08h and 28h poll (record 0010 slice
  1). Neither core calls into the other. The request-queue fallback stays
  unused unless the record 0010 slice 1 spike fails, which needs its own
  amendment.
- **3.x enhanced.** `RDCHID.386` takes the table through INT 2Fh AX=1684h
  BX=6D41h and V86 function 20h in the system VM at `Init_Complete`,
  validates signature, size, version and mapping, and takes the image
  reference (platform 0006 section 3). SMBus goes through `plat_smb_bus.c`
  linked into `RDCHID.386`, as `RDCHID.VXD` does on 9x (question 7.4).
  While enhanced mode runs, the DOS module is shut down by the platform's
  hand-over (`FN_SHUTDOWN`) and resumed on exit; the ring is reset by its
  generation rule (platform 0006 section 4.3).
- **9x.** Unchanged from Step A.
- **NT.** Unchanged: `\Device\PlatI2c` with the v1 query on NT 3.1 to 4.0,
  `PlatI2cInterfaceId` on WDM. The logical tables of platform 0009 slices I
  and J are task 8.34; Step B neither waits for them nor blocks them, and
  the platform keeps the v1 routes until task 8.34 has moved every client.

When the platform is absent or too old, the I2C functions report their
missing dependency (record 0001 section 9.4); PS/2 and SMBus work without
it.

### 3.3 DOS module interface 1.1

The module interface of platform 0006 section 4.2 (header version 1,
interface 1.0, imports 1 to 9) gives a module no capability word, no
settings or calibration source and no path for refusals or snapshots. The
platform line also loads before `RDCHDRV.SYS` (record 0011 section 10), so
the resident is not there when the module's `init` runs. Interface 1.1
adds, as part of P1 and W2:

| Import | Returns | Use |
|---|---|---|
| 10 `PLAT_SVC_CAPS` | A pointer to a constant `{u16 version; u16 size; u32 word}` of the running pair | The module's `init` refuses unless version is 0123h or later and the word is CLIENT_FREE (4.1). |
| 11 `PLAT_SVC_PEER` | A pointer to a constant peer slot in the platform's resident extension: `{u32 signature; u16 version; u16 size; u32 owner; u32 linear; u32 length; u32 generation}` | The module finds winhid's peer block through it. |

The platform fills the peer slot through the next free function of its
INT 2Fh API (the platform assigns the number), called by `RDCHDRV.SYS` at
its init with an owner id ('RDCH'), the linear address and the length of
the block, and with zero at its exit. The platform stores and returns the
values and never reads the block: it holds no knowledge of winhid's data,
as with the VxD table pointer of AL 0Ah. `PLAT_MOD_IF_MINOR` becomes 1. A
loader at interface 1.0 refuses imports 10 and 11 ("unknown or unavailable
import"), logs it and skips the module, so the token is safe on every
loader (section 4.4).

**The peer block** is winhid's, in `RDCHDRV.SYS`'s resident memory,
versioned and length-checked:

| Part | Writer | Content |
|---|---|---|
| Header | resident | Signature 'RDHB', version 1, size, the offsets and sizes of the parts below |
| Settings | resident | The values the module reads, by id, from the one settings table (`src/include/rdchset.tsv`, `touch-settings.tsv`), with a sequence word that is odd while the resident writes |
| Calibration | resident | Record 0013's fit record per touch source, under the same sequence word |
| Lock state | resident | Num, Caps and Scroll Lock with their source (BIOS flags or the Win16 helper, 3.4), under its own sequence word |
| Evidence | module | Refusal records and device evidence in record 0006's format (bounded count), and the module snapshot that record 0010 slice 6 needs, with the module's own sequence word |

Rules. The resident fills the settings and calibration at its init, from
its own settings file, and again after the client or Setup changes them
through its INT 2Fh API. It publishes the peer slot at its init; when the
platform is not yet resident then (a reordered `CONFIG.SYS`, a menu block
that loads the platform later, or an `INSTALL=` line), it retries the
publication from its INT 08h poll until the platform answers, and again
after the platform's 1606h exit notification if the slot reads zero. The
module copies them at a poll when the
sequence is even and the same before and after the copy. Until the first
complete copy the module registers its client but starts no device: no
power-on, reset or mode switch, no ring entry. Without a published block it
stays idle and logs once through `kprintf` that no winhid resident is
present. The module writes evidence only; the resident reads it under the
module's sequence word, so either side may interrupt the other (INT 08h
against INT 28h) without a torn read. No keyboard byte or key state is ever
written to the evidence part (record 0010, build baseline).

### 3.4 I2C HID keyboards on DOS and Windows 1.x to 3.x (new function)

The platform never delivered I2C keyboards on these systems (2.1, 2.3).
This is new function under the maintainers' decision. Record 0001 section
8.2 gives the routes and record 0010 slice 7 the states. This section is
the design that slice 7 asks for before coding.

**One keyboard translation, shared.** Record 0012d already names the unit
and its split: `src/core/hid/hidkeyboard.c` owns the keyboard layout, the
report ID and boot conversion, the LED payload and the key diffing, split
from NT's `hidparse.c` (layout, boot conversion, LED payload) and `hidin.c`
(`MapUsage`, diffing, repeat), and `src/core/hid/hidwalk.c` owns the one
descriptor walker. Slice K1 makes that split under record 0012's method
(frozen traces first, then one commit per decision id) and its decisions:
D-HID-15 (report roles, bounded result and report-length checks), D-HID-16
(the set 1 tables and transition rules, with the PrintScreen fixture across
modifier changes and a host key-event adapter) and D-HID-17 (key ownership,
timer configuration and observable LED completion). It also rebases
`hidmouse.c`'s walk onto `hidwalk`, keeping `hid_mouse_*` as the wrapper
0012d asks for, so the DOS module and `RDCHID.386` carry one walker for
pointer and keyboard collections, never two. D-I2C-15 (the I2C keyboard
report path with retry and length validation before LED writers are
enabled) lands before K2 or K3 enables LED output. No second keyboard
parser or walker is written; NT keeps its behaviour through its golden
traces.

The NT I2C LED writer uses the output register when present. Otherwise,
it uses SET_REPORT (Output) through the command and data registers per
HID over I2C 1.0 section 7.2.2. The command carries the report ID and,
as for feature reports, the data field repeats it before the report
bytes. The output-register path checks wMaxOutputLength against the
report and length word. Devices without an output register advertise
zero for that limit. The command path checks its own buffer capacity.
An empty report or missing required registers causes refusal without a
transfer. Both routes return
the bus status to the D-HID-17 service. Host fixtures check the command
bytes for unnumbered, numbered and escaped IDs, limit and register
refusal, status and retry. The frozen input traces retain their ledger.

The unit has two output modes and holds every framing rule of a single
keyboard itself. Its NT mode is the existing one. Its ring mode emits each
key change as one group of ring key entries carrying the complete set 1
byte sequence, including the E0 and E1 prefixes, the PrintScreen fake
shifts E0 2A and E0 AA chosen from its own modifier state, and the six
bytes of Pause. Group boundaries make every group parseable by its
receiver, which is what the hold-back below needs.

**Writer failure.** The unit keeps, per source, the key set it last
delivered. When the group writer refuses a group (ring full), the unit
marks the source dirty and delivers nothing further for it; at each later
poll it computes the difference between the device's current key set and
the last delivered set and emits it as groups, breaks first, until the
writer accepts them. A make for a key released meanwhile is never emitted;
a break is never lost, because the delivered set still holds the key until
its break is accepted. If the ring itself flags overflow, the platform's
resync (below) releases the source's keys in the receiver as well.

**Shared modifiers and the physical keyboard.** The hold-back runs where
the physical keys are seen, in the receiver, not in the module:

- On DOS and in Windows 1.x to 3.x real and standard mode the receiver is
  the resident. It parses each group it takes from the ring into set 1 key
  transitions and keeps, per source, the modifiers and lock keys held and
  the make sequences it delivered and not yet broken. It keeps the
  physical modifier set from its INT 15h AH=4Fh hook. It makes both
  hold-back decisions itself, in the hook (in real mode, inside IRQ 1) and
  in its poll, the poll changing the shared holder bits with interrupts
  disabled around each group's decision.
- In Windows 3.x enhanced mode the unit and the observer are in one image,
  `RDCHID.386`, which keeps the same state.

One rule applies to both directions: a modifier or lock-key break, from
the physical keyboard or from an I2C source, is delivered only when no
other holder of that key remains; otherwise it is suppressed and only the
holder's bit is cleared. A physical break suppressed in the hook is
consumed (the hook returns carry clear); a suppressed I2C break group is
not queued. Makes always pass, as a keyboard repeats makes. When a source
is reset (a ring resync entry, a changed generation, a detach, or
enhanced-mode exit), the receiver queues the break groups for every key
that source still holds, under the same rule. The rule is one table,
`src/core/hid/kbdhold.tsv` (state of the key's holders, event, action),
from which the build generates the C table that `RDCHID.386` and the K1
reference use and the NASM include that the resident's real-mode hook
uses. K1's fixtures run every row through the C reference, and K2's
execution fixtures run the same vectors through the resident's code.

| System | Observer of physical keys | Limits |
|---|---|---|
| DOS | The resident's INT 15h AH=4Fh hook, which the AT BIOS INT 9 handler calls for every scan code when INT 15h AH=C0h reports feature byte 1 bit 4. The resident probes that bit at init. Its own injected bytes are told from physical ones by order: the first IRQ 1 byte after its D2h data write is its own if it equals the injected value; otherwise, it counts as physical and the injected byte stays expected. The expectation ends by observation, not by time: when the byte arrives (a late byte equal to the pending injection counts as the resident's own, however long IRQ 1 was delayed), or when the controller's status bit 0 reads clear while the hook never saw the byte, meaning another program read the port. The resident injects only with the controller's input and output buffers empty, but some controllers admit a keyboard byte between the D2h command and its data; that race is why a mismatch counts as physical, never as the resident's. | Without feature bit 4 the BIOS issues no AH=4Fh: the hold-back covers the I2C sources only, and the resident writes an evidence line saying so. |
| Windows 1.x to 3.x real and standard | The same hook, for as long as Windows' keyboard driver calls AH=4Fh. K2's standard-mode leg reads whether it does. | Where the keyboard driver reads port 60h with no such call, no software sees a physical key before Windows does: the hold-back covers the I2C sources only, with the evidence line and the `docs/using/` line below. |
| Windows 3.x enhanced | `VKD_Filter_Keyboard_Input` is a Windows 95 VKD service, so 3.1 needs another point ahead of VKD. Where the VMM provides `Hook_Device_Service` (the 3.1 VMM), `RDCHID.386` hooks `VPICD_Virtualize_IRQ` at its `Sys_Critical_Init`. Its init order (0A0000001h) is after VKD's, so the hook works only if VKD virtualizes IRQ 1 in `Device_Init`, a later phase than every `Sys_Critical_Init`. When VKD then virtualizes IRQ 1, the hook substitutes `RDCHID.386`'s hardware-interrupt procedure. While no I2C keyboard is attached, or while the observer setting is off, that procedure chains straight to VKD's and never touches the port. While an I2C keyboard is attached and the setting is on, it reads the scan code from port 60h (the data register keeps it for VKD's own read on a standard 8042), applies the rule, and then either calls VKD's procedure or ends the interrupt with `VPICD_Phys_EOI` to consume the byte. Keys `RDCHID.386` forces itself are marked by a reentrancy flag around `VKD_Force_Keys`. At the end of its `Device_Init` `RDCHID.386` records whether the substituted procedure is installed; if not, IRQ 1 was already virtualized before its hook, and it writes an evidence line saying the observer is unavailable on this boot. | 3.0, whose VMM has no `Hook_Device_Service` (K3 confirms it against the 3.0 DDK), a 3.1 where VKD virtualized IRQ 1 earlier, and the setting off all fall to the stated limit: the hold-back covers the I2C sources only, with the evidence line and the `docs/using/` line below. An I/O trap on port 60h is not a second option: VKD already owns that port's trap, and VMM allows one handler per port. |

The second read of port 60h is the risk of the 3.x observer: on an emulated
or SMI-backed controller (USB legacy emulation, some embedded-controller
keyboards) a read can have side effects or a second read can return
something else, which would corrupt the physical keyboard's keys. Hence the
two limits above: the port is read only while an I2C keyboard is attached,
and a setting turns the observer off. The setting is `KeyboardObserver`
(0 off, 1 on), in the settings table with default 1, written by
Setup into `RDCHID.INI` for the enhanced image and into the resident's
settings for DOS. Its `SETTINGS.TXT` line is: "KeyboardObserver: in
Windows 3.1 enhanced mode, keeps Shift, Ctrl and Alt held on the built-in
keyboard while an I2C keyboard is used. 1 = on (default), 0 = off." It is
documented in `docs/using/` with the line: "If
keys of the built-in keyboard repeat, stick or go missing while an I2C
keyboard is attached in Windows 3.1, set KeyboardObserver to 0." The
default is 1 by the maintainers' decision (question 7.13); the reading on a
bench machine with a real controller is evidence still owed, recorded in
`docs/testing/` when taken, and does not gate the default. The DOS
hook needs no such guard: there the BIOS reads the port once and the hook
is only told the byte, so the setting governs the 3.x observer only.

The `docs/using/` line for this limit: "On systems where the
driver cannot see the built-in keyboard's keys first, holding Shift, Ctrl
or Alt on one keyboard and releasing it on the other can release the key
early."

**DOS, Windows 1.x, 2.x and 3.x real and standard mode.** One route: the
module writes its groups to the ring (kind 2); winhid's resident delivers
them through its 8042 queue with D2h, so INT 9, every keyboard TSR and
Windows' keyboard driver on IRQ 1 see a real key. This is the resident's
existing 8042 queue, which already carries the aux and wheel bytes; no
second injection path is added. The ring group framing (a platform
amendment, section 8):

| Field | Value |
|---|---|
| key code | One set 1 byte |
| flags bit 2 | Raw byte entry (the group form) |
| flags bit 3 | Another entry of the same group follows |
| writer | A new module import, `PLAT_SVC_RING_PUT_KEY_GROUP`, writes a whole group or none, within the four reserved entries' rule of platform 0006 section 4.3 |

The release 1 ring reader (record 0010 slice 2) is a version 1 reader of
platform 0006 section 4.3: it delivers relative and absolute pointer
entries and resyncs, and it takes key entries only in the group form above
once K2 lands. Until then, and for any kind or flag it does not know, it
consumes the entry, advances its head and drops it, so an unknown entry
never stalls the ring; the K2 framing adds rows to that reader, not a
second reader. Before K2 no writer sends key entries: the platform's
in-tree client sends pointers only, and the module refuses on every pair
that is not CLIENT_FREE.

The resident reserves queue room for a whole group or none. Overflow
follows platform 0006 section 4.3: a group is never cut, a dropped group
sets the overflow flag and queues a resync, and the resync releases every
key the source holds. Without a working D2h (probed at the resident's init
and coordinated with task 5.11), DOS falls back to the BIOS buffer and the
shift flags (0040h:001Ah, 001Ch, 0017h, 0018h) with INT 16h chained for
extended reads, through the layout table of record 0001 section 8.2; in
Windows real and standard mode the I2C keyboard is refused with a recorded
reason (record 0010 Q29).

**rdc-usb-dos.** `RDCUDOS.SYS` also injects USB keyboard keys through the
8042 with D2h, and two injectors would interleave command and data bytes.
While its resident answers its INT 2Fh signature, K2 declines its 8042 key
route with a refusal record and keeps the pointer routes, until the
rdc-usb-dos contract covers keyboard injection (request, section 8).

**Lock LEDs.** The module reads the lock state from the peer block. In DOS
the resident fills it from the BIOS shift flags at its poll. In Windows
real and standard mode the keyboard driver keeps its own toggle state and
may not update 0040h:0017h; there the Win16 helper (`RDCWHL.EXE`) reads
`GetKeyState` for Num, Caps and Scroll Lock on its timer and passes them
through the resident's INT 2Fh API, and that source takes precedence while
it stays fresh: the helper refreshes it every timer period, and the resident
drops back to the BIOS flags when three helper periods pass without a
refresh, since in standard mode it has no reliable notice that Windows has
exited. K2's standard-mode leg reads the LED verdict with and without the
helper.

**Windows 3.x enhanced mode.** `RDCHID.386` links the same unit and walker
with its I2C client and forces each group through `VKD_Force_Keys`, the sink
its platform fork already has for PS/2 keyboard bytes. Lock state comes from
the owner of the keyboard (`VKD_Get_Kbd_Owner`, confirmed against the 3.0
and 3.1 DDK declarations by K3): for a DOS box, that VM's BIOS shift flags;
for the system VM, whose BIOS flags may not track Windows' keyboard driver
for the same reason as in standard mode, the `RDCWHL.EXE` `GetKeyState`
source through `RDCHID.386`'s PM API, with the same three-period staleness
rule and the system VM's BIOS flags as the fallback. On
enhanced exit every held key is released before the DOS module resumes.

**Windows 95, 98 and Me** keep the routes of record 0001 section 8.2 and
are outside Step B; the shared unit makes them a later binding, not a new
parser.

The parser selects keys and LEDs from the first keyboard application.
It keeps the first 32 explicit local usages, skips zero-size and
zero-count main items and tracks collection depth beyond the seven
saved usages. It saves eight global states and pairs additional
Pushes with their Pops. Truncation, explicit report IDs outside
1 through 255, unmatched Pop or End Collection, and unclosed
collections or Pushes invalidate the descriptor. The keys' report ID
must be indexed. The keys input and selected LED output must each
fit in 65535 bits. See record 0012d for the shared limits.

### 3.5 One core, reused

- `RDCHI2C.MOD` and `RDCHID.386` build the I2C client from
  `src/core/i2chid/dos9x/i2c.c` with `i2c-client.inc`, the source and
  bus-table glue of `RDCHID.VXD`. The DOS build selects the `.MOD` host
  hooks; the client logic is not forked.
- The touch pad engine and the touch core are the files `RDCHID.VXD`
  builds (`src/core/engine/dos9x/ptp.c`, `src/core/touch`); the walker and
  the keyboard unit are K1's `hidwalk.c` and `hidkeyboard.c`, with
  `hidmouse.c` on `hidwalk` (3.4).
  Record 0012's slices (tasks 8.30 to 8.39) later merge the remaining NT
  and dos9x pairs into one core. Step B adds no image that 0012 must then
  merge: each new image is a build of an existing set, recorded in 0012e's
  build contract and checked by task 8.36's single-core link-map audit.
- The DOS module uses the touch core in its plain-pointer profile (P15);
  the 3.x VxD uses the translated profile. Settings are those of the one
  table, carried to the DOS module by the peer block; a system that cannot
  honour a setting says so in `docs/using/`.
- Calibration uses record 0013's store and fit on every system with a touch
  route, carried to the DOS module by the peer block.
- The platform-generation classifier of 4.1 is one source for every driver
  and every Setup, imported by the platform's Setup as it already imports
  `rdchup.c` (platform 0008 section 4).

## 4. Coexistence and handover

### 4.1 One classifier for the platform generation

`src/core/platgen` (new) holds the classifier and the Step B floor table
(4.3). Every winhid driver and Setup, and the platform's Setup, use it. Its
input is the evidence the caller read and the effective options; its output
is one of:

| Generation | Evidence | Meaning |
|---|---|---|
| ABSENT | No signature, DDB, V86 entry, service or file | No platform. PS/2 and SMBus are winhid's; I2C reports the missing platform. |
| INPUT | Version below 0121h, VALID clear, INPUT set, or a platform input image present (NT: `platps2`, `platsmb`, `plathidi` service or file) | The platform serves input. winhid takes over only by Setup's recorded transition (4.4). |
| INTERIM | VALID and BUS set, INPUT clear, INTREE_I2C set: 80000012h, 80000032h (9x); the DOS pair 8000001Fh or 8000003Fh with `/NOKBC` effective | PS/2 and SMBus are winhid's; the platform's client serves I2C through winhid's delivery (9x service 2, DOS ring source 10h). |
| CLIENT_FREE | VALID and BUS set, INPUT and INTREE_I2C clear: `PLAT.VXD` and `PLAT.386` 80000002h or 80000022h; the DOS pair at 0123h with 8000000Eh or 8000002Eh | Bus services only. winhid's I2C client may register. |
| DEVELOPMENT | NT: `platnt` service or file present | Refuse (record 0011 section 7.1). |
| UNKNOWN | Unreadable or inconsistent evidence | Fail closed for the function concerned; leave the other functions alone. |

Evidence per system: DOS, the PL/AT control block (INT 2Fh AL=00h: version
at 4, size at 6, word at 16 after size 20 or more) and the effective
`DEVICE=` options; 3.x enhanced, `PLAT.386`'s `PLAT_Get_Version` service, called only after its V86 function 20h answered with the 'RDCP' signature (the service table is older than function 20h, so that answer proves the call is safe; `PLAT.386`'s V86 API has no function 0, and its PM API cannot be reached from the system VM at `Init_Complete`); 9x,
`PLAT.VXD` service 0 or PM function 0, never the DOS control block while
`PLATDRV.SYS` is resident; NT, the service, file and devnode inventory
(4.2), independent of the NT version. Bits 0, 1 and 4 and VALID decide; a
defined bit that does not change ownership (RING, EXT, I2C_SUFFIX,
MODPATH) is read only by the caller that needs it; an undefined bit is
ignored. Ownership changes only through bits 0, 1 and 4 and the version,
and new bits are append-only facts: the platform is asked to commit to that
(section 8), so a later platform bit never fail-closes a deployed winhid
build. There is no DOS development marker: an early image such
as bf966bd reports the Step A values (platform 0006 section 7.2), so the
runtime goes by the word and Setup goes by the manifest and hashes of the
pair. Versions and words come from the pinned `winapi.h`, `platid.h` and
`platid.inc`, never retyped; `capcheck.py` keeps comparing them.

The input-clear floor is 0122h for DOS and Windows 3.x enhanced mode and
0121h for 9x as shipped at Step A, with each family's INPUT rule applying
below its floor.

The client-free DOS pair publishes WIN_VERSION 0123h (question 7.1). The
loader refuses a core whose offset 72 dword differs from its own version,
so a Step A `PLATDRV.SYS` cannot load a client-free `PLATCORE.BIN`, nor the
reverse, and a mixed pair cannot report CLIENT_FREE while an in-tree client
runs.

### 4.2 Runtime rules

- **One owner per function per boot.** A winhid driver claims a function
  only when the classifier says the platform does not serve it. Where
  evidence cannot exclude the platform, it declines that function with a
  refusal record (record 0006) and keeps the others.
- **DOS.** `RDCHDRV.SYS` owns the 8042 aux port, IRQ 12 and INT 15h C2h when
  the platform's control block holds a valid word at 0122h or later with
  INPUT clear, or with `/NOKBC` effective (record 0001 section 7.7 rule 2,
  extended; slice W0). Spelled out: the control block's size is 20 or more (24 or more when the options are read),
  VALID is set and the version is 0122h or later, AND (INPUT is clear OR
  `/NOKBC` is effective). A 0121h pair, or an unmarked one (version below
  0121h or VALID clear), refuses even with `/NOKBC`, as record 0001 section
  7.7 rule 2 requires. Today's resident refuses to load whenever the PL/AT
  signature answers (`scan_residents` in `src/dos/rdchdrv.asm`); W0 replaces
  that blanket refusal with this gate, and an older or unreadable word keeps
  the refusal. `RDCHI2C.MOD` starts devices only on a
  CLIENT_FREE pair (its `init` refuses otherwise, 3.3); on an INTERIM pair
  winhid's resident keeps draining source 10h. One ring reader: winhid's
  resident.
- **3.x enhanced.** `RDCHID.386` reads `PLAT.386`'s word as 4.1 says, not
  from the mere presence of a V86 entry (slice W0). With the word
  unreadable it declines all input and logs why. With an INPUT word it reads
  the effective option word from the PLATDRV control block through the
  nested V86 INT 2Fh call at `Init_Complete`, and claims PS/2 only with
  `/NOPS2`, `/NOTP` and `/NOKBC` effective and SMBus only with `/NOSMB`
  effective (slice W3; W0 declines under an INPUT word). The rule reads only
  evidence the driver has, the effective switches; Setup's judgement of
  what the platform serves (record 0011 section 9) is Setup's alone. With a
  CLIENT_FREE word, or no `PLAT.386`, it claims PS/2 and SMBus. It binds I2C
  only with a CLIENT_FREE `PLAT.386` (W3).
- **9x.** As at Step A; the client registers once the word is CLIENT_FREE.
- **NT.** Record 0008 section 7.2's skew rule stays, and Step B adds:
  - `RDCSMB` refuses while `\Device\PlatSmb` exists.
  - `RDCHIDI` refuses a `PLATI2C\HID` function that `plathidi` holds: on WDM
    by the function's devnode driver; on NT 4.0 by `\Driver\plathidi`
    through the pinned host's `NtRefDriver`; on NT 3.x, which has neither
    that lookup nor a module query, by a fail-closed configuration check
    (the `plathidi` service present, its Start not 4, and its image file
    present), which declines the I2C function and logs the reason.
  - The same checks run whatever the NT version, so an XP image installed by
    hand on 2000 or 7 is found.

### 4.3 Step B floors

Two levels. A winhid installation is "at the W0 level" when its
`RDCHDRV.SYS` and `RDCHID.386` carry slice W0 (4.2): it then keeps PS/2,
and on 3.x SMBus, next to a CLIENT_FREE platform, but serves no I2C there.
W0 ships in release 1, and with it, by the maintainers' decision, the DOS
resident's event-ring reader of record 0010 slice 2 (built on
`wt/winhid-ring` on top of `wt/winhid-w0`). A release 1 resident admitted
beside a Step A DOS pair with `/NOKBC` therefore drains source 10h and
delivers the platform's I2C pointer, so W0's gate never leaves that pointer
undelivered. It is "at the Step B floor" on a system when it can
serve every function the platform's Step B build stops serving there:

| System | Floor |
|---|---|
| DOS and Windows 1.x to 3.x real and standard | `RDCHDRV.SYS` at or above `HID_STEPB_FLOOR_DOS` (reads the module's ring sources and publishes the peer block), `RDCHI2C.MOD` staged in winhid's directory with its manifest hash, and its `/M:` path entry on every effective line that loads the platform pair; for a Windows tree, `RDCMOU.DRV` or `RDCMO12.DRV` bound, or rdc-usb-dos's driver bound with winhid registered as its source |
| 3.x enhanced | `RDCHID.386` at or above `HID_STEPB_FLOOR_386` (CLIENT_FREE admission and I2C binding) in `[386Enh]` |
| 95, 98, Me | `RDCHID.VXD` at or above the version with CLIENT_FREE admission (the 0.0.1.0 one) |
| NT | None: the platform's NT runtime gives up no function at Step B |

`HID_W0_LEVEL_DOS`, `HID_W0_LEVEL_386`, `HID_STEPB_FLOOR_DOS` and
`HID_STEPB_FLOOR_386` are file versions in `src/include/hidid.h`, set by the
slice that lands the capability (W0, W2, W3) and carried in platgen's floor
table. Platform Setup evaluates the floor
through the imported classifier from winhid's installed record and the
file versions on disk, not from the mere presence of a winhid file.

### 4.4 What each Setup refuses or migrates

The transitions reuse record 0011's journal, consent and recovery rules and
platform 0008's safe-state rules; Step B adds rows, not a mechanism. Each
package writes only its own objects; the other package's work is that
package's pending continuation (exit 4 with the next command named).

winhid Setup writes `/NOPS2 /NOTP /NOKBC /NOSMB` on the platform's line on
every generation, as owned tokens saved for rollback. On an INPUT build they
hand PS/2, the pad and SMBus to winhid; on an INTERIM or CLIENT_FREE build
they are no-ops that P1 and P2 accept and keep. A platform downgrade by any
Setup therefore lands in the switch-based takeover, never in a state where
winhid's driver is bound and declines.

| System and platform found | winhid Setup | Platform Setup (request, P4) |
|---|---|---|
| DOS, INPUT pair without `/NOKBC` | Record 0011 section 9's "DOS PLATDRV.SYS" row: one boot-profile transition adds `RDCHDRV.SYS` and the platform's switches, saved for rollback. | Step B upgrade to the CLIENT_FREE pair when winhid is at the floor on every affected profile. Where winhid below the W0 level owns the 8042 route on a profile: refuse the upgrade, with no consent path, and name winhid's upgrade. At the W0 level but below the floor: the outage warning for I2C, consent with another working pointer, refusal when unattended. |
| DOS, INTERIM pair | Install `RDCHDRV.SYS` with the switches. Add the `/M:` path entry where the loader reports MODPATH. I2C keyboards, touch settings and calibration on DOS wait for the platform upgrade: exit 4, naming the platform upgrade and then `SETUP /RESUME`. | As above. |
| DOS, CLIENT_FREE pair | Add `/M:` with the switches in one transition, stage `RDCHI2C.MOD` in winhid's directory. Refuse a pair whose manifest and marker disagree. | Keep foreign `/M:` entries and every `/NO*` token on its own line changes; exclude foreign modules from its manifest check (platform 0008 sections 1 and 4.1). Uninstall of the platform refuses while a winhid `/M:` entry is on its line, unless winhid's uninstaller has run. |
| 1.x to 3.x real/standard with `PLATMOU.DRV`, `PLATMO12.DRV` or `PLATWHL.EXE` | Replace them with `RDCMOU.DRV`, `RDCMO12.DRV` and `RDCWHL.EXE`, saving originals, unless rdc-usb-dos owns the pointer (record 0011 section 10). | Where winhid below the W0 level owns `[boot] mouse.drv` (or the linked module): refuse the upgrade and name winhid's upgrade. Where it still owns `[boot] mouse.drv` and winhid is below the floor for that tree: hand back to the stock or OEM driver it saved, with the outage warning for the pad and I2C; refuse when unattended. Where winhid is at the floor: leave winhid's binding alone. P1 makes the mailbox (INT 2Fh AL=03h) fail cleanly, so a stale `PLATMOU.DRV` fails its start instead of hanging. |
| 3.x enhanced, INPUT `PLAT.386`, no platform I2C function | Switch-based takeover now: save and set `/NOPS2 /NOTP /NOKBC /NOSMB` on the platform line, add `device=RDCHID.386` in `[386Enh]`, bind `RDCMOU.DRV`. The order of the two VxDs is their Init_Order (0A0000000h, 0A0000001h), not the line order. | Step B upgrade replaces `PLAT.386` with the CLIENT_FREE image when winhid is at the 3.x floor. Where winhid below the W0 level owns the enhanced pointer route: refuse, with no consent path, and name winhid's upgrade. At the W0 level: the outage warning for I2C, refusal when unattended. Where the platform still owns `mouse.drv` and `*vmd`: stock handback with the outage warning, refusal when unattended. P2 makes PM functions 1 to 4 return FFFFh with carry set. |
| 3.x enhanced, INPUT `PLAT.386` serving an I2C function | Stage `RDCHID.386`; PS/2, SMBus and I2C pending the platform upgrade (exit 4, next step named). | As above. |
| 3.x enhanced, CLIENT_FREE or no `PLAT.386` | Full install, with the no-op switches written. | - |
| 9x, INTERIM `PLAT.VXD` | Step A rules (record 0007 section 4). | Step B upgrade to 0.3.0.0 under platform 0008 section 4.2; the restore functions follow question 7.9. |
| NT, `platps2`, `platsmb`, `plathidi` 0.1.0.0 | Record 0011 sections 7.1 and 9. | The bus-only Setup leaves old input services alone and says that winhid's Setup moves them; it never removes `plati2c` while a client uses it without the effect being shown. |
| NT, `platnt` | Refuse (record 0011 section 7.1). | Unchanged. |

### 4.5 Pairing matrix

"Before W0" is an installed winhid without slice W0; "W0" has W0 but is
below the Step B floor (4.3); "Step B" is at the floor. Rows are the
platform generation on the machine after the last Setup ran.

| Platform | No winhid | winhid before W0 | winhid at W0 | winhid at Step B |
|---|---|---|---|---|
| INPUT | Platform serves everything it had | 9x: winhid takes what record 0011 section 9 admits. DOS: the resident refuses beside any platform; 3.x: `RDCHID.386` declines all input beside any `PLAT.386`; on both the platform serves everything it has | As before W0 on 9x and 3.x. DOS: with `/NOKBC` the release 1 resident takes PS/2 and drains source 10h; without it the resident refuses and the platform serves everything | DOS: as before W0; the module refuses on the INPUT pair. 3.x: switch-based takeover (4.2, 4.4) |
| INTERIM | 9x and DOS Step A as shipped | 9x: PS/2 and SMBus winhid's, I2C via service 2. DOS: the resident refuses beside any platform, so the platform serves everything it has | 9x: PS/2 and SMBus winhid's, I2C via service 2. DOS: PS/2 is winhid's under `/NOKBC`, and the I2C pointer comes from source 10h through the release 1 ring reader | As before W0; the module refuses on the INTERIM pair, so source 10h stays the I2C route |
| CLIENT_FREE | No input from the platform; reached only after the outage warning and consent | Not reached through P4, which refuses the upgrade wherever this winhid owns a pointer route (4.4). Reached only by a Setup outside these rules: DOS resident and `RDCHID.386` then decline, and the classifier's log says why | DOS: PS/2 kept, because P1 keeps `/NOKBC` and the A20 order and W0's gate admits the word; I2C idle. 3.x: `RDCHID.386` claims PS/2 and SMBus; I2C idle. Reached after the outage warning for I2C and consent | Every function winhid's |
| DEVELOPMENT | Platform's | winhid refuses | winhid refuses | winhid refuses |
| UNKNOWN | - | Fail closed per function | Fail closed per function | Fail closed per function |

Orders. Install winhid then the platform, or the platform then winhid:
each Setup classifies the other package's state first and lands in one of
the cells above; no cell has two owners of a function. Uninstall winhid
first: winhid's handback restores the saved platform options and bindings
where the platform still serves them, and otherwise the stock or OEM
binding; the CLIENT_FREE platform then serves no input, which winhid's
uninstaller states before it removes anything. Uninstall the platform
first: the platform's uninstaller refuses while winhid's `/M:` entry or a
winhid client of its bus is recorded, or proceeds after showing that the
I2C functions stop and PS/2 and SMBus stay winhid's.

Downgrade. Platform Setup refuses to install a pre-Step-B pair or
`PLAT.386` over a CLIENT_FREE one while winhid at Step B is installed,
unless the user consents after the effect is shown. An older platform Setup
that does not know this rule lands the machine in the INPUT or INTERIM row.
Because winhid wrote the switches on every generation (4.4), an INPUT
`PLAT.386` or DOS pair then runs with `/NOPS2 /NOTP /NOKBC /NOSMB`, and
`RDCHID.386` and the resident take PS/2 and SMBus by the switch rule of
4.2; the module and `RDCHID.386` refuse their I2C functions there. On 3.x
an INPUT build that serves an I2C function delivers it through its own
PLATMOU callback, which no driver has registered while `RDCMOU.DRV` is
bound, so that I2C pointer is lost until the platform is upgraded again;
PS/2 and SMBus keep working.

## 5. Slices

Platform slices (P) are requests to rdc-platform-drivers sent by the
maintainers; this repository does not edit that one. Guest legs run on box
3 only. A slice that edits a file owned by a release 1 lane starts after
that lane merges, or is sent to that lane as a request; the "Owning lane"
column names it.

| Slice | Content | Owning lane, start | Host tests and full gate | Guest reading needed (why a host test cannot show it) |
|---|---|---|---|---|
| W0 | Forward compatibility for release 1, on 0.0.1.0: `RDCHID.386` reads PLAT's word through V86 function 20h with the 'RDCP' signature, then `PLAT_Get_Version`, and declines input only for an INPUT or unreadable word; the DOS resident's gate of 4.2 replaces its blanket refusal of a resident platform. Its `/NOKBC` branch (a platform word with INPUT set) stays closed behind one constant, `HID_PLAT_NOKBC_ADMIT`, which the release 1 ring reader slice sets, so W0 merges alone with no change against shipped platform builds. `HID_W0_LEVEL_DOS` and `HID_W0_LEVEL_386` set. | This lane; no active lane edits `src/vxd/rdch386host.c` or the resident's platform gate (checked on the report and NT Setup branches). | `ts4host` static cases for words 80000013h (INPUT), 80000002h and 80000022h at 0122h, an undefined bit with INPUT clear, absent PLAT, function 20h absent or answering without the signature (no service call made), `PLAT_Get_Version` returning 0121h, and below 0121h with ECX preserved (declined whatever ECX holds), and VALID clear; resident fixtures for 0122h with 8000001Fh with and without `/NOKBC`, 0123h with 8000000Eh and 8000002Eh, 0121h with and without `/NOKBC` (refuses), an unmarked pair with `/NOKBC` (refuses), VALID clear, a short control block, an undefined bit set; paired mutations. Full gate: DOS, 3.x and 9x builds. | `RDCHID.386`'s half needs none: every `PLAT.386` shipped today is INPUT, so nothing changes there. The DOS half changes behaviour against the shipped Step A pair once the `/NOKBC` branch opens: then MS-DOS and FreeDOS with the Step A pair and `/NOKBC`, `RDCHDRV.SYS` with the ring reader, the PS/2 pad, and an I2C pointer delivered from source 10h (relative and absolute, with wheel), the row of record 0001 section 14's Step A list. Test machine A; the ring reader lane runs it, because its slice opens the branch. |
| W1a | The classifier and floor table in `src/core/platgen` (new files only). | None; starts now. | Table tests over every known word, version, option set, suffix word, NT inventory and floor, with paired mutations; built with GCC, flat wcc386 and MSVC 6.0. Full gate: every DOS, 9x, 3.x and NT build at exit 0 (the library is linked by nothing yet). | None. |
| W1b | One wiring commit per caller: `coexist.c` and `rdchup.c`; the NT Setup core; `RDCHDRV.SYS` and the DOS installer; `rdch386host.c`. Each replaces the caller's open-coded test. | After the 9x Setup adapter (task 5.8), NT Setup S4 to S6, record 0010 slices 2 and 10, and slice 4 lanes merge, one each. | The caller's existing fixtures unchanged; a fixture per caller for every generation. Full gate of the caller's targets. | None: no behaviour changes with today's platform builds. |
| P1 | Platform: the CLIENT_FREE DOS pair (WIN_VERSION 0123h; no client part of `i2c.c`, `hidmouse.c`, `ptp.c`, 8042 injection queue, INT 15h C2h tracking or mailbox pointer; the mailbox call fails cleanly; `/NOKBC`, `/NOPS2`, `/NOSMB`, `/NOTP` accepted and kept as no-op tokens, with the `/NOKBC` A20 order kept for every boot); module interface 1.1 (3.3) with the group writer and the raw and group flags of 3.4; `/M:` path entries and MODPATH; skip-on-missing kept with a fixture; `linkcheck --step-b-dos`. | Platform. | Platform `tmodload` (imports 10 and 11, interface 1.0 refusal, path entries, missing and refused modules), `tring`, `capcheck`, pairing fixture for 0122h against 0123h; winhid's W2 tests at the new pin. | Covered by W2's legs. |
| W2 | The module's interface 1.1 side, CLIENT_FREE admission and deferred device start; the peer block in `RDCHDRV.SYS` with its INT 2Fh publication; winhid's module directory and manifest. Consumes record 0010 slices 1 (module), 2 (resident and its ring reader, in release 1 on `wt/winhid-ring`), 6 (snapshot format) and K2 (ring key framing). | After record 0010 slices 1 and 6 merge and the ring reader lane has merged. | Module against `tmodload` and `tring` (bad imports, interface 1.0 loader, late registration, full ring, resync after enhanced exit), peer block sequence fixtures (torn copy, late resident, no resident, settings change), relative, absolute and wheel streams on a stub CLIENT_FREE core and an INTERIM core. Full gate: DOS builds and the 9x builds that share the client. | MS-DOS and FreeDOS with the P1 pair, `dw-i2c-pci` and `i2c-hid` mouse and pad models and the PS/2 pad together: module load from winhid's directory, registration, settings adopted from the peer block, ring delivery, conventional and upper memory. Windows 3.1 standard mode on the same image: `RDCMOU.DRV` fed from the ring. Real loader, XMS or VCPI switch and interrupt timing are not modelled on the host. |
| P2 | Platform: the CLIENT_FREE `PLAT.386` (no `ps2`, `kbc`, `ps2tp`, `smbtp`, I2C client, `ptp`, `hidmouse`, PLATMOU callback, INT 15h hook or `VKD_Force_Keys` sink; PM functions 1 to 4 return FFFFh with carry set; PM function 0 and V86 function 20h kept), version per question 7.1, `linkcheck --step-b-386`. | Platform. | Platform `tvxdlife` for the 3.x path; link-map check; `vxdversion.py`. | Covered by W3's legs. |
| W3 | `RDCHID.386` admission and binding only: CLIENT_FREE admission, the option read of 4.2, the V86 function 20h binding. Consumes record 0010 slices 4 (static image, SMBus), 8 (touch) and K3 (keyboard). | After record 0010 slice 4 merges. | `tvxdlife` static cases for INPUT with and without switches, CLIENT_FREE and absent `PLAT.386`, table skew, DOS box refusal, exit to DOS. Full gate: 3.x and 9x builds. | Windows 3.1 enhanced (3.0 where the image boots) on the P1 pair with `RDCHI2C.MOD` loaded and the P2 image: enter enhanced mode, `RDCHID.386` binds `PLAT.386`, PS/2 pad, i801 SMBus model, I2C mouse and touch, a DOS box, return to DOS with the module resumed, the ring resynchronised and no held input. VMM, VPICD and the hand-over of the controller are live behaviour. |
| K1 | Record 0012's split for the keyboard and the walker (task 8.35's part): `src/core/hid/hidwalk.c` and `hidkeyboard.c` from `hidparse.c` and `hidin.c`, `hidmouse.c` on `hidwalk` behind `hid_mouse_*`, the ring output mode (3.4); frozen traces first, one commit per decision id (D-HID-15, D-HID-16, D-HID-17); D-I2C-15 before any LED writer is enabled. | After the NT lane that owns `hidparse.c` and `hidin.c` merges; under record 0012's S5 ordering. | NT golden traces of `thidin` and the 9x `i2ctest` traces before and after, unchanged apart from the decision ids' approved deltas; unit tests: bitmap and report ID layouts, boot fallback, rollover, two sources with shared modifiers, the observer source, Pause and PrintScreen across modifier changes in both output modes, consumer keys, repeat, LED report with retry and length validation, detach, group writer refusal with the dirty-set replay (no break lost), and every row of `kbdhold.tsv` through the C reference. GCC, flat wcc386 and MSVC 6.0; task 8.36's audit shows one walker per image. Full gate: all NT images and every DOS, 3.x and 9x build. | None: no system-visible change. |
| K2 | DOS and real/standard keyboard: the module's key groups, delivery through the resident's 8042 queue, the INT 15h AH=4Fh observer and hold-back, the BIOS buffer fallback, the Q29 refusal, the decline while `RDCUDOS.SYS` is resident, the lock state from the BIOS flags or `RDCWHL.EXE`. | After K1 and W2, and D-I2C-15 before its LED output. | Resident fixtures: whole-group reservation, full queue, overflow and resync with break groups queued for the held keys, D2h probe and fallback, INT 16h chain, the AH=C0h feature-bit probe with and without bit 4 and its evidence line, own-byte matching by order including a physical byte between D2h and its data, the `kbdhold.tsv` vectors through the resident's hook and poll, physical and I2C modifier hold-back both ways, the `RDCUDOS.SYS` decline with its refusal record, lock-state source precedence and the three-period staleness fallback, LED output report; no key content in any log. Full gate: DOS builds. | MS-DOS and FreeDOS with `i2c-hid kind=kbd` and a PS/2 keyboard: keys at the prompt and in an INT 9 TSR, lock LEDs, shared modifiers across both keyboards. Windows 3.1 standard (and 3.0 real where it boots): keys in a Windows application, whether the keyboard driver calls INT 15h AH=4Fh, and the LED verdict after Caps Lock is toggled from each keyboard, with and without `RDCWHL.EXE`. Windows 1.x and 2.x where a guest boots. Verdicts only, no typed content. IRQ 1, the BIOS INT 9 path and the controller's D2h are live behaviour. |
| K3 | 3.x enhanced keyboard: the shared unit and walker in `RDCHID.386`, `VKD_Force_Keys`, the IRQ 1 observer through the `VPICD_Virtualize_IRQ` hook and the hold-back where it qualifies, the `KeyboardObserver` setting, the hook-effect evidence line, the lock state per keyboard owner, release on exit. | After K1 and record 0010 slice 4, and D-I2C-15 before its LED output. | `tvxdlife` with a VKD mock: forced groups, the substituted IRQ 1 procedure with the reentrancy mark (pass, consume with `VPICD_Phys_EOI`, no port access with no I2C keyboard attached or the setting off, VKD virtualizing before and after the hook with the evidence line in each case), the `kbdhold.tsv` vectors, hold-back both ways, focus changes, lock source per owner VM with the staleness fallback, release on exit; `Hook_Device_Service`, `VPICD_Virtualize_IRQ`, `VPICD_Phys_EOI` and the VKD services checked against the 3.0 and 3.1 DDK declarations, confirming that 3.0 has no `Hook_Device_Service`. Full gate: 3.x builds. | Windows 3.1 enhanced (3.0 where the VKD path is supported, at the stated limit): keys in a Windows application and in a DOS box, the hook-effect evidence line, a second port 60h read returning the same byte on the leg's controller, shared modifiers across both keyboards with the setting on, physical keys untouched with the setting off, the LED verdict after Caps Lock is toggled from each keyboard in Windows and in a DOS box, exit to DOS with no held key. Verdicts only. VKD's IRQ 1 path, focus and forcing are live behaviour. |
| W4 | Setup rows of 4.4 for DOS, 1.x to 3.x and 9x: the `/M:` path entry, the front-end migration, the switch-based 3.x takeover, pending states. | Requests to the DOS installer lane (record 0010 slice 10) and the 9x and 3.x Setup adapter lane (task 5.8), or after they merge. | Installer fixtures per family (task 8.22): every cell of 4.5, both install orders, both uninstall orders, downgrade, each interruption point, foreign `/M:` entries kept, the 95-byte tail limit with a path entry. Full gate: DOS and 9x builds and installer tests. | MS-DOS and FreeDOS (`FDCONFIG.SYS` with its menu) boot-profile transitions and their rollback; one Windows 3.1 tree migrated from `PLATMOU.DRV` in standard and enhanced mode. Boot files and Windows startup are live behaviour. |
| W5 | NT: the refusals of 4.2 and a settings migration table covering every `platps2`, `platsmb` and `plathidi` Parameters value the 0.1.0.0 images read. | After the NT Setup lane (record 0011 S4 to S6) and the NT driver lane merge, or as a request to them. | Skew and refusal fixtures per detection route; the migration table checked against the pinned platform's settings readers, so a value the platform reads and winhid drops fails. Full gate: all NT images, x86 and x64. | NT 3.51 and 4.0 (3.1 where it boots) with the 0.1.0.0 input images installed by hand: takeover and handback; XP x86 and XP x64: the `platps2` filter and the `PLATI2C\HID` INF withdrawn and restored. Service start order and PnP rebinding are live behaviour. |
| P3 | Platform: build and ship `PLAT.VXD` 0.3.0.0 (`PLAT_NO_INTREE_I2C`), the restore functions per question 7.9. It merges alone but reaches users only with P4's 9x row. | Platform. | `linkcheck --step-b`, `vxdversion.py`, `clientfree.py` on the real build. | 95 RTM or OSR2, 98 first edition, 98 SE and Me: `RDCHID.VXD`'s client over 0.3.0.0 with an I2C pad and an I2C screen; upgrades from 0.1.0.0 and from 0.2.0.0 (record 0001 section 14). |
| P4 | Platform Setup Step B rows of 4.4, with the imported classifier and floor table, including the refusal without a consent path wherever winhid below the W0 level owns a pointer route. | Platform, after W1a. | Platform Setup fixtures for every cell of 4.5 from its side, the W0-level refusal, the outage warning and unattended refusal. | Shared with W4 and W5 legs (same images, other package order). |
| P5 | Platform retirement per system (section 6). | Platform. | Section 6. | None beyond the legs that admitted the system. |

Order: W0 (its DOS `/NOKBC` branch closed), then the release 1 ring reader
(record 0010 slice 2, its own lane), which opens that branch in the same
release 1 image; then W1a and P1, P2, P3; W1b per caller as its lane merges; W2 after P1, the
ring reader and record 0010 slices 1 and 6; K1 after its NT lane; K2 after K1 and
W2; W3 after P2 and slice 4; K3 after K1 and slice 4; W4 after W2 and W3;
P4 with W4; W5 after its lanes; P5 per system as section 6 admits it.

Windows 1.x and 2.x: one reading of `RDCMO12.DRV` each for the `WIN100.BIN`
and `WIN200.BIN` links where a guest boots, in W2's legs; each attempt is
recorded, and a variant with no bootable guest stands on the host linking
fixture, said so in `docs/testing/` (question 7.11).

The rdc-usb-dos pointer-source contract (record 0011 section 10) is not a
Step B gate: until it qualifies, winhid declines the second pointer install
on DOS, and the readings above run without rdc-usb-dos.

## 6. Retirement of the platform's input code, per system

Each row retires image variants: it unlinks the named code from the images
of that system, checked by their link maps. A source file is deleted only in
the last row, or earlier when the link maps of every remaining shipped
variant show that no image links it. The retirement is the platform
maintainers' to merge (record 0001 section 14).

| System | Admitted when | Retired from that system's images | Proof that it is safe |
|---|---|---|---|
| DOS, Windows 1.x to 3.x (all modes) | W2, W3, K2, K3, W4, P1 and P2 legs recorded; winhid's `dos/` and `win1-3/` packages released. The DOS and 3.x enhanced variants retire together because they share `PLATMOU.DRV`, `PLATMO12.DRV`, `PLATWHL.EXE` and `win/winmouse.asm`. | The INPUT DOS pair variant (the client part of `i2c.c`, `hidmouse.c`, `ptp.c`, the 8042 injection queue, INT 15h C2h tracking, the mailbox pointer path, `plat_mouse`, `wheel_to_keys`); the INPUT `PLAT.386` variant (the non-WIN9X input branches of `platvxd.c`, `corent.c`, `vxdent.asm`, `ps2`, `kbc`, `ps2tp`, `smbtp`); `PLATMOU.DRV`, `PLATMO12.DRV`, `PLATWHL.EXE` and their INF from the packages. | `linkcheck --step-b-dos` and `--step-b-386` on the only remaining variants; the markers read CLIENT_FREE; platform Setup refuses to install an INPUT variant over new winhid without consent; the platform uninstaller restores `PLATMOU.DRV` only from a backup it owns. |
| 95, 98, Me | P3 legs recorded. | The 0.2.0.0 variant: the client part of `i2c.c` in `PLAT.VXD`, `ptp.c`, `hidmouse.c`, the service 2 forwarder; the V86 restore functions per question 7.9. | `linkcheck --step-b`; `clientfree.py` on the shipped image; upgrades from 0.1.0.0 and 0.2.0.0 read. |
| NT 3.1 to 4.0, 2000 and later | W5 legs and task 2.6's guest proof recorded for the systems the platform's input images were built for (NT 3.1, 3.51, 4.0, XP x86, XP x64); winhid's NT packages released. | `platps2.sys`, `platsmb.sys`, `plathidi.sys` and their INFs, REG and INI files; `platnt.sys` stays as a reduced legacy I2C development provider outside the release packages. | `build.py`'s module-ownership map has no `ps2`, `smb` or `hidi` function; the remaining images' import lists only shrink; the v1 I2C routes still pass winhid's pinned client tests. |
| Every system, last | All rows above. | The sources no image links any more: `src/input`, `src/smbus/smbtp`, the pad client and host of `src/smbus/smbtpnt` (`smbus.c`, `smbpci.h`, `smbtp.c`, `smbtpdec.c`), `src/i2c/i2chidnt/i2chid.c`, `ntinput.c`, `hidin.c`, `img_ps2.c`, `img_smb.c`, `img_hidi.c`, the client part of `src/i2c/i2chid/i2c.c`, `hidmouse.c`, `ptp.c`, `win/winmouse.asm` and the wheel helper, the input headers (`usbinput.h` fork, `ps2reg.h`); the input rows of README and `docs/using/`, which point here. `plat_smb_bus.c` stays. | Link maps of every remaining variant name none of them; no platform test references a removed file; the winhid pin bump after the removal builds every winhid image at exit 0. |

A retirement that deletes a file listed in `src/include/platform-files.txt`
waits until winhid's pin no longer lists it.

## 7. Questions for the maintainers

**7.1 Markers of the client-free DOS pair and `PLAT.386`.** Recommended:
the client-free DOS pair publishes WIN_VERSION 0123h (a distinct pairing
value; bit 4 stays defined from 0122h) with word 8000000Eh, or 8000002Eh
with the record 0009 suffix. `PLAT.386` takes the `PLAT.VXD` values:
0.3.0.0 with 80000002h, or 0.3.1.0 with 80000022h.

**7.2 An interim `PLAT.386`?** Recommended: no. Enhanced mode stays on its
working package until the CLIENT_FREE image and goes from 0.1.x straight to
0.3.x; 3.x has no delivery service for an interim client, and one would be
new input code in the frozen platform.

**7.3 The platform's DOS 8042 injection path for users without winhid.**
Recommended: retire it with the DOS row of section 6, under the floor
check, the stock handback, the outage warning and the unattended refusal
of 4.4.

**7.4 SMBus: source binding or a distinct provider?** Recommended: the
source binding (platform 0009 section 2.5) linked into `RDCHID.386` and
`RDCSMB.SYS`, as `RDCHID.VXD` does on 9x: one claim adapter source and one
SMBus core (0012c) linked into the single runtime owner on each system. The
platform's SMBus host and pad sources retire (section 6), and platform 0008
section 2.1's SMBus host component and 0007 question 30's provider move are
withdrawn (section 8). Platform 0009 slice K starts in the same change that
adds the first SMBus client outside winhid, with winhid becoming its client
and no period with two owners. Preferring a provider would first amend
record 0001 section 9.4.

**7.5 The DOS module's name.** Decided by the maintainers: `RDCHI2C.MOD`.

**7.6 Where the module lives.** Recommended: in winhid's own directory,
named to the loader by a path entry in `/M:` (3.2), added on every loader
that reports MODPATH, with the loader's skip-on-missing kept. Each file
has one owner and one manifest.

**7.7 A platform switch that disables only the in-tree I2C client?**
Recommended: no. The platform's input code is frozen, and `/NOI2C` empties
the inventory the module needs. W2 waits for P1.

**7.8 Package order.** Recommended: winhid first, then the platform; both
orders are safe through the floor checks of 4.3 to 4.5.

**7.9 The 9x V86 restore functions 3, 4 and 21h and the PS/2 backups.**
Recommended: keep them in 0.3.0.0; remove them only after platform Setup
has migrated or retired every PS/2 backup whose record names a devnode PLAT
owns, proved by fixtures from 0.1.0.0 records.

**7.10 The NT retirement set.** Recommended: admit NT on the systems the
platform's input images were built for (NT 3.1, 3.51, 4.0, XP x86, XP x64);
Setup's and the drivers' detection of platform input services does not
depend on the NT version (4.2).

**7.11 Windows 1.x and 2.x.** Recommended: one reading for each of the
`WIN100.BIN` and `WIN200.BIN` links where a guest boots, each attempt
recorded; the host linking fixture stands only for a variant with no
bootable guest.

**7.12 W0 in the first release.** Decided by the maintainers: W0 is in
winhid release 1. Without it a machine with winhid release 1 could not take
the client-free platform: P4 would have to refuse every such upgrade beside
it, or the pointer would be lost.

**7.13 The default of `KeyboardObserver` on 3.x enhanced.** Decided by the
maintainers: `KeyboardObserver` defaults to 1 on Windows 3.x enhanced
mode, and Setup writes 1. A user whose built-in keyboard misbehaves sets
it to 0, which gives the stated limit; `docs/using/` says so (3.4). The
reading on a real controller remains evidence owed, recorded when taken; it
no longer gates the default. The maintainers approved the name
`KeyboardObserver`, its `SETTINGS.TXT` line and both `docs/using/` lines
of 3.4 as worded there.

## 8. What this amends, and requests to other records

In this repository, on agreement:

- Record 0001 section 14: Step B covers DOS, Windows 1.x to 3.x, the 9x
  interim client and NT as sections 5 and 6 say; "NT is not affected" is
  replaced by section 6's NT row. Section 8.2's DOS and 3.x keyboard rows
  follow section 3.4.
- Record 0001 section 7.7 rule 2: `RDCHDRV.SYS` owns the aux port with a
  valid word at 0122h or later with INPUT clear, or with `/NOKBC` (4.2,
  slice W0); winhid Setup writes the `/NO*` switches on every generation
  (4.4).
- Record 0007 section 6 and record 0010 slice 4: `RDCHID.386` reads the
  platform word, not the presence of a V86 entry (slice W0).
- Record 0012d: K1 carries D-HID-15 to D-HID-17 and the `hidwalk.c` and
  `hidkeyboard.c` split of S5 for the keyboard; D-I2C-15 precedes LED output.
- Record 0008 section 7.2: the NT refusals of 4.2.
- Record 0010: section 5's ".MOD" row is named by question 7.5; slice 7's
  design is section 3.4 and its implementation K1 to K3.
- Roadmap task 4.6 is carried by these slices; the roadmap rows, including
  the keyboard slices, follow on agreement.

Requests to rdc-platform-drivers, through the maintainers:

- Record 0006 section 4.1: WIN_VERSION 0123h and words 8000000Eh and
  8000002Eh for the client-free DOS pair; the MODPATH bit.
- Record 0006 section 4.2: module interface 1.1 (imports 10 and 11, the peer
  slot and its INT 2Fh function, and `PLAT_SVC_RING_PUT_KEY_GROUP`), `/M:`
  path entries, skip-on-missing.
- Record 0006 section 4.3: ring key entry flags bit 2 (raw byte) and bit 3
  (group continues), a group written whole or not at all and never cut by
  overflow.
- Record 0006 sections 3 and 4.1: ownership changes only through bits 0, 1
  and 4 and the version; every new bit is an append-only fact that a reader
  may ignore.
- Record 0006 section 7.1 and record 0007 step 1c: `PLAT.386` 0.3.0.0 with
  80000002h (0.3.1.0 with 80000022h); P1 and P2's no-op `/NO*` tokens.
- Record 0008 section 1: exclude foreign modules from the platform's module
  manifest check. Section 2.1: withdraw the SMBus host component. Section
  4.1: preserve foreign `/M:` entries and `/NO*` tokens. Section 4.2 and the
  3.x rows: the floor check, the stock or OEM handback and the unattended
  refusal of 4.4.
- Record 0007 question 30: withdraw the move of provider-backed SMBus
  targets to a runtime table while winhid is the SMBus owner (7.4).
- Record 0009 slice K: starts with the first non-winhid SMBus client (7.4).

Request to rdc-usb-dos, through the maintainers: extend the pointer-source
contract of record 0011 section 10 to keyboard injection, so that one
resident owns the 8042 D2h queue and the other passes its keys to it (or
both follow one arbitration rule). Until that contract qualifies, winhid's
K2 declines its 8042 key route while `RDCUDOS.SYS` is resident (3.4).
