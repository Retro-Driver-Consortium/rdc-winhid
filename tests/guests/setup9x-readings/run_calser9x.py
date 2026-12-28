# SPDX-License-Identifier: GPL-2.0-or-later
# The serial reading of run_serial9x.py with calibration between the installed
# start and the removal (record 0013 sections 5.4 and 6): an Elo controller on
# COM2 behind a shifted panel (calstep9x.py, which says what a PASS claims).
# Boots: calibrate with a tap before and three after; the same three after a
# restart; an abandoned capture; Reset before any touch; after a restart no
# pointer, then calibrate again and tap, which shows the controller was fed.
import re
import sys

import calstep9x as cal
import run_serial9x as serial
import run_setup9x as base

# boot: [(step, how a tap is judged)]
STEPS = {
    'calibrate': [('tap:far1', 'none'), ('cal', None), ('store:stored', None), ('tap:far2', 'at'),
                  ('tap:left1', 'at'), ('tap:mid1', 'at')],
    'restarted': [('tap:far3', 'first'), ('tap:left2', 'at'), ('tap:mid2', 'at')],
    'dropped': [('store:held', None), ('abandon', None), ('store:after', None), ('tap:left3', 'at'),
                ('tap:mid4', 'at')],
    # Reset before any touch of this start.
    'reset': [('store:full', None), ('reset:cold', None), ('store:cleared', None), ('tap:far4', 'none')],
    # Two: the first after a start may be used up whatever the fit is.
    'redone': [('tap:far5', 'none'), ('tap:left5', 'none'), ('cal', None), ('store:again', None), ('tap:left4', 'at'), ('tap:mid3', 'at')],
}
ORDER = ('before', 'install', 'installed', *STEPS, 'uninstall', 'removed')
BOOTS = {tag: serial.BOOTS.get(tag, (None, None)) for tag in ORDER}
PORT = 9                    # of the job's port block, after the runner's own


def batch(tag, guest):
    if tag not in STEPS:
        return serial.batch(tag, guest)
    body = [line for step, _ in STEPS[tag] for line in cal.lines(step)]
    return '\n'.join(['@echo off', 'set XC=%1', r'set RS=%XC%:\RDCSTAGE.EXE', f'echo E0 BEGIN {tag}>COM1',
                      *body, f'echo E0 END {tag}>COM1', 'goto off', ':fail', f'echo E0 ERROR {tag}>COM1',
                      ':off', 'echo E0 POWEROFF>COM1', 'start %RS% restart', ''])


def judge(serials, played, exits):
    checks = serial.judge(serials, played, exits)

    def check(name, ok, detail=''):
        checks[name] = {'status': 'PASS' if ok else 'FAIL', 'detail': '' if ok else str(detail)[:400]}

    # A short or cut off reading is no calibration reading, live or saved.
    check('before.whole', all(tag in serials for tag in ORDER), [tag for tag in ORDER if tag not in serials])
    for tag, steps in STEPS.items():
        cal.judge(base.Capture(serials.get(tag, '')), played, steps, check, tag)
    return checks


# The port of COM2's socket, from the parsed or the plain form of --port.
TOUCH_PORT = next((int(a.split('=', 1)[1] if '=' in a else sys.argv[n + 1]) for n, a in enumerate(sys.argv)
                   if a == '--port' or a.startswith('--port=')), -PORT) + PORT


def answer(what):
    def run(reading, q, tag, log):
        feed = cal.Serial(TOUCH_PORT)
        try:
            cal.Host(reading, q, feed, log, tag).want(what)
        finally:
            feed.close()
    return run


for tag, steps in STEPS.items():
    for step, _ in steps:
        kind, _, name = step.partition(':')
        if kind == 'tap':
            base.WANTS[f'tap-{name}'] = answer(f'tap-{name}')
        elif kind in ('cal', 'abandon'):
            base.WANTS[kind] = answer(kind)
        elif kind == 'reset':
            base.WANTS[f'reset-{name}'] = answer(f'reset-{name}')

base.BOOTS = serial.BOOTS = BOOTS
base.batch = batch
base.judge_setup = judge
# COM2 is a socket the host writes the controller's reports into.
base.EXTRA_QEMU[:] = ['-chardev', 'socket,id=touch,host=127.0.0.1,port=%d,server=on,wait=off' % TOUCH_PORT,
                      '-serial', 'chardev:touch']
base.ONCE.update(STEPS)

if __name__ == '__main__':
    # A shortened reading would pass without a calibration.
    if any(a.startswith(('--until', '--repeat')) for a in sys.argv[1:]):
        sys.exit('the calibration reading runs whole')
    sys.exit(base.main())
