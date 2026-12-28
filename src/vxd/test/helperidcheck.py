# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the INT 2Fh VxD lookup in the linked Win16 helpers."""

from pathlib import Path
import re
import struct
import sys


def code_segments(path):
    data = path.read_bytes()
    ne, = struct.unpack_from("<I", data, 0x3C)
    if data[:2] != b"MZ" or data[ne:ne + 2] != b"NE":
        raise ValueError("expected a Win16 NE image")
    count, = struct.unpack_from("<H", data, ne + 0x1C)
    table, = struct.unpack_from("<H", data, ne + 0x22)
    align, = struct.unpack_from("<H", data, ne + 0x32)
    for index in range(count):
        sector, length, flags, _ = struct.unpack_from("<HHHH", data, ne + table + index * 8)
        if sector and not flags & 1:
            start = sector << align
            yield data[start:start + (length or 65536)]


def mouse_ids(code):
    # NASM: mov ax,1684h / mov bx,imm16 / xor di,di / mov es,di / int 2fh.
    for match in re.finditer(rb"\xb8\x84\x16\xbb(..)\x31\xff\x8e\xc7\xcd\x2f", code, re.S):
        yield int.from_bytes(match[1], "little")


def wheel_ids(code):
    # Watcom: set the local vid, then load the same BP slot into BX for INT 2Fh.
    for match in re.finditer(rb"\xb8\x84\x16\x8b\x9e(..)\xcd\x2f", code, re.S):
        displacement = int.from_bytes(match[1], "little", signed=True)
        stores = [b"\xc7\x86" + match[1]]
        if -128 <= displacement <= 127:
            stores.append(b"\xc7\x46" + bytes([displacement & 0xff]))
        before = code[max(0, match.start() - 256):match.start()]
        for store in stores:
            index = before.rfind(store)
            if index != -1:
                start = index + len(store)
                yield int.from_bytes(before[start:start + 2], "little")


def main():
    if len(sys.argv) != 3:
        print("usage: helperidcheck.py mouse.drv wheel.exe", file=sys.stderr)
        return 2
    failed = False
    for filename, lookup_ids in zip(sys.argv[1:], (mouse_ids, wheel_ids)):
        path = Path(filename)
        try:
            ids = [device for segment in code_segments(path) for device in lookup_ids(segment)]
            if ids != [0x6D42]:
                found = ", ".join(f"{device:04X}h" for device in ids) or "none"
                raise ValueError(f"expected one lookup of 6D42h, found {found}")
            print(f"Helper id check: {path.name} looks up 6D42h")
        except (OSError, ValueError, struct.error) as error:
            failed = True
            print(f"Helper id check: {path.name}: {error}", file=sys.stderr)
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
