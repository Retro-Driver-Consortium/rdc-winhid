# Notice

This repository is GPL-2.0-or-later. `LICENSE` is the text of the GNU General Public License version 2.

The first arrival is the move from rdc-platform-drivers (development branch at platform commit 4dbd3ec), merged with its history: `docs/provenance/source-files.tsv` lists every moved file (new path, platform path, earlier platform names, SHA-256 at arrival, class), `path-map.txt` the renames, `commit-map.txt` the old and new commit hashes. The platform's own `NOTICE.md` rows, which say where each moved file came from (WINUSB 1.4, Linux-derived files and their licence lines), are kept as `docs/from-platform/NOTICE.md` and apply to the moved files under their new paths. Each later arrival adds its rows here: what came from where, and any licence line a file carries (`docs/legal-provenance.md`).

The T1c HID moves put report parsing and input translation under
`src/core/hid/nt` and the HID over I2C client under `src/core/i2chid/nt`.

The DOS PS/2 split in record 0010 derived `src/dos/rdchdrv.asm` from
`src/dos/winstor.asm` and `src/dos/core/rdchdos.c` from `src/dos/platdos.c`.
Record 0018 section 3.4 retires the arrived DOS loader and flat-core entry.
Record 0046 takes the DOS and Windows 1.x to 3.x files out of the tree.
The first-arrival hashes of the files that left remain in
`docs/provenance/source-files.tsv`.

## Later arrivals from rdc-platform-drivers

| File | Where it comes from | Licence |
|---|---|---|
| `src/nt/test/imgcomb.c` | `src/host/nt/img_all.c` from rdc-platform-drivers at f139a25, retained as a pad interface test fixture, with an SPDX line added and its header comment replaced; the module order and entry table are unchanged | GPL-2.0-or-later |
| `src/nt/test/tsmblegacy.c` | `src/host/nt/test/tsmblegacy.c` from rdc-platform-drivers at 9c85322, adapted to use the pinned include path and exercise claim report conflicts, restoration and lost-report handling; it carries no licence line of its own | the platform's own licence statement for the file |
| `src/nt/test/mmio_width.py` | `src/host/nt/test/mmio_width.py` from rdc-platform-drivers at 9c85322, adapted for the WinHID layout | GPL-2.0-only |
| `src/nt/test/smbaudit.py` | `src/host/nt/test/smbaudit.py` from rdc-platform-drivers at 9c85322, adapted for the WinHID layout; it carries no licence line of its own | the platform's own licence statement for the file |
| `src/nt/rdchid.rc` | `src/host/nt/platnt.rc` from rdc-platform-drivers at the pinned commit, with an SPDX line and a comment added and `ProductName` changed | GPL-2.0-or-later |
| ACPI identity fixture generator in `src/vxd/test/modtest.py` | `src/host/9x/test/modtest.py` from rdc-platform-drivers at 9c85322 | GPL-2.0-or-later |

The SMBus pad-ID fixture `src/core/smbus/nt/test/tsmbids.c` keeps the
WinHID deferral cases from `src/core/smbus/nt/test/tsmbown.c` under
GPL-2.0-or-later.

## Arrived from TOUCHWIN 1.0

Touch screens, pens, precision touch pads and the shared gesture engine (design record 0002), from TOUCHWIN 1.0 by ages2001, at commit 2958949: used with the author's approval, per the maintainers. Each file keeps its own notices unchanged. TOUCHWIN's `LICENSE` and file notices are the GNU GPL version 2 only; that is recorded, with no conclusion drawn. The files are `src/core/touch/core/twcfg.c`, `twcore.h`, `twgest.c`, `twhid.c`, `twproto.h`, `twser.c`, `src/core/touch/test/host/twtest.c` and `src/core/touch/test/qemu/dev-mtouch.c`; their paths in the TOUCHWIN tree and their SHA-256 are in `docs/provenance/source-files.tsv` (and, as upstream bytes, `docs/provenance/touchwin-upstream.sha256`). `dev-mtouch.c` is QEMU device code and stays GPL-2.0-only with its own notice.

Also arrived from TOUCHWIN 1.0, at commit 1128db7 (same approval and notices): `src/wdm/rdctouch.c` (arrived as `twwdm.c`; the HID minidriver, to be reshaped into `RDCTOUCH.SYS` by later commits that say why), `src/wdm/rdctouch.inf` (arrived as `touchwin.inf`) and `src/wdm/ntcrt.c`. Their SHA-256 are in `docs/provenance/source-files.tsv`.

Also arrived from TOUCHWIN 1.0 by ages2001 (same approval and notices): `src/nt/twntser.c`, the NT serial reader, kept whole on arrival for `RDCTSER.SYS`. The first-arrival and upstream SHA-256 are in `docs/provenance/`.

## Arrived from USBWIN 1.3

