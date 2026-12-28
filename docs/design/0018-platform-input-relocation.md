<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0018: The platform's input code moves to rdc-winhid

Status: Proposed

Paths are rdc-platform-drivers paths at its development branch, head
9c85322, unless they start with `src/` in this repository, which is said
each time. This repository is read at 0.0.1.0, head 74964900, pin
`f139a25`. "Word" is the capability word of platform record 0006 sections
3 and 4.1 (`src/common/winusb9x/winapi.h`: bit 0 INPUT, 1 BUS, 2 RING,
3 EXT, 4 INTREE_I2C, 5 I2C_SUFFIX, 6 ACPI_IDS, 31 VALID). "F" is the
freeze commit of slice R0. Sizes marked "est." are estimates from a recent
platform link map and the built images here; the slices measure and record
them.

## 1. What this record decides

### 1.1 The maintainers' decisions it applies

- Both repositories are frozen except for the merges in flight, which
  land first.
- The platform's input code moves into this repository with unchanged
  behaviour. This repository builds and ships the input function, and the
  platform builds without input. The platform keeps the ACPI parsing
  (record 0009 slices L and J) and the I2C, SMBus and PCI bus layer, which
  this repository reads.
- The git history of both repositories is wiped before the first release.
  The move is therefore a plain file move: files are added here where
  needed and deleted in the platform. The provenance rows for third-party
  origins travel with the files. No history rewrite, graft or frozen copy
  is made.
- The input half of the mixed images, the DOS core
  (`PLATDRV.SYS`/`PLATCORE.BIN`) and `PLAT.386`, becomes winhid drivers.
  No mixed image is kept frozen, and no system is left without input.

### 1.2 What already exists

