# SPDX-License-Identifier: GPL-2.0-or-later
"""Write the Step A engine replay inputs beside this script."""

from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))


def hold_rows(sequence, lift=True):
    ms = 0
    # Include an explicit lift after the scheduled HOLD delays. The guest
    # keeps the last contact until it sends a separate release request.
    for step in (*sequence, '') if lift else sequence:
        if not isinstance(step, str):
            ms += round(step * 1000)
        elif not step:
            yield ms, -1, -1
        else:
            ident, tip, x, y = step.split(':')
            if (ident, tip) != ('1', '1'):
                raise ValueError(f'expected one tip-down contact: {step}')
            # i2c_hid_dev.c uses logical range 0..4095 for these frames.
            # twhid.c scale() truncates the result in engine units.
            yield ms, int(x) * 65535 // 4095, int(y) * 65535 // 4095


def fixtures():
    from run_stepa import GATE_POLL, HOLD, HOLD_END, HOLD_NUDGE, HOLD_SECONDS, frame

    # Preserve the original tap and slow second contact independently of HOLD.
    start = (9000, 10000)
    rejected = [frame(start), 0.07, '', 0.13, frame(start)]
    for i in range(1, 46):
        rejected.extend((0.15, frame((9000 + 1500 * i / 45, 10000 + 1100 * i / 45))))
    rejected.append(0.05)

    # Nominal read timing: the opening jump arrives on the next poll.
    held = [HOLD[0], GATE_POLL, *HOLD[1:]]
    held.append(HOLD_SECONDS - sum(step for step in held if not isinstance(step, str)))
    # The old ramp has already ended at the first read. Later nudges remain
    # within slop of that first sample, so the engine enters HELD.
    starved = [0.19, frame(HOLD_END), 0.9, frame(HOLD_NUDGE), 5.91, frame(HOLD_END)]

    header = '# SPDX-License-Identifier: GPL-2.0-or-later\r\n'
    return {
        name: header + ''.join(f'{ms},{x},{y}\r\n' for ms, x, y in rows)
        for name, rows in (
            ('held-drag.csv', hold_rows(held)),
            ('rejected-slow-stimulus.csv', hold_rows(rejected)),
            ('old-starved-hold.csv', hold_rows(starved, lift=False)),
        )
    }


if __name__ == '__main__':
    for name, contents in fixtures().items():
        HERE.joinpath(name).write_bytes(contents.encode('ascii'))
