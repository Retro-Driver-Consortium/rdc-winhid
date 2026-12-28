# SPDX-License-Identifier: GPL-2.0-or-later
"""Judge the start-load cases using the cursor and the raw RDCHCF32 export."""

import re
import struct

# Store states from rdchdiag.h and rdch_bind_state.
CASES = {
    'absent': (1, False),
    'canonical': (1, True),
    'backup': (3, True),
    'case-only': (3, False),
    'damaged': (3, False),
}
POINTS = {'left': (8192, 12288), 'right': (24576, 20480)}


def snapshots(lines):
    result = {}
    name = None
    for line in lines:
        if line.startswith('E0 CAL snapshot '):
            if name is not None:
                raise ValueError('nested snapshot')
            name, size = line.split()[3:]
            if not re.fullmatch(r'[0-9A-Z]{8}\.R[0-9A-Z]', name) or name in result:
                raise ValueError('invalid or repeated snapshot filename')
            data = bytearray()
        elif line.startswith('E0 CAL hex '):
            if name is None:
                raise ValueError('snapshot bytes outside frame')
            data.extend(bytes.fromhex(line.split()[3]))
        elif line == 'E0 CAL snapshot-end':
            if name is None or len(data) != int(size) or len(data) > 16384:
                raise ValueError('incomplete snapshot')
            result[name] = bytes(data)
            name = None
    if name is not None:
        raise ValueError('unterminated snapshot')
    return result


def touch_blocks(data):
    magic, _, size, driver, index, function, flags, _ = struct.unpack_from('<8I', data)
    if magic != 0x4e534852 or size != len(data):
        raise ValueError('invalid snapshot header')
    if (driver, function) != (7, 4) or index == 0xffffffff:
        return None
    if flags & 4:
        raise ValueError('RDCTOUCH refused start')
    blocks = {}
    offset = 32
    while offset < size:
        kind, length = struct.unpack_from('<II', data, offset)
        offset += 8
        end = offset + length
        if end > size or kind in blocks:
            raise ValueError('invalid snapshot block')
        blocks[kind] = data[offset:end]
        offset = end
    usb = blocks.get(14, b'')
    if len(usb) != 18 or struct.unpack_from('<HH', usb, 8) != (0x1209, 5):
        raise ValueError('RDCTOUCH snapshot has the wrong USB identity')
    if len(blocks.get(22, b'')) != 92:
        raise ValueError('RDCTOUCH snapshot lacks the store-state form of block 22')
    return blocks[22]


def seed_marker(fixture):
    parts = fixture.split()
    case, binding = parts[:2]
    value = {'absent': 'none', 'backup': 'TouchCalBackup'}.get(case, 'TouchCalData')
    return ' '.join(['E0', 'CAL', 'seed', case, binding, value, *parts[2:]])


def judge(install, measure, fixture, played, coefficients):
    case = fixture.split()[0]
    expected_state, inverted = CASES[case]
    checks = {}
    expected_seed = seed_marker(fixture)
    checks['seed before first plug'] = (
        install.count(expected_seed) == 1 and
        install.count('E0 WANT plug mtouch') == 1 and
        install.index(expected_seed) < install.index('E0 WANT plug mtouch'))
    checks['installed and restarted'] = (
        'E0 CAL installed' in install and 'E0 POWEROFF' in install and
        'E0 PHASE 2 measure' in measure and measure.count('E0 END') == 1 and
        'E0 CAL failed' not in install + measure)
    checks['touches played on measurement boot'] = played == list(POINTS)
    readings = {}
    for line in measure:
        if line.startswith('E0 CAL cursor '):
            try:
                _, _, _, label, *fields = line.split()
                if label in readings or len(fields) != 4:
                    raise ValueError('invalid cursor reading')
                readings[label] = tuple(map(int, fields))
            except ValueError:
                checks['cursor evidence'] = False
    checks.setdefault('cursor evidence', list(readings) == ['before', *POINTS])
    for label, (raw_x, raw_y) in POINTS.items():
        x, y, width, height = readings.get(label, (-1, -1, 0, 0))
        target_x = 32767 - raw_x if inverted else raw_x
        checks['cursor ' + label] = (
            width > 1 and height > 1 and readings.get('before', (0, 0, 0, 0))[2:] == (width, height) and
            0 <= x < width and 0 <= y < height and
            abs(x / (width - 1) - target_x / 32767) <= 0.12 and
            abs(y / (height - 1) - raw_y / 32767) <= 0.12)
    try:
        raw = snapshots(measure)
        blocks = [block for data in raw.values() if (block := touch_blocks(data)) is not None]
        if len(blocks) != 1:
            raise ValueError('expected one live RDCTOUCH USB snapshot')
        mode, points, _, _, _, flags, state = struct.unpack_from('<7I', blocks[0])
        terms = struct.unpack_from('<6i', blocks[0], 28)
        checks['block 22 store state'] = state == expected_state
        checks['block 22 fit'] = ((mode, points, flags & 6, terms) == (2, 4, 6, coefficients)
                                  if inverted else mode == points == 0 and not flags & 4)
        evidence = {'mode': mode, 'points': points, 'flags': flags, 'store_state': state, 'terms': terms}
    except (ValueError, struct.error) as error:
        checks['block 22'] = False
        evidence = {'error': str(error)}
        raw = {}
    return checks, readings, evidence, raw
