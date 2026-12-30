# Legal and provenance

## Licence

This repository is GPL-2.0-or-later (maintainers). `LICENSE` is the text of the GNU General Public License version 2. `README.md`, `NOTICE.md` and the SPDX line of each new source file say GPL-2.0-or-later, except a file that follows a GPL-2.0-only source by a recorded decision (record 0001, section 19.9), and a file that follows a Linux source under the maintainers' rule of roadmap tasks 8.14 and 8.16 (applied to task 8.17 by the same instruction): it says GPL-2.0-only and has its row in `NOTICE.md`. Code taken from elsewhere must be compatible and keeps its notices. No legal conclusion is written here.

## Where the code comes from

- rdc-platform-drivers: the PS/2, SMBus and HID over I2C drivers, the touch pad engines and the DOS and Windows 1.x to 3.x pointer pieces, with history. Those came from WINUSB 1.4; the maintainers' statement on its licence is recorded in rdc-platform-drivers and rdc-usb-core, `docs/legal-provenance.md`, and applies to what arrives.
- The DOS IRQ 12 chain check `src/dos/test/isrchain.py` came from rdc-platform-drivers at 9c85322 and keeps its notice; it is adapted to the header of RDCHDRV.SYS.
- The legacy NT register-width check `src/nt/test/mmio_width.py` came from rdc-platform-drivers at 9c85322 and keeps its notice.
- The combined image fixture `src/nt/test/imgcomb.c` came from
  `src/host/nt/img_all.c` in rdc-platform-drivers at f139a25. An SPDX line was
  added and its header comment replaced; the module order and entry table are
  unchanged.
- The legacy SMBus owner fixture `src/nt/test/tsmblegacy.c` came from rdc-platform-drivers at 9c85322. Its include path follows the pinned platform checkout. The local reporting fake captures each claim attempt for the conflict, restoration and lost-report scenarios, including rejection of a fresh bind after report loss.
- The SMBus binding audit `src/nt/test/smbaudit.py` came from rdc-platform-drivers at 9c85322. It resolves the shared adapter from the pinned platform checkout.
- `src/core/smbus/nt/test/tsmbids.c` keeps the local pad-ID deferral cases from
  `src/core/smbus/nt/test/tsmbown.c` as it stood at 10c8ce22.
- `src/nt/rdchid.rc` came from `src/host/nt/platnt.rc` at the pinned rdc-platform-drivers commit, with an SPDX line and a comment added and `ProductName` changed. Its source and SHA-256 are in `docs/provenance/source-files.tsv`.
- The ACPI identity fixture generator in `src/vxd/test/modtest.py`
  comes from `src/host/9x/test/modtest.py` at rdc-platform-drivers commit
  9c85322. Its upstream file SHA-256 is in `docs/provenance/source-files.tsv`.
- Files that follow Linux drivers (touch pad protocols, SMBus hosts, GPIO tables) carry that statement in the file and a row in `NOTICE.md`.
- The NT PS/2 pad decoder was moved to `src/core/ps2/ps2.c` and split under
  record 0012, section 10. The transport and framing, Synaptics, Elantech
  and ALPS sources keep their Linux source notices and carry GPL-2.0-only
  SPDX lines. The private declaration header carries GPL-2.0-or-later.
  The shared ELAN stick payload decoder in `src/core/ps2/elan-stick.h`
  comes from `src/core/ps2/elan.c` and carries the same SPDX identifier.
  The shared framing, Elantech and ALPS sources also incorporate the
  corresponding DOS/9x receive, probe and packet rules from
  `src/core/ps2/dos9x/ps2tp.c`. That file retains the host bindings,
  diagnostics and output policy.
- `src/core/ps2/mouse.c` takes the relative setup and packet rules from
  `src/nt/ps2/ntps2.c` and the owner-parameter rules from
  `src/nt/wdm/wdmps2.c` under record 0012a. The shared command transport
  was split from `src/core/ps2/ps2.c`.
- Task 5.11 extracted the DOS/9x host device model from
  src/core/ps2/dos9x/test/ps2test.c to ps2model.h in the same directory.
  The staged layout records the SHA-256 of both inputs. The replay
  capture records their individual blob IDs and the controller outcome
  declarations from kbcoutcome.h.
