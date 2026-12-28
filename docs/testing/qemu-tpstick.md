<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# PS/2 TrackPoint on QEMU 11.1.2

Ninja rebuilt `qemu-system-x86_64.exe` offline for `x86_64-softmmu`
with UCRT64 from the `qm-tpstick` worktree with the changes in
`ab7b617`. The executable's SHA-256 was
`f8f05db4a95350ba1e32f0f0bb7b090db7b5ac5a73b7785dbab8df5e452592f8`.

`git apply --check` accepted patch 0005 against files exported from
`7ec934b`. The reverse check accepted it against the QEMU worktree.
The rdc-winhid copy of `hw/input/tpstick.c` matched the QEMU source
after normalizing line endings.

The [QMP driver](../../qemu-models/tests/tpstick_qmp.py) takes the QEMU
executable and firmware directory as arguments. Run it from a writable
directory for the temporary snapshot image.

## Protocol references

The local Linux v6.12 references are `drivers/input/mouse/trackpoint.c`
and `trackpoint.h`. The same files at `ce8010f1` supply variant
`07` (`TP_VARIANT_JYT_NDT`). The local references contain no IBM
TrackPoint engineering specification.

| Change | Reference and model rule |
|---|---|
| `FF` and `E2 7F` | Linux `trackpoint_power_on_reset`, `trackpoint_sync` and `trackpoint_reconnect` distinguish the explicit TrackPoint power-on reset from mouse protocol reset. `TP_POR`, `TP_DEF_SENS` and `TP_DEF_PTSON` name the command and register defaults. The model preserves TrackPoint RAM across `FF` and restores it on `E2 7F` or machine reset. |
| Unread aux output on `FF` | Stock QEMU `ps2_write_mouse`, case `AUX_RESET`, discards the aux queue before its ACK and BAT reply. |
| Host `FE` | Linux `trackpoint.c` uses libps2 `ps2_command` to distinguish the command handshake from returned data. The model saves the data payload or standalone reply in VMState. The command ACK that precedes a data reply is excluded from replay. |
| Motion and buttons | Linux psmouse defines the PS/2 status and mode commands. In the model, `E9`, `F4` and `F5` clear motion, `EB` consumes it, and `FE` preserves it. The QMP button mask represents physically held buttons. `F6` and `FF` preserve it, and machine reset clears it. |
| 2:1 scaling | The model applies 2:1 scaling only to streaming packets in plain-mouse fallback. This is a model choice made without a reference because no IBM TrackPoint specification was available. |
| Invalid `F3` argument | The psmouse sample rates are 10, 20, 40, 60, 80, 100 and 200. The model follows the libps2 retry convention for `FE`, then returns `FC` after a second invalid argument. |
| Invalid `E8` argument | Set Resolution accepts 0 through 3. It uses the same retry sequence as Set Sample Rate. After a second bad byte, `FC` ends the pending argument and preserves the previous resolution. |
| Snapshot phase validation | The `TP_READ_ID` handshake in Linux `trackpoint_start_protocol` and the `TP_COMMAND` operations describe TrackPoint transactions. The model admits those argument phases only with a working TrackPoint ID. PS/2 wrap mode echoes input and therefore admits no pending argument phase. Version 4 adds the resolution retry phase and limits saved resend data to three bytes. Version 3 can carry four bytes and is converted to the payload on restore. Version 2 already stored payload bytes, and version 1 had no resend data. |

## Aux commands and registers

Single emulator readings per configuration on a headless PC with TCG
and no guest disks. The machine ran with `-display none -nodefaults
-nic none -S -qmp stdio`. QMP `human-monitor-command` sent each aux byte
using `o/b 0x64 0xd4` then `o/b 0x60 <byte>`. It checked OBF and AUX
with `i/b 0x64` and read each response byte with `i/b 0x60`. QMP
`qom-get` and `qom-set` used `/machine/peripheral/tp`.

| Device or command | Bytes read from the aux port |
|---|---|
| IBM `E1`, default firmware | `FA 01 0E` |
| ALPS `E1`, default firmware | `FA 02 0E` |
| `E1` with `fw=0x32` | `FA <variant> 32` for each of the seven variants, in ID order from `01` to `07` |
| `E2 81 4A 90` then `E2 4A` | `FA FA FA FA` then `FA FA 90` |
| `E2 47 2C 01` then `E2 2C` | `FA FA FA FA` then `FA FA 01` |
| `E2 47 2F`, retry with `2E 01`, then `E2 2E` | `FA FA FE`, then `FA FA`, then `FA FA 01` |
| `E2 7F` | `FA FA AA 00` |
| `FF` with five unread stream packets | `FA AA 00` and then empty aux output; `4A=90` and `2C=01` held |
| `E1`, `F4`, then host `FE` | `FA 01 0E`, then `FA`, then `FA` |
| `F2`, then two host `FE` commands | `FA 00`, then `00` each time |
| Host `FE` just after `FF` | `AA 00` |
| `F3`, invalid rate, corrected rate | `FA`, `FE`, `FA` |
| `F3`, two invalid rates | `FA`, `FE`, `FC`. `E9` confirmed the previous rate was still 100. |
| `E8`, invalid resolution, corrected resolution | `FA`, `FE`, `FA` |
| `E8`, two invalid resolutions, then `E9` and `FE` | `FA`, `FE`, `FC`, then `FA 00 03 64` and `00 03 64`. `E9` ran immediately and reported the previous resolution of 3. |
| `E2`, QMP `system_reset`, then `FF` | `FA` for `E2`; `FA AA 00` for `FF`. Before `FF`, QMP reads showed all 256 registers at defaults and all 256 write counters preserved. |

