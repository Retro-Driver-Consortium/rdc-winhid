# SPDX-License-Identifier: GPL-2.0-or-later
"""The calibration reading's judge, without a guest."""

import calpanel as c


def block(kind, shift=0):
    w, h = 640, 480
    lines = [f'screen {w} {h}']
    for name in ('tap', 'drag'):
        if kind == 'silent':
            lines += [f'begin {name} 80 60', f'end {name} 80 60']
            continue
        a, b = (c.TAP, c.TAP) if name == 'tap' else c.DRAG
        a = (round(a[0] * (w - 1)) + shift, round(a[1] * (h - 1)))
        b = (round(b[0] * (w - 1)) + shift, round(b[1] * (h - 1)))
        lines += [f'begin {name} 80 60', f'WM_MOUSEMOVE {a[0]} {a[1]}',
                  f'WM_LBUTTONDOWN {a[0]} {a[1]}', f'WM_MOUSEMOVE {b[0]} {b[1]}',
                  f'WM_LBUTTONUP {b[0]} {b[1]}',
                  f'end {name} {b[0]} {b[1]}']
    return '\n'.join(lines + ['probe-end']) + '\n'


def logs(**change):
    good = {boot: ''.join(block(k) for k in kinds) for boot, kinds in c.EXPECTED.items()}
    good.update(change)
    return good


def main():
    assert all(c.judge(logs()).values())
    # A pointer that moved and came back was not silent, and a drag moves.
    away = block('silent').replace('end tap 80 60', 'WM_MOUSEMOVE 9 9\nend tap 80 60')
    assert not c.silent(c.probes(away)[0])
    still = c.probes(block('placed'))[0]
    still['drag'] = (still['drag'][0], still['drag'][1],
                     [e for e in still['drag'][2] if e[0] != 'WM_MOUSEMOVE'])
    assert not c.placed(still)
    strayed = c.probes(block('placed'))[0]
    strayed['drag'] = (strayed['drag'][0], (1, 1), strayed['drag'][2])
    assert not c.placed(strayed)
    for bad in (dict(install=block('placed')), dict(calibrate=block('placed') * 2),
                dict(calibrate=block('silent') * 2),
                dict(calibrate=block('silent') + block('placed', 40)),
                dict(kept=block('placed') * 2), dict(noframes=block('silent') + block('placed'))):
        assert not all(c.judge(logs(**bad)).values()), bad
    # The panel is skewed: its reading is not the screen position.
    assert c.raw(0, 0) == (520, 3580) and c.raw(1, 1) == (3420, 530)
    assert len(c.packet(0.5, 0.5, True)) == 10
    print('calibration panel judge: passed')


if __name__ == '__main__':
    main()