- The TrackPoint module and host wire fixtures follow Linux v6.12 `drivers/input/mouse/trackpoint.c` and `trackpoint.h`, with `TP_VARIANT_JYT_NDT` from Linux commit `ce8010f1` (record 0001, section 19.9). These new files carry GPL-2.0-only SPDX lines and have rows in NOTICE.md.
- The record 0027 family files in `src/core/ps2` (`alps_v1.c`, `alps_v4.c`, `alps_v6.c`, `alps_v8.c`, `synold.c`, `elan_v1.c`, `focaltech.c`, `cypress.c`, `sentelic.c`, `lifebook.c`, `byd.c`, `vmmouse.c`) follow the Linux v6.12 `drivers/input/mouse` driver each names and carry GPL-2.0-only SPDX lines and rows in NOTICE.md. Each starts with its entry points only; the port that fills it keeps the Linux notice it takes and names its reference copies with their SHA-256. `src/core/ps2/ps2opt.c`, the default of the optional host calls, is new code under GPL-2.0-or-later.
- `src/core/ps2/vmmouse.c` is a port of the Linux v6.12 `drivers/input/mouse/vmmouse.c` and carries its notice. The reference copies have these SHA-256: `vmmouse.c` `e318d9c684300120345dfd4b607c27da45de3c994a26b29f47486721ca703707` and `vmmouse.h` `c030b7dfa140dd44aa8f037e25592e45b57ac5ff0ebce5c94c00d0e2c9928452`; Linux licenses them under GPL-2.0-only. The host fixtures `src/core/ps2/test/tfamvmm.c`, `vmmdev.h` and `famvmm-mutations.txt` follow the same files and are GPL-2.0-only; `run-famvmm.py`, `src/nt/vmwhost.c`, `src/nt/vmw64.asm` and `src/core/ps2/dos9x/vmwhost.c` are new code under GPL-2.0-or-later.
- Task 8.8 (record 0027, section 4) ports the ALPS v1, v4, v6 and v8 packets and set-up from Linux v6.12 `drivers/input/mouse/alps.c` (SHA-256 `f7e52165edc72a9cb5af764eca26af78cf494a33ce4f1825f9de96b3ec234294`) and `alps.h` (SHA-256 `6542fcafbfc51fba45017205873b31ac0b06df0a8ec324d3af33d246c6fbc82d`) into `src/core/ps2/alps_v1.c`, `alps_v4.c`, `alps_v6.c` and `alps_v8.c`, with the matching identification in `alps.c`. The four files keep the Linux notice. `src/core/ps2/test/tfamalps.c` and `famalps-mutations.txt` take their command sequences and packet formulas from the same two files and are GPL-2.0-only; `src/core/ps2/test/run-famalps.py` is GPL-2.0-or-later and takes nothing from Linux.
- `src/core/ps2/focaltech.c` and `src/core/ps2/lifebook.c` are ports of the Linux v6.12 drivers and carry their notices. The reference copies in `drivers/input/mouse` have these SHA-256: `focaltech.c` `4040b336e658cc153d633af6f74d91b087744b601194d00d336ab7835bac7930`, `focaltech.h` `fe08bcda545162fc0eee3466ab3b5c5d27622ade089af848ddf14b8cd6bf99bc`, `lifebook.c` `332a5acf2761cfd29dab12019d4351954ef51cc35de9e56b58c042a787f66bf9` and `lifebook.h` `1a5e270e8ee3d06c7b84c9a3a1bced78fdd05b75f34181b13bfc94080e499687`. Linux licenses the FocalTech files under GPL-2.0-or-later and the Lifebook files under GPL-2.0-only; both ports are GPL-2.0-only with the other family files. The host fixtures `src/core/ps2/test/focaldev.h`, `tfamfocal.c` and `famfocal-mutations.txt`, `src/nt/ps2/test/tfltgate.c`, `src/nt/ps2/test/tps2gate.c` and `src/core/ps2/dos9x/test/tgate9x.c` follow the same files and are GPL-2.0-only.
- `src/core/ps2/cypress.c`, `src/core/ps2/sentelic.c` and `src/core/ps2/byd.c` port the Linux v6.12 drivers of the same families (record 0027, sections 6.2, 6.3 and 6.5) and keep their notices. The reference copies in `drivers/input/mouse` have these SHA-256: `cypress_ps2.c` `a2fdb0e511d0068bc172a02f7d9c1fe165547d2c9e07e538515a687755e00a96`, `cypress_ps2.h` `8fd25f9bed7d9cb18ba7995505886d1c840ed3c740d5ba5de3490eb5fd563d60`, `sentelic.c` `abe3084aba8087422571403be6ea1804372cefcf5f1f68b1c59e5c9da74037ca`, `sentelic.h` `a885a602dcd0afbc1b735050134099681aa074c17408cdc222b51df346224e05` and `byd.c` `308265ca3bfc98332cf01a6f3293291fec8f61395786e85d0371e0972111821f`. Linux licenses the Sentelic files under GPL-2.0-or-later and the others under GPL-2.0-only; the ports are GPL-2.0-only with the other family files. The host fixtures `src/core/ps2/test/tfamcysb.c` and their planted faults `famcysb-mutations.txt` take their commands and packet bytes from the same files and say GPL-2.0-only; `run-famcysb.py` is GPL-2.0-or-later and takes nothing from Linux.
- The combined fixtures `src/core/ps2/test/famall.h`, `tfamall.c` and `famall-mutations.txt` and `src/core/ps2/dos9x/test/tfam9x.c` script the identification replies and packets that Linux v6.12 `drivers/input/mouse` expects in the family files named above, `synaptics.c`, `elantech.c` and `trackpoint.c`, and say GPL-2.0-only; `run-famall.py` is GPL-2.0-or-later and takes nothing from Linux. The files in `src/core/ps2/test/famtrace` are the output of these fixtures: the bytes the drivers send, the model's replies and packets, and the decoded contacts; they carry no licence line of their own and are GPL-2.0-only with their source.
- The RMI4 F03 transport `src/core/smbus/rmif03.c` and `rmif03.h`, and its fixtures `src/core/smbus/test/trmif03.c`, `src/core/smbus/test/rmimodel.h` (with `tsmblost.c` and `tsmblostnt.c`) and `src/core/smbus/nt/test/tsmbstick.c`, follow Linux v6.12 `drivers/input/rmi4/rmi_f03.c` (SHA-256 2ec2268723c59cc55e98bacbef4b25036ce2f8627ad3650a6e43ea060d893695; record 0027, section 10). They are new files with GPL-2.0-only SPDX lines, the Linux file's copyright holders named, and rows in NOTICE.md.
- The DOS PS/2 loader `src/dos/rdchdrv.asm` and core adapter `src/dos/core/rdchdos.c` are reduced forks of the arrived `src/dos/winstor.asm` and `src/dos/platdos.c`, respectively (record 0010). The fork rows in `docs/provenance/source-files.tsv` identify the platform sources and give the hashes of the arrived parents.