`plat_kbd_leds` in `src/vxd/platvxd.c` (the lock lights of an I2C keyboard) arrived from `usbwin:src/vxd/platvxd.c` (SHA-256 `2aee2b47d32fc25e58ba6e4443ad4458fdef98c9f3c88697e822a1bb4df52fdf`), adapted to this file's init-state query. The maintainers' GPL-2.0-or-later statement applies.

`src/nt/setup/pnpinst.c` arrived unchanged from `usbwin:src/nt/tools/pnpinst.c` (SHA-256 `2eb2767950ad7577f5ab5f457f380738f2a671d38e63c25884d5af1774313eb3`). The maintainers' GPL-2.0-or-later statement applies. The file carries no notice of its own. Record 0011 section 7.6.8 identifies the portions adapted in `src/nt/setup/portinf_native.c`.

The maintainers state that USBWIN 1.3 is GPL-2.0-or-later, like WINUSB, and decided that its code may be reused and cited (record 0009, section 9). The NT helper and five NT 3.1 export lists arrived at `27a73aa`. Each file keeps any notice it carries; `usbmon.c` carries no notice of its own. The paths and SHA-256 hashes are also recorded in `docs/provenance/source-files.tsv`.

| File here | USBWIN 1.3 path | SHA-256 at arrival |
|---|---|---|
| `src/win32/rdchmon/rdchmon.c` | `usbwin:src/nt/tools/usbmon.c` | `3452f6401ec722acead158b530b4a6acaa0bf7bcf51c297940d957f07c066df1` |
| `src/win32/rdchmon/nt31/kernel32.exp` | `usbwin:src/nt/build/nt31/kernel32.exp` | `19e36683b3ec2fbe0ccfe6ca82dcfe775afc1622d026e8f466cefadc336f2409` |
| `src/win32/rdchmon/nt31/user32.exp` | `usbwin:src/nt/build/nt31/user32.exp` | `475e6883c5acf837cc935273f9716d1f903f75cfd91fd1ca4eddf27e9c8505e8` |
| `src/win32/rdchmon/nt31/gdi32.exp` | `usbwin:src/nt/build/nt31/gdi32.exp` | `99773131a6fe7e80a600b9e4adc918d1be5abbf1321a0cce19b32c0cae7ca3bd` |
| `src/win32/rdchmon/nt31/advapi32.exp` | `usbwin:src/nt/build/nt31/advapi32.exp` | `c8bb8de7bf0829650a3b90a6fc110680aff5b47d193f8bd649f68dd6f1efc7d9` |
| `src/win32/rdchmon/nt31/winmm.exp` | `usbwin:src/nt/build/nt31/winmm.exp` | `a53d60b06b2b2f3658fc73fc8640c769adf0c2210f5a405ee4f1c3a7a817998e` |

- Drag lock and pinch from USBWIN 1.3 `usbwin:src/nt/src/ptp.c` (SHA-256 `40cb03124198145296e23f0ccea88628391157a11533df1e97e5089a0c7fab5b`): carried into `src/core/engine/nt/ptp.c` from `Settings()` (64-65), `CtrlKey()` (181-188), distance (190-196), `Frame()` (267-279, 324-356, 394-422, 445-450), and `PtpTick()` (557-566), under the maintainers' statement that USBWIN 1.3 is GPL-2.0-or-later, like WINUSB.

`src/core/usbpad/test/padrd.h` holds the report descriptor of the simulated touch pad of `usbwin:src/tests/qemu/uredir.py` (SHA-256 `412c65115f1099f58652ee72abf64a8190c77eb244de5e27720e1597e25eca9e`), as bytes. `src/wdm/usbpad/test/sim/rdcutpsim.py` holds the usbredir protocol, device base and touch pad of the same file (same SHA-256). The maintainers' GPL-2.0-or-later statement applies.

## Moved files with other sources or licence lines

