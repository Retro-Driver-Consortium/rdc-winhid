<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Q35 HID over I2C touch SSDT

From the repository root, these commands generated and checked the table.

```text
python -I -B tests/guests/i2ctouch/mkssdt.py
wsl --exec sh tests/guests/i2ctouch/check-ssdt.sh
```

The checker built the platform NT `acpi.c` and `aml.c` with WSL GCC
`-m32 -DUSB_HARNESS` and exposed the generated SSDT through a memory-backed
RSDP and RSDT. The parsers found device TCH0 with _HID PNP0C50, an address
of 0x2C at 400000 Hz on `\_SB.PCI0.SA8_`, and no GPIO interrupt resource.
_DSM revision 1 function 1 returned integer 0x0020. Functions 0 and 2
returned one-byte buffers containing 0x03 and 0x00, respectively.

The wrong HID (PNP0C51) and the changed address (0x2D) were rejected by
the checker's device and resource comparisons after their checksums were
recomputed. The platform ACPI reader rejected the table with a flipped
checksum bit.

A single firmware reading used the rig's QEMU build and these options
from the repository root.

```text
-machine q35,accel=tcg -m 64M -display none -serial none -qmp stdio
-device dw-i2c-pci,id=i2c0,bus=pcie.0,addr=0x15
-device i2c-hid,bus=i2c0.0,address=0x2c,desc-reg=0x20
-acpitable file=tests/guests/i2ctouch/ssdt-i2chid.aml
```

The probe used the same SSDT copied to its temporary working directory
and passed `-acpitable file=ssdt-i2chid.aml`. A QMP physical memory dump
showed the DSDT's SA8_ node with _ADR 0x00150000 and an RSDT entry
pointing to the byte-identical 180-byte SSDT. The probe stopped at
firmware and did not boot a guest OS.