- USBWIN 1.3: the maintainers state that it is GPL-2.0-or-later, like WINUSB, and decided that its code may be reused and cited (record 0009, section 9). Each file taken has its rows in `NOTICE.md` and `docs/provenance/source-files.tsv` with its `usbwin:src/` path and SHA-256, and keeps any notice it carries. Files that say they follow Linux are not taken from it. Drag lock and pinch arrived from `usbwin:src/nt/src/ptp.c` as parts of the NT engine and have their source and SHA-256 in `NOTICE.md`. The NT helper `RDCHMON.EXE` arrived from `usbwin:src/nt/tools/usbmon.c`, with the NT 3.1 export lists of `usbwin:src/nt/build/nt31/`. Exception recorded for that arrival: its commit carried the `NOTICE.md` and `source-files.tsv` rows, and this file named it in a later commit. The history stays as it is. The records here cover all six files. Every later arrival updates the three records in the arrival commit. The touch pad's test descriptor `src/core/usbpad/test/padrd.h` arrived as bytes from `usbwin:src/tests/qemu/uredir.py`.
- `plat_kbd_leds` in `src/vxd/platvxd.c` (the lock lights of an I2C keyboard) arrived from `usbwin:src/vxd/platvxd.c` (SHA-256 `2aee2b47d32fc25e58ba6e4443ad4458fdef98c9f3c88697e822a1bb4df52fdf`), adapted to this file's init-state query. The maintainers' GPL-2.0-or-later statement applies.
- `src/nt/setup/pnpinst.c` arrived unchanged from `usbwin:src/nt/tools/pnpinst.c` (SHA-256 `2eb2767950ad7577f5ab5f457f380738f2a671d38e63c25884d5af1774313eb3`). The maintainers' GPL-2.0-or-later statement applies. The file carries no notice of its own. Record 0011 section 7.6.8 identifies the portions adapted in `src/nt/setup/portinf_native.c`.
- TOUCHWIN 1.0 (touch screens, pens, precision touch pads, the gesture engine; design record 0002): used with the author's approval, per the maintainers. Its `LICENSE` is the GNU GPL version 2 only; each taken file keeps its own notices and has its row, with its SHA-256, in `docs/provenance/source-files.tsv`. `src/core/touch/test/qemu/dev-mtouch.c` is QEMU device code and stays GPL-2.0-only. No legal conclusion is written.
- QEMU models for the HID tests (`qemu-models/`, QEMU 11.1.2): `dev-mtouch.c` is the same TOUCHWIN device ported to that tree and stays GPL-2.0-only; the other three files say GPL-2.0-or-later and all three follow WINUSB 1.4's HID over I2C test devices. `dw_i2c_pci.c` arrived directly from WINUSB 1.4's QEMU test patch (`test/qemu/usbnt-qemu-test.patch`, hunk `hw/i2c/dw_i2c_pci.c`) and was committed as it arrived before its port to QEMU 11.1.2; by the maintainers' decision the WINUSB 1.4 licence statement covers this direct arrival. Their rows are in `NOTICE.md` and `docs/provenance/source-files.tsv`. No legal conclusion is written.
- `qemu-models/hw/input/synpad.c` ports the in-tree `src/core/ps2/dos9x/test/qemu/synpad.c` to QEMU 11.1.2. It was written for WINUSB's tests, arrived from WINUSB 1.4 via rdc-platform-drivers and retains its GNU GPL version 2 or later notice.
- `qemu-models/patches/0006-smbus-touchpad-models.patch` ports the models in `src/nt/smbus/test/qemu/smbus-touchpad.patch` to QEMU 11.1.2. The original patch arrived from WINUSB 1.4 via rdc-platform-drivers. The port carries the licence recorded for that arrival. The model files carry no in-file licence notice. No legal conclusion is written.
- The F03 TrackPoint of `qemu-models/patches/0006-smbus-touchpad-models.patch` (`hw/i2c/smbus_tpf03.c` and `smbus_tpf03.h`) was written for this repository, GPL-2.0-only, with `tpstick.c`'s command table; it follows Linux v6.12 `drivers/input/mouse/trackpoint.c`, `trackpoint.h` and `drivers/input/rmi4/rmi_f03.c` (record 0027, section 10). The pad model's own lines keep the licence recorded for the patch.
- `qemu-models/hw/input/tpstick.c` is a new QEMU 11.1.2 device model, GPL-2.0-only. Its command set follows Linux v6.12 `drivers/input/mouse/trackpoint.c` and `trackpoint.h`, with variant 0x07 from Linux commit `ce8010f1` (record 0001, sections 19.2, 19.3 and 19.9).
- `qemu-models/hw/usb/dev-vtouch.c` is a new QEMU 11.1.2 device model, GPL-2.0-only. Its packet formats and start requests follow Linux v6.12 `drivers/input/touchscreen/usbtouchscreen.c` (record 0030, section 11.2); no code is copied.
- `qemu-models/tests/tpstick_qmp.py` is the model's QMP reading script, GPL-2.0-only under record 0001, section 19.9. Its command sequences follow Linux v6.12 `drivers/input/mouse/trackpoint.c` and `trackpoint.h`, with variant 0x07 from Linux commit `ce8010f1`.
- Task 8.18 (record 0027, section 8) ports the ELO legacy 6-, 4- and 3-byte packets and the PenMount 6000 and 3000 packets into the TOUCHWIN-arrived `src/core/touch/core/twser.c` from Linux v6.12 `drivers/input/touchscreen/elo.c` (SHA-256 `d1cfcd276e01bb7cf83da11499439c9d9fa7f9d0299da88fc96e947bf17501b0`) and `penmount.c` (SHA-256 `3811054c68d9edc2389abbccf831da4a6edaf65608eaa286bfb86af3c0f07b4c`). The file keeps its TOUCHWIN notice, gains a GPL-2.0-only SPDX line and carries the copyright lines of both Linux files. The new host fixtures `src/core/touch/test/host/tserfmt.c` follow the same two files and say GPL-2.0-only. Both have rows in NOTICE.md.
- `qemu-models/hw/input/fampad.c`, `fampad_core.c` and `fampad_core.h` are a new QEMU 11.1.2 device model, GPL-2.0-only (record 0027, sections 3.7 and 3.8), with its build patch `qemu-models/patches/0007-ps2-fampad.patch` and its QMP reading script `qemu-models/tests/fampad_qmp.py`. Their identification replies, mode commands and packets follow the Linux v6.12 references, with these SHA-256: `drivers/input/mouse/alps.c` `f7e52165edc72a9cb5af764eca26af78cf494a33ce4f1825f9de96b3ec234294`, `alps.h` `6542fcafbfc51fba45017205873b31ac0b06df0a8ec324d3af33d246c6fbc82d`, `synaptics.c` `ccc89d3fb3e48acfc3de11d62e3ec9d114470d05002dbc6d6b625556ea1b28e1`, `synaptics.h` `c0ee05aef2936a14bff810ce9d59c883d5d5ea997ebaaf912089c2adee6668a5`, `elantech.c` `8c422056eeb241b5cc7b1d8929324371fd8a7a57d662153ff9b6ac36d80b22bb`, `elantech.h` `02e644ecac5282cbe042bcb0b4853718dbd0494125ba950faf46e9076a21bb21`, `focaltech.c` `4040b336e658cc153d633af6f74d91b087744b601194d00d336ab7835bac7930`, `cypress_ps2.c` `a2fdb0e511d0068bc172a02f7d9c1fe165547d2c9e07e538515a687755e00a96`, `cypress_ps2.h` `8fd25f9bed7d9cb18ba7995505886d1c840ed3c740d5ba5de3490eb5fd563d60`, `sentelic.c` `abe3084aba8087422571403be6ea1804372cefcf5f1f68b1c59e5c9da74037ca`, `sentelic.h` `a885a602dcd0afbc1b735050134099681aa074c17408cdc222b51df346224e05`, `lifebook.c` `332a5acf2761cfd29dab12019d4351954ef51cc35de9e56b58c042a787f66bf9`, `byd.c` `308265ca3bfc98332cf01a6f3293291fec8f61395786e85d0371e0972111821f`, `psmouse-base.c` `22b20190bc3469e1f35827e6f4652073731de908975419fbf8f57d33b26eec1b` and `psmouse.h` `8d65fe6d5c03d87da2aa63a0e3931db6667bc460868656b90214498aa8efe7b8`. `fampad_core.h` carries the notices of those files; `focaltech.c` and `sentelic.c` say GPL-2.0-or-later, the others GPL-2.0-only. No code is copied from them: each packet encoder inverts the matching decoder.
- `src/core/ps2/test/famdev.c`, `famdev.h`, `tfamdev.c` and `famdev-mutations.txt` put the model's engine behind a PS/2 transaction for the host fixtures, check it and plant its faults; GPL-2.0-only for the same reason. `tfamdev.c` repeats the Linux command sequences and packet formulas of the same files and the `TP_READ_ID` command of `trackpoint.c` (`cbc769b4091226f8a8aa1e0b6473a207fbaa2ac72b460b0dd0ea261758749c69`). `src/core/ps2/test/run-famdev.py` is GPL-2.0-or-later and takes nothing from Linux.
- Task 8.9 (record 0027, section 5): `src/core/ps2/synold.c` ports the mode command, the older byte checks and the older branch of `synaptics_parse_hw_state` of Linux v6.12 `drivers/input/mouse/synaptics.c` (SHA-256 `ccc89d3fb3e48acfc3de11d62e3ec9d114470d05002dbc6d6b625556ea1b28e1`) with the constants of `synaptics.h` (`c0ee05aef2936a14bff810ce9d59c883d5d5ea997ebaaf912089c2adee6668a5`), and `src/core/ps2/elan_v1.c` the hardware version 1 parts of `elantech.c` (`8c422056eeb241b5cc7b1d8929324371fd8a7a57d662153ff9b6ac36d80b22bb`) and `elantech.h` (`02e644ecac5282cbe042bcb0b4853718dbd0494125ba950faf46e9076a21bb21`). Both keep the Linux notice and say GPL-2.0-only. The host fixtures `src/core/ps2/test/tfamsynel.c` and their planted faults `famsynel-mutations.txt` take their command sequences and packet bytes from the same files and say GPL-2.0-only; `run-famsynel.py` is GPL-2.0-or-later and takes nothing from Linux.