| File | Where it comes from | Licence |
|---|---|---|
| `src/core/smbus/dos9x/smbtp.c` | Protocols and PCI ids as Linux's `rmi_smbus.c`, `elan_i2c_smbus.c`, `i2c-i801.c` and `i2c-piix4.c` have them, as the files say | GPL-2.0 (Linux, for what follows it) |
| `src/core/smbus/nt/smbtp.c` | Protocols and PCI ids as Linux's `rmi_smbus.c`, `elan_i2c_smbus.c`, `i2c-i801.c` and `i2c-piix4.c` have them, as the files say | GPL-2.0 (Linux, for what follows it) |
| `src/core/smbus/nt/smbus.c` | Protocols and PCI ids as Linux's `rmi_smbus.c`, `elan_i2c_smbus.c`, `i2c-i801.c` and `i2c-piix4.c` have them, as the files say | GPL-2.0 (Linux, for what follows it) |
| `src/core/smbus/nt/smbtpdec.c` | Protocols and PCI ids as Linux's `rmi_smbus.c`, `elan_i2c_smbus.c`, `i2c-i801.c` and `i2c-piix4.c` have them, as the files say | GPL-2.0 (Linux, for what follows it) |
| `src/core/ps2/dos9x/ps2tp.c` | Protocols "after Linux" `synaptics.c`, `elantech.c`, `alps.c`, `psmouse-base.c`, as the files say | GPL-2.0 (Linux, for what follows it) |
| `src/core/ps2/mouse.c` | Relative PS/2 protocol split from the direct NT controller and i8042prt filter, with shared wire helpers | GPL-2.0-or-later |
| `src/core/ps2/ps2.c` | Shared PS/2 dispatch and framing follow Linux psmouse-base.c and alps.c, split from the NT pad decoder with DOS/9x framing from ps2tp.c | GPL-2.0-only |
| `src/core/ps2/synaptics.c` | Synaptics protocol follows Linux synaptics.c, split from the NT pad decoder with DOS/9x packet handling from ps2tp.c | GPL-2.0-only |
| `src/core/ps2/elan.c` | Elantech protocol follows Linux elantech.c, split from the NT pad decoder with DOS/9x probe and packet handling from ps2tp.c | GPL-2.0-only |
| `src/core/ps2/elan-stick.h` | Shared ELAN stick payload decoder from `src/core/ps2/elan.c`, following Linux elantech.c | GPL-2.0-only |
| `src/core/ps2/alps.c` | ALPS model data, commands, mode setup and v2 packets follow Linux alps.c, split from the NT pad decoder with DOS/9x probe and v2 packet handling from ps2tp.c | GPL-2.0-only |
| `src/core/ps2/alps_v3.c` | ALPS v3 and v5 protocols follow Linux alps.c, split from the NT pad decoder | GPL-2.0-only |
| `src/core/ps2/alps_v7.c` | ALPS v7 protocol follows Linux alps.c, split from the NT pad decoder | GPL-2.0-only |
| `src/core/ps2/alps_v1.c` | ALPS v1 packets ported from Linux v6.12 `drivers/input/mouse/alps.c`, whose notice the file keeps (record 0027 section 4) | GPL-2.0-only |
| `src/core/ps2/alps_v4.c` | ALPS v4 set-up and packets ported from Linux v6.12 `drivers/input/mouse/alps.c`, whose notice the file keeps (record 0027 section 4) | GPL-2.0-only |
| `src/core/ps2/alps_v6.c` | ALPS v6 set-up and packets ported from Linux v6.12 `drivers/input/mouse/alps.c`, whose notice the file keeps (record 0027 section 4) | GPL-2.0-only |
| `src/core/ps2/alps_v8.c` | ALPS v8 (SS4, SS5) set-up and packets ported from Linux v6.12 `drivers/input/mouse/alps.c` and `alps.h`, whose notice the file keeps (record 0027 section 4) | GPL-2.0-only |
| `src/core/ps2/synold.c` | Older Synaptics absolute format, ported from Linux v6.12 synaptics.c with its notice (record 0027 section 5.1) | GPL-2.0-only |
| `src/core/ps2/elan_v1.c` | Elantech v1, ported from Linux v6.12 elantech.c and elantech.h with their notice (record 0027 section 5.2) | GPL-2.0-only |
| `src/core/ps2/focaltech.c` | FocalTech protocol port of Linux v6.12 focaltech.c and focaltech.h, with their notice (record 0027 section 6.1) | GPL-2.0-only |
| `src/core/ps2/cypress.c` | Cypress protocol, ported from Linux v6.12 cypress_ps2.c and cypress_ps2.h with their notice (record 0027 section 6.2) | GPL-2.0-only |
| `src/core/ps2/sentelic.c` | Sentelic Finger Sensing Pad protocol, ported from Linux v6.12 sentelic.c and sentelic.h with their notice (record 0027 section 6.3) | GPL-2.0-only |
| `src/core/ps2/lifebook.c` | Lifebook absolute protocol port of Linux v6.12 lifebook.c and lifebook.h, with their notice (record 0027 section 6.4) | GPL-2.0-only |
| `src/core/ps2/byd.c` | BYD protocol, ported from Linux v6.12 byd.c with its notice (record 0027 section 6.5) | GPL-2.0-only |
| `src/core/ps2/vmmouse.c` | VMware absolute mouse follows Linux v6.12 vmmouse.c (record 0027 section 7) | GPL-2.0-only |
| `src/core/ps2/nt/test/tps2pad.c` (ALPS v2 and v7 fixtures) | Mock detection replies and packet formats follow Linux `drivers/input/mouse/alps.c` | GPL-2.0 (Linux, for what follows it) |
| `src/core/ps2/dos9x/test/qemu/tptest.c` | WINUSB 1.4's test programs; "... ages2001. GPL-2.0-only." See the full notice in `docs/from-platform/NOTICE.md` | GPL-2.0-only |
| `src/core/ps2/dos9x/test/qemu/tptestw.c` | WINUSB 1.4's test programs; "... ages2001. GPL-2.0-only." See the full notice in `docs/from-platform/NOTICE.md` | GPL-2.0-only |
| `src/core/ps2/dos9x/test/qemu/alpspad.c` | QEMU device uses the ALPS v2 model data and wire rules from Linux `drivers/input/mouse/alps.c` through `alpspad_core.h` | GPL-2.0 (Linux, for what follows it) |
| `src/core/ps2/dos9x/test/qemu/alpspad_core.h` | QEMU device model data and wire rules follow Linux `drivers/input/mouse/alps.c` | GPL-2.0 (Linux, for what follows it) |
| `src/core/ps2/nt/test/talpsmodel.c` | ALPS v2 fixtures use model data and wire rules from Linux `drivers/input/mouse/alps.c` | GPL-2.0 (Linux, for what follows it) |
| `src/core/ps2/dos9x/test/ps2test.c` (ALPS v2 fixtures) | Mock model data and wire rules follow Linux `drivers/input/mouse/alps.c` | GPL-2.0 (Linux, for what follows it) |
| `src/core/ps2/dos9x/test/qemu/synpad.c` | QEMU device models written for WINUSB's tests; "licensed under the terms of the GNU GPL, version 2 or later" | GPL-2.0-or-later |
| `src/nt/i2chid/test/qemu/i2c_hid_dev.c` | QEMU device models written for WINUSB's tests; "licensed under the terms of the GNU GPL, version 2 or later" | GPL-2.0-or-later |
| `src/nt/smbus/test/qemu/smbus-touchpad.patch` | Patches to QEMU 8.2 files (`hw/i2c/`), which keep their QEMU notices | GPL-2.0-or-later (QEMU) |
| `src/nt/ps2/test/qemu/ps2-kbd-absent.patch` | Patches to QEMU 8.2 files (`hw/input/`, `include/hw/input/`), which keep their QEMU notices | GPL-2.0-or-later (QEMU) |
| `src/nt/ps2/test/qemu/ps2-mouse-bat.patch` | Patches to QEMU 8.2 files (`hw/input/`, `include/hw/input/`), which keep their QEMU notices | GPL-2.0-or-later (QEMU) |
| `src/nt/ps2/test/qemu/tp-ps2pad.patch` | Patches to QEMU 8.2 files (`hw/input/`, `include/hw/input/`), which keep their QEMU notices | GPL-2.0-or-later (QEMU) |
| `src/core/touch/core/twhid.c` | Windows 8 multitouch report layout, hybrid mode, Contact Count Maximum and Device Mode switching follow Linux `drivers/hid/hid-multitouch.c`, as TOUCHWIN's README says | GPL-2.0 (Linux, for what follows it) |
| `src/core/touch/test/qemu/dev-mtouch.c` | TOUCHWIN's QEMU device `usb-mtouch`; "QEMU code under GPL-2.0-only" | GPL-2.0-only |
| `src/core/touch/core/twser.c` | Serial touch controller packet formats follow Linux's `elo.c`, `mtouch.c`, `penmount.c` and `egalax_ts_serial.c`, as the file's header says | GPL-2.0 (Linux, for what follows it) |
| `src/core/touch/core/twser.c` (ELO legacy, PenMount 6000 and 3000) | ELO 6-, 4- and 3-byte and PenMount 6000 and 3000 packets ported from Linux v6.12 `drivers/input/touchscreen/elo.c` and `penmount.c`, with their copyright lines in the file's header | GPL-2.0-only |
| `src/core/touch/test/host/tserfmt.c` | Host fixtures for those packets follow Linux v6.12 `elo.c` and `penmount.c` | GPL-2.0-only |

