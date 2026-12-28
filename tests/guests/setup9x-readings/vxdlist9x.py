# SPDX-License-Identifier: GPL-2.0-or-later
"""The VxDs a running Windows 95, 98 or Me guest has loaded, from a memory
dump: the chain of device descriptor blocks (VMM.INC, VxD_Desc_Block), which
starts at VMM's. Linear addresses are read through the page tables of the CR3
given.

  vxds(data, cr3) -> [(linear, id, major, minor, name, services), ...]
"""
import struct


def _translate(data, cr3, linear):
    def word(offset):
        return struct.unpack_from('<I', data, offset)[0] if offset + 4 <= len(data) else 0

    pde = word((cr3 & ~0xFFF) + 4 * (linear >> 22))
    if not pde & 1:
        return None
    if pde & 0x80:
        return (pde & 0xFFC00000) | (linear & 0x3FFFFF)
    pte = word((pde & ~0xFFF) + 4 * ((linear >> 12) & 0x3FF))
    return (pte & ~0xFFF) | (linear & 0xFFF) if pte & 1 else None


def _read(data, cr3, linear, length):
    out = b''
    while len(out) < length:
        physical = _translate(data, cr3, linear + len(out))
        if physical is None or physical >= len(data):
            return None
        take = min(length - len(out), 0x1000 - (physical & 0xFFF))
        out += data[physical:physical + take]
    return out


def _linears(data, cr3, physical):
    """The linear addresses in the system arena that map a physical address."""
    for index in range(0x300, 0x400):
        pde = struct.unpack_from('<I', data, (cr3 & ~0xFFF) + 4 * index)[0]
        if not pde & 1 or pde & 0x80 or (pde & ~0xFFF) + 0x1000 > len(data):
            continue
        table = data[pde & ~0xFFF:(pde & ~0xFFF) + 0x1000]
        for entry, pte in enumerate(struct.unpack('<1024I', table)):
            if pte & 1 and pte & ~0xFFF == physical & ~0xFFF:
                yield (index << 22) | (entry << 12) | (physical & 0xFFF)


def _block(data, cr3, linear):
    raw = _read(data, cr3, linear, 0x38)
    if raw is None:
        return None
    after, _, number, major, minor = struct.unpack_from('<IHHBB', raw)
    name = raw[12:20]
    services = struct.unpack_from('<I', raw, 0x34)[0]
    if not all(32 <= byte < 127 for byte in name) or services > 0x2000:
        return None
    return after, (linear, number, major, minor, name.decode('ascii').rstrip(), services)


def vxds(data, cr3):
    best = []
    start = data.find(b'VMM     ')
    while start >= 0:
        head = start - 12
        if head >= 0 and struct.unpack_from('<H', data, head + 6)[0] == 1:
            for linear in _linears(data, cr3, head):
                chain, seen = [], set()
                while linear and linear not in seen and len(chain) < 1000:
                    seen.add(linear)
                    block = _block(data, cr3, linear)
                    if block is None:
                        break
                    linear = block[0]
                    chain.append(block[1])
                if len(chain) > len(best):
                    best = chain
        start = data.find(b'VMM     ', start + 1)
    return best
