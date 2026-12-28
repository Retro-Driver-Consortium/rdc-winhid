<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHIDI mixed pointer host tests

The NT host fixtures used MSVC 6.0, the NT 4.0 DDK, WinDDK 7.1
and the pinned platform checkout. The I2C fixture starts a mode-less
device against a stub bus and sends framed reports through the driver.
It checks relative mouse motion, absolute touch with tip down and up,
and relative motion after the lift, in both collection orders.

| Check | Exit | Reading |
|---|---:|---|
| NT host suite restricted to thidin and ti2cstatus with the original parser | 1 | Both fixtures compiled. The parser rejected the second layout and the I2C client dropped the absolute reports in both orders. The relative reports passed. |
| NT host suite with --hid-only | 0 | tptp, tptp_wdm, thidin, thidin_wdm, ti2cstatus and tsmbpm_pinch passed. The pointer parser fixture caught all four planted changes, including acceptance of a shared report ID or a touch pad beside a mouse. |
| Full NT host suite | 0 | The full suite passed, including the legacy RDCHIDI image harness, I2C startup and power fixtures, WDM control and image fixtures, and both WDM RDCHIDI builds. |
| NT legacy image build with all | 0 | RDCHIDI linked and passed the NT 3.1 through 4.0 import and map checks. |
| DOS host suite | 0 | The DOS I2C and resident fixtures passed. |
| DOS HID build | 0 | RDCHDRV.SYS, RDCHCORE.BIN and RDCHI2C.MOD built. The linker reported a missing stack segment for the raw image. |