- The USB and I2C touch decoders of records 0030, 0031 and 0032 (`src/core/touch/vendor`, `src/core/touch/apple`, `src/core/touch/elants`, `src/core/i2chid/quirks`) are ported from Linux v6.12 files. They arrived on their branch before these rows, which were added on the same branch before any merge. Each ported file keeps the copyright notices of the Linux files it follows, carries a GPL-2.0-only SPDX line and has its row in NOTICE.md and in `docs/provenance/source-files.tsv`. The host tests, the profile table and the binding core in `src/core/touch/bind` are written here (GPL-2.0-or-later). The Linux files and their SHA-256: `drivers/hid/hid-core.c` c12c3f89a2e04d7ef68a80d48cfe3b30f153f6de5bc7bb095c810b2f214d603b; `drivers/hid/hid-magicmouse.c` b1f11679dc59b3e8eef08c8ad01af491392d809bb6b2a61b63408151012b1491; `drivers/hid/hid-multitouch.c` afb88854b5905f905eb0a6d148c66a89654b86600bd1e5273bb40f61feed08f5; `drivers/hid/i2c-hid/i2c-hid-acpi.c` bd22e8e158688d2f024359083fae9771d65a83a5d8bace2cb1bc724e74099945; `drivers/hid/i2c-hid/i2c-hid-core.c` 1995297323573cdb80afb6efe811189e9c2476ce45f414ee33397a6c129a1b96; `drivers/hid/i2c-hid/i2c-hid-dmi-quirks.c` 3ecd7b2240edc309876c8f22b127fe147033da901bde8f5ce544b53da215ba25; `drivers/hid/i2c-hid/i2c-hid-of-elan.c` c28cc6ec7a96828f416eef43e50bcddd79f1040493f3b77521849c04873d5467; `drivers/hid/i2c-hid/i2c-hid-of-goodix.c` 2d2e97f26b370567e7304455336fd89f05357ba161b4d31c57a69df92e6eabc0; `drivers/input/mouse/bcm5974.c` 5c007e4ae25a10a1ad17576c801cfcb0cf529e7bea4499ee7c60ab0ca512fa67; `drivers/input/touchscreen/elants_i2c.c` 5e068d4f8759393eca9d9083c3e959b4b0357407a25658a428cf7f0bcd718821; `drivers/input/touchscreen/goodix.c` 2b347a56752fe294306a8ef494475b63eb680b6705b742a85c8c8f92920ea851; `drivers/input/touchscreen/goodix.h` 85344fc53ade364f9ed0251e8507488048d39768b35f0019995eb2cf786d368f; `drivers/input/touchscreen/usbtouchscreen.c` 05ed38008a79e83be7d75486e78f436189f3de1fc37beb32bd2ea8fe55cc3835.
- The Wacom decoders of record 0030, section 8.4 (`src/core/touch/wacom/twacom.c`, `twacom.h`) are ported from Linux v6.12 `drivers/hid/wacom_wac.c` (SHA-256 964cb85ddc41e2655473cd4502cf73915324635435a410d33f64ee6178789715), `wacom_wac.h` (c161f4708356fcec8f2a60117ac359881e38cad09abcb7ad72a0b87e769a8ca3) and `wacom_sys.c` (f7ff483a1335611eaf1769c7ea1d87a0d1ff872e339607aa8670d2e607beeac6). They keep the copyright notices of `wacom_wac.h`, carry a GPL-2.0-only SPDX line and have their rows. The presented descriptors (`twcdesc.c`, `twcdesc.h`) and the host tests are written here (GPL-2.0-or-later); the test packets follow the formats of the same files and copy no code.

