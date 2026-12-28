# SPDX-License-Identifier: GPL-2.0-or-later
"""Check PE imports against the selected RDCTOUCH allow list."""
import argparse
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent


def pe_imports(path, machine):
    data = path.read_bytes()

    def u16(offset):
        return struct.unpack_from("<H", data, offset)[0]

    def u32(offset):
        return struct.unpack_from("<I", data, offset)[0]

    def string(offset, limit):
        end = data.find(b"\0", offset, limit)
        if end < 0:
            raise ValueError("unterminated PE import string")
        return data[offset:end].decode("ascii")

    pe = u32(0x3c)
    if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("invalid PE signature")
    if u16(pe + 4) != machine:
        raise ValueError("unexpected PE machine")
    optional = pe + 24
    magic, directories, width = (0x10b, 96, 4) if machine == 0x14c else (0x20b, 112, 8)
    optional_size = u16(pe + 20)
    if (u16(optional) != magic or optional_size < directories + 16
            or u32(optional + directories - 4) < 2):
        raise ValueError("missing PE import directory")
    imports, size = struct.unpack_from("<II", data, optional + directories + 8)
    if not imports or size < 20:
        raise ValueError("empty PE import directory")

    sections = []
    section_table = optional + optional_size
    for i in range(u16(pe + 6)):
        virtual, rva, raw, offset = struct.unpack_from("<IIII", data, section_table + 40*i + 8)
        if offset + raw > len(data):
            raise ValueError("truncated PE section")
        sections.append((rva, min(virtual or raw, raw), offset))

    def bounds(rva, length=1):
        for start, extent, offset in sections:
            if start <= rva and rva + length <= start + extent:
                return offset + rva - start, offset + extent
        raise ValueError("unmapped PE import RVA %#x" % rva)

    start, _ = bounds(imports, size)
    found = False
    for offset in range(start, start + size - 19, 20):
        lookup, stamp, forward, name, iat = struct.unpack_from("<IIIII", data, offset)
        if not (lookup or stamp or forward or name or iat):
            if not found:
                raise ValueError("empty PE import directory")
            return
        dll = string(*bounds(name)).lower()
        offset, limit = bounds(lookup or iat, width)
        for thunk in range(offset, limit - width + 1, width):
            value = int.from_bytes(data[thunk:thunk + width], "little")
            if not value:
                break
            found = True
            if value & (1 << (width * 8 - 1)):
                yield dll, "#%d" % (value & 0xffff)
            else:
                hint, end = bounds(value, 3)
                yield dll, string(hint + 2, end)
        else:
            raise ValueError("unterminated PE import lookup table")
    raise ValueError("unterminated PE import directory")


def read_allow(path):
    return {tuple(line.split()) for line in path.read_text(encoding="ascii").splitlines()
            if line.strip() and not line.lstrip().startswith("#")}


def check(path):
    imports = sorted(pe_imports(path, 0x14c))
    allowed = read_allow(HERE / "wdm10-imports.allow")
    for module, name in imports:
        print(module, name)
    missing = set(imports) - allowed
    if missing:
        raise ValueError("outside the WDM 1.0 allow list: " +
                         ", ".join("%s!%s" % pair for pair in sorted(missing)))
    print("%d x86 imports, all on the WDM 1.0 allow list" % len(imports))
    return imports


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("--arch", choices=("x86", "amd64", "x86-legacy"), default="x86-legacy")
    args = parser.parse_args()
    try:
        if args.arch == "x86-legacy":
            check(args.image)
        else:
            machine = 0x14c if args.arch == "x86" else 0x8664
            imports = set(pe_imports(args.image, machine))
            missing = imports - read_allow(HERE / (args.arch + "-imports.allow"))
            if missing:
                raise ValueError("outside the %s allow list: %s" %
                                 (args.arch, ", ".join("%s!%s" % pair for pair in sorted(missing))))
            print("%d %s imports, all on the allow list" % (len(imports), args.arch))
    except (OSError, ValueError, struct.error) as error:
        parser.exit(1, "%s\n" % error)


if __name__ == "__main__":
    main()
