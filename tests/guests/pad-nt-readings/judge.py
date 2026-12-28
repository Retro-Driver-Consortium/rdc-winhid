# SPDX-License-Identifier: GPL-2.0-or-later
"""The checks of a pad reading (README.md): JOYPROBE's lines against the pad
simulator's pattern, which walks every button, the hat and both ends of every
axis."""
import re

BUTTONS = 11            # a wired Xbox 360-protocol pad with the Guide button
FULL = 6554             # an end is reached within a tenth of 0..65535


def check(lines, ex):
    """[(name, ok, detail)] for the JOY lines; ex: joyGetPosEx is exported
    (NT 3.51 and 4.0)."""
    out = []

    def add(name, ok, detail=''):
        out.append((name, bool(ok), detail))

    text = [l.strip() for l in lines]
    head = next((l for l in text if l.startswith('JOY devs ')), '')
    add('probe', head == f'JOY devs 2 ex {int(ex)}', head)
    caps = next((l for l in text if l.startswith('JOY caps 0 ')), '')
    m = re.match(r'JOY caps 0 rc 0 name "Game Pad \(RDC\)" x 0 65535 buttons (\d+) ', caps)
    add('caps', m and int(m.group(1)) == BUTTONS, caps)
    seen = next((l for l in text if l.startswith('JOY seen 0 ')), '')
    m = re.match(r'JOY seen 0 samples (\d+) errors (\d+) last \d+ buttons ([0-9a-f]{8}) povs (\d+)((?: \d+)*)$', seen)
    add('samples', m and int(m.group(1)) > 100 and int(m.group(2)) == 0, seen)
    want = (1 << BUTTONS) - 1 if ex else 0xF
    add('buttons', m and int(m.group(3), 16) == want, seen)
    povs = {int(v) for v in m.group(5).split()} if m else set()
    add('pov', povs == ({0, 9000, 18000, 27000, 65535} if ex else set()), seen)
    for axis in range(6 if ex else 3):
        row = next((l for l in text if l.startswith(f'JOY axis 0 {axis} ')), '')
        parts = row.split()
        lo, hi = (int(parts[4]), int(parts[5])) if len(parts) == 6 else (None, None)
        if axis == 5:           # no sixth axis on this pad: it stays centred
            add('axis-5', lo == hi == 32768, row)
        else:
            add(f'axis-{axis}', lo is not None and lo <= FULL and hi >= 65535 - FULL, row)
    second = next((l for l in text if l.startswith('JOY seen 1 ')), '')
    add('second-empty', re.match(r'JOY seen 1 samples 0 errors \d+ last 167 ', second), second)
    return out