- Record 0018 section 3.4 retires the local `src/dos/winstor.asm` and
  `src/dos/dosent.asm`. Their arrival rows and notices remain part of the
  move record.

## First arrival

The move came from the rdc-platform-drivers dev branch at platform commit
4dbd3ec and was merged here as 88d43cb. `provenance/source-files.tsv`
records each arrival under its current path. `provenance/path-map.txt` records
the platform-to-winhid move, the T1b layout move and the T1c decoder move.
The NT PS/2 and SMBus touch pad protocols and their host fixtures are in
`src/core/ps2/nt` and `src/core/smbus/nt` after T1c. The NT HID report
parser, input translation and I2C HID client moved with their host fixtures
to `src/core/hid/nt` and `src/core/i2chid/nt`.
`provenance/commit-map.txt` maps the rewritten history.

The platform's `NOTICE.md` and `docs/legal-provenance.md` were copied to
`from-platform/NOTICE.md` and `from-platform/legal-provenance.md`. The
maintainers' statement for WINUSB 1.4 is the one recorded in the copied
legal-provenance file.

The TOUCHWIN 1.0 minidriver files and calibration window have these upstream paths. The raw
upstream hashes are in `provenance/touchwin-upstream.sha256` and the
first-arrival hashes are in `provenance/source-files.tsv`.