## QEMU models

| File | Where it comes from | Licence |
|---|---|---|
| `qemu-models/patches/0006-smbus-touchpad-models.patch` | QEMU 11.1.2 port of the in-tree SMBus touch pad and FCH models from WINUSB 1.4 via rdc-platform-drivers; its `hw/i2c/smbus_tpf03.c` and `smbus_tpf03.h`, the TrackPoint behind the RMI4 pad's F03, were written for this repository with `tpstick.c`'s command table and follow Linux v6.12 `drivers/input/mouse/trackpoint.c`, `trackpoint.h` and `drivers/input/rmi4/rmi_f03.c` (record 0027, section 10) | GPL-2.0-or-later (QEMU); `smbus_tpf03.c` and `smbus_tpf03.h` GPL-2.0-only |
| `qemu-models/hw/usb/dev-mtouch.c` | The QEMU 11.1.2 form of TOUCHWIN's `usb-mtouch`; "QEMU code under GPL-2.0-only" | GPL-2.0-only |
| `qemu-models/hw/usb/dev-hid-touch.c`, `qemu-models/hw/i2c/i2c_hid_dev.c`, `qemu-models/hw/i2c/dw_i2c_pci.c` | QEMU device models for the HID tests; follow WINUSB 1.4's HID over I2C test devices (`dw_i2c_pci.c` is its `hw/i2c/dw_i2c_pci.c` in `test/qemu/usbnt-qemu-test.patch`, ported to QEMU 11.1.2) and, for the touch frame syntax, `tp-ps2pad.patch`; "GNU GPL, version 2 or later" | GPL-2.0-or-later |
| `qemu-models/hw/input/synpad.c` | QEMU device models written for WINUSB's tests; QEMU 11.1.2 port of the in-tree Synaptics model that arrived from WINUSB 1.4 via rdc-platform-drivers; "licensed under the terms of the GNU GPL, version 2 or later" | GPL-2.0-or-later |
| `qemu-models/hw/input/tpstick.c` | QEMU 11.1.2 device model written for this repository. The command set follows Linux v6.12 `drivers/input/mouse/trackpoint.c` and `trackpoint.h`, with variant 0x07 from Linux commit `ce8010f1` (record 0001, sections 19.2, 19.3 and 19.9). | GPL-2.0-only |
| `qemu-models/hw/usb/dev-vtouch.c` | QEMU 11.1.2 device model written for this repository. Its packet formats and start requests follow Linux v6.12 `drivers/input/touchscreen/usbtouchscreen.c` (record 0030, section 11.2) | GPL-2.0-only |
| `qemu-models/tests/tpstick_qmp.py` | The QMP reading script of the TrackPoint model; its command bytes and answers follow Linux v6.12 `drivers/input/mouse/trackpoint.c` and `trackpoint.h` (record 0001, section 19.9) | GPL-2.0-only |
| `qemu-models/hw/input/fampad.c`, `qemu-models/hw/input/fampad_core.c`, `qemu-models/hw/input/fampad_core.h` | QEMU 11.1.2 device model written for this repository (record 0027, section 3.7). The identification replies, mode commands and packets follow Linux v6.12 `drivers/input/mouse/alps.c`, `alps.h`, `synaptics.c`, `synaptics.h`, `elantech.c`, `elantech.h`, `focaltech.c`, `cypress_ps2.c`, `cypress_ps2.h`, `sentelic.c`, `sentelic.h`, `lifebook.c`, `byd.c`, `psmouse-base.c` and `psmouse.h`; `fampad_core.h` carries those files' notices | GPL-2.0-only |
| `qemu-models/patches/0007-ps2-fampad.patch` | The three files above as new files with their QEMU 11.1.2 Kconfig and meson entries | GPL-2.0-only |
| `qemu-models/tests/fampad_qmp.py` | The QMP reading script of the touch pad family model; its command sequences and packet formulas follow the same Linux v6.12 files | GPL-2.0-only |
| `src/core/ps2/test/famdev.c`, `src/core/ps2/test/famdev.h`, `src/core/ps2/test/tfamdev.c`, `src/core/ps2/test/famdev-mutations.txt` | The host side of the model's engine for the PS/2 fixtures, its self-check and planted faults; the self-check repeats the command sequences and packet formulas of the same Linux v6.12 files and of `trackpoint.c` | GPL-2.0-only |
| `src/core/ps2/test/tfamcysb.c`, `src/core/ps2/test/famcysb-mutations.txt` | Host fixtures and planted faults of the Cypress, Sentelic and BYD ports; their commands and packet bytes follow the same Linux v6.12 files | GPL-2.0-only |
| `src/core/ps2/test/tfamvmm.c`, `src/core/ps2/test/vmmdev.h`, `src/core/ps2/test/famvmm-mutations.txt` | Host fixtures and planted faults of the VMware mouse port; the scripted backdoor follows the same Linux v6.12 vmmouse.c | GPL-2.0-only |
| `src/core/ps2/test/focaldev.h`, `src/core/ps2/test/tfamfocal.c`, `src/core/ps2/test/famfocal-mutations.txt`, `src/nt/ps2/test/tfltgate.c`, `src/nt/ps2/test/tps2gate.c`, `src/core/ps2/dos9x/test/tgate9x.c` | Host fixtures and planted faults of the FocalTech and Lifebook ports, the probe gate and the absolute sinks; their device commands and packet layouts follow the same Linux v6.12 focaltech and lifebook files, and those of the single send sentelic.c | GPL-2.0-only |
| `src/core/ps2/test/famall.h`, `src/core/ps2/test/tfamall.c`, `src/core/ps2/test/famall-mutations.txt`, `src/core/ps2/test/famtrace/`, `src/core/ps2/dos9x/test/tfam9x.c` | Host fixtures, their recorded traces and planted faults of the whole NT and DOS/9x probe orders and of the Elantech middle button; the scripted replies and packets follow Linux v6.12 alps.c, synaptics.c, elantech.c, elantech.h, sentelic.c and trackpoint.c | GPL-2.0-only |
| `src/core/ps2/test/tfamsynel.c`, `src/core/ps2/test/famsynel-mutations.txt` | Host fixtures of the older Synaptics format and Elantech v1 and their planted faults; the command sequences and packet bytes follow Linux v6.12 synaptics.c, synaptics.h, elantech.c and elantech.h | GPL-2.0-only |
| `src/core/ps2/test/tfamalps.c`, `src/core/ps2/test/famalps-mutations.txt` | The ALPS family fixtures and their planted faults; the command sequences, packet bytes and expected values are written out from Linux v6.12 `drivers/input/mouse/alps.c` and `alps.h` | GPL-2.0-only |