Record 0001 section 13 copied every input file from platform commit
4dbd3ec, and this repository has since built its own drivers from those
copies. Of the 107 platform input files with a copy here, 25 are still
byte-identical, 7 still hold the 4dbd3ec text while the platform changed
them, and 75 were changed here (a per-file table with the verdicts of
section 2 is kept with slice R1's working files). Each system's input half
therefore already has a winhid owner, built or designed:

| System | Platform input today | winhid owner | State here |
|---|---|---|---|
| DOS | `PLATCORE.BIN`: the in-tree I2C pointer client (`i2c.c` client part, `hidmouse.c`, `ptp.c`). `PLATDRV.SYS`: the 8042 injection queue, INT 09h and INT 74h hooks with the IRQ 12 sharing header, INT 15h C2h tracking, the mailbox. No PS/2 pad (gone at DOS Step A), no SMBus (`-DNO_SMBUS`). | `RDCHDRV.SYS` with `RDCHCORE.BIN`: PS/2 mouse, pads, stick, its own 8042 queue, INT 09h/74h hooks, INT 15h C2h, mailbox, and the event-ring reader that already delivers the platform's I2C pointer (ring source 10h). The I2C client becomes `RDCHI2C.MOD`, loaded by the platform's module loader (record 0017 W2). | Built, except `RDCHI2C.MOD`. |
| Windows 1.x to 3.x real and standard | `PLATMOU.DRV`, `PLATMO12.DRV`, `PLATWHL.EXE` over the DOS mailbox | The same sources in `src/dos/win`, renamed `RDCMOU.DRV`, `RDCMO12.DRV`, `RDCWHL.EXE`, over `RDCHDRV.SYS`'s mailbox (record 0010 slice 3) | Built under the old names. |
| 3.x enhanced | `PLAT.386`: PS/2 (`kbc`, `ps2`, `ps2tp`), SMBus (`smbtp`), the I2C client, `ptp`, `hidmouse`, the `PLATMOU` callback (PM 1 to 4), the INT 15h V86 hook, IRQ 12, the `VKD_Force_Keys` sink | `RDCHID.386` (58,201 bytes): PS/2, SMBus, IRQ 12, the INT 15h hook, the VKD sink, the pointer PM API on 6D42h. The I2C client and touch are record 0010 slice 8 and record 0017 W3. | Built, except the I2C client. |
| 95, 98, Me | `PLAT.VXD` 0.2.x: the interim I2C client forwarding to `RDCHID` service 2 | `RDCHID.VXD` with its own client over `PLAT_Get_Bus_Interface` | Built. |
| NT | `platps2.sys`, `platsmb.sys`, `plathidi.sys` (never in a platform package: the NT packages are provider-only) | `RDCPS2.SYS`, `RDCSMB.SYS`, `RDCHIDI.SYS` | Built. |

I2C touch on each system needs the platform part for that system, which this repository's Setup supplies (3.5). So the move does four things. It deletes each input half from the
platform. It adds here only what has no owner yet: the DOS I2C module and
the 3.x I2C client, both built from the one client source `RDCHID.VXD`
already uses. It ports into those owners the platform input fixes they
lack. And it retires the move-check copies here, which existed only to
rebuild the platform's mixed images. No new mechanism is invented: the
module loader, the event ring, the ring reader, the mailbox, the 6D42h PM
API and the bus table all exist.

## 2. Inventory

Verdicts: **move** (the platform deletes the file; the winhid owner keeps
or gains the function), **split** (the platform deletes the input part in
a commit of its own), **stays**. "Owner here": `=` identical, `div`
diverged, `add` to be added.

### 2.1 Pad, PS/2, SMBus, engines, HID

| Platform path | Verdict | Owner here |
|---|---|---|
| `src/input/ps2tp/*` with tests and QEMU models | move | `src/core/ps2/dos9x/` (models `=`); in `RDCHID.386` and `RDCHCORE.BIN` |
| `src/input/ps2nt/*` with tests and QEMU patches | move | `src/nt/ps2/`, `src/core/ps2/` |
| `src/smbus/smbtp/*` | move | `src/core/smbus/dos9x/` (in `RDCHID.386`) |
| `src/smbus/smbtpnt/smbus.c`, `smbtp.c`, `smbtp.h`, `smbtpdec.c`, `README.md`, `test/*` | move | `src/core/smbus/nt/`, `src/nt/smbus/` |
| `src/smbus/smbtpnt/smbpci.h` | stays | Included by the kept `smbowner.h`, which the claim layer in `plati2c.sys` needs (`platclaim.c` line 330) |
| `src/common/winusb9x/ptp.c` | move | `src/core/engine/dos9x/ptp.c` |
| `src/common/winusbnt/ptp.c`, `ptp.h`, `test/tptp.c` | move | `src/core/engine/nt/` |
| `src/host/9x/core/hidmouse.c` | move | `src/dos/core/hidmouse.c` (digitizer and mouse layouts side by side, as the platform's `80a2014`) |
| `src/i2c/i2chid/i2c.c` | split | The client part goes (`struct hi2c`, `try_device`, `read_input`, `hid_cmd`, `reg_read`, `irq_line`, `owner_report`, `drop_device`, the `ptp_*` and `hid_mouse_*` calls); its owner is `src/core/i2chid/dos9x/i2c.c` with `i2c-client.inc`. `discover_fallback` stays in the platform's owner lifecycle (client-free build, `PLAT_NO_INTREE_I2C`): it is bus evidence only: it probes the usual touch pad addresses with one-byte address probes through the bus table (`i2c_discovery_probe`), retries when the build is client-free, and publishes the acknowledge evidence (`i2c_store_fallback`) that the interface's native inventory and suffix catalog need (`i2cif.c`: `i2c_cached_fallback`); without it the inventory is never complete for a PCI owner with no ACPI description and this repository's client, which reads the inventory, finds no candidate address. It reads and delivers no input, and a scan that did not complete leaves the owner start retryable. The owner lifecycle stays (`i2c_start_owner`, `i2c_stop_owner`, `i2c_suspend_owner`, `i2c_poll`, `i2c_suspend`, `i2c_shutdown`, `i2c_cached_route`, `i2c_address_attached`), reduced so it registers owners with `i2cif.c` and probes no touch device and starts no client. That reduction is new platform code, not a deletion. |
| `src/i2c/i2chid/test/i2ctest.c`, `tp.h` | move | `src/core/i2chid/dos9x/test/` |
| `src/i2c/i2chidnt/i2chid.c`, `test/ti2cpm.c`, `ti2cstart.c`, `test/qemu/i2c_hid_dev.c` | move | `src/core/i2chid/nt/`, `src/nt/i2chid/test/qemu/` |
| `src/i2c/i2chidnt/i2chid.h` | platform header stays | The platform keeps its own header at that path. The moved winhid client uses `src/core/i2chid/nt/i2chid.h`. |
| `src/i2c/i2chidnt/i2clegacy.c` | stays | winhid stages it for `ti2cpm.c`, which `ti2cstart.c` also includes. It can leave the pin list when those fixtures no longer use it. |
| Controller, GPIO, bus layer and their tests (`dwi2c.c`, `gpio.c`, `i2cif.*`, `i2cbus.h`, `i2cctrl.*`, `lpssids.h`, `dwi2cids.h`, the ACPI, identity, owner and resolve tests) | stays | referenced by pin where listed |

### 2.2 The DOS core and loader

| Platform path | Verdict | Input part (deleted) | Kept |
|---|---|---|---|
| `src/host/9x/core/corent.c` | split | `pointer_poll_busy`; the `smbtp_poll`, `ps2tp_tick`, `ptp_tick` calls | Init, PCI, I2C owners, module poll, ring tick, `core_api` |
| `src/host/9x/core/hostopt.c`, `hostopt.h` | split | The effect of `/NOSMB /NOTP /NOPS2` | The parser. The input tokens stay accepted as no-op tokens; `/NOKBC` keeps only its A20 order (port 92h first); `/NOI2C` means no controller. |
| `src/host/9x/core/usb.h` | split | HID mouse, engine, ps2tp, kbc and smbtp declarations | |
| `src/common/winusb9x/core.h` (pinned) | split | The declarations of `plat_mouse`, `plat_mouse_abs` and `plat_key`, which no platform image defines after the split, are marked retired; they leave in a later pin-coordinated commit | |
| `src/host/9x/dos/platdos.c` | split | `kq_hw_space`, `kq_move`, `kq_space`, `kq_put`, `kq_drain`, `plat_key`, `clamp`, `wheel_to_keys`, `ps2_flush`, `plat_mouse`, `plat_mouse_abs` | Timing, screen, MMIO, `plat_irq_attach/detach`, `plat_pnp_ours`, `ent_*` |
| `src/host/9x/dos/winstor.asm` (pinned) | split | `kq_drain`, the INT 09h and INT 74h hooks with the sharing header, INT 15h C2h tracking, the mailbox (INT 2Fh AL=03h), and the upkeep of `CBF_AUXWIN`, `CBF_AUXBIOS`, `CBF_MBOX`, `CBF_WINSTD`, `CBF_WHEEL4` | Loader, control block, INT 2Fh API (AL=03h answers a clean failure, 4.2), ring, module loader, 1605h/1606h, the A20 order, the option scan. The KQ area (`CB_KQHEAD`, `CB_KQTAIL`, `CB_KQ`) stays reserved. |
| `dos/dosent.asm`, `win30x.inc` | stays | Any input thunk is removed under the link check | |
| `core/evring.*`, `core/modload.*`, `dos/modopts.inc`, `dos/winmod.inc` | stays | | The DOS transport winhid uses |

The DOS input half moves as one unit into `RDCHDRV.SYS`, which already
holds each piece: the 8042 queue and `kq_drain`, the INT 09h and INT 74h
hooks, INT 15h C2h tracking, the mailbox, `wheel_to_keys`, and the
`plat_mouse`/`plat_mouse_abs` delivery (from ring entries). No piece stays
behind in the platform. The aux ownership bits come with it (4.2).

### 2.3 Windows pieces and the 9x line

| Platform path | Verdict | Owner here or kept part |
|---|---|---|
| `src/host/9x/win/winmouse.asm`, `winwheel.c`, `winwheel.rc`, `nefix.py`, `as*.cur` | move | `src/dos/win/` |
| `src/host/9x/inf/OEMSETUP.INF`, `PLATMOU.INF` | move | `src/dos/inf/`, `src/vxd/inf/` `=` |
| `src/host/9x/build-win.cmd` | split | The three pointer-driver steps go; `PLATINST`/`PLATUNIN` stay until platform Setup replaces them. |
| `src/host/9x/setup/winsetup.c`, `mouseini.h`, `setupini.h`, `winfix.h`, `ps2pre.h` | split | Install rows for `PLATMOU.DRV` and the wheel helper go. The uninstaller restores `PLATMOU.DRV` only from a backup it owns. |
| `src/host/9x/setup/s2*`, `ps2import.h` | stays | Platform Setup, including its detection of an installed `PLATMOU.DRV` route (a field fact) |
| `src/host/9x/vxd/platvxd.c` | split | Deleted: `mouse_status`, `vxd_mouse_update/stop/release`, `queue_event`, `plat_key`, `queue_mouse_event`, `mouse_event`, both `plat_mouse` pairs, `vxd_ps2_mouse`, `vxd_input_init`, `vxd_kbd_sink`, `deliver_pointer` and `pointer_report` (the service 2 forwarder), `plat_aux_irq`, `plat_aux_poll`, `vxd_hwint` (IRQ 12 virtualization moves whole to `RDCHID.386`), `keys_ready`, `retry_keys`, `vxd_keyretry`, the `pointer_*` exit machinery, `register_ps2`, PM 1 to 4 (now FFFFh with carry), `plat_smbus_allowed`. Kept: VMM control, the poll timer, services 0 and 1, V86 function 20h, PM function 0, WINUSB coexistence, the start gates. |
| `src/host/9x/vxd/vxdent.asm` | split | `_thk_keyretry` and the INT 15h and hardware-interrupt thunks go. |
| `src/host/9x/vxd/pnp.c`, `pnpint.h` | split | The remaining SMBus window and PS/2 adopt events go. |
| `src/host/9x/vxd/pnpin.c`, `src/host/9x/inc/ps2reg.h` | stays for now | The PS/2 backup restore and V86 3, 4, 21h (record 0017 question 7.9) |
| `inc/platid.*`, `vxd/vxd.h`, `platver.rc`, `devnode_probe.c`, `inf/PLATDEV.INF` | stays | Contract constants |
| `src/host/9x/build.cmd` | split | The `kbc ps2tp ps2 smbtp hidmouse ptp` objects and the `i2c` client part go. |

### 2.4 NT

| Platform path | Verdict | Owner here or reason |
|---|---|---|
| `img_ps2.c`, `img_smb.c`, `img_hidi.c`, `ntinput.c`, `hidparse.c`, `hidin.c`, `padif.*`, `ntservice.c`, `platsmb.c`, `wdm/wdmps2.c`, `wdmsmb.c`, `wdmhidi.c`; the INFs, REG and INI files of `PLATPS2`, `PLATSMB`, `PLATSMOU`, `PLATHIDI`, `PLATHIDK`, `PLATHIMO` | move | `src/nt/`, `src/core/hid/nt/`, `src/nt/inf/RDC*` |
| `platsmb.h`, `smbowner.h` (both pinned) | stays | The SMBus claim layer: the kept `platclaim.c`, linked into `plati2c.sys`, includes both (lines 9 and 330) and defines `NtSmbOwnerInit` |
| `usbinput.h` (pinned) | stays until the pin list drops it | The declarations match `src/nt/usbinput.h`. |
| `img_all.c`, `build.py`, `build_wdm.py` | split | `platnt.sys` stays as a reduced legacy I2C development provider outside the release packages; `ps2`, `smb`, `hidi` leave `IMAGES` and `MODULE_FUNCTIONS`; `INPUT_SOURCES` goes |
| Framework and providers (`ntos.c`, `ntmain.c`, `platutil.c`, `platscan.c`, `platclaim.c`, `i2cif.*`, the other `wdm/*`, `img_i2c.c`, `img_rel.c`, `PLATI2C.*`, `PLATREL.*`) | stays | |

The NT HID over I2C legacy pointer route keeps a digitizer report layout
alongside the mouse layout when their report IDs differ, as the DOS and
9x route does. Collection order does not affect delivery. The touch
host still owns digitizer reports when its mode setup succeeds. The NT
host fixture sends relative motion and absolute tip down and up reports
through the I2C client in both descriptor orders.

### 2.5 Pinned files the split touches

`src/include/platform-files.txt` lists these platform files that the split
edits: `src/host/9x/dos/winstor.asm` (hooks, C2h, mailbox removed),
`src/common/winusb9x/core.h` (retired declarations). The split also
keeps `platsmb.h`, `smbowner.h` and `usbinput.h`. Before the pin bump
(R5), fixtures that depend on deleted input code move to winhid-owned
sources. In particular, the
ring reader's INT 74h route fixture reads `winstor.asm`'s hook, so it moves
to a winhid-owned header stub built from `RDCHDRV.SYS`'s own hook (slice
W2). The NT pad interface test keeps the former combined entry in
`src/nt/test/imgcomb.c` as a comparison for the separate RDCPS2 and RDCSMB
images. The combined cases exercise aux-port ownership, boot discovery
and explicit SMBus overrides, including keeping PS/2 input after a
refused InterTouch take-over. The split drivers still exercise these
policies through their own entries. The comparison builds from the
winhid-owned fixture and does not use the platform's reduced
`img_all.c`. The pin bump commit lists every pinned file whose content
changed. RDCHIDI links `include/i2c/nt/i2copen.c` and
`include/plat_i2c_validate.c` (platform record 0009 section 5). The pad
interface fixture uses the native provider query from
`src/host/nt/i2cif.c` to exercise legacy open and close. The pin lists
the private `src/common/acpiident/` inputs used by 9x ACPI host staging.
The platform NT owner uses the identity types header and builds its own
identity collector.

The PS/2 VxD builds reference the pinned `src/input/ps2tp/ps2vxd.h`
for the IRQ descriptor, VPICD services, INT 15h bridge and pointer sink.
Winhid owns the PS/2 lifecycle declarations and the additional input
host declarations in `src/vxd/vxdhost.h`, including VKD and the
mouse lifecycle. The implementations stay with their existing hosts.

The DOS input resident and its Windows mouse drivers use the input
resident's own mailbox, wheel control and 8042 queue. The platform
0123h block supplies ring discovery and the peer interface.

### 2.6 Tests and checks

| Platform path | Verdict |
|---|---|
| `src/host/9x/test/t_host.c`, `hdrcheck.py`, `isrchain.py`; NT `thidin.c`, `tinputops.c`, `tpadif.c`, `thidiimg.c`, `keylog_check.py` | move (`isrchain.py` is adapted here to `RDCHDRV.SYS`'s header). `tpointer.asm` and `pointer_wire.h` are deleted by P3 with the service 2 forwarder; this repository's `tvxdlife.c` covers the receiver side |
| `tvxdlife.c`, `contract.c`, `modtest.py`, `tdosptr.c`, `test.cmd`, `layout.txt`, `stage.py`, `winfix.c`, `thavedisk.c`; NT `twdm.c`, `twdmi2c.inc`, `tsmblegacy.c`, `smbaudit.py`, `hosttest.py`, `contract.c`, `layout.txt`, `stage.py` | split |
| `linkcheck.py` (gains `--step-b-dos`, `--step-b-386`, `--step-b`), `capcheck.py`, `clientfree.py`, `vxdversion.py`, `ringcheck.py`, `statecheck.py`, `ioscan.py` (the no-8042 audit), the module, ring, probe, setup and bus tests; NT `tentry.c`, `tbootimg.c`, `trefdriver.c`, `plantmutex.c`, `mmio_width.py` | stays |

### 2.7 Switches, settings, documents, provenance

- DOS tokens as 2.2. This repository's client takes `/NOHIDI` (record
  0001 section 3.3) from its own settings.
- NT `Parameters` of `platps2`, `platsmb`, `plathidi` (`Touchpad*`,
  `Mouse*`, `SmbusTouchpad`, `InterTouch`, `ReportWheel`, `DisableMouse`,
  `DisableKeyboard`, `TouchHoldTime`, `DeviceWake`, `DebugLevel`): the
  owners here read them already; record 0017 W5's migration table is
  checked against a fixture captured from the platform readers at F.
- Documents: `docs/using/plat-input.md`, `platps2-wdm.md`,
  `platsmb-wdm.md`, `plathidi-wdm.md`, `platdos.md` and
  `docs/testing/alps-v2-*.md` merge into the pages here that cover the
  same drivers. `plat-i2c.md`, `nt3-4-install.md`, `platnt.md`, the
  testing records and the README are split. Platform design records and
  issues stay.
- Provenance: the platform's `NOTICE.md` rows for Linux-derived protocol
  code (`smbtp`, `ps2tp`, `ps2pad`, the ALPS fixtures and models), the
  WINUSB 1.4 test programs (`tptest.c`, `tptestw.c`, GPL-2.0-only), and
  the QEMU models and patches travel with their files. R2 checks that
  every moved or added file has its row in `NOTICE.md`,
  `docs/legal-provenance.md` and `docs/provenance/source-files.tsv`. The
  platform keeps rows only for files it keeps (`gpiotab.h`, `lpssids.h`).
  `path-map.txt` and `commit-map.txt` are not extended.

## 3. The splits

### 3.1 DOS: `RDCHDRV.SYS` plus `RDCHI2C.MOD`

The I2C client becomes a module, `RDCHI2C.MOD`, loaded by the platform's
loader; the rest of the DOS input half is already in `RDCHDRV.SYS`. This is
record 0017 W2, unchanged in shape.

Why a module and not an extended `RDCHDRV.SYS`:

- **Serialisation.** The bus table is a set of 32-bit calls into the
  platform core. They are serialised inside `core_poll` by transfer
  admission (`i2c_busy`), the poll context (`i2cif_poll_context`) and the
  module poll (`mod_poll`, `module_poll_busy`), and a module runs inside
  that context. `RDCHCORE.BIN` is a separate 32-bit core with its own entry
  and timer; calling the platform table from it would cross two cores with
  nothing serialising them, which would be a second mechanism.
- **Memory.** The module costs no conventional memory. It lives in the
  module window (`PLAT_MOD_BASE` 80200000h, `PLAT_MOD_BYTES` 512 KB,
  extended) and allocates through `PLAT_SVC_KMALLOC`.
- **Output path.** The module writes ring entries through
  `PLAT_SVC_RING_PUT_POINTER`. `RDCHDRV.SYS`'s ring reader (merged,
  record 0010 slice 2) already delivers ring pointer entries through the
  BIOS pointing-device interface, IRQ 12 and its 8042 queue. That is the
  route that carries the platform's in-tree client at source 10h today.
