# S1 slice B DOS and 9x common Elantech and ALPS

The DOS flat, plain VxD and packaged RDCHID builds exercised the common
PS/2 probe, framing and decoder sources. DOS/9x still probes Elantech
before the 20-model ALPS v2 allowlist. The DOS map contains no later
ALPS decoder or command-mode register helpers.

The DOS/9x adapter supplies the millisecond clock and readiness delay,
keeps probe evidence and report logging, and delivers contact and stick
output to the host. Common wire counts are carried forward across
reprobe for DOS recovery. The ALPS idle deadline remains 20 ms and the
partial-packet gap remains greater than 40 ms. The host still ticks
the gesture engine separately.

| Gate | Reading | Exit |
| --- | --- | ---: |
| Golden trace replay, GCC in WSL | All 99 golden bodies matched across both DOS/9x profiles and all three NT profiles. | 0 |
| verify-e2.py nt | MSVC 6.0 and NT 4.0 DDK built and ran tps2pad, talpsmodel, ttpoint and tps2give. All PS/2 mutation checks passed. | 0 |
| verify-e2.py vxd | The plain Watcom PS/2 fixture passed and caught 54 ALPS and one gesture mutation. | 0 |
| verify-e2.py pkg | The Watcom PKG_HID PS/2 fixture passed. | 0 |
| verify-e2.py owners | ownertest, resolvetest and i2cif_test passed. | 0 |
| build-e2-dos.cmd | Watcom and NASM linked PLATCORE.BIN, PLATDRV.SYS, PLAT.386 and PLAT.VXD. | 0 |
| build-e2-vxd.cmd | Watcom and NASM linked RDCHID.VXD. The log, keyboard log and DDB checks passed. | 0 |
| test-e2-vxd.cmd | The packaged PS/2 fixture and full VxD host test command passed. | 0 |

The Windows gates used the exact pinned platform export. The DOS flat
map measures the resident span from the image base to image_end, with
BSS, alignment and the private stack included.

| DOS core measure | Slice A (bytes) | Slice B (bytes) | Change (bytes) |
| --- | ---: | ---: | ---: |
| Resident span | 200640 | 189376 | -11264 |
| PLATCORE.BIN file | 107442 | 96258 | -11184 |

The names, settings and keyboard log checks each exited 0. The golden
bodies and ledger are unchanged. There was no guest or hardware reading.
