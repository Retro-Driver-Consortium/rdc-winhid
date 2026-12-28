#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Emit the AML described by ssdt-i2chid.asl."""

from pathlib import Path
from struct import pack
from uuid import UUID


CONTROLLER = rb"\_SB.PCI0.SA8_"
HID_DSM_UUID = UUID("3cdff6f7-4267-4555-ad05-b30a3d8938de").bytes_le
ZERO = b"\x00"
ONE = b"\x01"


def package(opcode, body):
    # ACPI 6.5 section 20.2.4: PkgLength includes its own bytes.
    length = len(body) + 1
    if length <= 0x3F:
        return opcode + bytes([length]) + body
    for following in range(1, 4):
        length = len(body) + 1 + following
        if length < 1 << (4 + 8 * following):
            lead = (following << 6) | (length & 0x0F)
            return opcode + bytes([lead]) + (length >> 4).to_bytes(following, "little") + body
    raise ValueError("AML package is too large")


def byte_const(value):
    return bytes([0x0A, value])


def aml_buffer(data):
    size = ONE if len(data) == 1 else byte_const(len(data))
    return package(b"\x11", size + data)


def aml_name(segment, value):
    return b"\x08" + segment + value


def if_equal(operand, value, terms):
    return package(b"\xA0", b"\x93" + operand + value + terms)


def resources():
    # ACPI 6.5 sections 6.4.3.8.2 and 6.4.3.8.2.1.
    # Revision 1, source index 0, I2C type 1, consumer/controller-initiated,
    # 7-bit addressing, type revision 1, six bytes of I2C type data.
    descriptor = pack("<BBBBHBHIH", 1, 0, 1, 2, 0, 1, 6, 400_000, 0x2C)
    descriptor += CONTROLLER + ZERO
    return b"\x8E" + pack("<H", len(descriptor)) + descriptor + b"\x79\x00"


def dsm():
    arg0, arg1, arg2 = b"\x68", b"\x69", b"\x6A"
    ret = b"\xA4"
    # The 9x scanner looks for the UUID, then LEqual (Arg2, One)
    # followed by Return of a literal descriptor register.
    functions = if_equal(arg2, ONE, ret + b"\x0B" + pack("<H", 0x20))
    functions += if_equal(arg2, ZERO, ret + aml_buffer(b"\x03"))
    terms = if_equal(arg0, aml_buffer(HID_DSM_UUID), if_equal(arg1, ONE, functions))
    terms += ret + aml_buffer(ZERO)
    return package(b"\x14", b"_DSM\x04" + terms)


def ssdt():
    # MultiNamePrefix with three four-byte NameSegs, including QEMU's pad.
    scope = b"\\\x2F\x03_SB_PCI0SA8_"
    device = aml_name(b"_HID", b"\x0DPNP0C50\x00")
    device += aml_name(b"_CRS", aml_buffer(resources()))
    device += dsm()
    aml = package(b"\x10", scope + package(b"\x5B\x82", b"TCH0" + device))
    # ACPI 6.5 section 5.2.11.2 and Table 5.4, Description Header.
    header = bytearray(pack("<4sIBB6s8sI4sI", b"SSDT", 36 + len(aml), 1, 0,
                            b"RDC   ", b"I2CHID  ", 1, b"RDC ", 1))
    header[9] = -(sum(header) + sum(aml)) & 0xFF
    return header + aml


if __name__ == "__main__":
    Path(__file__).with_name("ssdt-i2chid.aml").write_bytes(ssdt())