- **Source.** The source is `src/core/i2chid/dos9x/i2c.c` with
  `i2c-client.inc`, the client that `RDCHID.VXD` builds. The DOS build
  selects the module host hooks; the client logic is not forked.

| Function | Platform before | After |
|---|---|---|
| I2C HID pointer (mouse, pad with the engine, screen and pen as plain absolute) | `PLATCORE.BIN` in-tree client | `RDCHI2C.MOD` |
| 8042 injection (D3h aux packets, D2h wheel keys), INT 09h and INT 74h hooks, INT 15h C2h tracking, mailbox, wheel-to-keys, the aux ownership bits | `PLATDRV.SYS` | `RDCHDRV.SYS` (existing), as one unit |
| Draining the 8042 queue | The platform's `do_poll` (skipped under InDOS) and the INT 09h/74h hooks | `RDCHDRV.SYS`'s own timer tick and its hooks |
| PS/2 pad | gone at DOS Step A | `RDCHDRV.SYS` (existing) |
| SMBus pad | none on DOS (record 0001 P10) | none |

### 3.2 Windows 3.x enhanced mode: `RDCHID.386`

`RDCHID.386` already carries every input function of `PLAT.386` except the
I2C client: PS/2 (`kbc`, `ps2`, `ps2tp`, the pad families), SMBus
(`smbtp`), IRQ 12 virtualization, the INT 15h V86 hook, the
`VKD_Force_Keys` sink, and the pointer PM API on 6D42h, which `RDCMOU.DRV`
calls instead of `PLAT.386`'s PM 1 to 4. Record 0010 slice 8 and record
0017 W3 add the I2C client from the same source as the 9x client and
DOS module. On 3.x, screens and pens use the plain absolute pointer
path, as on DOS and at platform F. The 3.x touch engine belongs to
record 0010 slice 8.

Binding at `Init_Complete` (`PLAT.386`, init order 0A0000000h, runs before
`RDCHID.386`, 0A0000001h):

1. Look up 6D41h through V86 INT 2Fh AX=1684h. Windows 3.x has no
   `Get_DDB`. If the entry is absent, PS/2 and SMBus run and I2C
   reports the missing platform (record 0001 section 9.4).
2. Call V86 function 20h in the system VM. A successful reply with the
   platform signature admits the ring-0 version service call.