## TrackPoint protocol

| File | Where it comes from | Licence |
|---|---|---|
| `src/core/ps2/tpoint.c` | Command sequences follow Linux v6.12 `drivers/input/mouse/trackpoint.c` and `trackpoint.h`, with `TP_VARIANT_JYT_NDT` from Linux commit `ce8010f1` (record 0001, section 19) | GPL-2.0-only |
| `src/core/ps2/tpoint.h` | Commands, registers and defaults follow Linux v6.12 `drivers/input/mouse/trackpoint.c` and `trackpoint.h`, with `TP_VARIANT_JYT_NDT` from Linux commit `ce8010f1` | GPL-2.0-only |
| `src/core/ps2/test/ttpoint.c` | Wire fixtures follow Linux v6.12 `drivers/input/mouse/trackpoint.c` and `trackpoint.h`, with `TP_VARIANT_JYT_NDT` from Linux commit `ce8010f1` | GPL-2.0-only |
| `src/core/ps2/test/ttpstart.c` | Set-up fixtures; the scripted stick follows Linux v6.12 `drivers/input/mouse/trackpoint.c` and `trackpoint.h` (record 0027, section 9) | GPL-2.0-only |
| `src/core/ps2/tpguest.c`, `src/core/ps2/tpguest.h` | The TrackPoint behind a touch pad's pass-through port; the wrapped packets follow Linux v6.12 `drivers/input/mouse/synaptics.c` (record 0027, section 9) | GPL-2.0-only |
| `src/core/ps2/test/ttpguest.c` | Fixture of that route; the wrapped packets follow Linux v6.12 `drivers/input/mouse/synaptics.c`, the guest's commands `drivers/input/mouse/trackpoint.c` | GPL-2.0-only |
| `qemu-models/hw/input/synpad_guest.h` | The TrackPoint behind the QEMU Synaptics model's pass-through port, written for this repository; it follows Linux v6.12 `drivers/input/mouse/trackpoint.c`, `trackpoint.h` and `synaptics.c` | GPL-2.0-only |
| `src/core/smbus/rmif03.c` | The RMI4 F03 PS/2 pass-through transport follows Linux v6.12 `drivers/input/rmi4/rmi_f03.c` (copyright Red Hat and Lyude Paul; record 0027, section 10) | GPL-2.0-only |
| `src/core/smbus/rmif03.h` | Declarations and F03 constants follow Linux v6.12 `drivers/input/rmi4/rmi_f03.c` | GPL-2.0-only |
| `src/core/smbus/test/trmif03.c` | Host fixtures; the scripted F03 function follows Linux v6.12 `drivers/input/rmi4/rmi_f03.c`, the TrackPoint behind it Linux v6.12 `drivers/input/mouse/trackpoint.c` | GPL-2.0-only |
| `src/core/smbus/dos9x/smbf03.c`, `.h` | Glue between the 9x SMBus client and `rmif03.c`, written for this repository; the three-byte packet is read as `smbtpdec.c` reads it | GPL-2.0-only |
| `src/core/smbus/dos9x/test/tsmbf03.c` | Host fixtures of the glue with a short scripted stick, written for this repository over `rmif03.c` | GPL-2.0-only |
| `src/core/smbus/test/rmimodel.h`, `src/core/smbus/dos9x/test/tsmblost.c`, `src/core/smbus/nt/test/tsmblostnt.c` | Model of an RMI4 pad on SMBus with a TrackPoint behind F03 that loses transfers, and its two tests; the TrackPoint's commands follow Linux v6.12 `drivers/input/mouse/trackpoint.c` | GPL-2.0-only |
| `src/core/smbus/nt/test/tsmbstick.c` | Host fixture of the NT SMBus pad; the scripted TrackPoint behind F03 follows Linux v6.12 `drivers/input/mouse/trackpoint.c` | GPL-2.0-only |

