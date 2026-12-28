# SPDX-License-Identifier: GPL-2.0-or-later
"""Check x86 stack adjustments in linked Win32 images."""
import argparse
import re
import sys
from pathlib import Path

import pefile
from capstone import CS_ARCH_X86, CS_MODE_32, Cs

FRAME_LIMIT = 4096


def frame_return(instructions, offset):
    # A frame-pointer restore can jump to a shared return tail.
    tail = instructions.get(offset)
    if tail and tail[1] == 'jmp' and re.fullmatch(r'0x[0-9a-f]+', tail[2]):
        tail = instructions.get(int(tail[2], 16))
    restored = False
    while tail and tail[1] == 'pop' and tail[2] in ('ebp', 'ebx', 'edi', 'esi', 'ecx', 'edx'):
        restored |= tail[2] == 'ebp'
        tail = instructions.get(tail[0])
    return restored and tail and tail[1] == 'ret'


def stack_allocations(code, address):
    decoder = Cs(CS_ARCH_X86, CS_MODE_32)
    decoder.skipdata = True
    instructions = {offset: (offset + size, mnemonic, operands)
                    for offset, size, mnemonic, operands in decoder.disasm_lite(code, address)}
    for offset, (following, mnemonic, operands) in instructions.items():
        if mnemonic not in ('sub', 'add', 'lea') or not operands.startswith('esp, '):
            continue
        if mnemonic == 'lea':
            match = re.fullmatch(r'\[esp(?: ([+-]) (0x[0-9a-f]+|[0-9]+))?\]', operands[5:])
            if not match:
                # A fixed displacement from the saved frame pointer can
                # tear down a frame immediately before restoring registers.
                if (re.fullmatch(r'\[ebp [+-] (0x[0-9a-f]+|[0-9]+)\]', operands[5:]) and
                        frame_return(instructions, following)):
                    continue
                raise ValueError(f'nonconstant stack adjustment at 0x{offset:08x}: {mnemonic} {operands}')
            sign, number = match.groups()
            size = int(number, 0) if number else 0
            yield offset, size if sign == '-' else -size
        else:
            try:
                size = int(operands[5:], 0)
            except ValueError:
                raise ValueError(f'nonconstant stack adjustment at 0x{offset:08x}: {mnemonic} {operands}') from None
            yield offset, size if mnemonic == 'sub' else -size


def check(path, reserve, segments):
    image = pefile.PE(str(path))
    header = image.OPTIONAL_HEADER
    if image.FILE_HEADER.Machine != 0x14c or header.Magic != 0x10b:
        raise SystemExit(f'{path.name}: expected a 32-bit x86 image')
    if header.SizeOfStackReserve != reserve:
        raise SystemExit(f'{path.name}: expected a {reserve}-byte stack reserve')
    # The map bounds the compiler's code, excluding alignment and PE padding.
    link_map = path.with_suffix('.map').read_text(encoding='ascii')
    frames = []
    for segment in segments:
        matches = re.findall(rf'^{re.escape(segment)}[ \t]+CODE[ \t]+AUTO[ \t]+'
                             r'([0-9a-f]+)[ \t]+([0-9a-f]+)$',
                             link_map, re.MULTILINE | re.IGNORECASE)
        if len(matches) != 1:
            raise SystemExit(f'{path.name}: expected one linked code range for {segment}')
        address, length = (int(part, 16) for part in matches[0])
        code = image.get_data(address - header.ImageBase, length)
        if not length or len(code) != length:
            raise SystemExit(f'{path.name}: incomplete linked code range for {segment}')
        try:
            frames.extend(stack_allocations(code, address))
        except ValueError as error:
            raise SystemExit(f'{path.name}: {error}') from None
    largest = max(frames, key=lambda entry: entry[1], default=(0, 0))
    if not largest[1]:
        raise SystemExit(f'{path.name}: no fixed stack allocations found')
    print(f'{path.name}: largest fixed stack allocation {largest[1]} bytes '
          f'at 0x{largest[0]:08x} (limit {FRAME_LIMIT})')
    for offset, size in frames:
        if size > FRAME_LIMIT:
            print(f'{path.name}: stack allocation of {size} bytes at 0x{offset:08x}')
    return largest[1] <= FRAME_LIMIT


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reserve', type=int, required=True)
    parser.add_argument('--segment', action='append', required=True)
    parser.add_argument('images', nargs='+', type=Path)
    args = parser.parse_args()
    sys.exit(0 if all([check(path, args.reserve, args.segment) for path in args.images]) else 1)