3. Service 0, `PLAT_Get_Version`, returns the platform interface version
   in EAX and the word in ECX. The floor for `PLAT.386` is its own
   `WIN_386_VERSION`, 0123h as published by platform slice P2. Bind I2C
   at or above that floor when VALID and BUS are set and INPUT and
   INTREE_I2C are clear. The file version belongs to the VERSIONINFO
   resource.
4. Service 1, `PLAT_Get_Bus_Interface`, returns the ring-0 table. Check
   `size` and `version` before use (4.3). Retry a NULL table at the next
   system-VM poll, up to 100 attempts.
5. Register as a bus client with attach replay, as `RDCHID.VXD` does.
   PM function 1 admits an I2C-only callback while the client is serving
   when the asynchronous PS/2 route is unavailable.

PM function 0 of `PLAT.386` stays the version-and-word read for Win16 and
Setup callers. V86 function 20h (system VM only) stays exported. Release
1's W0 gate keeps using function 20h as the proof that the table is
readable and then reads the word through service 0, and is not reworked.

When RDCMOU.DRV enables the BIOS pointing-device route, it checks the
installed DOS mouse driver's version through real-mode INT 33h. The
last hardware step of enhanced-mode Disable restarts the DOS mouse
driver with function 20h for version 6.0 or later, or a reset for older
drivers. Function 20h preserves the DOS event handler, cursor, ranges
and sensitivity. BIOS reporting and its callback are cleared first,
followed by VxD unregister or the PS/2 reset. The BIOS fallback after
VxD retirement uses the same path. The host fixture checks the order,
the vector guard and the once-only restart. The enhanced-mode return to
DOS leg checks pointer movement after Windows exits.

### 3.3 Windows 95, 98, Me

`PLAT.VXD` 0.3.0.0 drops the interim client and the service 2 forwarding
(record 0017 P3). `RDCHID.VXD`'s `coexist.c` admits its own client once
INTREE_I2C is clear.

### 3.4 Mixed-image build retirement (done in R5)

R5 retired the local mixed-image builds, the separate output check, and
the DOS loader and flat-core entry used only by those builds. The retired
loader and entry were `src/dos/winstor.asm` and `src/dos/dosent.asm`.
The Windows helper build produces the RDC pointer and wheel images. The
DOS build delegates to the input resident build.

The DOS resident still includes `win30x.inc`. RDCHID.VXD still links
`src/dos/core/corent.c`, `src/vxd/platvxd.c`, `src/vxd/pnp.c` and
`src/vxd/vxdent.asm`. The DOS host fixtures still use `platdos.c`. The
ring extension fixture reads the loader in the pinned platform checkout.

### 3.5 Setup supplies the platform part

HID over I2C touch on every system needs the platform's I2C bus part for
that system: the DOS pair (`PLATDRV.SYS` and `PLATCORE.BIN`, version 0123h,
client-free) on DOS and Windows 3.x, `PLAT.VXD` on Windows 95 to Me, the legacy
`plati2c.sys` on NT 3.1 to 4.0, and the WDM `plati2c.sys` on Windows 2000 to
Windows 7 (x86 and x64). PS/2, SMBus and USB need no platform part.

The rule for this repository's Setup on each of those systems:

- It carries the platform part for that system. It installs or updates it in
  the same run when the I2C component is selected. Record 0019 section 4
  defines the version checks, file ownership, update and removal rules.
- On a machine with only PS/2, SMBus or USB devices this repository's Setup
  installs alone.
- Record 0019 section 4 supersedes Q89 for older platform input drivers.
  Setup refuses the affected component and asks the user to remove those
  drivers first. This includes `PLATMOU.DRV` and the `PLATMO12.DRV` mouse
  driver linked into `WIN100.BIN` or `WIN200.BIN`. Other qualified takeovers
  still follow Q89.
- Both installers, this repository's and the platform's, detect the hardware
  they support and preselect those components; the user may select more. This
  repository's installer handles the selected I2C part according to record
  0019 section 4.
- Installer technology: NSIS (the NSIS 3.11 ANSI build of rdc-winwdm) for
  Windows 95 to Windows 7, x86 and x64. DOS, Windows 3.x and NT 3.1 and 3.5 keep
  small native installers with the same detect-and-preselect rule. On 9x the
  platform's NSIS front end calls the existing approved install engine (SETUPX
  on the device node, the Me startup block, the hash check) for the device
  install itself.
- Removing this repository's drivers also removes the platform's I2C part
  when this repository's installer installed it and no other platform
  component depends on it.
- Support goes up to Windows 7. Setup never refuses to install on a newer
  Windows (8, 10 or 11) for that reason: it may say that the system is beyond
  the supported range and goes on, and the same holds for the platform part it
  installs. The slices below remove any operating system upper bound that
  refuses installation: in this repository, `setup_provider_row` and
  `provider_wdm_version` in `src/nt/setup/setupplan.c` refuse a system whose
  version has no provider row or is above Windows 7 (reason family).

## 4. Interface contracts

### 4.1 Markers

| Image | Before | After the split |
|---|---|---|
| DOS pair | WIN_VERSION 0122h, word 8000001Fh | 0123h, 8000000Eh; +20h with the I2C suffix, +40h with the identity query |
| `PLAT.386` | 0.1.x / 80000013h (0.1.1.0 / 80000033h with the suffix; the F candidate is 0.1.2.0 / 80000073h, with the identity bit) | 0.3.0.0 / 80000002h (0.3.1.0 / 80000022h; +40h; built as 0.3.2.0 / 80000062h). Its service 0 returns the API version 0123h (`WIN_386_VERSION`, distinct from `WIN_VERSION` 0122h of `PLAT.VXD`) |
| `PLAT.VXD` | 0.2.x / 80000012h (0.2.1.0 / 80000032h; the F candidate is 0.2.2.0 / 80000072h, with the identity bit) | 0.3.0.0 / 80000002h (+20h, +40h) |
| NT | `platps2`, `platsmb`, `plathidi` 0.1.0.0 built | not built; `plati2c`, `platrel` unchanged |

A mixed DOS pair cannot load, because the loader refuses a core whose
offset 72 dword differs from its own version. Undefined bits are ignored,
and VALID clear or an unreadable word declines input (record 0017
section 4.1).

### 4.2 The DOS control block and INT 2Fh at 0123h

- `CBF_AUXWIN`, `CBF_AUXBIOS`, `CBF_MBOX`, `CBF_WINSTD` and `CBF_WHEEL4`
  are not maintained by a platform whose word has INPUT clear: they read
  0 and mean nothing. `RDCHDRV.SYS` (`AUX_OWNER_FLAGS` in `rdchdos.c`)
  keeps the aux ownership state itself from its own INT 15h C2h tracking
  and mailbox and does not read these bits from a client-free platform.
  Fixtures: a 0123h control block with the bits zero while a DOS mouse
  driver owns the aux port through INT 15h C2h, and while Windows standard
  mode holds the mailbox. In both cases the resident must not take the
  port.
- The KQ area (`CB_KQHEAD`, `CB_KQTAIL`, `CB_KQ`) stays reserved in the
  0123h layout and is never reused.
- INT 2Fh AL=03h (mailbox registration) returns a clean failure, so a
  stale `PLATMOU.DRV` fails its start (record 0017 M3 and P1).

### 4.3 Bus calls from a separate binary

- Version and size: all flat bus table layouts use `I2C_IF_VERSION` (1).
  The `size` field distinguishes the base `struct i2c_bus_if`, the
  84-byte layout with target services and the 92-byte layout with
  `acpi_identity` at offset 84 and `acpi_input_nodes` at offset 88
  (`include/i2c/9x/i2cif.h`). `RDCHI2C.MOD` checks for version 1 and at
  least `sizeof(struct i2c_bus_if)` before using the base services.
  `RDCHID.386` also checks version and size before using the table.
  Optional services require a table long enough to contain them. `RDCHID.386` accepts the 44-byte base table and
  requires each entry the client uses; a short table, a wrong interface
  version or a missing required entry is refused.
- Context: DOS calls the bus table inside `mod_poll`. On 3.x, only a
  system-VM poll event and the System_Exit and Sys_Critical_Exit
  control messages may forward bus calls. VMM delivers those two
  messages in the system VM. A timeout schedules a system-VM priority
  event and a VPICD hardware-interrupt callback does no bus I/O.
  PLAT.386 also runs its poll in a system-VM priority event. A suspend
  or hardware-permitted detach can put a device to sleep inline in
  that event while the provider still accepts transfers. Notices that
  cannot run inline are serialized and applied without attempting
  hardware access after the provider window closes.
