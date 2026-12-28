# T1c PS/2 host tests

The PS/2 touch pad protocol source and header moved to `src/core/ps2/nt`
with identical contents. The NT host and filter still build against those
files. This slice was checked on the build machine.

| Gate | Reading |
|---|---|
| NT host suite, MSVC 6.0, NT 4.0 DDK and WinDDK 7.1 | Staged 75 files. The host fixtures, kernel compiles and image builds passed. The existing result counts matched the 0.0.1.0 baseline, including 1234 checks in `talpsmodel`, except `tps2pad`, which runs 18 more assertions (the added Synaptics, Elantech and ALPS fixture checks). |
| NT mutations | PTP scroll 3/3 and ALPS v2 58/58 caught. Synaptics 13/13, Elantech 15/15 and additional ALPS and framing checks 6/6 caught. Each altered copy built and exited with a matching fixture assertion failure. |
| 9x host tests, Open Watcom 2 | winfix 120 checks, t_host 101, tvxdlife 489, Have Disk 162, tcorei2c 20, three startup entries and three package INFs. Owner and resolver tests passed. Both exit codes were zero and the output matched the baseline. |
| DOS and Windows builds, Open Watcom 2 and NASM | Both exit codes were zero. PLAT.386 had 24 preload pages and PLAT.VXD had 30. The output, including the installer hashes, matched the baseline. |
| Touch host build, GCC in WSL | 187 host, 1405 descriptor and contact interface, 1201 settings, and 17 pad parity fixtures across three engines. Zero failures. |
| Platform pin | 55 files passed. |

The 9x host wrapper still pointed to `tests/host/9x`. A temporary directory
junction at that path let the unedited wrapper run the scripts in
`src/vxd/test`. The junction was removed after the run.

The PS/2 fixture additions check the two Synaptics packet signatures and
recovery after a bad signature, all coordinate fields, physical button
bits and the W value for three fingers. They check Elantech v2 contact
positions and the fourth-finger flag, v3 head and tail assembly, and v4
status, contact IDs and weighted motion for two contacts. The ALPS checks
cover v3 position and bitmap assembly, opposite-corner placement and v5
position decoding. The existing fixtures also caught changes to v7 Y
inversion and the three-byte bare PS/2 packet length.

The mutation definitions and expected assertion prefixes are in
[`hosttest.py`](../../src/nt/test/hosttest.py).
