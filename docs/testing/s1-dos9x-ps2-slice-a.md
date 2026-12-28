# S1 slice A DOS and 9x common PS/2 and Synaptics

The DOS flat, plain VxD and packaged RDCHID link maps each contained
the seven common PS/2 modules. VxD maps listed the controller object
separately. The Synaptics command and contact fixtures ran through the
common PS/2 decoder and the DOS/9x gesture adapter. The existing ELAN,
ALPS and controller fixtures ran alongside them.

| Gate | Reading | Exit |
| --- | --- | ---: |
| Golden trace replay, GCC in WSL | All 99 golden bodies matched across both DOS/9x profiles and all three NT profiles. | 0 |
| verify-e2.py nt | MSVC 6.0 and NT 4.0 DDK built and ran tps2pad, talpsmodel, ttpoint and tps2give. All PS/2 mutation checks passed. | 0 |
| verify-e2.py vxd | The plain Watcom PS/2 host fixture passed and caught 54 ALPS and one gesture mutation. | 0 |
| verify-e2.py pkg | The Watcom PKG_HID PS/2 host fixture passed. | 0 |
| verify-e2.py owners | ownertest, resolvetest and i2cif_test passed. | 0 |
| build-e2-dos.cmd | Watcom and NASM linked PLATCORE.BIN, PLATDRV.SYS, PLAT.386 and PLAT.VXD. | 0 |
| build-e2-vxd.cmd | Watcom and NASM linked RDCHID.VXD. The log, keyboard log and DDB checks passed. | 0 |
| test-e2-vxd.cmd | The packaged PS/2 fixture and full VxD host test command passed. | 0 |

The Windows gates used the exact platform manifest export. The frozen
bodies and ledger are unchanged. The names, settings and key log checks
each exited 0. There was no guest or hardware reading.