| Repository file | TOUCHWIN 1.0 upstream file |
|---|---|
| `src/wdm/rdctouch.c` | `src/wdm/twwdm.c` |
| `src/wdm/rdctouch.inf` | `src/wdm/touchwin.inf` |
| `src/wdm/ntcrt.c` | `src/nt/ntcrt.c` |
| `src/win32/calcli/calui.c` | `src/win32/twctl.c` |

The NT serial reader `src/nt/twntser.c` arrived from the same path in
TOUCHWIN 1.0 by ages2001, with its GPL-2.0-only notice intact. Its hashes
are in the same provenance inventories. The RDCTSER adaptation keeps the
arrived notice. It replaces the original USBWIN callbacks and registry
assumptions with the legacy NT port sinks, COM links and optional device
path of record 0002, section 26.2. Its changes also check serial setup,
feed the shared touch host, and join the reader before unloading. Later
changes set handflow explicitly and purge both serial queues, query
communications status to clear a line read error, and wait up to 50 ms
from the second consecutive recovered error. A note beneath the opening
description identifies it as upstream wording and points to the design
record. The first-arrival hashes remain the upstream record.

## What is not used

No vendor driver, package, UI resource or text; no leaked source.

## K1 HID split

The walker and keyboard units carry code from the NT `hidparse.c`,
`hidin.c` and `usbinput.h` files listed in `provenance/source-files.tsv`.
The WINUSB 1.4 `usbhid.c` origin of the translation and repeat code is
retained in the `hidin.c` and `hidkeyboard.c` source comments.
The Win32 calibration window in `src/win32/calcli/calui.c` adapts the target drawing and window procedure from TOUCHWIN 1.0 `src/win32/twctl.c`, used with the author's approval, per the maintainers. The adaptation carries the upstream file's GPL-2.0-only notice. The upstream SHA-256 is recorded in `docs/provenance/source-files.tsv`.

