# Check the C and NASM definitions of the 9x capability marker.
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory


ASM_EQUATE = r"^[ \t]*%s[ \t]+equ[ \t]+([0-9A-Fa-f]+)[hH][ \t]*(?:;.*)?$"
C_DEFINE = r"^[ \t]*#[ \t]*define[ \t]+%s[ \t]+0[xX]([0-9A-Fa-f]+)[uUlL]*[ \t]*(?:/\*.*\*/)?$"
# Platform record 0006, sections 4.1 and 7.1.
EXPECTED_CAPS = {
    "PLAT_CAP_VALID": 0x80000000,
    "PLAT_CAP_INPUT": 0x01,
    "PLAT_CAP_BUS": 0x02,
    "PLAT_CAP_RING": 0x04,
    "PLAT_CAP_EXT": 0x08,
    "PLAT_CAP_INTREE_I2C": 0x10,
    "PLAT_CAP_I2C_SUFFIX": 0x20,
    "PLAT_CAP_ACPI_IDS": 0x40,
    "PLAT_CAPS_VXD_PREFIX": 0x80000012,
    "PLAT_CAPS_386_PREFIX": 0x80000002,
    "PLAT_CAPS_DOS_PREFIX": 0x8000000E,
}
EXPECTED_SHARED = {
    "WIN_VERSION": 0x0122,
    "WIN_386_VERSION": 0x0123,
    "WIN_DOS_VERSION": 0x0123,
    **EXPECTED_CAPS,
}
IMAGE_CAPS = ("PLAT_CAPS_VXD", "PLAT_CAPS_386", "PLAT_CAPS_DOS")
EXPECTED_FLOORS = {
    "PLATFLOOR_MARKER": 0x0121,
    "PLATFLOOR_BIT4": 0x0122,
    "PLATFLOOR_DOS_CLIENT_FREE": 0x0123,
}
MOVE = "WINHID_MOVE_CAPS"
EXPECTED_MOVE = 0x80000013
I2C = "PLAT_CAP_INTREE_I2C"
CAP_EXPRESSION = r"(PLAT_CAP_[A-Z0-9_]+(?:[ \t]*\|[ \t]*PLAT_CAP_[A-Z0-9_]+)*)"
C_COMPOSITE = r"^[ \t]*#[ \t]*define[ \t]+%s[ \t]+\([ \t]*" + CAP_EXPRESSION + r"[ \t]*\)[ \t]*(?:/\*.*\*/)?$"
ASM_COMPOSITE = r"^[ \t]*%s[ \t]+equ[ \t]+" + CAP_EXPRESSION + r"[ \t]*(?:;.*)?$"
IMAGE_C = r"^[ \t]*#[ \t]*define[ \t]+%s[ \t]+\(([A-Z0-9_ |]+)\)[ \t]*$"
def nasm_command(root):
    if os.name != "nt":
        return "nasm"
    return str(Path(os.environ.get("NASM") or root / "tools" / "nasm") / "nasm.exe")


