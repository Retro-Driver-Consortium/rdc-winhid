#!/usr/bin/env python3
"""Stage the module tests as WINUSB 1.4 laid them out, then build and run
them on the host. Exit with 0 when every test passes, and 1 otherwise.

Write the ACPI and HID-over-I2C fixtures (rd.bin, rep.bin and aml.bin)
from the original precision-touchpad model and build the tests with Watcom.
Use --identity-fixtures to write only the ACPI identity fixtures."""

import os
import pathlib
import shutil
import struct
import subprocess
import sys

import stage

RUN = stage.ROOT / "out" / "host" / "9x" / "test"

WATCOM = pathlib.Path(os.environ.get("WATCOM", str(stage.ROOT / "tools" / "watcom")))
WCL386 = WATCOM / "binnt64" / "wcl386.exe"

OWNERSHIP_TESTS = ["ownertest", "resolvetest", "i2cif_test", "i2cif_aml"]
TESTS = ["ps2test", "smbtest", "i2ctest", "acpitest", "acpiidtest"] + OWNERSHIP_TESTS


def watcom_env():
    env = dict(os.environ)
    env["WATCOM"] = str(WATCOM)
    env["INCLUDE"] = os.pathsep.join(
        str(p) for p in (WATCOM / "h", WATCOM / "h" / "nt", WATCOM / "h" / "win"))
    env["PATH"] = os.pathsep.join(
        [str(WATCOM / "binnt64"), str(WATCOM / "binnt"), env.get("PATH", "")])
    return env


# ---------------------------------------------------------------- data files
# The precision touchpad whose report descriptor (PTP_RD) and report script
# (PTP.make_script / PTP.report) the i2ctest harness reads, and the AML blob
# acpitest reads, exactly as WINUSB's run.sh wrote them.

XU = 4095 / 105.0
YU = 2047 / 65.0


def ptp_finger():
    return bytes([
        0x09, 0x22, 0xA1, 0x02,
        0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x09, 0x47, 0x81, 0x02,
        0x09, 0x42, 0x81, 0x02,
        0x95, 0x06, 0x81, 0x03,
        0x75, 0x08, 0x25, 0x0F, 0x95, 0x01, 0x09, 0x51, 0x81, 0x02,
        0x05, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x55, 0x0E, 0x65, 0x11,
        0x09, 0x30, 0x35, 0x00, 0x46, 0x1A, 0x04, 0x81, 0x02,
        0x26, 0xFF, 0x07, 0x46, 0x8A, 0x02, 0x09, 0x31, 0x81, 0x02,
        0x05, 0x0D, 0xC0])


PTP_TAIL = bytes([
    0x55, 0x0C, 0x66, 0x01, 0x10, 0x47, 0xFF, 0xFF, 0x00, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00,
    0x75, 0x10, 0x95, 0x01, 0x05, 0x0D, 0x09, 0x56, 0x81, 0x02,
    0x09, 0x54, 0x25, 0x7F, 0x95, 0x01, 0x75, 0x08, 0x81, 0x02,
    0x05, 0x09, 0x09, 0x01, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x95, 0x07, 0x81, 0x03,
    0x05, 0x0D, 0x85, 0x02, 0x09, 0x55, 0x09, 0x59, 0x75, 0x04, 0x95, 0x02, 0x25, 0x0F, 0xB1, 0x02,
    0xC0,
    0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01, 0x85, 0x03, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x52, 0x15, 0x00, 0x25, 0x0A, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0,
    0x09, 0x22, 0xA1, 0x00, 0x85, 0x04, 0x09, 0x57, 0x09, 0x58, 0x75, 0x01, 0x95, 0x02,
    0x25, 0x01, 0xB1, 0x02, 0x95, 0x06, 0xB1, 0x03, 0xC0,
    0xC0,
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x05, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F,
    0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0xC0, 0xC0])


def ptp_rd(fingers):
    return (bytes([0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01]) + ptp_finger() * fingers + PTP_TAIL)


PTP_RD = ptp_rd(3)


class PTP:
    slots = 3

    def __init__(self):
        self.scan = 0

    def make_script(self):
        out, t = [], 0.0

        def add(cs, b=0):
            nonlocal t
            out.append((t, cs, b))
            t += 0.01

        def pause(s):
            nonlocal t
            t += s

        for i in range(51):
            add([(1, 20 + 30 * i / 50, 30)])
        add([])
        pause(1.0)
        for i in range(8):
            add([(2, 50, 30)])
        add([])
        pause(1.0)
        for i in range(51):
            add([(3, 40, 20 + 20 * i / 50), (4, 60, 20 + 20 * i / 50)])
        add([])
        pause(1.0)
        for i in range(51):
            add([(5, 40, 40 - 10 * i / 50), (6, 60, 40 - 10 * i / 50)])
        add([])
        pause(1.0)
        for i in range(8):
            add([(7, 40, 30), (8, 60, 30)])
        add([])
        pause(1.0)
        for i in range(30):
            add([(9, 50, 50)], 1 if 5 <= i < 20 else 0)
        add([])
        return out

    def report(self, cs, b, count=None, step=True):
        if step:
            self.scan = (self.scan + 100) & 0xFFFF
        r = bytearray([1])
        for k in range(self.slots):
            if k < len(cs):
                cid, x, y = cs[k]
                r += bytes([0x03, cid & 15]) + struct.pack("<HH", int(x * XU), int(y * YU))
            else:
                r += bytes(6)
        r += struct.pack("<HBB", self.scan, len(cs) if count is None else count, b)
        return bytes(r)


def write_rep_bin():
    d = PTP()
    with open(RUN / "rep.bin", "wb") as out:
        for t, cs, b in d.make_script()[:200]:
            r = d.report(cs, b) if cs else bytes([1] + [0] * 18) + struct.pack("<HBB", 0, 1, 0)
            out.write(struct.pack("<IB", int(t * 1000), len(r)) + r)


# AML blob for acpitest: the writer of WINUSB's run.sh, unchanged.
def pl(n):
    if n + 1 < 64:
        return bytes([n + 1])
    n += 2
    return bytes([0x40 | (n & 15), n >> 4])


def i2c(addr, speed, path):
    body = bytes([2, 0, 1, 2]) + struct.pack("<HBH", 0, 1, 6) + struct.pack("<IH", speed, addr) + path.encode() + b"\0"
    return bytes([0x8E]) + struct.pack("<H", len(body)) + body


def gpioint(pin, ctl, flags):
    name = ctl.encode() + b"\0"
    body = bytes([1, 0]) + struct.pack("<HHBHH", 0, flags, 0, 0, 0) + struct.pack("<HBHHH", 23, 0, 25, 0, 0) + struct.pack("<H", pin) + name
    return bytes([0x8C]) + struct.pack("<H", len(body)) + body


def rt(d):
    data = d + bytes([0x79, 0])
    buf = bytes([0x0A, len(data)]) + data
    return bytes([0x11]) + pl(len(buf)) + buf


def name(n, v):
    return b"\x08" + n.encode() + v


def dev(n, body):
    b = n.encode() + body
    return bytes([0x5B, 0x82]) + pl(len(b)) + b


