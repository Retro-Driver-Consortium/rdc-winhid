# S1 PS/2 decisions G2

The WSL GCC gate runs the decision fixtures and frozen traces. Each
mutant compiled and failed its named assertion before the restored gate
passed.

| Decision | Change | Test | Ledger entries |
| --- | --- | --- | --- |
| D-PS-14 | Unified Synaptics pressure hysteresis and invalid X for ordinary and image packets. | 30, 31, 25 and 24 pressure endpoints and a broken primary coordinate. | 0 |
| D-PS-15 | Shared Synaptics AGM validity, image counts and synthetic IDs. | Early zero-coordinate type 1, type 2 count and lift invalidation. | 37 (28 superseded) |
| D-PS-16 | Kept the existing PKG_HID edge policy under the S2 compatibility bit. | Right/bottom detents, tap cancellation and drag precedence. | 0 |
| D-PS-17 | Used the Synaptics C0 sync masks and retained candidate suffixes on both hosts. | Bit 3 set at both sync positions and a valid header in byte four. | 0 |
| D-PS-18 | Limited register writes to ELAN v2, v3 and v4. | Unsupported versions refuse the v4 encoding. | 0 |
| D-PS-19 | Made ELAN samples mandatory for v3 exclusion and v2 geometry only when used. | Broken and incomplete v3, optional v4 evidence and v2 fixed geometry. | 0 |
| D-PS-20 | Applied a shared version and capability gate for ELAN clickpad and stick routing. | v2 false flags and validated v3 stick reports. | 0 |
| D-PS-21 | Validated ELAN bounds before writing mode registers and widened the v2 product. | Invalid v4 range sends no mode writes and maximal v2 samples produce positive bounds. | 0 |
| D-PS-22 | Shared PS/2 companion evidence and ELAN resolution, and exposed the route policy hook. | ELAN query and firmware fallback, Synaptics address, and rejected port. | 9 |
| D-PS-23 | Bound readiness to six attempts with adapter delay and a drain limited to missing reply bytes. | Late status reply after a delay, NACK and retry exhaustion. | 0 |
| D-PS-24 | Ignored ELAN v2 debounce payloads and preserved the compressed fourth finger. | Debounce counts only on the wire, and fourth-contact bit reaches the engine. | 0 |
| D-PS-25 | Made ELAN v3 two-finger heads single-use and invalidated them on gaps and incompatible packets. | Orphan and repeated tails, receive gap and single-finger interruption. | 132 (6 superseded) |
| D-PS-26 | Kept five valid ELAN v4 slots and applied motion only to known active positions. | Unlocated and lifted slots ignore motion, with five active IDs delivered. | 66 (63 superseded) |

## Full gates

| Gate | Reading | Exit |
| --- | --- | ---: |
| WSL GCC trace and decision fixtures | Both DOS/9x and all three NT profiles replayed 99 frozen scenarios against the ledger. | 0 |
| verify-e2.py nt | MSVC 6.0 and the NT 4.0 DDK ran the PS/2 host fixtures and their mutation checks. | 0 |
| verify-e2.py vxd | Open Watcom ran the plain PS/2 fixture and mutation checks. | 0 |
| verify-e2.py pkg | Open Watcom ran the PKG_HID PS/2 host fixture. | 0 |
| verify-e2.py owners | Open Watcom ran the owner, resolver and I2C interface fixtures. | 0 |
| build-e2-dos.cmd | Open Watcom and NASM linked the DOS, enhanced-mode and plain 9x move-check images. | 0 |
| build-e2-vxd.cmd | Open Watcom and NASM linked RDCHID.VXD and ran the package checks. | 0 |
| test-e2-vxd.cmd | Ran the packaged PS/2 fixture and the full VxD host tests. | 0 |

The Windows gates used the pinned platform export. The frozen bodies
were kept verbatim. D-PS-15 superseded 28 D-PS-08 ledger deltas when
the changed contact frames altered the diff alignment.

These are host and build readings. There was no guest, hardware or
native NT driver image reading.
