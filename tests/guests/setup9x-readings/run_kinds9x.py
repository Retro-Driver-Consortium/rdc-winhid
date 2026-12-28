# SPDX-License-Identifier: GPL-2.0-or-later
"""Read the choice by device kind of the 95 and 98-me SETUP.EXE in one guest
(record 0033 section 5.1), on the rig of run_setup9x.py and with its
arguments.

Each boot first reads what the run before it left, then runs Setup. The
`before` boot also opens the dialog, without consent, for its picture. With
RDC_PAD_PORT set to the port of the game pad simulator of
rdc-usb-function-drivers (tests/pads/rdcupdem.py), the guest has a UHCI
controller and that pad, and the shorter game pad sequence is run.
"""
import os
from pathlib import Path
import re
import sys

import run_setup9x as rs
from judge import Capture, positions

PAD = os.environ.get('RDC_PAD_PORT')
DROP = '/DROP:TOUCHPAD,MOUSE'
ADD = '/ADD:TOUCHPAD,MOUSE'
MOU = r'%windir%\SYSTEM\RDCMOU.DRV'
# boot: (state it must start in, switches of its Setup run or None, cut)
PLAN = {
    'before': ('absent', None, None),
    'install': ('absent', '', None),
    'drop-tp': ('full', '/DROP:TOUCHPAD', None),
    'add-tp': ('notp', '/ADD:TOUCHPAD', None),
    'cut-drop': ('full', DROP, (MOU, 'gone', 0)),
    'redo-drop': ('any', DROP, None),
    'cut-add': ('none', ADD, (MOU, 'there', 0)),
    'redo-add': ('any', ADD, None),
    'drop-all': ('full', '/DROP:ALL', None),
    'removed': ('removed', None, None),
}
if PAD:
    PLAN = {'before': ('absent', None, None), 'install': ('absent', '', None),
            'drop': ('full', DROP, None), 'add': ('none', ADD, None), 'added': ('full', None, None)}

rs.BOOTS = {tag: ('KIT1' if switches is not None else None, cut) for tag, (_, switches, cut) in PLAN.items()}
rs.REMOVED = tuple(tag for tag in ('removed',) if tag in PLAN)
rs.NODES = ('before', *rs.REMOVED)
rs.CHECKED = {}
plain_batch = rs.batch


def batch(tag, guest):
    text = plain_batch(tag, guest)
    switches = PLAN[tag][1]
    if switches:
        text = text.replace('/yes /nopause', f'/yes /nopause {switches}')
    path = r'C:\E0\KEY.REG'
    lines = [f'if exist {path} del {path}', f'start /w regedit /e {path} "HKEY_LOCAL_MACHINE\\Software\\RDC\\WinHid"',
             '%RS% delay 1500', f'call %XC%:\\E0SEND.BAT settings {path}']
    head = f'echo E0 BEGIN {tag}>COM1\n'
    text = text.replace(head, head + '\n'.join(lines) + '\n', 1)
    if tag == 'before':
        exe = rf'%XC%:\KIT1\{rs.FOLDER[guest]}\SETUP.EXE'
        look = [f'start {exe} /log C:\\E0\\DIALOG.LOG', '%RS% delay 30000', 'echo E0 WANT still>COM1',
                '%RS% delay 10000']
        end = f'echo E0 END {tag}>COM1'
        text = text.replace(end, '\n'.join(look) + '\n' + end, 1)
    return text


def value(record, key):
    found = re.search(rf'^{key}=(.*?)\s*$', record, re.M)
    return found.group(1) if found else ''