def method(n, args, body):
    b = n.encode() + bytes([args]) + body
    return bytes([0x14]) + pl(len(b)) + b


def iff(pred, body):
    b = pred + body
    return bytes([0xA0]) + pl(len(b)) + b


def write_aml_bin():
    uuid = bytes([0xF7, 0xF6, 0xDF, 0x3C, 0x67, 0x42, 0x55, 0x45, 0xAD, 0x05, 0xB3, 0x0A, 0x3D, 0x89, 0x38, 0xDE])
    touuid = bytes([0x11]) + pl(18) + bytes([0x0A, 0x10]) + uuid
    dsm1 = method("_DSM", 4, iff(b"\x93\x68" + touuid, iff(b"\x93\x6A\x00", b"\xA4\x11\x03\x0A\x01\x03") + iff(b"\x93\x6A\x01", b"\xA4\x0A\x20")))
    dsm2 = method("_DSM", 4, iff(b"\x93\x68" + touuid, b"\x08_T_0\x99\x6A\x00" + iff(b"\x93_T_0\x01", b"\xA4HIDA")))
    aml = dev("TPD0", name("_HID", b"\x0dSYNA1234\x00") + name("_CID", b"\x0dPNP0C50\x00") +
              name("SBFB", rt(i2c(0x2C, 400000, "\\_SB.PCI0.I2C1"))) + name("SBFG", rt(gpioint(0x35, "\\_SB.GPI0", 2))) + dsm1)
    aml += dev("TPD1", name("_HID", b"\x0dELAN0001\x00") + method("_CID", 0, b"\xA4\x0c\x41\xd0\x0c\x50") + name("HIDA", b"\x01") +
               name("SBF1", rt(i2c(0x15, 400000, "\\_SB.PCI0.I2C0"))) + name("SBF2", rt(i2c(0x2C, 400000, "\\_SB.PCI0.I2C0"))) + dsm2)
    aml += dev("ALS0", name("_HID", b"\x0dACPI0008\x00") + name("_CRS", rt(i2c(0x1E, 100000, "\\_SB.PCI0.I2C0"))))
    with open(RUN / "aml.bin", "wb") as out:
        out.write(aml)


def write_owner_aml():
    adr = name("_ADR", b"\x0C\x00\x00\x15\x00")
    root_hid = name("_HID", b"\x0DPNP0A08\0")
    def window(base, size=0x1000):
        return name("_CRS", rt(b"\x86\x09\x00\x01" + struct.pack("<II", base, size)))

    def region(base):
        return b"\x5b\x80PWR0\x00\x0c" + struct.pack("<I", base) + b"\x0a\x04"

    field = b"\x5b\x81" + pl(10) + b"PWR0\x03PSAT\x20"
    intel = name("_HID", b"\x0DINT3432\0")
    root = dev("PCI0", root_hid + dev("CTL0", adr + region(0xF1201000)) + dev("I2C1", b"") +
               dev("I2C3", intel + window(0xF1401000)) +
               dev("I2C5", name("_HID", b"\x0D80865AAC\0") + window(0xF1409000)) + b"\x06I2C1ALS1")
    other = dev("PCIX", root_hid + name("_BBN", b"\x0A\x04") + dev("I2C2", b"") + dev("CTLX", adr))
    mmio = b"\x86\x09\x00\x01" + struct.pack("<II", 0xF1301000, 0x2000)
    amd = dev("AMDC", name("_HID", b"\x0DAMDI0010\0") + name("_CRS", rt(mmio)))
    child = dev("MIX0", name("_HID", b"\x0DPNP0C50\0") + name("BUF0", rt(i2c(0x15, 400000, "\\_SB.PCI0.I2C1"))))
    child += dev("EXT0", name("_HID", b"\x0dELAN0001\0"))
    intel_acpi = dev("IAC0", intel + window(0xF1403000) + field) + \
                 dev("IAC1", intel + window(0xF1405000) + region(0xF14057fc) + field)
    dynamic = dev("AMDD", name("_HID", b"\x0DAMDI0010\0") +
                  name("MBUF", rt(mmio)) + method("_CRS", 0, b"\xA4MBUF"))
    for i, opcode in enumerate((b"\x8A", b"\x8B", b"\x8C", b"\x8D", b"\x8F", b"\x5B\x13")):
        width = b"\x20" if i == 5 else b""
        dynamic += dev("DYN%d" % i, intel + window(0xF1407000) +
                       method("_INI", 0, opcode + b"_CRS\x00" + width + b"PART"))
    body = b"\\_SB_" + root + other + amd + child + dynamic + intel_acpi
    (RUN / "owners.aml").write_bytes(b"\x10" + pl(len(body)) + body)
    (RUN / "duplicate.aml").write_bytes(dev("OTHR", dev("I2C1", b"")))
    for filename, speed in (("scope.aml", 400000), ("speed.aml", 9000)):
        body = b"\\\x2e_SB_MIX0" + name("BUF1", rt(i2c(0x15, speed, "\\_SB.PCI0.CTL0")))
        (RUN / filename).write_bytes(b"\x10" + pl(len(body)) + body)
    body = b"\\\x2e_SB_EXT0" + name("_CRS", rt(i2c(0x2C, 400000, "\\_SB.PCI0.NOTH"))) + \
           name("_CID", b"\x0dPNP0C50\0")
    (RUN / "scope-hid.aml").write_bytes(b"\x10" + pl(len(body)) + body)


def aml_package(opcode, body):
    for width in range(1, 5):
        size = width + len(body)
        if size < (64 if width == 1 else 1 << (4 + 8 * (width - 1))):
            if width == 1:
                length = bytes([size])
            else:
                head = (width - 1) * 64 + (size & 15)
                length = bytes([head]) + (size >> 4).to_bytes(width - 1, "little")
            return opcode + length + body
    raise ValueError("AML package does not fit")


def aml_device(name, body):
    return aml_package(b"\x5b\x82", name + body)


def aml_method(name, body, args=0):
    return aml_package(b"\x14", name + bytes([args]) + body)


def aml_eisa(text):
    first = ((ord(text[0]) - 64) << 10 | (ord(text[1]) - 64) << 5 |
             (ord(text[2]) - 64))
    return b"\x0c" + struct.pack(">HH", first, int(text[3:], 16))


def aml_i2c(path, address=0x2c):
    source = path + b"\0"
    data = b"\x01\x00\x01\x02\x00\x00\x01\x06\x00"
    data += struct.pack("<IH", 400000, address) + source
    return b"\x8e" + struct.pack("<H", len(data)) + data


def aml_buffer(*descriptors):
    data = b"".join(descriptors) + b"\x79\0"
    return aml_package(b"\x11", b"\x0b" + struct.pack("<H", len(data)) + data)


def aml_string(text):
    return b"\x0d" + text + b"\0"


def aml_if_else(yes, no):
    return aml_package(b"\xa0", b"\x01" + yes) + aml_package(b"\xa1", no)


def aml_path(segments):
    return b"\x5c\x2f" + bytes([len(segments)]) + b"".join(segments)


