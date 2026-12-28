<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# D3 Windows pointer build

Single Windows host readings with the pinned platform checkout, Open Watcom
and NASM. Both build commands ran after calling `env-d3.cmd`.

| Command | Exit | Reading |
|---|---:|---|
| `python -B src/dos/test/win13check.py --self-test` | 0 | The checker accepted the synthetic NE images and OEM Setup INF, including comments and disk row spacing. It rejected wrong module names, missing named exports and a cleared entry export flag. It also rejected invalid image types, real-mode headers, segment and relocation layout, table bounds, truncated images, legacy names and malformed, missing or duplicate INF records. |
| `src/dos/build-win.cmd` | 0 | The pin check accepted 94 files. The build produced RDCMOU.DRV, RDCMO12.DRV and RDCWHL.EXE alongside DO-NOT-SHIP.txt, with nine intermediates in obj. The NE checker verified the MOUSE and RDCWHL module names, the driver entries and named exports at their expected ordinals, image types, bounds and the real-mode layout. It accepted the commented OEM Setup INF and verified its single pointing-device row and disk declaration. RDCMOU.DRV and RDCWHL.EXE looked up device ID 6D42h. The installer compile check printed both hashes, removed its temporary files and passed the move check. |
| `src/vxd/build-win.cmd` | 0 | The pin check accepted 94 files. The Windows 95, 98 and ME build produced RDCMOU.DRV and RDCWHL.EXE, which looked up device ID 6D42h. |
| `python -B src/dos/test/win13check.py out/win1-3 .` | 0 | The standalone checker accepted the marker, all three images, the allowed intermediates and the OEM Setup INF. |

A scratch copy of the DOS output was rejected with a missing marker, an
extra INF, an unlisted object file or a legacy backup filename. The
`cleanup-build.py --win13` fixture removed the named build outputs,
temporary installer files and legacy pointer filenames. The extra INF,
unlisted object file and legacy backup filename remained in the fixture.