- Sys_VM_Terminate closes admission, advances the transfer epoch and
  drops the I2C button level through the release path. The next
  system-VM poll event or final exit performs teardown. A busy
  client keeps the wrapper and provider table pinned until its
  active operation unwinds and releases its references. A pending
  stop keeps polling eligible and retries wakeup allocation on later
  entries, including system-VM idle if both allocations failed.
  PLAT.386 retires every registration itself in its own
  Sys_Critical_Exit (`i2cif_force_exit`), which runs after this image's
  exit (init order 0A0000001h exits first). PLAT.386 owns retirement
  of registrations that could not be released by RDCHID.386 at exit.
- `I2C_XFER_BUSY` means no part of the transfer was issued, and the
  read is retried at the next poll.
- `ptp_tick` runs in the same poll as the client's reads.
- The client is polled only: the bus table gives no interrupt service
  (`core_irq` returns 0 today), so this is the stated model on DOS and
  3.x. IRQ 12 virtualization belongs to `RDCHID.386` alone.

### 4.4 The DOS module interface

Module interface 1.1 of record 0017 section 3.3, which the platform
implements in P1:

| Import | Use |
|---|---|
| 1 to 9 (1.0) | Allocation, log, delay, clock, options, `PLAT_SVC_BUS_IF`, `PLAT_SVC_RING_PUT_POINTER`, `PLAT_SVC_RING_PUT_KEY` (unused until record 0017 K2) |
| 10 `PLAT_SVC_CAPS` | `init` refuses unless the version is 0123h or later and the word is client-free (VALID and BUS set, INPUT and INTREE_I2C clear) |
| 11 `PLAT_SVC_PEER` | A pointer to the platform's constant peer slot `{signature, version, size, owner, linear, length, generation}`, through which the module finds `RDCHDRV.SYS`'s peer block: settings, calibration per touch source, lock state. Until the first complete copy the module registers but starts no device. |

Interface 1.1 also has two parts that are not imports (record 0017
section 3.3):

- **The peer-slot INT 2Fh function.** It is the next free function of
  `PLATDRV.SYS`'s INT 2Fh API; the platform assigns the number in P1.
  `RDCHDRV.SYS` calls it at its init with owner 'RDCH', the linear address
  and the length of its peer block, and calls it with zero at its exit.
  The platform stores and returns the values and never reads the block.
  The same owner presenting an identical block registration succeeds
  idempotently and leaves the generation unchanged.
- **Evidence and snapshot write-back.** The module writes refusal
  records, device evidence (record 0006 format, bounded count) and the
  module snapshot of record 0010 slice 6 into the evidence part of the
  peer block, under its own sequence word. `RDCHDRV.SYS` reads them under
  that sequence word. No keyboard byte or key state is written there.

The DOS calibration writer target is record 0018w2. Each 64-byte slot
holds the unsealed record 0013 payload for the device at that DOS I2C
pointer sink index. An all-zero slot selects identity. An undecodable
or inapplicable nonzero slot also selects identity and adds one
evidence record for the slot in that update. The module copies
settings and calibration together under the settings sequence and
reads lock state independently under its own sequence.

A 1.0 loader refuses imports 10 and 11, logs it and skips the module.
`RDCHI2C.MOD` writes ring entries with its own source id, which the
platform assigns in P1 beside source 10h. The ring reader accepts both, so
the old in-tree client and the module are delivered through one path.
Screens and pens use the plain absolute pointer path on DOS and 3.x,
as at platform F. The 3.x touch engine belongs to record 0010 slice 8.
Loading by path entry in `/M:` (MODPATH) is record 0017 question 7.6.

### 4.5 Windows start and exit between the two residents

The platform keeps `winstor.asm`'s order as it is. On 1605h it chains
first, then calls `FN_SHUTDOWN` (which shuts the module down) only when CX
is still 0, so a vetoed start shuts nothing down and needs no 1606h. On
1606h it marks the module for resume, and `mod_resume` runs at the next
poll (`module_resume_pending`), not inside the 1606h handler.

`RDCHDRV.SYS` therefore does not depend on the module's button release
reaching the ring. The DEVICE= line order decides which resident's
handler runs first, so it may act before the module has released
anything. It keeps the button state it has itself delivered from ring
entries. For a client-free enhanced start, before chaining a 1605h
with CX = 0 it gates DOS delivery and validates route ownership and
controller readiness without issuing a controller command. A local
refusal returns CX = 1 without chaining.
A lower veto lifts the delivery gate and preserves the native IRQ queue,
decoder, pending output and peer slot. After acceptance, the resident
stops the native path, releases delivered buttons, neutralises its
hooks and withdraws the peer. A controller failure at this point is
logged and the resident delivery stays stopped. If RDCH is the lower
handler, this whole sequence runs inside the platform's chain call.
On 1606h the resident restarts and reads the ring, whose generation rule
resynchronises it once the module resumes.

Windows standard mode (the 1605h broadcast with DX bit 0 set) and
enhanced mode both start neutral, all buttons up. A held button is
released before the chain in standard mode and in the legacy enhanced
path. In the client-free enhanced handover, the release follows
acceptance by the lower handler, before the broadcast returns. After
1606h DOS returns released with no stale held state, and the next real
report sets the state afresh.

When RDCHDRV.SYS loads before PLATDRV.SYS it attaches to the platform
at its first idle retry about one second later. Reports in that first
second after the late attach are not delivered.

Fixtures: both DEVICE= orders, each with a button held across 1605h; a
vetoed start (CX non-zero after the chain), with no shutdown, no button-up
and no lost entry; and a 1606h followed by the deferred resume. The DOS
and Windows 3.1 guest legs repeat both orders.

### 4.6 The IRQ 12 sharing header

The client-free pair hooks neither INT 09h nor INT 74h. The rule now binds
`RDCHDRV.SYS`, which becomes the hooker. Its INT 74h hook carries the
standard sharing header (short jump, previous vector, 'KB', flags, reset
stub), and it unhooks only when it is at the head of the chain, otherwise
it neutralises in place. Its chain guard keeps handling headerless hooks
from platform builds before `f139a25`, and gains a "no platform hook"
fixture.

### 4.7 Old and new pairings

| | Platform INPUT (F or older) | Platform client-free |
|---|---|---|
| DOS, winhid release 1 (W0 gate and ring reader) | As today: with `/NOKBC`, `RDCHDRV.SYS` takes the aux port and delivers source 10h. | PS/2 works, no I2C pointer. Platform Setup refuses this pairing without a consent path (record 0017 P4). |
| DOS, winhid with `RDCHI2C.MOD` | The module refuses (not client-free), and the platform's client keeps source 10h: same behaviour as today. | Full function, one I2C client. |
| 3.x, `RDCHID.386` release 1 (W0) | Declines input under an INPUT word. | Claims PS/2 and SMBus, binds no I2C; platform Setup refuses the pairing. |
| 3.x, `RDCHID.386` with W3 | Takes PS/2 and SMBus only with the effective switches; binds no I2C (record 0017 section 4.2). | Full function. |
| 9x, `RDCHID.VXD` 0.0.1.0 | INTREE_I2C is set: it holds its own client and serves service 2. | Admits its own client. |
| NT | `RDCSMB` and `RDCHIDI` refuse while `plat*` input services are installed (record 0017 section 4.2). | No platform input image exists. |
| No platform | `RDCHDRV.SYS` and `RDCHID.386` serve PS/2 (and SMBus on 3.x); I2C reports the missing platform. | |
| DOS, `RDCHI2C.MOD` loaded but no `RDCHDRV.SYS` | | The module finds no published peer block, registers its client, starts no device, and logs once through `kprintf` that no winhid resident is present. This changes behaviour from F, where the platform's client worked alone. winhid Setup always installs the module and the resident together, and `docs/using/` says so. |
| DOS, `RDCHDRV.SYS` loaded after the platform, in a later menu block or by `INSTALL=` | | The module stays idle until the peer slot is published. The resident retries publication from its INT 08h poll until the platform answers, and reissues the registration after the platform's 1606h and periodically thereafter (record 0018w2). Delivery starts at the module's first complete copy. |
| Build | The pin check refuses any other platform commit; `capcheck.py` compares the words with the pinned headers; a deletion of a file in `platform-files.txt` waits until the pin no longer lists it. | |