def judge(serials, played, exits):
    boots = {tag: Capture(serials.get(tag, ''), played=tuple(played.get(tag, ()))) for tag in PLAN}
    checks = {}

    def check(name, ok, detail=''):
        checks[name] = {'status': 'PASS' if ok else 'FAIL', 'detail': '' if ok else str(detail)}

    for tag, boot in boots.items():
        if tag not in serials:
            continue
        state, switches, cut = PLAN[tag]
        if cut:
            check(f'{tag}.power', boot.has('E0 DONE cut-armed') and exits.get(tag) == rs.CUT_EXIT
                  and not boot.has('E0 DONE cut-missed'), exits.get(tag))
        else:
            check(f'{tag}.complete', boot.phase_completed(tag, '9x') and exits.get(tag) == 0, exits.get(tag))
            good, events = boot.events('drag')
            check(f'{tag}.pointer', good and len(set(positions(events))) > 5, len(events))
        if switches is not None and not cut:
            code = boot.exit('setup')
            check(f'{tag}.setup', code in (0, 3), f'exit {code}')
        ini = (boot.block('system-ini') or '').lower()
        ours = 'mouse.drv=rdcmou.drv' in ini
        served = 'RDCHID.VXD' in [name.upper() for name in rs.mouse_loaders(boot)]
        check(f'{tag}.binding', '[boot]' in ini and served == ours, f'loader {served} mouse.drv {ours}')
        record = boot.block('record') or ''
        kinds, options = value(record, 'Kinds').split(','), boot.block('settings') or ''
        seen = f'mouse.drv ours {ours} Kinds={value(record, "Kinds")} Declined={value(record, "Declined")} ' \
               f'NOTP {"NOTP" in options}'
        if state == 'full':
            check(f'{tag}.state', ours and {'TOUCHPAD', 'MOUSE'} <= set(kinds) and 'NOTP' not in options, seen)
        elif state == 'notp':
            # The pad is known as one once its driver has run: Mice then has no
            # device on the PS/2 port, which goes back to Windows.
            check(f'{tag}.state', 'MOUSE' in kinds and 'TOUCHPAD' not in kinds
                  and 'TOUCHPAD' in value(record, 'Declined') and (not ours or 'NOTP' in options), seen)
        elif state == 'none':
            check(f'{tag}.state', not ours and not {'TOUCHPAD', 'MOUSE'} & set(kinds)
                  and not re.search(r'RDCMOU +DRV|RDCWHL +EXE', boot.block('system-dir') or '', re.I), seen)
        elif state == 'removed':
            check(f'{tag}.files', rs.version_set(boot) == 0 and rs.folder_empty(boot)
                  and not rs.left_files(boot.block('system-dir') or ''), 'files left')
            check(f'{tag}.ini', all((boot.block(name) or '').strip() == 'same'
                                    for name in ('system-ini-back', 'win-ini-back')), 'an INI file is not as before')
    return checks


def finish(folder, result, save=True):
    serials = {tag: rs.serial_text((folder / f'serial-{tag}.log').read_bytes())
               for tag in PLAN if (folder / f'serial-{tag}.log').is_file()}
    checks = result['checks'] = judge(serials, result['played'], result['exits'])
    for name, lines in result.get('disks', {}).items():
        fault = rs.disk_fault(lines, name == 'cut-drop')
        checks[f'{name}.disk'] = {'status': 'FAIL' if fault else 'PASS', 'detail': fault or ''}
    # A short reading (--until) is judged by the boots it was asked for.
    tags = list(PLAN)
    asked = tags[:tags.index(result.get('until') or tags[-1]) + 1]
    missing = [tag for tag in asked if tag not in serials]
    bad = missing + [name for name, row in checks.items() if row['status'] != 'PASS']
    result['verdict'] = 'FAIL' if bad or result['error'] else 'PASS'
    if save:
        (folder / 'result.json').write_text(rs.json.dumps(result, indent=2) + '\n', encoding='ascii')
    for name, row in checks.items():
        print(row['status'], name, row['detail'])
    print('not run:', ' '.join(missing) or 'none')
    print('error', result['error'])
    print('VERDICT', result['verdict'])
    return int(result['verdict'] != 'PASS')


rs.batch, rs.judge_setup, rs.finish = batch, judge, finish


def plug_pad():
    """A UHCI controller with the simulated pad, on the shared rig's machine."""
    sys.path.insert(0, sys.argv[sys.argv.index('--shared') + 1])
    import run_e0
    plain = run_e0.Reading.qemu_args

    def qemu_args(self, tag):
        return plain(self, tag) + ['-device', 'piix3-usb-uhci,id=uh', '-chardev',
                                   f'socket,id=pad,host=127.0.0.1,port={PAD}', '-device',
                                   'usb-redir,chardev=pad,bus=uh.0']

    run_e0.Reading.qemu_args = qemu_args


if __name__ == '__main__':
    if PAD and '--shared' in sys.argv:
        plug_pad()
    sys.exit(rs.main())
