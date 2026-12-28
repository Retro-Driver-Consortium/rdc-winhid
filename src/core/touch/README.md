# Touch support

Touch screens, pens and precision touch pads: the portable core taken from TOUCHWIN 1.0 and the new code around it (design record 0002).

## Files

| Path | What it is | Where it came from |
|---|---|---|
| `core/twcore.h`, `twproto.h` | Core types, contact and frame structures, settings, the driver and program interface | TOUCHWIN 1.0 `src/core` |
| `core/twhid.c` | HID report descriptor parser and report reader for digitizers, pens, touch pads | TOUCHWIN 1.0 `src/core`; follows Linux hid-multitouch |
| `core/twgest.c` | Contact tracker and gesture engine | TOUCHWIN 1.0 `src/core` |
| `core/twcfg.c` | Settings by name, calibration | TOUCHWIN 1.0 `src/core` |
| `core/twser.c` | Serial touch controller protocols | TOUCHWIN 1.0 `src/core`; follows Linux `elo.c`, `mtouch.c`, `penmount.c`, `egalax_ts_serial.c` |
| `core/descbuild.c`, `descbuild.h` | The HID descriptor and report encoders of record 0002, section 5.3 | New |
| `test/host` | Host tests: TOUCHWIN's 187 checks, the descriptor builder, the settings table, the pad parity fixtures | `twtest.c` from TOUCHWIN 1.0; the rest new |
| `test/qemu/dev-mtouch.c` | The QEMU device `usb-mtouch` (GPL-2.0-only) | TOUCHWIN 1.0 `src/tests/qemu` |

The interfaces shared with the drivers are in `src/include` (`touch.h`, `touch-settings.tsv`, `touch-ids.txt`).

## Build and test

`sh src/core/touch/test/host/build.sh` (GCC, for example under WSL) builds and runs every host test.

## Licence

The arrived files keep their notices (TOUCHWIN's files say GPL-2.0-only; the maintainers report the author's approval to use them under the repository's licence, `NOTICE.md`). New files are GPL-2.0-or-later.