## USB and I2C touch decoders (records 0030, 0031, 0032)

| File | Where it comes from | Licence |
|---|---|---|
| `src/core/touch/vendor/tvendor.c`, `src/core/touch/vendor/tvendor.h` | The packet decoders, device ranges and multi-packet assembler follow Linux v6.12 `drivers/input/touchscreen/usbtouchscreen.c` (`*_read_data`, `*_get_pkt_len`, `*_dev_info`, `usbtouch_process_pkt`, `usbtouch_process_multi`; record 0030, section 8.2) | GPL-2.0-only |
| `src/core/touch/vendor/tvstart.c`, `src/core/touch/vendor/tvstart.h` | The start requests follow Linux v6.12 `drivers/input/touchscreen/usbtouchscreen.c` (`egalax_init`, `mtouch_init`, `mtouch_get_fw_revision`, `e2i_init`, `dmc_tsc10_init`, `nexio_init`; record 0030, section 8.3) | GPL-2.0-only |
| `src/core/touch/apple/tapple.c`, `src/core/touch/apple/tapple.h` | The bcm5974 family table, report layouts and mode switch follow Linux v6.12 `drivers/input/mouse/bcm5974.c`; the Magic Trackpad 2 report and mode bytes follow `drivers/hid/hid-magicmouse.c` (record 0032) | GPL-2.0-only |
| `src/core/touch/wacom/twacom.c`, `src/core/touch/wacom/twacom.h` | The model ids and ranges, the pen and touch packet decoders and the mode switch follow Linux v6.12 `drivers/hid/wacom_wac.c` (`wacom_ids`, `wacom_graphire_irq`, `wacom_bpt_pen`, `wacom_tpc_irq`, `wacom_tpc_pen`, `wacom_tpc_single_touch`, `wacom_tpc_mt_touch`, `wacom_mt_touch`) and `wacom_sys.c` (`_wacom_query_tablet_data`, `wacom_set_device_mode`, `wacom_usage_mapping`; record 0030, section 8.4) | GPL-2.0-only |
| `src/core/i2chid/quirks/i2cquirk.c`, `src/core/i2chid/quirks/i2cquirk.h` | I2C HID quirks, ACPI ids, power timing, the DMI row, the hid-multitouch I2C rows and the group scan follow Linux v6.12 `drivers/hid/i2c-hid/i2c-hid-core.c`, `i2c-hid-acpi.c`, `i2c-hid-of-elan.c`, `i2c-hid-of-goodix.c`, `i2c-hid-dmi-quirks.c`, `drivers/hid/hid-multitouch.c` and `hid-core.c`, with ACPI ids from `drivers/input/touchscreen/elants_i2c.c` and `goodix.c` (record 0031) | GPL-2.0-only |
| `src/core/touch/elants/telan.c`, `src/core/touch/elants/telan.h` | The ELAN I2C touch screen protocol follows Linux v6.12 `drivers/input/touchscreen/elants_i2c.c` (record 0031) | GPL-2.0-only |

