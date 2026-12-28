# SPDX-License-Identifier: GPL-2.0-or-later
"""The skewed serial panel of the calibration reading, and its judge.

No guest needed: the runner imports this and test_calpanel.py checks it."""

import re
import struct

# Record 0013 section 6.1: targets in monitor-local units, top left, top
# right, bottom left, bottom right.
TARGETS = ((8192, 8192), (57343, 8192), (8192, 57343), (57343, 57343))
# Screen fractions the checks touch.
TAP = (0.30, 0.62)
DRAG = ((0.22, 0.30), (0.72, 0.58))


def raw(fx, fy):
    """The panel's 12-bit reading at screen fraction (fx, fy): offset,
    narrower than the screen and mirrored in Y."""
    return round(520 + fx * 2900), round(3580 - fy * 3050)


def packet(fx, fy, touch):
    # ELO SmartSet, as the serial reading sends it.
    x, y = raw(fx, fy)
    report = struct.pack('<2sBHHH', b'UT', 1 if touch else 4, x, y, 0x80)
    return report + bytes([(0xaa + sum(report)) & 255])


def touch(fx, fy, count=8):
    """A still touch and its lift."""
    return [packet(fx, fy, True)] * count + [packet(fx, fy, False)]


def target(index):
    x, y = TARGETS[index]
    return touch(x / 65535, y / 65535, 12)


def phase(name):
    if name == 'tap':
        return touch(*TAP, count=2)
    (ax, ay), (bx, by) = DRAG
    return [packet(ax + (bx - ax) * i / 12, ay + (by - ay) * i / 12, True)
            for i in range(13)] + [packet(bx, by, False)]


EVENT = re.compile(r'(WM_[A-Z]+) (-?\d+) (-?\d+)')


def probes(log):
    """One entry per finished probe run in a boot's COM2 log."""
    found = []
    for block in re.split(r'^probe-end$', log, flags=re.M)[:-1]:
        screen = re.findall(r'^screen (\d+) (\d+)$', block, re.M)
        entry = {'screen': tuple(map(int, screen[-1])) if screen else None}
        for name in ('tap', 'drag'):
            m = re.findall(rf'^begin {name} (\d+) (\d+)\n(.*?)^end {name} (\d+) (\d+)$',
                           block, re.M | re.S)
            if m:
                x, y, body, ex, ey = m[-1]
                entry[name] = ((int(x), int(y)), (int(ex), int(ey)),
                               [(k, int(a), int(b)) for k, a, b in EVENT.findall(body)])
        found.append(entry)
    return found


def near(point, fraction, size):
    return all(abs(p - f * (s - 1)) <= max(8, s * 0.03)
               for p, f, s in zip(point, fraction, size))


def silent(probe):
    """No pointer movement and no button from the panel."""
    # A window that appears under a still pointer is told of a move there.
    return all(name in probe and probe[name][0] == probe[name][1] and
               all(e[0] == 'WM_MOUSEMOVE' and e[1:] == probe[name][0]
                   for e in probe[name][2])
               for name in ('tap', 'drag'))


def placed(probe):
    """The touches arrive where they were made."""
    size = probe.get('screen')
    if not size or 'tap' not in probe or 'drag' not in probe:
        return False
    start, end, events = probe['tap']
    buttons = [(k, x, y) for k, x, y in events if 'BUTTON' in k]
    if [b[0] for b in buttons] != ['WM_LBUTTONDOWN', 'WM_LBUTTONUP']:
        return False
    if not all(near(b[1:], TAP, size) for b in buttons) or not near(end, TAP, size):
        return False
    start, end, events = probe['drag']
    at = [i for i, e in enumerate(events) if 'BUTTON' in e[0]]
    if [events[i][0] for i in at] != ['WM_LBUTTONDOWN', 'WM_LBUTTONUP']:
        return False
    down, up = events[at[0]], events[at[1]]
    if not near(end, DRAG[1], size):
        return False
    return (near(down[1:], DRAG[0], size) and near(up[1:], DRAG[1], size) and
            any(e[0] == 'WM_MOUSEMOVE' and e[1:] != down[1:]
                for e in events[at[0] + 1:at[1]]))


# Per boot, what each probe run in order must show.
EXPECTED = {
    'install': ('silent',),                       # no driver yet
    'fenced': ('silent', 'silent'),               # auto: touches, no fit
    'calibrate': ('silent', 'placed'),            # before the fit, after it
    'kept': ('placed', 'placed', 'placed'),       # restart, reset, abandoned
    'noframes': ('silent', 'silent'),             # nothing on the line
}


def judge(logs):
    checks = {}
    for boot, log in logs.items():
        found = probes(log)
        want = EXPECTED[boot]
        checks[boot + '-probes'] = len(found) == len(want)
        for i, (kind, probe) in enumerate(zip(want, found)):
            checks[f'{boot}-{i}-{kind}'] = (silent if kind == 'silent' else placed)(probe)
    return checks
