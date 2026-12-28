<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# DOS reading overlay writes

The DOS readings host check on Windows exited with code 0 with QEMU_IMG
set. All 13 tests passed. The overlay test wrote two groups of sectors
into a temporary QCOW2 overlay backed by a six-sector raw file. Readback
matched every byte, including 0x1A and 0D 0A in the first group, a zeroed
sector over nonzero backing data, and the unedited sectors. The backing
file matched its original contents and the temporary sector file was gone.

With QEMU_IMG unset, the host check exited with code 0 with 12 tests
passed and the overlay test skipped. No guest was booted for this check.