## The status program's notice

`src/win32/rdchmon/monpop.c` and `monpop.h` are written here, following `rdc-usb-windows:src/tree/rdcu_tr_popw.c` and `rdcu_tr_pop.c` (commit b22e5a7c), cut to one notice without a stem or a queue; the maintainers' GPL-2.0-or-later statement applies.

## The in-use status icons

`src/win32/rdchmon/status-pad-inuse.ico`, `status-stick-inuse.ico`, `status-screen-inuse.ico` and `status-stylus-inuse.ico` are drawn here from the white status icons by `src/win32/rdchmon/make-inuse-icons.py`; GPL-2.0-or-later.

## K1 HID split

| File | Where it comes from | Licence |
|---|---|---|
| `src/core/hid/hidwalk.c`, `src/core/hid/hidwalk.h` | Descriptor traversal, field access and field layout from the NT `hidparse.c` and `usbinput.h` moved from rdc-platform-drivers. | GPL-2.0-or-later |
| `src/core/hid/hidkeyboard.c`, `src/core/hid/hidkeyboard.h` | Keyboard layout, LED payload and declarations from NT `hidparse.c` and `usbinput.h`, plus key translation, typematic and indicator conversion from NT `hidin.c`. Its copied ranges came from WINUSB 1.4's `usbhid.c` via rdc-platform-drivers. | GPL-2.0-or-later |
The Win32 calibration window in `src/win32/calcli/calui.c` adapts the target drawing and window procedure from TOUCHWIN 1.0 `src/win32/twctl.c`, used with the author's approval, per the maintainers. The adaptation carries the upstream file's GPL-2.0-only notice. The upstream SHA-256 is recorded in `docs/provenance/source-files.tsv`.

`src/nt/setup/portinf_api.c` adapts the USBWIN 1.3 `pnpinst.c` resolver, and `src/nt/setup/infsetup.c` its device enumeration, driver-list and class-install patterns, as record 0011 section 7.6.8 states. They use the upstream hash recorded above and the maintainers' GPL-2.0-or-later statement.

`src/nt/setup/infsetup.c` follows the order of installs, the exact driver node, the repeated `SetupCopyOEMInf`, the choice of a driver that is not ours and the withdrawal on Windows 2000 of `rdc-usb-windows:src/installer/rdcu_inst_eng.c` (SHA-256 `1fe3a59772d7fdaea0ed18c43dd55826e0de22c1b3d0d294e074b4191b19b49b`, file last changed at commit 73700f58). It is written here for the fixed device rows of this repository; the maintainers' GPL-2.0-or-later statement applies.
## Arrived from rdc-usb-function-drivers: the USB game pad driver

