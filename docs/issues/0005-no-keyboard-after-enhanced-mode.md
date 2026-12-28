# 0005 - No keyboard at DOS after Windows 3.x enhanced mode
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Open. Not caused by this driver alone: untouched Windows 3.0 shows it.

Emulator readings only, on the rig of
[issue 0004](0004-shift-stays-down-after-enhanced-mode.md): keys typed while
enhanced mode ends can leave DOS without a keyboard. The test then started the
machine again; whether anything else brings the keyboard back was not tried. No
report from a real machine.

| Driver | Windows 3.0 | Windows 3.1 |
|---|---|---|
| none | 2 of 24 | 0 of 24 |
| without a change for it | 1 of 48 | 3 of 48 |
| with the wait of issue 0004 | 1 of 24 | 0 of 24 |
| test image that opens IRQ 1 at the end of Windows | 0 of 24 | 0 of 24 |

These counts are too small to say whether the driver changes how often it
happens. In one such end, of a test image that decodes the pad in Windows, IRQ 1
was masked at the interrupt controller; the others were not looked at. Why it is masked is not known.

**Tried, not in a release.** Opening IRQ 1 at INT 2Fh 1606h, when it was open
before Windows started. None of its 48 ends was without a keyboard, which at
these rates can be chance.
