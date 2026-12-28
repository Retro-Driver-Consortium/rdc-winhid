# T1c SMBus host tests

The five SMBus source and header files moved to `src/core/smbus/nt`
with identical contents. The three host fixtures moved with them.
The tests ran on the build machine.

| Gate | Reading |
|---|---|
| NT host suite, MSVC 6.0, NT 4.0 DDK and WinDDK 7.1 | Passed. Staged 75 files. Existing fixture results and kernel and image build counts matched the baseline. The SMBus power, startup and ownership fixtures passed 80, 28 and 12 checks. The pad fixture passed the original 30 checks and 13 additions. |
| NT SMBus mutations | RMI4 decoder 14/14, ELAN decoder 12/12, RMI4 protocol 4/4 and ELAN protocol 3/3 caught. Each altered copy built and exited with a matching fixture assertion failure. |
| 9x host tests, Open Watcom 2 | The output matched the baseline byte for byte. Winfix passed 120 checks, t_host 101, tvxdlife 489, Have Disk 162, tcorei2c 20, and the INF checks covered three startup entries and three package INFs. Both wrapper-reported exit codes were zero. |
| DOS and Windows builds, Open Watcom 2 and NASM | The output matched the baseline byte for byte. PLAT.386 had 24 preload pages and PLAT.VXD had 30. Both wrapper-reported exit codes were zero. |
| Touch host build, GCC in WSL | 187 host, 1405 descriptor and contact interface, 1201 settings and 17 pad parity fixtures across three engines. Zero failures. |
| Platform pin | 55 files passed. |

The 9x host wrapper used its original `tests/host/9x` path. A temporary
junction to `src/vxd/test` let the unedited wrapper run and was removed
afterward.

The original pad fixture caught 17 of the 26 decoder mutations. The
additional decoder assertions check the final F12 object, F11 width and
truncation, F03 parity, ELAN touch and stick lengths, the middle button,
report 5F and the stick motion header. The report assertions reuse the
SMBus power fixture's host fakes to run the RMI4 F11 and F12 poll paths
and the ELAN touch and stick report paths.

The mutation definitions are in [`hosttest.py`](../../src/nt/test/hosttest.py).