def ident_fixture():
    hid = b"\x08_HID"
    cid = b"\x08_CID"
    sta = b"\x08_STA"
    crs = b"\x08_CRS"
    i2c = aml_eisa("PNP0C50")
    kbd = aml_eisa("PNP0303")
    literal = hid + aml_string(b"ELAN0501") + cid + i2c
    route = aml_i2c(b"\x5cI2C0")
    qword = lambda high: b"\x0e" + struct.pack("<II", 0x12345678, high)
    ret = b"\xa4"

    def node(number, body):
        return aml_device(("N%03d" % number).encode("ascii"), body)

    controllers = aml_device(b"I2C0", b"") + aml_device(b"I2C1", b"")
    long = [b"ROOT"] + [b"ABCD"] * 24
    long_controller = long + [b"I2C2"]
    cases = [
        node(0, literal + crs + aml_buffer(route)),
        node(1, aml_method(b"_HID", ret + aml_string(b"ELAN0501")) + cid + i2c),
        node(2, aml_method(b"_HID", ret + i2c)),
        node(3, aml_method(b"_HID", aml_if_else(ret + aml_string(b"ELAN0501"),
                                                ret + aml_string(b"SYNA0001"))) +
             aml_method(b"_STA", aml_if_else(ret + b"\x00", ret + b"\x01")) + cid + i2c),
        node(4, aml_method(b"_HID", aml_if_else(ret + i2c, ret + b"\x00"))),
        node(5, hid + b"\x00" + cid + i2c + aml_method(b"HSET", ret + b"\x68", 1) +
             aml_method(b"_INI", b"\x70HSET\x01_HID")),
        node(6, aml_method(b"_HID", aml_if_else(ret + kbd, ret + b"\x00"))),
        node(7, hid + aml_string(b"LEN0001") + cid + kbd),
        node(8, hid + i2c + sta + b"\x00"),
        node(9, hid + i2c + cid + aml_package(b"\x12", b"\x05" +
             b"".join(aml_string(("TEST%04d" % j).encode("ascii")) for j in range(5)))),
        node(10, hid + i2c + sta + qword(0)),
        node(11, hid + i2c + sta + qword(1)),
        node(12, hid + i2c + aml_method(b"_STA", ret + qword(0))),
        node(13, hid + i2c + aml_method(b"_STA", ret + qword(1))),
        node(14, hid + i2c + aml_method(b"_CRS", aml_if_else(ret + aml_buffer(route),
                                                            ret + b"RBUF"))),
        node(15, literal + crs + aml_buffer(aml_i2c(b"\x5cMISS"))),
        node(16, literal + crs + aml_buffer(route, aml_i2c(b"\x5cI2C1", 0x31))),
        node(17, literal + crs + aml_buffer(aml_i2c(b"\x5cMISS"), route)),
        node(18, literal + crs + aml_buffer(aml_i2c(
             b"\x5c" + b".".join(long_controller)))),
        node(19, literal + crs + aml_buffer(route, route, *(
             aml_i2c(b"\x5cI2C0", 0x30 + j) for j in range(4)))),
        node(20, hid + aml_string(b"FIRST001") + hid + aml_string(b"LAST0001") + cid + i2c),
        node(21, hid + b"\x0c\0\0\0\0" + cid + i2c),
        node(22, hid + b"\x0a\x01" + hid + i2c),
        node(23, hid + b"\x0a\x01" + hid + i2c + aml_method(b"_INI", b"\x75_HID")),
        node(24, b""),
        aml_package(b"\x10", b"\x5cN024" + hid + i2c),
        node(25, literal + b"\x06_HIDALIA" + aml_method(b"_INI", b"\x72\x00\x01ALIA")),
        aml_device(aml_path(long_controller), b""),
    ]
    for depth in (12, 13, 25):
        cases.append(aml_device(aml_path([b"DEEP"] + [b"ABCD"] * (depth - 2) +
                                        [b"HID0"]), literal))
    for last in (b"HID1", b"HID2"):
        cases.append(aml_device(aml_path([b"DEEP"] + [b"ABCD"] * 24 + [last]), literal))
    (RUN / "ident.bin").write_bytes(controllers + b"".join(cases))
    deep = aml_device(aml_path([b"DEEP"] + [b"ABCD"] * 24 + [b"HID0"]), literal)
    join = (aml_device(b"BOX0", deep) + controllers +
            aml_device(b"TPA0", literal + crs + aml_buffer(
                aml_i2c(b"\x5cI2C0"), aml_i2c(b"\x5cI2C0", 0x31))) +
            aml_device(b"TPB0", hid + aml_string(b"SYNA0001") + cid + i2c +
                       crs + aml_buffer(aml_i2c(b"\x5cI2C1", 0x32))))
    (RUN / "ident-join.bin").write_bytes(join)
    dropped = (controllers + aml_device(b"BOX0", aml_device(aml_path(long_controller), b"")) +
               aml_device(b"TPA0", literal + crs + aml_buffer(
                   aml_i2c(b"\x5cI2C0"), aml_i2c(b"\x5cI2C1", 0x31))) +
               aml_device(b"TPB0", literal + crs + aml_buffer(
                   aml_i2c(b"MISS"), aml_i2c(b"\x5cI2C1", 0x32))) +
               aml_device(b"TPD0", literal + crs + aml_buffer(aml_i2c(
                   b"\x5c" + b".".join(long_controller)))) +
               aml_device(b"TPF0", literal + crs + aml_buffer(route, route, *(
                   aml_i2c(b"\x5cI2C0", 0x34 + j) for j in range(4)))))
    (RUN / "ident-drop.bin").write_bytes(dropped)
    # A table that declares the controller External and then opens its Scope.
    declared = aml_path([b"_SB_", b"I2C1"])
    (RUN / "ident-external.bin").write_bytes(
        b"\x15" + declared + b"\x06\x00" + aml_package(b"\x10", declared) +
        aml_device(b"_SB_", aml_device(b"I2C1", b"")) +
        node(0, literal + crs + aml_buffer(aml_i2c(b"\x5c_SB_.I2C1"))))
    repeated = aml_device(b"KEY0", hid + kbd)
    (RUN / "ident-region.bin").write_bytes(
        b"\x5b\x88REG0" + aml_string(b"DSDT") + aml_string(b"OEMID0") +
        aml_string(b"OEMTAB00") + repeated)
    (RUN / "ident-predicate.bin").write_bytes(
        node(0, literal + aml_package(b"\xa0", b"\x75_HID")) +
        node(1, literal + aml_package(b"\xa2", b"\x75_HID")))
    (RUN / "ident-size.bin").write_bytes(
        controllers + node(0, literal + b"\x08SIZE\x0a\x40" +
                           crs + aml_package(b"\x11", b"SIZE" + route + b"\x79\0")))
    nested = repeated
    for _ in range(256):
        nested = aml_device(b"BOX0", nested)
    (RUN / "ident-depth.bin").write_bytes(nested + repeated)
    (RUN / "ident-kind.bin").write_bytes(
        node(0, hid + aml_eisa("PNP0F13")) +
        node(1, hid + aml_string(b"ACPI0C50") + cid + aml_eisa("PNP0F13")) +
        node(2, hid + kbd + cid + aml_string(b"PNP0F13")) +
        node(3, hid + aml_string(b"PNP0F20")))
    def controls(body, depth):
        for _ in range(depth):
            body = aml_package(b"\xa0", b"\x01" + body)
        return body

    alias = lambda source, target: b"\x06" + source + target
    (RUN / "ident-operands.bin").write_bytes(
        controllers + alias(b"I2C0", b"ALS1") + alias(b"ALS1", b"ALS2") +
        alias(b"ALS2", b"ALS3") + alias(b"ALS3", b"ALS4") +
        alias(b"CYC1", b"CYC0") + alias(b"CYC0", b"CYC1") +
        node(0, literal + sta + b"\x01\x5b\x80REG0\x00\x75_STA\x01") +
        node(1, literal + b"\x08BUF0" + aml_package(b"\x11", b"\x75_HID")) +
        node(2, literal + sta + b"\x01" + aml_method(b"_INI", controls(b"\x75_STA", 46))) +
        node(3, literal + aml_method(b"_CRS", controls(ret + aml_buffer(route), 46))) +
        node(4, literal + crs + aml_buffer(aml_i2c(b"\x5cALS4"))) +
        node(5, literal + crs + aml_buffer(aml_i2c(b"\x5cCYC0"))) +
        node(6, literal + sta + b"\x01" +
             aml_package(b"\x5b\x87", b"REG0BNK0\x75_STA\x00")) +
        node(7, literal + sta + b"\x01" +
             aml_package(b"\x5b\x81", b"REG0\x00\x02" + aml_package(b"\x11", b"\x75_STA"))) +
        node(8, literal + sta + b"\x01\x8c\x75_STA\x00FLD0") +
        node(9, literal + sta + b"\x01\x5b\x88REG0\x75_STA" +
             aml_string(b"OEMID0") + aml_string(b"OEMTAB00")))
    (RUN / "ident-cut.bin").write_bytes(
        node(0, literal) +
        aml_package(b"\x10", b"\x5cN000" + controls(b"\x75_HID" + sta + b"\x01", 48)) +
        node(1, literal + aml_method(b"_CRS", controls(ret + aml_buffer(route), 47))) +
        node(2, literal + crs + aml_buffer(route)) +
        controls(aml_device(b"I2C0", b""), 48))
    match = b"\x89" + aml_package(b"\x12", b"\x01\x01") + b"\x01\x01\x00\x00\x00"
    deep_predicate = aml_package(b"\xa0", b"\x92" * 16 + b"\x75_STA")
    long_alias = [b"_STA"] + [("A%03d" % j).encode("ascii") for j in range(49)]
    (RUN / "ident-aliases.bin").write_bytes(
        controllers +
        node(0, literal + sta + b"\x01" +
             aml_method(b"_INI", b"\x70" + match + b"\x60\x75_STA")) +
        node(1, literal + sta + b"\x01" +
             aml_method(b"_CRS", deep_predicate + ret + aml_buffer(route))) +
        node(2, literal + sta + b"\x01" +
             b"".join(alias(a, b) for a, b in zip(
                 (b"_STA", b"ALS1", b"ALS2", b"ALS3", b"ALS4"),
                 (b"ALS1", b"ALS2", b"ALS3", b"ALS4", b"ALS5"))) +
             aml_method(b"_INI", b"\x75ALS5")) +
        node(3, literal + sta + b"\x01" + alias(b"CYC1", b"CYC0") +
             alias(b"CYC0", b"CYC1") + aml_method(b"_INI", b"\x75CYC0")) +
        node(4, b"\x08BUF0" + aml_buffer(b"\x5b\x82") + hid + kbd) +
        node(5, aml_device(b"CHLD", hid + kbd)) +
        node(6, literal + sta + b"\x01" + aml_method(b"_INI", b"\x02\x75_STA")) +
        node(7, literal + aml_method(b"_CRS", b"\xcc\x70" + match + b"\x60" +
                                     ret + aml_buffer(route))) +
        node(8, b"") + aml_package(b"\x10", b"\x5cN008\x08BUF0" +
                                   aml_buffer(b"\x5b\x82") + hid + kbd) +
        node(9, b"\x08BUF0" + aml_buffer(b"\x5b\x82" + hid + aml_string(b"FAKE0001")) +
             hid + kbd) +
        node(10, literal + sta + b"\x01" +
             b"".join(alias(a, b) for a, b in zip(long_alias, long_alias[1:])) +
             aml_method(b"_INI", b"\x75" + long_alias[-1])))
    connect = b"\x02" + aml_package(b"\x11", b"\x92" * 16 + b"\x01")
    (RUN / "ident-field-cut.bin").write_bytes(
        aml_device(b"BOX0", aml_package(b"\x5b\x81", b"REG0\x00" + connect)) + repeated)
    (RUN / "ident-scope-external.bin").write_bytes(
        aml_device(b"ROOT", aml_device(b"BOX0", aml_package(
            b"\x10", b"TARG" + sta + b"\x01" +
            aml_method(b"_INI", b"\x5cCALL\x75_STA"))) + aml_device(b"TARG", hid + kbd)) +
        b"\x15CALL\x08\x01")
    declared = lambda j: aml_method(("%c%03X" % (77 + j // 4096, j % 4096)).encode("ascii"), b"", 1)
    (RUN / "ident-index-full.bin").write_bytes(
        b"".join(declared(j) for j in range(16385)) +
        node(0, literal + sta + b"\x01" + aml_method(b"_INI", b"Q000\x75_STA")) +
        b"\xa3" * 262144)
    def stress(calls):
        # Calls and Alias-redirected writes 46 levels below the root, in a
        # HID over I2C node whose Methods are walked more than once.
        body = node(0, literal + sta + b"\x01" + aml_method(b"_INI", b"CALL\x75MISS" * calls))
        for i in range(44, -1, -1):
            body = aml_device(b"D%03d" % i, body)
        return aml_method(b"CALL", b"", 1) + alias(b"MISS", b"ALIA") + body
    (RUN / "ident-work-bound.bin").write_bytes(stress(2000))
    # The same pattern over at least 256 KB of AML for the timing case.
    (RUN / "ident-work-bound-large.bin").write_bytes(stress(29200))
    # 66,000 references to a root Method from 45 nested Devices.
    body = aml_method(b"M000", b"XXXX" * 66000)
    for i in range(44, -1, -1):
        body = aml_device(b"D%03d" % i, body)
    deep = aml_method(b"XXXX", b"") + body
    # 3,000 chained Aliases, routes through the whole chain and writes
    # through its links.
    chain = aml_device(b"I2C0", b"") + alias(b"I2C0", b"A000")
    chain += b"".join(alias(b"A%03X" % j, b"A%03X" % (j + 1)) for j in range(3000))
    writes = b"".join(b"\x70\x0a\x01" + b"A%03X" % (j % 3000) for j in range(2000))
    chain += b"".join(aml_device(b"T%03d" % d, hid + aml_string(b"PNP0C50") +
                                 crs + aml_buffer(aml_i2c(b"A%03X" % 3000)) +
                                 aml_method(b"_INI", writes)) for d in range(8))
    chain += b"\xa3" * max(0, 262144 - len(chain))
    for filename, table in (("ident-deep-refs.bin", deep), ("ident-alias-chain.bin", chain)):
        (RUN / filename).write_bytes(struct.pack("<I", len(table)) + table)
    (RUN / "ident-32.bin").write_bytes(repeated * 32)
    (RUN / "ident-33.bin").write_bytes(repeated * 33)
    (RUN / "ident-many.bin").write_bytes(repeated * 65537)
    realistic_tables()


def realistic_tables():
    """Write a laptop-shaped table set of at least 256 KB: PCI-like Devices
    with Methods, OperationRegions and Fields, SSDT-style Scopes that
    reopen them, Aliases, and HID over I2C nodes with _CRS routes and
    named Stores, one table per length-prefixed record."""
    def name(seg, value):
        return b"\x08" + seg + value

    def word(value):
        return b"\x0b" + struct.pack("<H", value)

    def dword(value):
        return b"\x0c" + struct.pack("<I", value)

    def store(value, target):
        return b"\x70" + value + target

    def if_equal(left, right, body):
        return aml_package(b"\xa0", b"\x93" + left + right + body)

    uuid = aml_package(b"\x11", b"\x0a\x10" + bytes(range(16)))
    tables = []
    for t in range(6):
        pc = b"PC%02d" % t
        sb = b"\\_SB_"
        children = b""
        reopen = b""
        for d in range(150):
            dev = b"D%03d" % d
            fields = b"".join(b"F%03d" % (d * 4 + f) + bytes([8]) for f in range(4))
            dsm = if_equal(b"\x68", uuid, b"".join(
                if_equal(b"\x6a", bytes([0x0a, k]),
                         store(b"F%03d" % (d * 4 + k % 4), b"\x60") + b"\xa4\x60")
                for k in range(1, 9)) + b"\xa4" + aml_package(b"\x11", b"\x0a\x01\x01\xff"))
            body = (name(b"_ADR", dword((d << 16) | 7)) +
                    b"\x5b\x80REG0\x02\x00" + word(0x100) +
                    aml_package(b"\x5b\x81", b"REG0\x01" + fields) +
                    aml_method(b"_STA", b"\xa4\x0a\x0f") +
                    aml_method(b"_PS0", store(b"\x00", b"F%03d" % (d * 4)) +
                               store(b"\x01", b"F%03d" % (d * 4 + 1))) +
                    aml_method(b"_PS3", store(b"\x01", b"F%03d" % (d * 4)) +
                               store(b"\x00", b"F%03d" % (d * 4 + 1))) +
                    aml_method(b"_DSM", dsm, 4))
            children += aml_device(dev, body)
            reopen += aml_package(b"\x10", aml_path([b"_SB_", pc, dev]) +
                                  aml_method(b"_PRW", b"\xa4" + aml_package(
                                      b"\x12", b"\x02\x0a\x0d\x0a\x03")))
        controller = aml_device(b"I2C0", name(b"_HID", aml_string(b"INT33C3")) +
                                aml_method(b"_STA", b"\xa4\x0a\x0f"))
        nodes = b""
        for n in range(2):
            path = b"\\_SB_._" + pc[2:] + b"I" if n else b"\\_SB_." + pc + b".I2C0"
            variables = b"".join(name(b"V%03d" % j, b"\x0a\x01") for j in range(8))
            writes = b"".join(store(b"\x0a\x02", b"V%03d" % (j % 8)) for j in range(10))
            if n:
                writes += store(b"\x0a\x0f", b"XSTA")
            nodes += aml_device(b"TPD%d" % n,
                                name(b"_HID", aml_string(b"ELAN0001")) +
                                name(b"_CID", aml_eisa("PNP0C50")) +
                                name(b"_CRS", aml_buffer(aml_i2c(path, 0x15 + n))) +
                                variables + aml_method(b"_INI", writes) +
                                (name(b"_STA", b"\x0a\x0f") if n else
                                 aml_method(b"_STA", b"\xa4\x0a\x0f")))
        aliases = (b"\x06" + aml_path([b"_SB_", pc, b"I2C0"]) + b"\\\x2e_SB__" + pc[2:] + b"I" +
                   b"\x06" + aml_path([b"_SB_", pc, b"TPD1", b"_STA"]) +
                   aml_path([b"_SB_", pc, b"TPD1", b"XSTA"]))
        dsdt = aml_package(b"\x10", sb + aml_device(pc, name(b"_HID", aml_eisa("PNP0A08")) +
                                                     children + controller + nodes) + aliases)
        tables += [dsdt, reopen]
    # One more table with an Alias and eight HID over I2C nodes whose
    # _INI Methods Store to ten named objects each.
    probe = b""
    for d in range(8):
        variables = b"".join(name(b"V%03d" % j, b"\x0a\x01") for j in range(16))
        writes = b"".join(store(b"\x0a\x02", b"V%03d" % (j % 16)) for j in range(10))
        probe += aml_device(b"T%03d" % d,
                            name(b"_HID", aml_string(b"ELAN0001")) +
                            name(b"_CID", aml_string(b"PNP0C50")) + variables +
                            name(b"_CRS", aml_buffer(aml_i2c(b"I2C0", 0x20))) +
                            aml_method(b"_INI", writes) + aml_method(b"_STA", b"\xa4\x0a\x0f"))
    probe = aml_package(b"\x10", b"\\_SB_" + aml_device(b"I2C0", b"") +
                        b"\x06I2C0ALI0" + probe)
    # A dense set: Methods 9 Devices below the root Store root Field names,
    # resolved upward through every level, about 2,000 Methods in all.
    gnames = [b"G%03X" % j for j in range(256)]
    dense = [b"\x5b\x80GNVS\x00\x0c\x00\x00\xf0\x7f\x0b\x00\x01" +
             aml_package(b"\x5b\x81", b"GNVS\x00" + b"".join(g + b"\x08" for g in gnames)) +
             b"".join(aml_method(b"R%03X" % j, b"\xa4\x00") for j in range(256))]
    m = 0
    for t in range(12):
        methods = b""
        while len(methods) < 23000:
            methods += aml_method(b"M%03X" % (m % 4096), b"".join(
                b"\x70" + gnames[(m * 7 + k) % 256] + b"\x60" for k in range(10)))
            m += 1
        inner = aml_device(b"SUB2", methods)
        for segment in (b"SUB1", b"SUB3", b"SUB4", b"SUB5", b"SUB6", b"EC0_", b"LPCB", b"P%03d" % t):
            inner = aml_device(segment, inner)
        dense.append(aml_package(b"\x10", b"\\_SB_" + inner))
    with (RUN / "ident-dense.bin").open("wb") as out:
        for table in dense:
            out.write(struct.pack("<I", len(table)))
            out.write(table)
    for filename, extra in (("ident-realistic.bin", []), ("ident-alias-stores.bin", [probe])):
        with (RUN / filename).open("wb") as out:
            for table in tables + extra:
                out.write(struct.pack("<I", len(table)))
                out.write(table)


def write_i2c_files():
    RUN.mkdir(parents=True, exist_ok=True)
    with open(RUN / "rd.bin", "wb") as out:
        out.write(PTP_RD)
    write_rep_bin()


def write_data_files():
    write_i2c_files()
    write_aml_bin()
    ident_fixture()
    write_owner_aml()


def i2c_test(env):
    src = stage.ROOT / "src"
    i2c = src / "core" / "i2chid" / "dos9x"
    touch = src / "core" / "touch"
    hid = src / "core" / "hid"
    staged = stage.stage()
    # The staged tree supplies the platform's i2cif.h and i2cif_stub.h; the
    # harness defines its own bus types and operations (tp.h guards).
    includes = [RUN, i2c, hid, src / "include", src / "core" / "engine" / "dos9x", src / "dos" / "core", touch / "host",
                staged / "tests" / "host" / "tp", staged / "core",
                src / "core/calib", src / "core/store"]
    sources = [i2c / "test" / "i2ctest.c", hid / "hidwalk.c", hid / "hidkeyboard.c",
               touch / "host" / "touchhost.c"] + [
        touch / "core" / (name + ".c") for name in ("twhid", "twgest", "twcfg")
    ] + [src / name for name in ("core/calib/calib.c", "core/store/inifmt.c", "core/store/rdchcrc.c")]
    exe = RUN / "i2ctest.exe"
    build = subprocess.run([str(WCL386), "-bt=nt", "-DWIN9X", "-fe=" + str(exe)] +
                           ["-I" + str(path) for path in includes] + [str(path) for path in sources],
                           cwd=RUN, env=env)
    if build.returncode:
        return build.returncode
    return subprocess.run([str(exe)], cwd=RUN, env=env).returncode


# Each variant changes one ALPS rule in the staged source. A build failure
# or crash does not count as a test catching the change.
ALPS_MUTANTS = [
    ("alps.c", "D800 signature", "0x6303C8, 2,", "0x6303C9, 2,"),
    ("alps.c", "D600 mask", "0x220214, 2, 0xFF, 0xFF", "0x220214, 2, 0xFF, 0xF8"),
    ("alps.c", "plain v2 signature", "0x73020A, 2,", "0x73030A, 2,"),
    ("alps.c", "v1 exclusion", "0x33020A, 1,", "0x33020A, 2,"),
    ("alps.c", "v6 exclusion", "0x730014, 6,", "0x730014, 2,"),
    ("alps.c", "E6 mask", "(e6[0] & 0xF8)", "(e6[0] & 0xF0)"),
    ("alps.c", "E6 middle byte", "|| e6[1] != 0 ||", "||"),
    ("alps.c", "E6 rates", "e6[2] != 100", "e6[2] != 20"),
    ("alps.c", "report repetitions",
     "Ps2Cmd(Io, Rep) && Ps2Cmd(Io, Rep) && Ps2Cmd(Io, Rep)", "Ps2Cmd(Io, Rep) && Ps2Cmd(Io, Rep) && (Init || Ps2Cmd(Io, Rep))"),
    ("alps.c", "EC report", "Ps2Cmd(Io, 0xEC) && Ps2ReadStatus(P, Io, ec)", "Ps2Cmd(Io, 0xEB) && Ps2ReadStatus(P, Io, ec)"),
    ("alps.c", "pass-through on", "AlpsV2Pass(Io, 0xE7)", "AlpsV2Pass(Io, 0xE6)"),
    ("alps.c", "pass-through off", "AlpsV2Pass(Io, 0xE6)", "AlpsV2Pass(Io, 0xE7)"),
    ("alps.c", "pass-through drain",
     "i < 3; i++) {\n        elapsed = Ps2ProbeTimeMs()", "i < 2; i++) {\n        elapsed = Ps2ProbeTimeMs()"),
    ("alps.c", "pass-through deadline", "Io->Read(Io->Ctx, 100 - elapsed)", "Io->Read(Io->Ctx, 100)"),
    ("alps.c", "tap status", "!Ps2AlpsRpt(P, Io, 0, 0xF5, status)", "!Ps2AlpsRpt(P, Io, 0, 0xF6, status)"),
    ("alps.c", "tap off command", "!Ps2Arg(Io, 0xE8, 0x00) ||", "!Ps2Arg(Io, 0xF3, 0x00) ||"),
    ("alps.c", "tap off argument", "!Ps2Arg(Io, 0xE8, 0x00) ||", "!Ps2Arg(Io, 0xE8, 0x01) ||"),
    ("alps.c", "magic knock count",
     "i < 4; i++) {\n        if (!Ps2Cmd(Io, 0xF5))", "i < 3; i++) {\n        if (!Ps2Cmd(Io, 0xF5))"),
    ("alps.c", "magic knock enable", "!Ps2Cmd(Io, 0xF4) || !Ps2Cmd(Io, 0xF0)", "!Ps2Cmd(Io, 0xF5) || !Ps2Cmd(Io, 0xF0)"),
    ("alps.c", "remote mode", "!Ps2Cmd(Io, 0xF4) || !Ps2Cmd(Io, 0xF0)", "!Ps2Cmd(Io, 0xF4) || !Ps2Cmd(Io, 0xEA)"),
    ("alps.c", "stream mode", "Ps2Cmd(Io, 0xEA) && Ps2Cmd(Io, 0xF5)", "Ps2Cmd(Io, 0xF0) && Ps2Cmd(Io, 0xF5)"),
    ("alps.c", "reporting off", "Ps2Cmd(Io, 0xEA) && Ps2Cmd(Io, 0xF5)", "Ps2Cmd(Io, 0xEA) && Ps2Cmd(Io, 0xF4)"),
    ("alps.c", "init missing ACK", "Ps2Cmd(Io, 0xEA) && Ps2Cmd(Io, 0xF5)", "Ps2Cmd(Io, 0xEA) && (Ps2Cmd(Io, 0xF5), TRUE)"),
    ("alps.c", "absolute x", "p[1] | ((p[2] & 0x78) << 4)", "p[1] | ((p[2] & 0x78) << 3)"),
    ("alps.c", "absolute y", "p[4] | ((p[3] & 0x70) << 3)", "p[4] | ((p[3] & 0x70) << 4)"),
    ("alps.c", "ALPS y inverted", "t.Id = 0; t.X = x; t.Y = y;", "t.Id = 0; t.X = x; t.Y = P->MaxY - y;"),
    ("ps2tp.c", "edge scroll sign", "wheel -= edge_cfg.scroll != 2 ?",
     "wheel += edge_cfg.scroll != 2 ?"),
    ("alps.c", "pressure byte", "int z = p[5];", "int z = p[4];"),
    ("alps.c", "button bits", "(p[3] & 7), extra = 0", "(p[3] & 3), extra = 0"),
    ("alps.c", "FW_BK_1 back", "if (p[0] & 0x10) extra |= 8;", "if (p[0] & 0x20) extra |= 8;"),
    ("alps.c", "FW_BK_2 forward",
     "if (p[2] & 4) extra |= 16;\n            buttons &= ~4;", "if (p[2] & 2) extra |= 16;\n            buttons &= ~4;"),
    ("alps.c", "FW_BK_2 middle",
     "buttons |= 4;                              /* both navigation", "buttons |= 1;                              /* both navigation"),
    ("alps.c", "wheel direction",
     "((p[2] << 1) & 8) - ((p[0] >> 4) & 7)", "((p[2] << 1) & 8) + ((p[0] >> 4) & 7)"),
    ("alps.c", "four-button middle",
     "/* Ignore the four directional keys", "if (P->AFlags & ALPS_FOUR_BUTTONS) buttons &= ~4;\n    /* Ignore the four directional keys"),
    ("alps.c", "touch down", "if (z > 30) P->Touching = TRUE;", "if (z >= 30) P->Touching = TRUE;"),
    ("alps.c", "touch up", "if (z < 25) P->Touching = FALSE;", "if (z <= 25) P->Touching = FALSE;"),
    ("alps.c", "stick pressure", "P->Stick && z == 127", "P->Stick && z == 126"),
    ("alps.c", "stick X limit", "x > 383 ? x - 768 : x", "x >= 383 ? x - 768 : x"),
    ("alps.c", "stick Y limit", "y > 255 ? y - 512 : y", "y >= 255 ? y - 512 : y"),
    ("alps.c", "stick Y sign", "-(y > 255 ? y - 512 : y)", "(y > 255 ? y - 512 : y)"),
    ("ps2tp.c", "middle went down in a pad frame guard at the top of stick_out()",
     "if (pad_state.Proto == T_ALPS && pad_state.Ver == 2 && (ptp_physical_buttons(pad) & 4)) {", "if (0) {"),
    ("ps2tp.c", "pad frame can end the stick press", "else stick_out(0, 0, btn);", "else (void)0;"),
    ("ps2tp.c", "external mouse", "if (buttons) stickbtn = b[0] & 7;", "if (0) stickbtn = b[0] & 7;"),
    ("ps2tp.c", "guest given up enabled", "return !(guest->Start & TP_START_LOST);", "return 1;"),
    ("ps2tp.c", "register commands behind ALPS v2",
     "            TpDescribe(&guest, pad_state.Info, sizeof(pad_state.Info));\n        deselected",
     "            TpDescribe(&guest, pad_state.Info, sizeof(pad_state.Info)), ps2_guest_start(&wire, &guest);\n        deselected"),
    ("ps2pad.c", "inter-byte gap reset", "now - P->LastByteMs > 40) {\n        P->MultiPacket = 0;", "now - P->LastByteMs > 400) {\n        P->MultiPacket = 0;"),
    ("alps.c", "Tecra interleave flag",
     "0x520114, 2, 0xFF, 0xFF, ALPS_PASS | ALPS_DUALPOINT | ALPS_PS2_INTERLEAVED", "0x520114, 2, 0xFF, 0xFF, ALPS_PASS | ALPS_DUALPOINT"),
    ("ps2pad.c", "bare sync guard", "(P->Ver != 2 || P->AlpsSync) && (P->Pkt[0] & 0xC8)", "(P->Pkt[0] & 0xC8)"),
    ("ps2pad.c", "first-byte mask", "(B & P->Mask0) == P->Byte0", "(B & 0xF8) == P->Byte0"),
    ("ps2pad.c", "interleave marker", "(P->Pkt[3] & 0x0F) == 0x0F", "(P->Pkt[3] & 0x0F) == 0x0E"),
    ("ps2pad.c", "interleave seventh byte", "if (Next & 0x80)", "if (Next & 0x40)"),
    ("ps2pad.c", "seventh-byte header", "if (AlpsFirst(P, Next))", "if (Next & 0x80)"),
    ("ps2pad.c", "interleave suppressed buttons",
     "AlpsRelative(P, p + 3, FALSE)", "AlpsRelative(P, p + 3, TRUE)"),
    ("ps2pad.c", "interleave continuation", "Next & 0xF7", "Next & 0xFF"),
    ("ps2pad.c", "idle deadline", "ALPS_FLUSH_MS   20", "ALPS_FLUSH_MS   19"),
    ("ps2pad.c", "interleaved tail validation", "(p[3] | p[4] | p[5]) & 0x80", "(p[3] | p[5]) & 0x80"),
]


PTP_MUTANTS = [
    ("ptp.c", "two-finger scroll sign", "dz = -(int)(p->sy / uy16);", "dz = (int)(p->sy / uy16);"),
]


SMB_MUTANTS = [
    ("RMI4 Y counted upwards", "c[n].y = y > rmax_y ? 0 : rmax_y - y;", "c[n].y = y;"),
    ("RMI4 Y out of range", "c[n].y = y > rmax_y ? 0 : rmax_y - y;", "c[n].y = rmax_y - y;"),
    ("RMI4 wired trackpoint buttons", "if (!(b[0] & (1 << i))) r |= 8 << k;", "if (!(b[0] & (1 << i))) r |= 0;"),
    ("RMI4 write entry without its count", "e[2] = (u8)cnt;", "e[2] = (u8)(wr ? 0 : cnt);"),
    ("RMI4 write entry reused for another length", "map[i].wr == (u8)wr && map[i].cnt == (u8)cnt) return i;",
     "map[i].wr == (u8)wr && (wr || map[i].cnt == (u8)cnt)) return i;"),
    ("RMI4 single F3A button left as its GPIO", "if (r && btn_one) r = 1;", ""),
    ("RMI4 version read without its wait", "plat_udelay(30000);", ""),
    ("SMBus semaphore taken by the clock alone", "if (inuse_seen < 50 || plat_ms() - inuse_since < 1000) {",
     "if (plat_ms() - inuse_since < 1000) {"),
    ("SMBus pad never told it has buttons", "ptp_set_buttons(pad, !(ps2tp_clickpad() || (k == T_SYN && btn_one)));", ""),
    ("click lost with its list", "if (!pad || (btn_len && !rmi_click_wanted())) click_high = 0;", "click_high = 0;"),
    ("click list not read again", "        if (!click_unread) click_unread = 20;", "        if (!click_unread) return;"),
    ("click list forgotten by a set-up without its query", "                    click_unread = clicku0;\n", ""),
    ("button without an interrupt held for ever", "    if (rmi_btn && !button_irq) rmi_resample = 1;       /* nothing tells of its release */\n", ""),
    ("F12 entry without its map taken", "        if (off >= ss) break;\n        map_off = 0;", "        map_off = 0;"),
    ("F12 entry with an open map taken", "        if (st[off - 1] & 0x80) break;\n", ""),
    ("F12 data too small for a finger", " || d.size[i] < 8) return -1;", ") return -1;"),
    ("F12 fingers past the data", " || nfingers * 8 > d.size[i])) nfingers--;", ")) nfingers--;"),
    ("SMBus one button not taken for a clickpad", "ps2tp_clickpad() || (k == T_SYN && btn_one)", "ps2tp_clickpad()"),
]


# the failed assertions each altered copy must show, in the order of SMB_MUTANTS
SMB_EXPECT = [
    ("F11: raw Y 0 delivered", "F12: raw Y 0 delivered"),
    ("F11: raw Y 2625 delivered", "F12: raw Y 2625 delivered"),
    ("F30 pass 0: GPIO 3 down", "F3A pass 0: GPIO 3 down"),
    ("write: start",),
    ("entries ",),
    ("one button: the pad button",),
    ("version read ",),
    ("semaphore: taken over at the second look",),
    ("clickpad 0: left pressed", "clickpad 0: ELAN"),
    ("click list 4: down",),
    ("click list 0: down",),
    ("click list and query: down",),
    ("no interrupt: up",),
    ("F12 descriptor 0:",),
    ("F12 descriptor 1:",),
    ("F12 descriptor 2:",),
    ("F12 descriptor 4:",),
    ("one button: the engine takes it for a clickpad",),
]


def check_smb_mutants(src, env):
    """Each altered copy of smbtp.c must build and fail smbtest at its own assertions."""
    work = RUN / "smb-mutants"
    core = work / "core"
    tests = work / "tests" / "host" / "tp"
    shutil.copytree(src / "core", core, dirs_exist_ok=True)
    tests.mkdir(parents=True, exist_ok=True)
    for name in ("smbtest.c", "tp.h"):
        shutil.copyfile(src / "tests" / "host" / "tp" / name, tests / name)
    original = (core / "smbtp.c").read_text(encoding="ascii")
    good = True
    for (name, old, new), want in zip(SMB_MUTANTS, SMB_EXPECT):
        if original.count(old) != 1:
            print("smb mutant %s: FAILED (the line is not there once)" % name)
            good = False
            continue
        (core / "smbtp.c").write_text(original.replace(old, new), encoding="ascii")
        exe = work / "smbmutant.exe"
        built = subprocess.run([str(WCL386), "-bt=nt", "-q", str(tests / "smbtest.c"), "-I" + str(core),
                                "-I" + str(stage.ROOT / "src/vxd"), "-fe=" + str(exe)], cwd=str(work), env=env)
        rejected = False
        if built.returncode == 0:
            ran = subprocess.run([str(exe)], cwd=str(work), env=env, capture_output=True, text=True)
            failed = [line for line in ran.stdout.splitlines() if line.startswith("FAIL ")]
            rejected = ran.returncode == 1 and all(any(w in line for line in failed) for w in want)
        print("smb mutant %s: %s" % (name, "rejected" if rejected else "FAILED"))
        good = good and rejected
    (core / "smbtp.c").write_text(original, encoding="ascii")
    return good


def ps2_build_args(core):
    return ["-DPS2_DOS9X", "-DPS2_DOS9X_TEST", "-DWH_PS2_HOST_SEND_ONCE",
            "-I" + str(core), "-I" + str(stage.ROOT / "src/include"),
            *[str(core / name) for name in stage.PS2_SOURCES]]


def check_mutants(src, env, suite, mutants):
    work = RUN / (suite.lower() + "-mutants")
    core = work / "core"
    tests = work / "tests" / "host" / "tp"
    core.mkdir(parents=True, exist_ok=True)
    tests.mkdir(parents=True, exist_ok=True)
    for name in (
        "ptp.c", "ps2tp.c", "usb.h", "hidtrace.h", "ptpcfg.h", "ptpgain.h", "plat_smb_bus.h", "plat_types.h",
        *stage.PS2_HEADERS, *stage.PS2_SOURCES,
    ):
        (core / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src / "core" / name, core / name)
    for name in ("ps2test.c", "ps2model.h", "tp.h"):
        shutil.copyfile(src / "tests" / "host" / "tp" / name, tests / name)
    sources = {module: (core / module).read_text(encoding="ascii")
               for module in {row[0] for row in mutants}}
    exe = work / "ps2test.exe"
    caught = 0
    for module, name, old, new in mutants:
        source = sources[module]
        if source.count(old) != 1:
            print("%s mutant anchor missing or ambiguous: %s" % (suite, name))
            continue
        (core / module).write_text(source.replace(old, new, 1), encoding="ascii")
        build = subprocess.run([str(WCL386), "-q", "-bt=nt", str(tests / "ps2test.c"), *ps2_build_args(core)],
                               cwd=work, env=env, capture_output=True, text=True)
        (core / module).write_text(source, encoding="ascii")
        if build.returncode != 0:
            print("%s mutant failed to build: %s\n%s%s" % (suite, name, build.stdout, build.stderr))
            continue
        run = subprocess.run([str(exe), "0", "alps"], cwd=work, env=env,
                             capture_output=True, text=True)
        if run.returncode == 1 and any(line.startswith("FAIL ") for line in run.stdout.splitlines()):
            caught += 1
        else:
            print("%s mutant escaped: %s (exit %d)" % (suite, name, run.returncode))
    print("%s mutants: %d/%d caught" % (suite, caught, len(mutants)))
    return caught == len(mutants)


def main():
    if "--identity-fixtures" in sys.argv[1:]:
        RUN.mkdir(parents=True, exist_ok=True)
        ident_fixture()
        return 0
    if not WCL386.is_file():
        print("Required build kit not found.", file=sys.stderr)
        return 1
    env = watcom_env()
    if "--i2c" in sys.argv[1:]:
        write_i2c_files()
        return i2c_test(env)
    src = stage.stage()
    write_data_files()
    failed = 0
    for t in OWNERSHIP_TESTS if "--owners" in sys.argv[1:] else TESTS:
        if t == "i2ctest":
            failed += i2c_test(env) != 0
            continue
        source_test = "i2cif_test" if t == "i2cif_aml" else t
        c = src / "tests" / "host" / "tp" / (source_test + ".c")
        exe = RUN / (t + ".exe")
        extra = ps2_build_args(src / "core") if t == "ps2test" else []
        if t in ("acpitest", "acpiidtest", "resolvetest", "i2cif_test", "i2cif_aml", "ownertest", "smbtest"):
            extra += ["-I" + str(src / "core")]
        if t in ("acpitest", "resolvetest", "i2cif_test", "i2cif_aml"):
            extra += [str(src / "core" / "i2c_result.c")]
        if t in ("i2cif_test", "i2cif_aml"):
            extra += [str(src / "core" / "plat_i2c_validate.c")]
        if t == "acpiidtest":
            extra += ["-ox"]
        if t == "i2cif_aml":
            extra += ["-dI2CIF_TEST_AML", "-fe=" + str(exe)]
        if t == "ownertest":
            hid = stage.ROOT / "src/core/hid"
            extra += ["-I" + str(hid), "-I" + str(stage.ROOT / "src/include"),
                     str(hid / "hidwalk.c")]
        if t == "smbtest":
            extra += ["-I" + str(stage.ROOT / "src/vxd")]
        r = subprocess.run([str(WCL386), "-bt=nt", str(c), *extra], cwd=str(RUN), env=env)
        if r.returncode != 0:
            print("BUILD FAILED: %s (exit %d)" % (t, r.returncode))
            failed += 1
            continue
        r = subprocess.run([str(exe)], cwd=str(RUN), env=env)
        if r.returncode == 0:
            print("%s: ok" % t)
            if t == "ps2test":
                failed += not check_mutants(src, env, "ALPS", ALPS_MUTANTS)
                failed += not check_mutants(src, env, "PTP", PTP_MUTANTS)
            if t == "smbtest":
                failed += not check_smb_mutants(src, env)
        else:
            print("%s: FAILED (exit %d)" % (t, r.returncode))
            failed += 1
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
