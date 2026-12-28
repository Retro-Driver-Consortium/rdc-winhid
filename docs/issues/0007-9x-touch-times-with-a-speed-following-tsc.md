# 0007 - Windows 9x touch times change with the CPU speed on some machines
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Open, low severity. Found by reading the code; not reproduced, and no
report from a real machine.

On Windows 95, 98 and Me the touch engine takes its time from the CPU time
stamp counter. The rate of the counter is measured and then kept. On a CPU whose
counter follows the CPU speed, a later speed change (for example battery to
mains power) leaves the kept rate wrong, and hold and tap times stretch or
shrink: a rate taken at 500 MHz and used at 600 MHz makes a 900 ms hold act after
about 750 ms. A contact shorter than the set hold time can then give a right
click.

The rate was also kept before the longer second measurement was added.