## Guest rig helpers

`tests/guests/dos-ring/legacy/hostrun.py` arrived from rdc-usb-dos (`tests/dos-host/hostrun.py` and `tests/dos-host/irqbase.py`, commit 33df7bae), trimmed to the helpers the runner imports; the origin note is in the file and the rows are in `provenance/source-files.tsv`.
- `src/nt/setup/portinf_api.c` adapts the resolver, and `src/nt/setup/infsetup.c` the device enumeration and selected-driver installation portions, of USBWIN 1.3 `pnpinst.c`, as record 0011 section 7.6.8 states. The same upstream hash and maintainers' licence statement apply.
- `src/nt/setup/infsetup.c` follows the order and rules of the installer of rdc-usb-windows, `src/installer/rdcu_inst_eng.c` (SHA-256 `1fe3a59772d7fdaea0ed18c43dd55826e0de22c1b3d0d294e074b4191b19b49b`, file last changed at commit 73700f58): the exact driver node, the repeated publication, the choice of a driver that is not ours and the withdrawal on Windows 2000. The maintainers' GPL-2.0-or-later statement applies.
## USB game pad driver from rdc-usb-function-drivers

The USB game pad driver moved from rdc-usb-function-drivers (branch 0.2.0.0 at commit 50734464) into `src/wdm/pad/` by plain file copy, with no history (design record 0020; roadmap task 8.3). It came to rdc-usb-function-drivers from usb-wdm-free's `xpad98` at commit 8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b, whole, by that repository's own range map; the files that are the maintainers' own carry the notices they arrived with, and three files carry the notice of Linux `xpad.c` (see `NOTICE.md`). `src/wdm/pad/build.py` and `src/wdm/pad/test/padtest.py` are written here as Python ports of rdc-usb-function-drivers's `scripts/build-pads.ps1`, `scripts/test-pads.ps1` and `scripts/check-padinf.ps1`, with the same steps, flags and altered copies; they carry rows in `docs/provenance/source-files.tsv`. The path there, the upstream path, the SHA-256 at arrival and the upstream blob of each file are in `docs/provenance/source-files.tsv`. `src/wdm/pad/rdcuplat.c` and `rdcuplat.h` are the platform answer file that rdc-usb-function-drivers keeps in `src/common`, copied unchanged.

