# SPDX-License-Identifier: GPL-2.0-or-later
"""Evaluate the three boot logs and the model actions they triggered."""

from client_judge import TAP, at_tap, decode, field

OFFER = 'E0 SETUP text This touch screen needs calibrating before it can be used.'
COMPLETE = 'E0 SETUP text Calibration complete.'


def ordered(lines, *expected):
    try:
        index = -1
        for marker in expected:
            if lines.count(marker) != 1:
                return False
            index = lines.index(marker, index + 1)
        return True
    except ValueError:
        return False


def judge(install, resumed, cold, played):
    checks = {
        'interactive install and restart': ordered(
            install, 'E0 SETUP install', 'E0 SETUP nonce absent',
            'E0 SETUP apply', 'E0 SETUP runonce', 'E0 SETUP restart') and OFFER not in install,
        'continuation offer and Complete': ordered(
            resumed, 'E0 SETUP resumed', OFFER, 'E0 SETUP accept-fit', COMPLETE,
            'E0 SETUP result 0', 'E0 SETUP service running'),
        'four targets and live tap': played == [0, 1, 2, 3, 'tap'],
        'no rig failure': all(not line.startswith('E0 SETUP error ')
                              for line in install + resumed + cold),
    }
    evidence = {}
    checks['volatile nonce'] = False
    checks['sealed four-point fit'] = False
    checks['live pointer after Apply'] = False
    try:
        raw = field(resumed, 'E0 SETUP nonce ')
        nonce = int(raw, 16)
        checks['volatile nonce'] = (
            0 < nonce <= 0xffffffff and
            ordered(resumed, OFFER, 'E0 SETUP nonce ' + raw, 'E0 SETUP accept-fit') and
            ordered(cold, 'E0 SETUP cold', 'E0 SETUP nonce absent'))
        evidence['nonce'] = nonce
    except ValueError:
        pass
    try:
        fit = decode(bytes.fromhex(field(resumed, 'E0 SETUP fit ')))
        evidence['fit'] = fit
        checks['sealed four-point fit'] = (
            (fit['mode'], fit['points']) == (2, 4) and
            all(abs(value - expected) <= 64 for value, expected in zip(
                fit['terms'], (-8192, 0, 8192, 0, 8192, 0))))
    except ValueError:
        pass
    try:
        checks['live pointer after Apply'] = at_tap(resumed, 'fitted', True)
    except ValueError:
        pass
    return checks, evidence
