# SPDX-License-Identifier: GPL-2.0-or-later
"""Judge registry, UI and live pointer evidence from the calibration legs."""

import struct
import zlib

TARGETS = (8192, 57343)
TAP = (8192, 12288)


def target_sample(step, x, y, width, height, maximum):
    if not (0 <= step < 4 and 64 <= width <= 65536 and 64 <= height <= 65536):
        raise ValueError('invalid target geometry')
    u, v = TARGETS[step & 1], TARGETS[step >> 1]
    if (x, y) != ((u * (width - 1) + 32767) // 65535,
                  (v * (height - 1) + 32767) // 65535):
        raise ValueError('target differs from the displayed inset')
    # Reflect input X so that a test tap can distinguish Apply from the default mapping.
    return ((width - 1 - x) * maximum + (width - 1) // 2) // (width - 1), (
        y * maximum + (height - 1) // 2) // (height - 1)


def decode(raw):
    if (len(raw) != 76 or raw[:8] != b'RDC1\x01\x00\x40\x00' or
            struct.unpack_from('<HH', raw, 8) != (1, 64) or
            zlib.crc32(raw[:72]) != int.from_bytes(raw[72:], 'little')):
        raise ValueError('invalid calibration seal')
    mode, points = struct.unpack_from('<HH', raw, 12)
    terms = struct.unpack_from('<6i', raw, 16)
    bounds = struct.unpack_from('<8H', raw, 40)
    flags, protocol, rotation, reserved, baud, revision = struct.unpack_from('<4H2I', raw, 56)
    if reserved or not revision:
        raise ValueError('invalid calibration metadata')
    return dict(mode=mode, points=points, terms=terms, bounds=bounds, flags=flags,
                protocol=protocol, rotation=rotation, baud=baud, revision=revision)


def field(lines, prefix):
    matches = [line[len(prefix):] for line in lines if line.startswith(prefix)]
    if len(matches) != 1:
        raise ValueError('expected one ' + prefix.strip())
    return matches[0]


def value(lines, label):
    return bytes.fromhex(field(lines, 'E0 CLIENT ' + label + ' '))


def cursor(lines, label):
    x, y, width, height = map(int, field(lines, 'E0 CAL cursor ' + label + ' ').split())
    if not (width > 1 and height > 1 and 0 <= x < width and 0 <= y < height):
        raise ValueError('invalid cursor sample')
    return x / (width - 1), y / (height - 1)


def at_tap(lines, label, inverted):
    x, y = cursor(lines, label)
    tx, ty = (p / 32767 for p in TAP)
    return abs(x - (1 - tx if inverted else tx)) <= .12 and abs(y - ty) <= .12


def judge(kind, install, lines, played, block=None, reset_block=None):
    failures = [line for line in install + lines
                if line == 'E0 CLIENT failed' or line.startswith('E0 CLIENT failed ')]
    checks = {'completed': lines.count('E0 END') == 1 and 'E0 POWEROFF' in lines and
              not failures,
              'live calibration exit': 'E0 CLIENT exit CALIBRATE 0' in lines}
    evidence = {}
    try:
        if kind == 'serial':
            checks['stream and four targets played'] = played == ['stream', 0, 1, 2, 3, 'tap']
            stream = decode(value(lines, 'stream-record'))
            fit = decode(value(lines, 'serial-fit'))
            evidence.update(stream=stream, fit=fit)
            # The guest port is a non-shared serial port: the stream check publishes
            # the verified credential (identity record, protocol and baud) and the
            # fit is an ordinary four-point affine on top of it (record 0013 6.1).
            checks['verified stream publication'] = (
                (stream['mode'], stream['points'], stream['protocol'], stream['baud'],
                 stream['flags'], stream['bounds']) == (0, 0, 2, 9600, 0, (0,) * 8))
            checks['tuple'] = (
                (fit['mode'], fit['points'], fit['protocol'], fit['baud'], fit['flags'],
                 fit['bounds']) == (2, 4, 2, 9600, 0, (0,) * 8) and
                fit['revision'] == stream['revision'] + 1 and
                all(abs(v - want) <= 64 for v, want in zip(
                    fit['terms'], (-8192, 0, 8192, 0, 8192, 0))))
            checks['live serial pointer'] = at_tap(lines, 'fitted', True)
            return checks, evidence

        checks['installed then cold started'] = (
            'E0 CLIENT installed' in install and 'E0 POWEROFF' in install and
            'E0 PHASE 2 measure' in lines)
        checks['four targets and probes played'] = played == (
            [0, 1, 2, 3, 'tap', 'mouse', 'tap'] if kind == '98se' else [0, 1, 2, 3, 'tap'])
        if kind == '98se' and failures:
            if not checks['installed then cold started'] and 'E0 CLIENT installed' not in install:
                missing = [line for line in install if line.startswith('E0 LOG-MISSING ')]
                if missing:
                    evidence['missing_install_logs'] = missing
            raise ValueError(failures[0])
        captured = value(lines, 'captured')
        fit = decode(captured)
        evidence['fit'] = fit
        # RDCH affine wire terms use Q13.
        checks['inverted X affine'] = (
            (fit['mode'], fit['points'], fit['protocol'], fit['baud'], fit['flags']) == (2, 4, 0, 0, 0) and
            all(abs(v - want) <= 128 for v, want in zip(
                fit['terms'], (-8192, 0, 8192, 0, 8192, 0))))
        checks['live USB pointer'] = at_tap(lines, 'fitted', True)
        if block is not None:
            mode, points, _, _, _, flags, state = struct.unpack_from('<7I', block)
            terms = struct.unpack_from('<6i', block, 28)
            evidence['block_22'] = dict(mode=mode, points=points, flags=flags, state=state, terms=terms)
            checks['block 22 same and live'] = (mode, points, flags & 6, state, terms) == (
                2, 4, 6, 1, fit['terms'])
        else:
            checks['block 22 same and live'] = False
        if kind == '98se':
            backup = value(lines, 'backup')
            damaged = value(lines, 'damaged')
            repaired = value(lines, 'repaired')
            restored = decode(repaired)
            reset = decode(value(lines, 'reset'))
            evidence.update(restored=restored, reset=reset)
            checks['bit flip and repair'] = (
                'E0 CLIENT exit REPAIR 0' in lines and captured == backup and
                damaged == backup[:-1] + bytes([backup[-1] ^ 1]) and
                repaired[:68] == backup[:68] and restored['revision'] == fit['revision'] + 1)
            checks['independent pointer moved'] = cursor(lines, 'mouse-before') != cursor(lines, 'mouse-after')
            checks['reset block 22 matches canonical'] = False
            if reset_block is not None:
                mode, points, _, _, _, flags, state = struct.unpack_from('<7I', reset_block)
                terms = struct.unpack_from('<6i', reset_block, 28)
                evidence['reset_block_22'] = dict(mode=mode, points=points, flags=flags,
                                                  state=state, terms=terms)
                checks['reset block 22 matches canonical'] = (mode, points, flags & 6, state, terms) == (
                    0, 0, 4, 1, (0,) * 6)
            checks['reset cleared the live fit'] = (
                'E0 CLIENT exit RESET 0' in lines and reset['mode'] == reset['points'] == 0 and
                reset['revision'] > restored['revision'] and at_tap(lines, 'reset', False))
    except (ValueError, struct.error) as error:
        checks['complete evidence'] = False
        evidence['error'] = str(error)
    return checks, evidence
