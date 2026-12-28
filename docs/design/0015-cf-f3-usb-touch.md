# 0015 - Panasonic CF-F3 USB touch screen
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

The maintainers assigned the CF-F3 internal Fujitsu Component USB Touch
Panel (USB VID 0430, PID 056A) to RDCTOUCH under task 8.16. The ID is in
contract F3, the NT Models sections and the Windows 98 SE test package.

The maintainers' 105-byte report descriptor declares a Digitizer Touch
Screen application with one Stylus physical collection. There are no
report IDs. The seven-byte input report carries Tip Switch in bit 0
of byte 0, seven padding bits, 16-bit little-endian X and Y in bytes
1 through 4, and 16-bit Scan Time in bytes 5 and 6. Both axes declare
logical 0..16383 and physical extents of 26.57 by 19.93 cm. Endpoint
0x81 has an eight-byte packet and a 10 ms interval.

RDCTOUCH accepts the normal digitizer collection and uses the INF's
mode policy. The application usage selects touchscreen tracking.
Without In Range, tip set yields one contact and tip clear lifts it.
The engine uses the host frame time for its single-pointer gestures,
including left-button tap and drag in translated mode. It publishes
normalized, oriented raw coordinates before screen range scaling and
also reports the scaled coordinates, tip state and sample sequence.
The interface identifies as HID 03/01/02. RDCTOUCH uses the report
protocol in effect after enumeration and sends SET_IDLE at startup.
There is no startup feature access for this descriptor. The 256-byte
FF00:C5 feature plays no part in input or calibration.

Test the dumped descriptor with synthetic seven-byte reports at a
simulated 10 ms interval. Exercise down, drag, lift, corners, an edge,
scan time, and all combinations of axis swap and inversion with default
and inset screen ranges. The target sequence reads fresh tip samples in
target order through the calibration interface, independent of where
the current settings place the pointer. Calibration supplies the
screen's raw extremes and the required axis direction and swap.

Closure uses the host tests and the Windows 98 SE guest legs. No
real-device input or calibration reading was taken. Reopen issue 0003
on a user report.