def check_effective(root, platform, work, header, equates):
    common = platform / "src" / "common" / "winusb9x"
    inc = platform / "src" / "host" / "9x" / "inc"
    (work / "winapi.h").write_text(header, encoding="ascii")
    (work / "platid.inc").write_text(equates, encoding="ascii")
    (work / "caps.asm").write_text('%include "platid.inc"\ndd PLAT_CAPS_VXD, PLAT_CAPS_386, PLAT_CAPS_DOS\n',
                                   encoding="ascii")
    # The identity bit needs both publication switches (platpublish.h, platid.inc).
    for suffix, ids, expected in ((0, 1, (0x80000012, 0x80000002, 0x8000000E)),
                                  (1, 0, (0x80000032, 0x80000022, 0x8000002E)),
                                  (1, 1, (0x80000072, 0x80000062, 0x8000006E))):
        switch = f"-DPLAT_I2C_SUFFIX_PUBLISHED={suffix} -DPLAT_ACPI_IDS_PUBLISHED={ids}"
        source = '#define WINAPI_CAPABILITIES_ONLY\n#include "winapi.h"\n'
        for name, value in zip(IMAGE_CAPS, expected):
            source += f"typedef char check_{name}[({name} == 0x{value:08X}UL) ? 1 : -1];\n"
        (work / "caps.c").write_text(source, encoding="ascii")
        if os.name == "nt":
            compiler = ["wcc386", "-q", "-bt=nt", "-fo=caps.obj"]
        else:
            compiler = ["cc", "-std=c89", "-c", "-o", "caps.o"]
        subprocess.run([*compiler, *switch.split(), "-I" + str(common), "caps.c"],
                       cwd=work, check=True)
        subprocess.run([nasm_command(root), "-f", "bin", *switch.split(),
                        "-I", str(inc) + os.sep, "-o", "caps.bin", "caps.asm"],
                       cwd=work, check=True)
        actual = struct.unpack("<III", (work / "caps.bin").read_bytes())
        if actual != expected:
            raise ValueError(f"effective assembly capabilities with suffix {suffix}: "
                             f"got {actual[0]:08X}h/{actual[1]:08X}h/{actual[2]:08X}h, "
                             f"expected {expected[0]:08X}h/{expected[1]:08X}h/{expected[2]:08X}h")


def literal(source, pattern, label):
    matches = list(re.finditer(pattern, source, re.M))
    if len(matches) != 1:
        raise ValueError("expected one %s, found %d" % (label, len(matches)))
    return matches[0]


def current_value(source, pattern, label, caps):
    value = 0
    for term in literal(source, pattern, label)[1].split("|"):
        name = term.strip()
        if name not in caps:
            raise ValueError("%s uses unknown capability %s" % (label, name))
        value |= caps[name]
    return value


def mismatches(header, equates, host, entry, consumer):
    errors = []
    c_values = {}
    asm_values = {}
    for name in EXPECTED_SHARED:
        c_values[name] = int(literal(header, C_DEFINE % name, "winapi.h " + name)[1], 16)
        asm_values[name] = int(literal(equates, ASM_EQUATE % name, "platid.inc " + name)[1], 16)
        if c_values[name] != asm_values[name]:
            errors.append("%s differs between winapi.h and platid.inc" % name)

    for name, expected in EXPECTED_SHARED.items():
        for filename, values in (("winapi.h", c_values), ("platid.inc", asm_values)):
            if values[name] != expected:
                errors.append("%s %s must equal %08Xh" % (filename, name, expected))

    for image in IMAGE_CAPS:
        # Slice L: the suffix and identity bits join the prefix only when the
        # build publishes them, so the words are expressions in both files.
        want = image + "_PREFIX | PLAT_SUFFIX_CAP | PLAT_IDENT_CAP"
        if literal(header, IMAGE_C % image, "winapi.h " + image)[1].replace(" ", "") != want.replace(" ", ""):
            errors.append("winapi.h %s must be %s" % (image, want))
        if literal(equates, r"^[ \t]*%s[ \t]+equ[ \t]+([A-Z0-9_ |]+?)[ \t]*(?:;.*)?$" % image,
                   "platid.inc " + image)[1].replace(" ", "") != want.replace(" ", ""):
            errors.append("platid.inc %s must be %s" % (image, want))
    ident_c = literal(header, r"^[ \t]*#[ \t]*define[ \t]+PLAT_IDENT_CAP[ \t]+\((.*)\)[ \t]*$", "winapi.h PLAT_IDENT_CAP")[1]
    if ident_c.replace(" ", "") != "PLAT_ACPI_IDENT_ENABLED*PLAT_CAP_ACPI_IDS":
        errors.append("winapi.h PLAT_IDENT_CAP must publish PLAT_CAP_ACPI_IDS only with PLAT_ACPI_IDENT_ENABLED")
    ident_asm = literal(equates, r"^[ \t]*PLAT_IDENT_CAP[ \t]+equ[ \t]+(.*?)[ \t]*$", "platid.inc PLAT_IDENT_CAP")[1]
    if ident_asm.replace(" ", "") != "PLAT_I2C_SUFFIX_PUBLISHED*PLAT_ACPI_IDS_PUBLISHED*PLAT_CAP_ACPI_IDS":
        errors.append("platid.inc PLAT_IDENT_CAP must need both the suffix and identity publication switches")

    consumer_i2c = literal(consumer, C_DEFINE % I2C, "coexist.h " + I2C)
    if int(consumer_i2c[1], 16) != EXPECTED_CAPS[I2C]:
        errors.append("coexist.h " + I2C + " must equal 00000010h")

    c_move = current_value(host, C_COMPOSITE % MOVE, "vxdhost.h " + MOVE, c_values)
    asm_move = current_value(entry, ASM_COMPOSITE % MOVE, "vxdent.asm " + MOVE, asm_values)
    if c_move != asm_move:
        errors.append(MOVE + " differs between vxdhost.h and vxdent.asm")
    if c_move != EXPECTED_MOVE or asm_move != EXPECTED_MOVE:
        errors.append(MOVE + " must equal 80000013h (VALID, INPUT, BUS and INTREE_I2C)")

    ring_min = int(literal(header, C_DEFINE % "WIN_RING_MIN_VERSION",
                           "winapi.h WIN_RING_MIN_VERSION")[1], 16)
    if ring_min != 0x0121:
        errors.append("winapi.h WIN_RING_MIN_VERSION must equal 0121h")

    return errors