### 4.8 What the platform exports afterwards

| System | Export |
|---|---|
| DOS | `PLATDRV.SYS`: INT 2Fh multiplex ('PL' 'AT'), control block (4.2), event ring (AL=08h, `winring.h` version 1), module loader 1.1, 1605h/1606h in the order of 4.5 (chain, then shutdown only when CX = 0; deferred resume), the flat I2C table (4.3), the ACPI identity query (slice L) |
| 3.x | `PLAT.386`: services 0 and 1 (table as 4.3, identity at offset 84), PM function 0, V86 function 20h (system VM); PM 1 to 4 return FFFFh with carry |
| 9x | `PLAT.VXD`: services 0 and 1, the identity query, V86 3, 4 and 21h |
| NT 3.1 to 4.0 | `plati2c.sys`: `\Device\PlatI2c` with 0x801 (v1 query); slice J serves a limited 0x802 table and adds 0x810 and 0x811 |
| 2000 and later | `plati2c.sys` WDM: `PlatI2cInterfaceId` (version 1), no identity query |
| Build | The pinned framework and headers; `plat_smb_bus.c` and the claim headers by source binding |

### 4.9 The slice J findings

1. **Logical acquire (0x802) is served as a limited table (4.8).** It is a provider
   function of `plati2c.sys`, which stays. After the move its only client
   is `RDCHIDI.SYS` (task 8.34). Slice J tests it with a stub client, and
   the pinned winhid client is the acceptance check. 0x801 stays until
   task 8.34 has moved every client.
2. **The slice L collector sits in `winusb9x/acpi.c` with 32-bit
   casts.** ACPI stays, and the move does not touch `acpi.c`. J's move of
   the collector reaches here by a pin bump, which must add the new files
   to `platform-files.txt`.
3. **NT discovery records no table position or Device offset.**
   `i2cctrl.c` and `aml.c` stay. This work is independent of the move.
4. **0x810/0x811.** The NT I2C HID client is already here as
   `RDCHIDI.SYS`, and `plathidi.sys` is deleted. On NT the platform
   exports exactly the rows of 4.8, to kernel-mode callers only, with the
   reply layout in a public header under `include/i2c/nt/`. The consumers
   are `RDCHIDI.SYS` and, optionally, `RDCSMB.SYS` for SMBus pad ids.

J touches only kept files: `acpi.c`, `aml.c`, `i2cctrl.c` and `include/`, and it moved the identity collector to `src/common/acpiident` and added `i2copen.c` and `plat_i2c_validate.c`. It
can run in parallel with the move, and the platform deletions rebase over
it on the build lines. By the maintainers' decision it restarts now.

## 5. Memory budgets

| Item | Today | After | Budget |
|---|---|---|---|
| `PLATDRV.SYS` (conventional or upper, resident) | 18,192-byte image | Loses the 8042 queue code, the INT 09h/74h hooks, C2h tracking and the mailbox (est. 1 to 2 KB; the KQ area stays reserved) | No growth; resident paragraphs measured and recorded in P1 |
| `RDCHDRV.SYS` (conventional or upper) | 18,064-byte image | Gains the peer-slot publication and its retry, the timer-tick queue drain, and the delivered-button state with the 1605h button-up (W2) | Growth over 512 bytes needs a maintainer decision |
| Peer block (record 0017 section 3.3) | none | In `RDCHDRV.SYS`'s resident memory, as record 0017 has it, so that it loads into an upper memory block with the resident. It cannot live in `RDCHCORE.BIN`'s XMS block: `RDCHI2C.MOD` runs in the platform core's address space, which does not map that block (above 16 MB). Header 16 bytes, settings est. 512 bytes, calibration 4 touch sources at est. 64 bytes, lock state 8 bytes, evidence 16 records at 32 bytes, snapshot at most 1 KB: est. 2.3 KB | At most 4 KB, in addition to the 512-byte figure above, loadable into an upper memory block (maintainers' decision). |
| `PLATCORE.BIN` (extended) | 79,786 bytes | Loses `ptp` (est. 4.5 KB code), the `i2c` client part (est. 5 KB), `hidmouse`, the `kq` code (est. 1.5 KB) and their BSS | Shrinks |
| `RDCHI2C.MOD` (module window, extended) | none | Client, engine, `hidmouse`, glue (est. 16 to 24 KB image) | Image at most 48 KB; pool use at most 16 KB, refused above that with a log line |
| `PLAT.386` (3.x, locked) | 128,492 bytes | Loses PS/2, SMBus, the client, the engine and the PLATMOU callback (est. 35 to 45 KB) | Shrinks |
| `RDCHID.386` (3.x, locked) | 58,201 bytes | Gains the client and `hidmouse` (the engine is already linked) | At most 96 KiB on disk |
| 3.x total locked | `PLAT.386` and `RDCHID.386` both carry PS/2 and SMBus | One copy | Lower than today |

The built RDCHI2C.MOD image occupies 48,257 of 49,152 bytes, leaving
895 bytes free in the module window. Any further client port needs a
maintainer budget decision.

## 6. Build, packaging and Setup

### 6.1 The platform

- `build.cmd` builds only client-free images (`PLAT_NO_INTREE_I2C` for
  every marker producer). The link checks and `clientfree.py` refuse any
  input symbol, and `ioscan.py` finds no 8042 access in the DOS core.
- `build-win.cmd` drops the three pointer drivers. `build.py` and
  `build_wdm.py` build `plati2c` and `platrel`. The legacy NT build
  keeps `platnt.sys` as a reduced I2C development provider outside the
  release packages.
- The INFs `PLATPS2`, `PLATSMB`, `PLATSMOU`, `PLATHIDI`, `PLATHIDK`,
  `PLATHIMO`, `PLATMOU`, `OEMSETUP` and their REG and INI files go.
  `SHA256.TXT` and `free/` do not change.
- Platform Setup (lane platsetup, record 0008):
  - Its DOS and 3.x rows install the client-free pair and `PLAT.386` only
    when winhid's DOS and 3.x drivers are installed at record 0017's floor
    (P4), and refuse otherwise.
  - Its 9x rows ship `PLAT.VXD` 0.3.0.0 with `RDCHID.VXD` 0.0.1.0 or later.
  - It recognises a running DOS pair by an accepted set, not by its own
    build's WIN_VERSION. Today `s2probe.c` (the resident probe) and
    `s2recipe.c` (the live-flat check) compare the live version with
    `WIN_VERSION` for equality, and the non-bridge route requires
    `live_input`. Once P1 sets 0123h, a Setup built from the new tree would
    no longer recognise a running 0122h pair. The accepted set is
    independent of the build's own version and has two entries, each with
    its own `live_input` rule:
    - 0122h with a word mask: VALID, INPUT, BUS, RING, EXT and INTREE_I2C
      set, with the I2C suffix (20h) and identity (40h) bits allowed. The
      word reads 8000001Fh, 8000003Fh or 8000007Fh, with or without
      `/NOKBC` effective.
    - 0123h with the client-free mask: VALID and BUS set, INPUT and
      INTREE_I2C clear, with the suffix and identity bits allowed.
    Fixtures cover a live 0122h INPUT pair (an upgrade from F), a live
    0123h pair, a mixed pair and an unknown version. This change lands in
    P1, before any F fallback or upgrade is used.
  - It keeps the detection of an installed `PLATMOU.DRV`, the PS/2
    handback and the restore, because they undo the platform's own earlier
    state.
- The layout move of platform record 0007 comes last.

### 6.2 This repository

- New image `RDCHI2C.MOD`, built by `src/dos/build-hid.cmd` against the
  pinned `winmod.h`. `RDCHID.386` links the client in
  `src/vxd/build-386.cmd`.
- The pointer drivers build as `RDCMOU.DRV`, `RDCMO12.DRV` and
  `RDCWHL.EXE`, with their INF and `OEMSETUP.INF` rows renamed. These
  names are drafts until the maintainers approve them.
- Release layout: `dos/` takes `RDCHDRV.SYS`, `RDCHCORE.BIN` and
  `RDCHI2C.MOD`; `win1-3/` takes `RDCMOU.DRV`, `RDCMO12.DRV`, `RDCWHL.EXE`,
  `RDCHID.386` and the INF.
