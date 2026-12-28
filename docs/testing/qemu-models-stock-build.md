# QEMU models on a stock QEMU 11.1.2 tree

What was run: a stock QEMU 11.1.2 source tree with only the four files of `qemu-models/` and its two patches added, configured for `x86_64-softmmu`, then the four object files (`dev-mtouch.c`, `dev-hid-touch.c`, `dw_i2c_pci.c`, `i2c_hid_dev.c`) were compiled.

What was observed: both patches applied without change and the four objects built with no warning or error. This is a single reading, a compile only; the emulator was not linked or run on the stock tree. The tree's own `scripts/symlink-install-tree.py` fails on a host without the symlink privilege, so a copying version was used there; it is not part of the patches.
