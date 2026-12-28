# T1c HID host tests

The NT HID descriptor parser and input translator moved to
`src/core/hid/nt`, and the HID over I2C client moved to
`src/core/i2chid/nt`, with identical production source and header
contents. The three host fixtures moved with them. The NT HID over I2C
fixtures still use the controller and legacy adapter staged from the
pinned platform checkout.

| Gate | Reading |
|---|---|
| NT host suite, MSVC 6.0, NT 4.0 DDK and WinDDK 7.1 | Passed. Staged 75 files. The host fixture, kernel and legacy NT and WDM image results matched the baseline with the added HID assertions described below. |
| NT HID mutation checks | Descriptor parser 13/13, input translator 12/12 and I2C client 8/8 caught. Each altered copy compiled and exited with a fixture assertion failure. |
| 9x host tests, Open Watcom 2 | Output matched the baseline byte for byte. Winfix passed 120 checks, t_host 101, tvxdlife 489, Have Disk 162, tcorei2c 20, and the INF checks covered three startup entries and three package INFs. Both wrapper-reported exit codes were zero. |
| DOS and Windows builds, Open Watcom 2 and NASM | Output matched the baseline byte for byte. PLAT.386 had 24 preload pages and PLAT.VXD had 30. Both wrapper-reported exit codes were zero. |
| Touch host build, GCC in WSL | 187 host, 1405 descriptor and contact interface, 1201 settings, and 17 pad parity fixtures across three engines. Zero failures. |
| Platform pin | 55 files passed. |

The original HID report fixture caught 8 of 13 parser mutations and
8 of 12 input translator mutations. It now checks a nested collection
with a four-byte usage, two-byte signed minimum, signed maximum, and
signed 16-bit motion and wheel. Separate assertions check the unsigned
touch maximum, the left Shift modifier and the extended right arrow.
The legacy fixture passed 40 checks and the WDM fixture passed 44,
five more each.

The original I2C power fixture caught none of the eight framing
mutations. Six added assertions check register offsets, the delivered
report ID and payload length, a different report ID, the high length
byte, a truncated input transfer and a length word with no payload.
The power fixture passed 78 checks, up from 72. The startup fixture
passed its original 32 checks.

The shared NT staging list now uses the hash for the previously
committed PS/2 fixture comment. The 9x host wrapper ran unedited through
a temporary junction from `tests/host/9x` to `src/vxd/test`, removed
after the run.

The mutations are listed in [hosttest.py](../../src/nt/test/hosttest.py).