- winhid Setup:
  - The DOS installer (record 0010 slice 10) writes the `/M:` entry and
    the `RDCHDRV.SYS` line.
  - The 3.x rows write `RDCHID.386` and `RDCMOU.DRV` (record 0017 W4).
  - NT Setup keeps its takeover of hand-installed `platps2`, `platsmb`
    and `plathidi` (lane S5).
- The pin moves past the platform deletions in its own commit (R5), after
  the fixture swap of 2.5.

### 6.3 Release 1, and the fallback

By the maintainers' decision, `dos/` and `win1-3/` are in winhid release
1, and the platform's client-free DOS pair and `PLAT.386` ship together
with it. W2, W3, D3, the S rows and their legs are on release 1's path
(section 9).

The fallback only applies if a DOS/3.x half misses the release. Before
the history wipe, F is kept outside git as a source snapshot (an archive
of the tree with its SHA-256). The hashes of the Step A candidates built
at F (the DOS pair, whose candidate manifest reads 8000007Fh while the build
prints 8000001Fh for the DOS core, `PLAT.386` 0.1.2.0, `PLAT.VXD` 0.2.2.0, all with
the identity bit) are recorded
with it in the platform candidate manifest. The platform deletions merge
only after those hashes are recorded. Platform Setup refuses the
client-free DOS and 3.x images until W2 and W3 are admitted. If a half
misses the release, that family ships its F candidates instead, which are
the bytes already read, and a defect fix is rebuilt from the snapshot.
This route is usable only after Setup's accepted-version set of 6.1 has
landed, so that a new Setup recognises the F pair.

## 7. Identical-behaviour verification

### 7.1 Golden traces (host)

This follows the method of record 0012: frozen traces are recorded first,
and a difference is allowed only as its own commit with a decision id.

- **I2C pointer, DOS and 3.x.** A host harness drives the platform's
  in-tree client at F in both DOS delivery modes: without `/NOKBC`,
  through `kq_put`; with `/NOKBC`, through the ring with its clamps
  (as built at F: relative coordinates clamp at +-32767, wheel and pan at +-127,
  and absolute coordinates are stored as unsigned 16-bit values). The harness runs the client (the
  `i2c.c` client part, `hidmouse.c` and `ptp.c`)
  with the `i2ctest.c` and `t_host.c` fixtures: a mouse with wheel and AC
  Pan, a pad in touch-pad mode, a touch screen, a pen, several report ids,
  and a touch screen with a mouse collection. It records the
  `plat_mouse`/`plat_mouse_abs` calls. The same inputs go through
  `RDCHI2C.MOD`'s client (module build) and `RDCHID.386`'s client (host
  build), which record ring entries and PM API calls. The normalised
  streams must be equal: position, wheels, buttons, and timing in ticks.
  The platform traces are committed here under
  `src/core/i2chid/test/trace/golden/` in R0, before the platform deletes
  the code.
- **Legacy I2C PCI fallback.** Follow platform change `1ef65a8`.
  The legacy scan tries the usual addresses on eligible Intel LPSS PCI
  controllers when no legacy ACPI controller has started. A controller
  already started by an earlier scan still suppresses fallback. The
  staged owner fixture covers missing, opened and cancelled ACPI
  controllers. The winhid I2C fixture checks whether fallback is tried
  with a missing controller and suppressed across repeated starts with
  an open controller.
- **DOS delivery.** For the same event stream, the platform's `kq_put`
  bytes (D3h packets, D2h wheel keys) and `RDCHDRV.SYS`'s delivery from the
  ring (its loader model in `src/dos/test`) must give the same 8042 bytes
  and mailbox calls. This includes the drain from `RDCHDRV.SYS`'s timer
  tick under InDOS.
- **PS/2 and SMBus on 3.x.** A trace of `PLAT.386`'s PS/2 and SMBus path
  at F is added beside record 0012's traces and must match `RDCHID.386`'s.
- **Timing on 3.x.** `PLAT.386` and `RDCHID.386` run different timers.
  F requests a 16 ms timer, and the schedule file, not that timer, sets the
  comparison grid (10 ms). F emits no inertial wheel events after a lift, and
  the goldens keep that. Timing (taps, drag, scroll inertia) is compared only with both harnesses
  driven by one virtual clock and one poll schedule. The traces compare
  event order and tick values under that schedule, never wall time.
- **Known defect at F.** The F images carry a reversal of absolute vertical motion on the BIOS pointing-device route: `plat_mouse_abs` forms the previous Y minus the new Y and `ps2_flush` negates it again, so a pen or touch screen moved down reaches a DOS mouse driver as motion up. winhid's resident does not reproduce it, and the golden difference is an intended correction. The F fallback (6.3) therefore ships this known defect, and is not chosen without that knowledge.
- **Delivery granularity on 3.x (D-0018-386-1).** `RDCHID.386` delivers one callback per client sample and clamps each relative sample at +-32767. Platform F accumulated the samples between two drains, clamped the sum, and let an absolute sample win the tick. A single HID relative sample always fits in 16 bits, so the per-sample clamp never changes a real report; the sums differ only past 32767 counts between two drains, and an absolute sample no longer discards relative motion of the same tick. The client-call stream, the button edges and their order are identical to F. The six I2C scenarios are compared with F at the client boundary and the shared-pointer case at the PM boundary; the replay prints both differences as labelled expected differences.
- **NT.** No shipped NT image changes. `plati2c.sys` and `platrel.sys` are
  compared with their pre-split builds; only the `__DATE__` banner, the PE
  TimeDateStamp and the checksum may differ.

### 7.2 Host checks after the split

**Platform:**

- every image builds at exit 0;
- `linkcheck.py --step-b-dos`, `--step-b-386` and `--step-b`, plus
  `clientfree.py`, `vxdversion.py`, `capcheck.py` and `ioscan.py`;
- `tcorei2c.c`, `tvxdi2c.inc`, `ownertest.c`, `resolvetest.c`,
  `i2cif_test.c` and `acpiidtest.c`;
- `tmodload.c` (imports 10 and 11, refusal by a 1.0 loader, the
  peer-slot function, shutdown only when CX = 0 after the chain, deferred
  resume);
- `tring.c` (the new source id);
- a control-block fixture for 4.2 (bits zero, KQ area reserved, AL=03h
  refused);
- NT `hosttest.py`.

**Here:**

- the full build of every target, the pin check, `capcheck.py` and every
  host suite;
- the module against `tmodload` and `tring`;
- `rdchdos.c` fixtures for the aux bits of 4.2;
- the INT 74h route fixture on the winhid-owned stub, in both load
  orders;
- `tvxdlife` cases for the service 0 and 1 binding: an absent DDB, a
  short service table, an INPUT word, EAX 0122h with a client-free-looking
  word (refused), a NULL table and its retry, and the base, 84-byte and
  92-byte layouts, all with version 1. Also a poll timer that fires
  while a DOS-box VM is current: it
  schedules a system-VM event and makes no bus call. A bus call attempted
  from a hardware-interrupt callback must be refused;
- DOS module replay: start the I2C client with the base, 84-byte and
  92-byte tables at version 1. Refuse version 2 and a table shorter than
  the base layout.
- `RDCHDRV.SYS` hand-over fixtures of 4.5: both DEVICE= orders with a
  button held, a vetoed 1605h, and the deferred resume;
- the pairing rows of 4.7 for the module without the resident and for a
  resident loaded later;
- platform Setup's accepted-version fixtures of 6.1.

### 7.3 Guest legs

Each leg runs the old pair (the F images with winhid release 1) and the new
pair (the client-free platform with the winhid drivers). The verdicts must
be the same for both.

- **MS-DOS and FreeDOS.** `dw-i2c-pci` with the `i2c-hid` mouse, pad and
  touch-screen models, plus the PS/2 pad. Pointer motion, wheel, buttons
  and absolute position; the module loading, and its refusal on a 1.0
  loader; both DEVICE= orders; conventional and upper memory read with
  `MEM`.
- **Windows 3.1 standard mode**, on the same image: `RDCMOU.DRV` fed
  through the mailbox; Windows started with a button held.
- **Windows 3.1 enhanced mode**, `PLAT.386` 0.3.0.0 with `RDCHID.386`: the
  PS/2 pad, the i801 SMBus model, I2C mouse and touch, a DOS box, and exit
  to DOS with the module resumed and no button held.
- **Windows 95 RTM or OSR2, 98 first edition, 98 SE and Me.**
  `RDCHID.VXD`'s client over `PLAT.VXD` 0.3.0.0 with an I2C pad and
  screen; upgrades from 0.1.0.0 and 0.2.x.
