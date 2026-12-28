# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the RDCHID device descriptor in the linked 9x VxD."""
import argparse
from pathlib import Path
import re
import struct


def check_ddb(image):
    if len(image) < 64 or image[:2] != b"MZ":
        raise ValueError("missing MZ header")
    le_offset = struct.unpack_from("<I", image, 0x3C)[0]
    if image[le_offset:le_offset + 2] != b"LE":
        raise ValueError("missing LE header")

    # The Windows 95 DDB ends in Prev, its size, then Rsv1, Rsv2 and Rsv3.
    trailer = struct.pack("<IIIII", 0x50726576, 80, 0x52737631, 0x52737632, 0x52737633)
    matches = list(re.finditer(re.escape(trailer), image))
    if len(matches) != 1 or matches[0].start() < 60:
        raise ValueError("expected one Windows 95 DDB")
    ddb = matches[0].start() - 60
    device, major, minor, name, order = struct.unpack_from("<HBB2x8sI", image, ddb + 6)
    table, count = struct.unpack_from("<II", image, ddb + 48)
    expected = (0x6D42, 1, 0, b"RDCHID  ", 0x15000001, 4)
    if (device, major, minor, name, order, count) != expected:
        raise ValueError(f"DDB id {device:04X}h, version {major}.{minor}, name {name!r}, "
                         f"init order {order:08X}h, services {count}")
    if table == 0:
        raise ValueError("missing service table pointer")


def check_build_id(image, expected):
    le, = struct.unpack_from("<I", image, 0x3c)
    start, size = struct.unpack_from("<II", image, le + 0xb8)
    end = start + size
    if start < le + 0xc4 or not size or end > len(image):
        raise ValueError("missing LE Windows resource table")
    while start + 12 <= end:
        type_tag, kind, name_tag, name, _, size = struct.unpack_from("<BHBHHI", image, start)
        start += 12
        if type_tag != 0xff or name_tag != 0xff or start + size > end:
            raise ValueError("invalid LE resource entry")
        if (kind, name) == (16, 1):
            version = image[start:start + size]
            if len(version) < 72 or version[4:20] != b"VS_VERSION_INFO\0":
                raise ValueError("invalid VERSIONINFO")
            signature, _, major_minor, patch_build = struct.unpack_from("<4I", version, 20)
            if (signature, major_minor, patch_build) != (0xfeef04bd, 0x00010000, 0):
                raise ValueError("unexpected fixed file version")
            if not re.search(rb"BuildID\x00\x00{0,3}" + expected + rb"\x00", version):
                raise ValueError("version resource build ID does not match the generated ID")
            return
        start += size
    raise ValueError("missing VERSIONINFO")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("vxd", type=Path)
    parser.add_argument("--build-header", type=Path)
    args = parser.parse_args()
    try:
        image = args.vxd.read_bytes()
        check_ddb(image)
        if args.build_header:
            header = args.build_header.read_bytes()
            match = re.search(rb'#define RDCH_BUILD_ID 0x([0-9a-f]{8})UL', header)
            if not match:
                raise ValueError("missing generated build ID")
            check_build_id(image, match[1])
    except (OSError, ValueError, struct.error) as error:
        parser.exit(1, f"DDB check: {args.vxd}: {error}\n")
    print(f"DDB check: {args.vxd}: 6D42h, RDCHID, 1.0, 15000001h, 4 services")


if __name__ == "__main__":
    main()