The USB game pad driver `rdcupad.sys` (design record 0020) moved here from rdc-usb-function-drivers (branch 0.2.0.0 at 50734464, `src/manufacturer/gamepad/rdcupad`), where it came from usb-wdm-free's `xpad98` at commit 8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b. The move is by plain file copy with no history; the files are in `src/wdm/pad/` and keep the notices they arrived with. `docs/provenance/source-files.tsv` has a row for each file with its path there, its upstream path in usb-wdm-free, its SHA-256 at arrival and the upstream commit and blob. The files that follow Linux keep their Linux notice in the file and have these rows:

| File | Where it comes from | Licence |
|---|---|---|
| `src/wdm/pad/rdcupdxu.c` | Xbox 360 wired and wireless receiver packet handling adapted from Linux `drivers/input/joystick/xpad.c` at commit a804c5742bff224d4cb4d25dd383554d598be32b | GPL-2.0-or-later |
| `src/wdm/pad/rdcupdid.c` | The original Xbox input report as Linux `drivers/input/joystick/xpad.c` v6.12 reads it (`xpad_process_packet`) | GPL-2.0-or-later |
| `src/wdm/pad/rdcupds3.c` | The DualShock 3 start sequence, button and axis order and output report of Linux `drivers/hid/hid-sony.c` v6.12 | GPL-2.0-or-later |
| `src/wdm/pad/rdcupdns.c` | The Switch Pro Controller start sequence, calibration layout and input report of Linux `drivers/hid/hid-nintendo.c` v6.12 | GPL-2.0-or-later |
| `src/wdm/pad/rdcupdgi.c` | Xbox One and Series init packets, input and acknowledgement adapted from Linux `drivers/input/joystick/xpad.c` at commit a804c5742bff224d4cb4d25dd383554d598be32b | GPL-2.0-or-later |
| `src/wdm/pad/rdcupddt.c` | The Xbox 360, receiver and Xbox One rows of `xpad_device[]` of Linux `drivers/input/joystick/xpad.c` at commit a804c5742bff224d4cb4d25dd383554d598be32b, and its original Xbox rows at v6.12 | GPL-2.0-or-later |

## Arrived from rdc-usb-windows: the 9x device install helper

The Win16 device install helper of the Windows 95, 98 and Me Setup (`RDCHDI.EXE`, record 0033 section 2) arrived from rdc-usb-windows at commit 05792a36 (its `RDCUDI.EXE`: `src/installer/di/`, with `src/installer/rdcu_inst_regstr.h` and its host suite `tests/host/test_di.c`, `test_harness.h` and `rdcu_nodialog.h`), byte-identical, into `src/vxd/installer/di/`. rdc-usb-windows took the helper from xHCI98 3.6.0.0 (`xhciinst/di`); both repositories are the same maintainers', and rdc-usb-windows's `LICENSE` states GPL-2.0-or-later. The arrived files carry no notice of their own; the renamed files carry an SPDX line added with the winhid changes, which are commits of their own. `docs/provenance/source-files.tsv` has a row for each file with its path there, the arrival path here, its SHA-256 at arrival and its blob there.

| File | Where it comes from | Licence |
|---|---|---|
| `src/vxd/installer/di/rdchdi.c`, `rdchdi_core.c`, `rdchdi_core.h`, `rdchdi_sys.c`, `rdchdi_sys.h`, `rdchdi_regstr.h`, `test/t_rdchdi.c`, `test/test_harness.h`, `test/rdcu_nodialog.h` | rdc-usb-windows `src/installer/di/rdcudi.c`, `rdcu_di_core.c`, `rdcu_di_core.h`, `rdcu_di_sys.c`, `rdcu_di_sys.h`, `src/installer/rdcu_inst_regstr.h`, `tests/host/test_di.c`, `test_harness.h`, `rdcu_nodialog.h` at 05792a36 | GPL-2.0-or-later |
| `src/vxd/installer/di/ne16.py`, `win16exports.py`, `check_imports.py`, `stageddk.py`, `rdchdi.allow` | Written here, porting rdc-usb-windows `scripts/gap/ne.py`, `scripts/gap/win16exports.py`, the Win16 part of `scripts/check-imports.ps1`, the DDK members of `scripts/build-installer.ps1` and `scripts/imports/rdcudi.exe-win16.allow` at 05792a36 | GPL-2.0-or-later |
| `src/vxd/installer/di/win16-exports.csv`, `win16-exports-files.csv` | Facts read by `win16exports.py` from the installation media of the seven editions: each ordinal and export name of `SETUPX.DLL`, `KRNL386.EXE` and `USER.EXE`, and each file's size and SHA-256. No file of the media is tracked | none (ordinals and names only) |

## Apple USB trackpad decoders (record 0032)

| File | Where it comes from | Licence |
|---|---|---|
| `src/core/touch/apple/tapple.c`, `src/core/touch/apple/tapple.h` | The bcm5974 family table, report layouts and mode switch follow Linux v6.12 `drivers/input/mouse/bcm5974.c`; the Magic Trackpad 2 report and mode bytes follow `drivers/hid/hid-magicmouse.c` (record 0032) | GPL-2.0-only |