- **NT:** none.

These are record 0017's W2, W3 and P3 legs, with the old pair added.

## 8. Lanes and rebase order

| Lane | State | Overlap | Order |
|---|---|---|---|
| Ring reader | Merged (74964900), pin `f139a25` | | Its reader is the DOS delivery path; W2 adds the second source id, the winhid-owned INT 74h stub and the "no platform hook" fixture. |
| Calibration K8 (`wt/winhid-calib-k8`) | 19 ahead | `src/win32`, `src/nt/setup` | Independent. |
| Device report R4 (`wt/winhid-r4`) | 9 ahead | `src/win32`, `src/core/diag` | Independent. |
| NT Setup S5 (`wt/winhid-s5`) | 8 ahead | `NOTICE.md`, `docs/legal-provenance.md`, `source-files.tsv`, `src/nt/inf` | Lands before R2. |
| Logical I2C client 8.34 (`wt/winhid-834`) | 1 ahead, 3 behind; WIP pin to 9c85322 | pin, `platform-files.txt`, build scripts | Its pin move lands before W2 and W3 if its suites turn green; its client work continues after R5. |
| Platform Setup s2b and s2c (`wt/plat-setup-s2b`, `wt/plat-setup-s2c`) | 22 ahead each | `build-win.cmd`, `setup-s2.cmd`, the `s2*` sources | Land before P-W; otherwise rebase over it, keeping their Setup lines and dropping the pointer-driver steps. |
| Slice J (`wt/plat-j`) | record text only | kept files only | Restarted now by the maintainers' decision; it runs in parallel with the move, and the P slices rebase over it on the build lines. |

Order: S5, s2b/s2c, the 8.34 pin move (if green), J (any time); R0 (F, the
snapshot, hashes, traces); R1, R2; W2 with P1 and W3 with P2, each pair
together; P3; P-NT; P-W; the fixture swap; R5; the platform layout move
last.

## 9. Slices

| Slice | Repository | What | Size | After |
|---|---|---|---|---|
| R0 | both | Freeze; land the in-flight merges; record F; keep the source snapshot and the Step A candidate hashes (6.3); capture the platform golden traces and the NT settings-reader fixture. | S | Lanes of 8 |
| R1 | winhid | Delta audit against the owners here, over a generated list: `git log 4dbd3ec..F` restricted to the move and split paths of section 2 (161 commits at 9c85322; the list is regenerated at F and kept with R1's working files). Each missing fix is ported as its own commit ("follows platform `<hash>`"). Already ported: the kernel-mode port requests, the legacy PS/2 synchronization event, the FCH series, the ring reader's fork updates. Still to check: SMBus source binding parts 3 and 4, the keyboard-logging series, `winmouse.asm`'s quiet start, the `i2c.c` fallback-address commits. | M | R0 |
| R2 | winhid | Adapt `isrchain.py`; provenance rows; document merges. | S | R1 |
| P1 | platform | Client-free DOS pair: delete the DOS input half (2.2) as one unit; the `i2c.c` owner-only reduction; 0123h; the control-block rules of 4.2; module interface 1.1 (imports 10 and 11, the peer-slot INT 2Fh function, the evidence write-back, the module's ring source id), keeping the 1605h/1606h order of 4.5; no-op tokens; `core.h` declarations retired; platform Setup's accepted-version set (6.1); link and I/O checks. | L | R0 |
| W2 | winhid | `RDCHI2C.MOD` from the shared client source; client-free admission; the peer block in resident memory (upper memory when available) with its publication and retry; evidence write-back; `RDCHDRV.SYS`: second ring source, aux bits kept internally (4.2), timer-tick queue drain, delivered-button state and the 1605h button-up (4.5), the INT 74h header rule and the winhid-owned stub; traces in both modes; DOS and 3.1 standard legs. | L | P1 on a branch, 8.34's pin |
| D3 | winhid | `RDCMOU.DRV`, `RDCMO12.DRV`, `RDCWHL.EXE` names; INF and `OEMSETUP.INF` rows. | S | R0 |
| P2 | platform | Client-free `PLAT.386` 0.3.0.0 (2.3). | M | P1 |
| W3 | winhid | I2C client and absolute pointer in `RDCHID.386` through services 0 and 1 (floor EAX >= 0123h and a client-free word), bus call context as in 4.3; traces under one virtual clock; enhanced-mode leg. | M to L | P2 |
| P3 | platform | `PLAT.VXD` 0.3.0.0 without the interim client; 9x legs. | M | R0 |
| P-NT | platform | Delete the NT input images, sources, INFs and tests; keep `platsmb.h`, `smbowner.h`, `smbpci.h`; reduce `img_all.c`. | M | R1 |
| P-W | platform | Delete the Windows pointer drivers and installer rows; README, NOTICE, legal provenance, roadmap and docs point here. Platform Setup replaces `PLATMOU.DRV` and `PLATMO12.DRV` with this repository's counterparts when it installs the 0123h DOS pair: the SYSTEM.INI mouse line on 3.x, and the driver linked into `WIN100.BIN` and `WIN200.BIN` on 1.x and 2.x; until then the old drivers get no motion. | S | D3 |
| R5 | winhid | Pin past the P slices after the fixture swap; list every pinned file that changed; drop deleted files from the list; link RDCHIDI with `include/i2c/nt/i2copen.c` and `include/plat_i2c_validate.c` in place of `src/host/nt/i2cif.c`, which remains in the tpadif stage. List the private ACPI identity inputs for 9x ACPI host staging in `platform-files.txt` (platform record 0009 section 5 and section 2.5); mixed-image build retirement completed (3.4); full build. | S to M | All P slices, W2 |
| S | both | Setup rows: platform Setup pairing refusals (record 0017 P4), and platform Setup's install logic and version checks as the entry that this repository's Setup calls to install or update the platform part (winhid Setup calls it, 3.5); this repository's Setup carries the platform part of each system and installs it as 3.5 says, with the pointer driver swap on DOS and 3.x and no refusal on a newer Windows; winhid DOS and 3.x installer rows (W4), which install the module and the resident together; the release-1 layout of `dos/` and `win1-3/` in `scripts/release-layout.txt`. | M | W2, W3 |

Release 1 path: R0, R1, R2, D3 and P3 start together. P1 and W2 run as a
pair, then P2 and W3, then S, P-NT, P-W and R5. The legs of 7.3 close the
release. W2 and W3 are the two L slices on the release path, and the DOS
and Windows 3.1 standard and enhanced legs are new release-1 legs.

## 10. Maintainers' decisions recorded

- **Release scope.** `dos/` and `win1-3/` are in winhid release 1. The
  platform's client-free DOS pair and `PLAT.386` ship with it. The F
  candidates are a fallback only (6.3).
- **History.** Both repositories' histories are wiped before the first
  release, so the move is a plain file move (1.1).

- **Slice J.** It restarts now and runs in parallel with the move.

- **Peer block budget.** About 2.3 KB estimated, 4 KB cap, in `RDCHDRV.SYS`'s
  resident memory, loadable into an upper memory block (section 5).

### Open items

- `rdch_mod_lock_state` has no consumer yet. It is reserved for the lock
  indicator and tray status in 0010 slice 10 (Clients, reports, applet
  and setup) and 0013 slices S3 tray and S4 early status UI, where
  applicable.
- `rdch_peer_latest_evidence` has no consumer yet. The DOS calibration
  writer in 0013 slice S7 early calibration will use it.

## 11. What this amends

- Record 0017: its P1 and P2 now delete the input halves, with the
  interface work of 4.2 to 4.5. W2 and W3 bind as 3.1 and 3.2 say
  (services 0 and 1 for W3). Section 6's per-system retirement no longer
  holds back source deletion; package admission waits for the floors.
- Record 0001 sections 13 and 14: no second copy is made with history; the
  removal branch is P1, P2, P3, P-NT and P-W.
- Requests to the platform: the markers of 4.1; the control-block and
  INT 2Fh rules of 4.2; module interface 1.1 with the peer-slot function,
  the evidence write-back and a ring source id; the unchanged 1605h/1606h
  order of 4.5; the table checks of 4.3; Setup's accepted-version set
  (6.1); and the snapshot and hashes of 6.3.
- Release layout here: `dos/` and `win1-3/` join release 1.