The sensitivity and press-to-select sequences gave the same readbacks
on IBM and ALPS. QMP read all 256 IBM registers and counters at startup.
The registers matched the defaults in record 0001, section 19.3, and all
counters were zero. After the sensitivity write and press-to-select
toggle, counters `writes-4a` and `writes-2c` both read 1. `F6` restored
the mouse status defaults and retained sensitivity `90`. `E2 7F`
restored `4A=80` and `2C=00` while leaving the counters at 1. Writing
sensitivity again raised only `writes-4a` to 2. A complete counter read
showed activity only at `4A`, `2C`, `2E`, `20` and `23`.
Before `system_reset`, a further write to `4A` and toggle of `2C`
brought their counts to 3 and 2. Both counts held through the reset.
In a separate reset sequence from enabled remote mode with 2:1 scaling
selected, pending motion and pressed buttons, `FE` returned `FE`,
`EB` returned `FA 08 00 00`, and `E9` returned `FA 00 02 64` after
`system_reset`.
The seven valid rates each received an ACK.

With `idfail=reject`, `E1` returned `FE`. With `idfail=timeout`,
the output buffer stayed empty across ten polls over at least 100 ms.
In both cases a disable and reset succeeded and the IntelliMouse and
Explorer sample-rate knocks left `F2` at `FA 00`. A middle-button
motion in each mode returned the three bytes `1C FF 07`. Both orders
of configuring `synpad` and `tpstick`, and a pair of `tpstick`
devices, rejected the second model.

## Motion and buttons

| Input or command | Bytes read |
|---|---|
| `stick="3,-4,5"` with 2:1 scaling selected on an identified TrackPoint, followed by host `FE` | `2D 03 FC` for both |
| Same input with 2:1 scaling selected in either ID-failure mode | `2D 03 FA` |
| `stick="12,-5,5"` with 1:1 scaling | `2D 0C FB` |
| `stick="-7,9,2"` with source tag enabled | `12 F9 09` |
| Same input with source tag cleared | `1A F9 09` |
| `stick="0,0,0"` to release buttons | `08 00 00` |
| `stick="1,2,4"` with middle button disabled | `08 01 02` |
| Remote `stick="2,-1,6"` followed by `EB` | `FA 2E 02 FF` |
| Host `FE` after `EB`, with new remote motion pending | `2E 02 FF`. The next `EB` still returned the new motion as `FA 2E 02 FF`. |
| `EB` with no new motion, or after `E9`, `F4` or `F5` discard pending motion | `FA 0E 00 00` |
| Left held with pending motion, then `F6`, `EB` and `E9` | `FA`, then `FA 09 00 00`, then `FA 04 02 64` |
| Right and middle held, then `FF`, `FE`, `EB` and `E9` | `FA AA 00` for `FF`, `AA 00` for `FE`, then `FA 0E 00 00` and `FA 03 02 64` |

`E8` and `E9` confirmed the resolution change. `F5` stopped streaming
and remote mode held motion for the read. The tagged and untagged motion
had identical data bytes, with bit 3 of byte one changing from zero to
one when the tag was cleared.

## Snapshot restore

The script saved and loaded VMState through QMP using a temporary
qcow2 image. It reset the machine between saves and loads. On the first
restore, host `FE` replayed the three-byte `E9` payload `73 03 50`.
For the pending toggle restore, the script checked register defaults
before loading. Restore recovered sensitivity `90`, its write count
of 1, the pending toggle address `2C` and the enabled, scaled remote
mode with its rate, resolution, buttons and polled motion. The pending
toggle completed with `01`, leaving `2C=01` and its write count at 1.
Host `FE` replayed the toggle's ACK. `EB` returned `FA 2E 02 FF`
before `E9` returned `FA 73 03 50`. Two further snapshots restored the
sample-rate and resolution retry phases. A second invalid byte returned
`FC` in each case. The next `E9` returned `FA 73 03 50`, with rate 80
and resolution 3.

Single cross-version emulator readings used disposable qcow2 snapshots
from builds with the version 1 (`7efc047`) and version 3 (`d958d9f`)
models. Version 1 allowed arbitrary rates. On restore, `E9` returned
`FA 00 02 64` for a saved rate of 7 and `FA 00 02 50` for a saved
rate of 80.

The resave procedure used the same paused PC and `tpstick,id=tp` in
each build. Each process opened the same disposable qcow2 image as
node `state`. QMP `snapshot-save` and `snapshot-load` used that node
for both VMState and the device list.

1. In version 1 (`7efc047`), send `F3 07`, read `FA 00 02 07` from
   `E9`, and save snapshot `v1-rate-7`.
2. In version 3 (`d958d9f`), load `v1-rate-7`, read `FA 00 02 07`
   from `E9`, and save snapshot `v3-rate-7`.
3. In the rebuilt QEMU, load `v3-rate-7` and read `FA 00 02 64` from
   `E9`, confirming rate 100. The executable at `42ecdfb` failed the
   same load with `-EINVAL` from the TrackPoint post-load hook.

Inspection of `tpstick_post_load()` confirmed that an invalid rate
is set to 100 in versions 1 through 3 and returns `-EINVAL` in
version 4 and later.

After version 3 restores, `FE` returned `AA 00` for cached reset data,
`00` for cached ID data, and `00 02 64` for cached status data. It
also replayed a bare `FA` and the fallback stream packet `FA 00 00`.
An earlier direct file migration attempt on Windows failed at transport
setup with `Failed to set FD nonblocking`.

These readings cover the emulated device and its i8042 path. The
driver's setting policy has [separate host fixtures](tpoint-host.md).
Operating-system detection, middle-button scrolling and click, and
reset handling remain in the later integration proof rows in section 19.8.
