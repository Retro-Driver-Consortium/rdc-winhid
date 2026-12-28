# SPDX-License-Identifier: GPL-2.0-or-later
"""Small files of the kind a release name asks for, for the host fixtures of
the packager. They pass its structural check and are not programs."""


def stand_in(path, tag, amd64=False):
    """A small file of the kind the name asks for, told apart by its tag."""
    def put(data, at, value, size=4):
        data[at:at + size] = value.to_bytes(size, "little")
    suffix = path.suffix.lower()
    if suffix not in {".sys", ".exe", ".dll", ".cpl", ".drv", ".vxd"}:
        return tag
    data = bytearray(0x200)
    data[:2] = b"MZ"
    put(data, 0x18, 0x40, 2)
    put(data, 0x3c, 0x40)
    if suffix == ".vxd":
        data[0x40:0x42] = b"LE"
        put(data, 0x40 + 0x14, 1)
        put(data, 0x40 + 0x28, 0x1000)
        put(data, 0x40 + 0x2c, len(tag))
        put(data, 0x40 + 0x80, 0x200)
    elif suffix == ".drv":
        data[0x40:0x42] = b"NE"
        put(data, 0x40 + 0x22, 0x40, 2)
        put(data, 0x40 + 0x24, 0x60, 2)         # no resources
        put(data, 0x40 + 0x26, 0x60, 2)
    else:
        data[0x40:0x44] = b"PE\0\0"
        put(data, 0x40 + 6, 1, 2)
        put(data, 0x40 + 20, 0xe0, 2)
        put(data, 0x58, 0x10b, 2)
        put(data, 0x58 + 92, 16)
        put(data, 0x138 + 16, len(tag))
        put(data, 0x138 + 20, 0x200)
        put(data, 0x40 + 4, 0x8664 if amd64 else 0x14c, 2)
        put(data, 0x40 + 92, 1, 2)
    return bytes(data) + tag
