# 0003 - Panasonic Toughbook CF-F3 internal USB touch screen
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Host tests passed. Closure requires the Windows 98 SE guest
legs in roadmap task 5t.5a. Reopen on a user report after closure.

The maintainers supplied the report and USB descriptors for the internal
Fujitsu Component USB Touch Panel (`USB\VID_0430&PID_056A`). The target
system is Windows 98 SE. The device declares a Touch Screen application
with a Stylus physical collection, one tip bit, two absolute 16-bit axes,
and Scan Time in a seven-byte input report with no report ID. The
interrupt endpoint advertises a 10 ms interval. RDCTOUCH uses the
digitizer path and leaves the boot-class interface in report protocol.

The [host record](../testing/touch-cf-f3-host.md) covers synthetic input
using the panel's descriptor. No real-device input or calibration reading
was taken. Calibration supplies the raw extremes, axis direction and
swap on the machine.
