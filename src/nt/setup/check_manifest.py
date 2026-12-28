# SPDX-License-Identifier: GPL-2.0-or-later
"""Validate the NT Setup application manifest in XML or PE resources."""
import argparse
from pathlib import Path
import struct
import sys
import xml.etree.ElementTree as ET

ASM1 = "{urn:schemas-microsoft-com:asm.v1}"
ASM2 = "{urn:schemas-microsoft-com:asm.v2}"
ASM3 = "{urn:schemas-microsoft-com:asm.v3}"
COMPAT = "{urn:schemas-microsoft-com:compatibility.v1}"
SUPPORTED_OS = ("{e2011457-1546-43c5-a5fe-008deee3d3f0}",  # Windows Vista
                "{35138b9a-5d96-4fbd-8e2d-a2440225f93a}")  # Windows 7


def check_xml(data):
    assembly = ET.fromstring(data)
    if assembly.tag != ASM1 + "assembly" or assembly.get("manifestVersion") != "1.0":
        raise ValueError("expected an asm.v1 application assembly")
    identity = assembly.findall(ASM1 + "assemblyIdentity")
    if len(identity) != 1 or not identity[0].get("name"):
        raise ValueError("expected one named asm.v1 assemblyIdentity")
    trust = [node for node in assembly.iter() if node.tag.split("}")[-1] == "trustInfo"]
    levels = [node for node in assembly.iter()
              if node.tag.split("}")[-1] == "requestedExecutionLevel"]
    expected = assembly.find(ASM2 + "trustInfo/" + ASM2 + "security/"
                             + ASM3 + "requestedPrivileges/" + ASM3 + "requestedExecutionLevel")
    if (len(trust) != 1 or len(levels) != 1 or levels[0] is not expected
            or expected.get("level") != "requireAdministrator"
            or expected.get("uiAccess") != "false"):
        raise ValueError("expected asm.v2 trustInfo with asm.v3 requireAdministrator and uiAccess=false")
    listed = assembly.findall(COMPAT + "compatibility/" + COMPAT + "application/"
                              + COMPAT + "supportedOS")
    if tuple(node.get("Id") for node in listed) != SUPPORTED_OS:
        raise ValueError("expected compatibility.v1 supportedOS for Windows Vista and Windows 7")


def check_image(image):
    data = image.read_bytes()
    u16 = lambda pos: struct.unpack_from("<H", data, pos)[0]
    u32 = lambda pos: struct.unpack_from("<I", data, pos)[0]
    pe = u32(0x3c)
    opt = pe + 24
    if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("expected a PE image")
    magic = u16(opt)
    if magic not in (0x10b, 0x20b):
        raise ValueError("unsupported PE optional header")
    directories = opt + (96 if magic == 0x10b else 112)
    first_section = opt + u16(pe + 20)
    if directories + 24 > first_section or u32(directories - 4) < 3:
        raise ValueError("missing resource directory")
    sections = range(first_section, first_section + 40 * u16(pe + 6), 40)

    def offset(rva, size):
        for section in sections:
            virtual = u32(section + 12)
            raw_size = u32(section + 16)
            raw = u32(section + 20)
            delta = rva - virtual
            if 0 <= delta < raw_size and size <= raw_size - delta:
                if raw + delta + size <= len(data):
                    return raw + delta
        raise ValueError("invalid PE resource range")

    rva, size = struct.unpack_from("<II", data, directories + 16)
    if not rva or not size:
        raise ValueError("missing resource directory")
    base = offset(rva, size)

    def resource(relative, length):
        if relative + length > size:
            raise ValueError("invalid resource directory entry")
        return base + relative

    def entries(relative):
        directory = resource(relative, 16)
        names, ids = struct.unpack_from("<HH", data, directory + 12)
        start = resource(relative + 16, 8 * (names + ids))
        table = data[start:start + 8 * (names + ids)]
        return list(struct.iter_unpack("<II", table))

    def subdirectory(relative, number):
        matches = [target for entry, target in entries(relative) if entry == number]
        if len(matches) != 1 or not matches[0] & 0x80000000:
            raise ValueError("missing or invalid manifest resource type 24, ID 1")
        return matches[0] & 0x7fffffff

    languages = entries(subdirectory(subdirectory(0, 24), 1))
    if not languages:
        raise ValueError("manifest resource ID 1 has no data")
    for language, target in languages:
        if (language | target) & 0x80000000:
            raise ValueError("invalid manifest language entry")
        xml_rva, length = struct.unpack_from("<II", data, resource(target, 16))
        start = offset(xml_rva, length)
        check_xml(data[start:start + length])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, metavar="XML")
    parser.add_argument("--image", type=Path, metavar="PE")
    args = parser.parse_args()
    if not (args.source or args.image):
        parser.error("supply --source or --image")
    try:
        if args.source:
            check_xml(args.source.read_bytes())
        if args.image:
            check_image(args.image)
    except (OSError, ValueError, ET.ParseError, struct.error) as error:
        sys.exit(str(error))
    print("Setup manifest check passed")


if __name__ == "__main__":
    main()