## 9x device install helper from rdc-usb-windows

`src/vxd/installer/di/` arrived from rdc-usb-windows at commit 05792a36 by plain file copy, byte-identical, as its own commit (record 0033 section 2): the helper `RDCUDI.EXE`'s source, `src/installer/rdcu_inst_regstr.h` and the host suite of its pure part. rdc-usb-windows took the helper from xHCI98 3.6.0.0 (`xhciinst/di`). The renames, the version stamp, the editions, the `section` job and the removal of the `removestale` and `pciread` jobs are later commits that say why; `NOTICE.md` names the files. The import check ports rdc-usb-windows's approach; `win16-exports.csv` holds only the ordinals and names read from the media, whose image hashes `win16exports.py` records, and no Microsoft file or header is tracked. The build takes the Windows 98 DDK's `setupx.h`, `windows.h`, `prsht.h` and `setupx.lib` from the kit folder at build time, each held to its SHA-256 (`stageddk.py`).

## Device ids listed as untried

The ids tagged `untried` in `src/include/touch-ids.txt` are facts taken from the id tables of Linux v6.12:
the vendor packet panels from `drivers/input/touchscreen/usbtouchscreen.c` (`usbtouch_devices`), the Wacom
tablets from `drivers/hid/wacom_wac.c` (`wacom_features`, pen only models). `src/include/touch-profiles.tsv`
names the source of each row.

## The status program's notice

`src/win32/rdchmon/monpop.c` and `monpop.h` (the tray corner notice) are written here, following `rdc-usb-windows:src/tree/rdcu_tr_popw.c` and `rdcu_tr_pop.c` at commit b22e5a7c (its pop-up for shells without balloons); both repositories are the same maintainers', and rdc-usb-windows's `LICENSE` states GPL-2.0-or-later.

## The in-use status icons

The four in-use status icons are drawn here from this repository's white status icons by `src/win32/rdchmon/make-inuse-icons.py`, which `--check` repeats.

## Apple USB trackpad decoders

`src/core/touch/apple/tapple.c` and `tapple.h` (record 0032) are ported from Linux v6.12 `drivers/input/mouse/bcm5974.c` (SHA-256 `5c007e4ae25a10a1ad17576c801cfcb0cf529e7bea4499ee7c60ab0ca512fa67`) and `drivers/hid/hid-magicmouse.c` (`b1f11679dc59b3e8eef08c8ad01af491392d809bb6b2a61b63408151012b1491`), keep their copyright notices and say GPL-2.0-only. The host test in `src/core/touch/apple/test` is written here (GPL-2.0-or-later) and copies no Linux code.

The interface numbers of the trackpads (record 0032, section 3.3) are facts read from `AmtPtpDevice.inf` of the mac-precision-touchpad project (GPL-2.0); nothing of it is copied or tracked.
