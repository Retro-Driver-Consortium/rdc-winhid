# R5 mixed legacy I2C controllers

On the Windows host with Open Watcom and platform dae4c82, the WINHID
I2C fixture advertised two legacy ACPI controllers. One path refused
to open and the other opened. In each discovery order the test checked
the outcome for both controllers and checked that PCI was untried.

The standalone fixture (modtest.py --i2c) exited 0 with 121 checks
passed. A scratch build jumped directly from the first failed open
to PCI scanning. It linked and exited 1 with 118 checks passed and
three failed. PCI fallback was detected in both discovery orders.
The missing-first order also skipped the controller that could open.

The final src/vxd/test/test.cmd run exited 0. The staging hash refresh
check was silent and the log-key inventory check exited 0.
