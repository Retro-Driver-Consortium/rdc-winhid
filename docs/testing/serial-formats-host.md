<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Older serial touch formats host record (task 8.18)

`src/core/touch/core/twser.c` gained the ELO legacy 6-, 4- and 3-byte packets and the PenMount
6000 and 3000 packets (record 0027, section 8), selected by name: `elo6b`, `elo4b`, `elo3b`
(9600 baud), `penmount6000` (19200 baud) and `penmount3000` (38400 baud). AUTO keeps its three
candidates. The existing protocol ids 0 to 4 are unchanged; the new ones are 5 to 9. The
calibration store (`inifmt.c`, `rdchbind.c`) and the Win32 `Serial=` parser (`serialwire.c`)
accept the new names.

| Command | Exit | Observation |
|---|---|---|
| `tserfmt` (built by `src/core/touch/test/host/build.sh`) | 0 | Per format: a stray byte before the first packet, touch and lift, framing errors with resynchronisation on the next packet; the PenMount checksum; the ELO 6-byte position-only packet and the pressure byte; the ELO 4-byte lift by the idle timer; the PenMount 3000 pointer moving to the second contact when the first lifts, and both contacts cleared by the idle lift; the five formats left undetected by AUTO; the names and default rates. |
| `src/core/touch/test/host/tserfmt-mutants.sh` | 0 | 12 of 12 altered copies of `twser.c` built and failed a named check: legacy ELO sync bits, the 6-byte short packet, the pressure high bits, the 4-byte touch, the 3-byte touch bit, the PenMount checksum, the 6000 lead byte, the 3000 resolution, pointer switching, slot clearing on the idle lift, the AUTO candidate list and the 3000 rate. |
| `twtest` | 0 | The existing serial cases (SmartSet, MicroTouch, PenMount 9000, eGalax, AUTO) pass unchanged. |
| `sh src/core/store/test/build.sh inifmt bind recover storeio` | 0 | The new `Protocol=` names round-trip with their ids, an unknown name is binding damage, and the new binding ids encode and classify. |
| `src/win32/rdchmon/test/build.sh` | 0 | `rdch_serial_parse` accepts the new names with their default rates and an explicit rate. |
| `python -B src/nt/test/tser.py <scratch-output-directory>` | 0 | The RDCTSER fixture and its altered copies behave as before. |
| `tsertouch` and its named fixtures | 0 | The VxD serial fixtures pass unchanged. |
| `python -B src/nt/build.py all`, `src/vxd/build.cmd`, `python -B src/wdm/build.py both`, `src/win32/build.cmd`, `python -B src/nt/setup/build.py`, `src/dos/build-hid.cmd` | 0 | Every image linking the changed files was rebuilt. Each PE image has the same import set as its build from the starting revision: RDCPS2, RDCSMB, RDCHIDI, RDCTSER, RDCTOUCH (x86, x64, legacy and hosted 95), RDCHMON, RDCHCF32, RDCHCFN, SETUP and RDCHCMD (each NT package). RDCHID.VXD passed its link checks; RDCHI2C.MOD built. |
| `python -B scripts/check_names.py`, `python -B src/nt/test/stage.py`, `python -B scripts/check_log_keys.py` | 0 | The names, the staging hashes and the log-key inventory (resealed for the three changed units, which emit no log text) pass. |

Serial pointer readings fed from a host pipe on one NT system, one 9x system and DOS remain owed
under 5t.7 and 3.6. The formats have no physical controller reading.
