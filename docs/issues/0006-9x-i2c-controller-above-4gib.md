# 0006 - Windows 95, 98 and Me: an I2C controller above 4 GiB is reported as set up
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Open, for the version after 0.0.1.0. Found by reading the
source; not seen on a computer or in an emulator.

Where the firmware puts the I2C controller's registers above 4 GiB, the
platform's `PLAT.VXD` cannot drive it without `WIN4G.VXD`, which the
winhid package does not carry. The computer gets no I2C touch pad or
touch screen, and Setup does not say so: `PLAT.VXD` accepts the start of
the controller and sets no problem on its devnode (`src/host/9x/vxd/pnp.c`
of rdc-platform-drivers), and 9x Setup reads only that the controller is
bound to the bus driver (`bus_bound` in `src/vxd/installer/s9xapply.c`).

Both halves are needed:

1. `PLAT.VXD` sets a devnode problem on an I2C controller whose register
   window it cannot use.
2. Setup counts a controller with a problem as not bound, so that the run
   after the restart reports the I2C row as not done.