def check_floors(header, equates):
    for name, expected in EXPECTED_FLOORS.items():
        c_value = int(literal(header, C_DEFINE % name, "platfloor.h " + name)[1], 16)
        asm_value = int(literal(equates, ASM_EQUATE % name, "platfloor.inc " + name)[1], 16)
        if c_value != asm_value:
            raise ValueError(name + " differs between platfloor.h and platfloor.inc")
        if c_value != expected:
            raise ValueError("%s must equal %04Xh" % (name, expected))


def replace_capture(source, match, replacement):
    start, end = match.span(1)
    return source[:start] + replacement + source[end:]


def flip_bit(source, pattern, label):
    match = literal(source, pattern, label)
    return replace_capture(source, match, "%X" % (int(match[1], 16) ^ 1))


def self_test(header, equates, host, entry, consumer):
    c_move = literal(host, C_COMPOSITE % MOVE, "vxdhost.h " + MOVE)
    asm_move = literal(entry, ASM_COMPOSITE % MOVE, "vxdent.asm " + MOVE)
    bad_host = replace_capture(host, c_move, c_move[1] + " | PLAT_CAP_RING")
    bad_entry = replace_capture(entry, asm_move, asm_move[1] + " | PLAT_CAP_RING")
    consumer_i2c = literal(consumer, C_DEFINE % I2C, "coexist.h " + I2C)
    mutations = [
        (name + " differs between winapi.h and platid.inc",
         (header, flip_bit(equates, ASM_EQUATE % name, name), host, entry, consumer))
        for name in EXPECTED_SHARED
    ]
    mutations.extend([
        (MOVE + " differs between vxdhost.h and vxdent.asm",
         (header, equates, bad_host, entry, consumer)),
        (MOVE + " must equal 80000013h (VALID, INPUT, BUS and INTREE_I2C)",
         (header, equates, bad_host, bad_entry, consumer)),
        ("coexist.h " + I2C + " must equal 00000010h",
         (header, equates, host, entry, replace_capture(consumer, consumer_i2c, "02"))),
        ("winapi.h WIN_RING_MIN_VERSION must equal 0121h",
         (flip_bit(header, C_DEFINE % "WIN_RING_MIN_VERSION", "WIN_RING_MIN_VERSION"),
          equates, host, entry, consumer)),
    ])
    for name, value in (("WIN_VERSION", "0121"), ("PLAT_CAPS_DOS_PREFIX", "8000001E"), ("PLAT_CAP_ACPI_IDS", "20"),
                        ("PLAT_CAPS_VXD_PREFIX", "80000013"), (I2C, "02")):
        bad_header = replace_capture(header, literal(header, C_DEFINE % name, name), value)
        bad_equates = replace_capture(equates, literal(equates, ASM_EQUATE % name, name), value)
        for filename in ("winapi.h", "platid.inc"):
            expected = "%s %s must equal %08Xh" % (filename, name, EXPECTED_SHARED[name])
            mutations.append((expected, (bad_header, bad_equates, host, entry, consumer)))
    for image in IMAGE_CAPS:
        want = image + "_PREFIX | PLAT_SUFFIX_CAP | PLAT_IDENT_CAP"
        bad = replace_capture(header, literal(header, IMAGE_C % image, image), image + "_PREFIX | PLAT_SUFFIX_CAP")
        mutations.append(("winapi.h %s must be %s" % (image, want),
                          (bad, equates, host, entry, consumer)))
    mutations.append(("winapi.h PLAT_IDENT_CAP must publish PLAT_CAP_ACPI_IDS only with PLAT_ACPI_IDENT_ENABLED",
                      (header.replace("PLAT_ACPI_IDENT_ENABLED * PLAT_CAP_ACPI_IDS", "PLAT_CAP_ACPI_IDS"),
                       equates, host, entry, consumer)))
    for expected, inputs in mutations:
        if expected not in mismatches(*inputs):
            raise ValueError("mutation escaped: " + expected)
    print("Capability check: %d/%d mutations caught" % (len(mutations), len(mutations)))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[3]
    platform = Path(os.environ.get("PLATFORMDIR") or root.parent / "plat-dev")
    header = platform / "src" / "common" / "winusb9x" / "winapi.h"
    try:
        definitions = header.read_text(encoding="ascii")
        equates = (platform / "src" / "host" / "9x" / "inc" / "platid.inc").read_text(encoding="ascii")
        host = (root / "src" / "vxd" / "vxdhost.h").read_text(encoding="ascii")
        entry = (root / "src" / "vxd" / "vxdent.asm").read_text(encoding="ascii")
        consumer = (root / "src" / "vxd" / "coexist.h").read_text(encoding="ascii")
        include = root / "src" / "include"
        floors = (include / "platfloor.h").read_text(encoding="ascii")
        asm_floors = (include / "platfloor.inc").read_text(encoding="ascii")
        check_floors(floors, asm_floors)
        inputs = definitions, equates, host, entry, consumer
        errors = mismatches(*inputs)
        if errors:
            raise ValueError("\n".join(errors))
        out = root / "out" / "host" / "9x"
        out.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=out) as temp:
            work = Path(temp)
            check_effective(root, platform, work, definitions, equates)
            if args.self_test:
                expression = literal(equates, r"^PLAT_CAPS_VXD[ \t]+equ[ \t]+([^;\r\n]+)",
                                     "PLAT_CAPS_VXD effective expression")
                mutated = replace_capture(equates, expression, expression[1] + " | PLAT_CAP_INPUT")
                try:
                    check_effective(root, platform, work, definitions, mutated)
                except ValueError as error:
                    if not str(error).startswith("effective assembly capabilities with suffix 0:"):
                        raise
                    print("Capability check: effective expression mutation rejected (%s)" % error)
                else:
                    raise ValueError("effective PLAT_CAPS_VXD expression mutation escaped")
        if args.self_test:
            self_test(*inputs)
        print("Capability check: shared capability values and version floors match")
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print("Capability check: %s" % error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
