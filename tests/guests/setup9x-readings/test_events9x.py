#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
import json
import tempfile
import unittest
from pathlib import Path

from events9x import TAGS, again, main, read, series


def log(waits=(), forced=False, asked=100, end=None, hole=None, exit='exit 0', drop=(), save=None, more=()):
    """A start from 0 to its request at asked; events wait in the seconds of waits."""
    end = end if end is not None else asked + (301 if forced else 12)
    rows = [(0, 'mark E0 BOOT 9x'), (0, 'mark E0 BEGIN cout1'), (1, "task ['0x1000']"), (30, 'mark E0 SETUP start'),
            (60, 'mark E0 EXIT setup =3'), (asked - 1, 'mark E0 END cout1'), (asked, 'mark E0 POWEROFF')]
    for t in range(1, int(end)):
        if not (hole and hole[0] <= t < hole[1]):
            rows += [(t + 0.5, f'events {6 if t in waits else 0}'), (t + 0.6, 'read')]
    rows += list(more)
    if save:
        rows += [(save[0], 'held'), (save[1], 'goes on')]
    rows.append((end, 'forced' if forced else exit))
    return '\n'.join(f'{t:.2f} {x}' for t, x in sorted(rows, key=lambda r: r[0]) if not any(d in x for d in drop))


def series_of(folder):
    return series(folder, lambda _, result: result['checks'])[:3]


class Events(unittest.TestCase):
    def test_restart(self):
        self.assertEqual(read(log(), 'cout1')['restart'], 'Windows ended')
        self.assertEqual(read(log(forced=True), 'cout1')['restart'], 'did not come')
        got = read(log(end=405), 'cout1')           # how long after the marker is told, not judged
        self.assertEqual((got['restart'], got['after']), ('Windows ended', 305))
        self.assertEqual(read(log(end=80), 'cout1')['restart'], 'before it was asked for')
        got = read(log(forced=True, end=398), 'cout1')      # the runner's limit ends it, the time is told
        self.assertEqual((got['restart'], got['after']), ('did not come', 298))
        self.assertIn('ended with exit 3', read(log(exit='exit 3'), 'cout1')['restart'])
        self.assertEqual(read(log(drop=('E0 END',)), 'cout1')['restart'], 'Windows ended (the batch did not get to its end)')
        self.assertEqual(read(log(drop=('E0 END',), forced=True), 'cout1')['restart'], 'did not come (the batch did not get to its end)')
        self.assertEqual(read(log(drop=('E0 BEGIN',)), 'cout1')['restart'], 'not one whole start')
        # the runner stopped in a sample: the samples before still tell, and the request is counted
        got = read(log(waits=range(35, 50), drop=('exit 0',)), 'cout1')
        self.assertEqual((got['restart'], got['cut'], got['open']), ('not known: the end was not recorded', True, True))
        self.assertIn('in 15 samples over 14 s', got['waiting'])
        # Setup never came back: the restart was not asked for, the samples still tell
        got = read(log(waits=range(40, 500), exit='timeout', end=200, drop=('E0 END', 'E0 POWEROFF', 'E0 EXIT')), 'cout1')
        self.assertEqual(got['restart'], 'not known: the time limit of the run')
        self.assertEqual(read(log(end=90, exit='exit 3', drop=('E0 END', 'E0 POWEROFF')), 'cout1')['restart'], 'was never asked for (exit 3)')
        self.assertIn('begun after "E0 SETUP start"', got['waiting'])
        self.assertEqual(read(log() + '\n120.00 mark E0 BEGIN cout1', 'cout1')['restart'], 'not one whole start')

    def test_waiting(self):
        self.assertEqual(read(log(), 'cout1')['waiting'], 'no')
        self.assertEqual(read(log(waits=range(35, 42)), 'cout1')['waiting'], 'in 7 of 111 samples, none 10 s after the first of its row')
        self.assertIn('in 15 of 111 samples: in 15 samples over 14 s, at most 16 s, and then none', read(log(waits=range(35, 50)), 'cout1')['waiting'])
        self.assertIn('after "E0 SETUP start"', read(log(waits=range(40, 500), forced=True), 'cout1')['waiting'])
        self.assertIn('after "E0 EXIT setup =3"', read(log(waits=range(70, 500), forced=True), 'cout1')['waiting'])
        self.assertIn('after "E0 POWEROFF"', read(log(waits=range(105, 500), forced=True), 'cout1')['waiting'])
        # read right after the sample, the marker can be the older one
        self.assertIn('after "E0 EXIT setup =3" or after "E0 NEW"',
                      read(log(waits=range(70, 500), forced=True, more=[(70.55, 'mark E0 NEW')]), 'cout1')['waiting'])
        self.assertIn('after "E0 EXIT setup =3" or after "E0 NEW"',
                      read(log(waits=range(70, 500), forced=True, more=[(69.55, 'mark E0 NEW')]), 'cout1')['waiting'])
        self.assertNotIn('NEW', read(log(waits=range(70, 500), forced=True, more=[(70.65, 'mark E0 NEW')]), 'cout1')['waiting'])
        self.assertIn('its begin not known: the first sample has events', read(log(waits=range(1, 500), forced=True), 'cout1')['waiting'])
        # a marker between the last sample without and the first one with events
        self.assertIn('after "E0 EXIT setup =3" or after "E0 END cout1", "E0 POWEROFF"',
                      read(log(waits=range(100, 500), hole=(98, 100), forced=True), 'cout1')['waiting'])
        # the time the guest stood still is no waiting for the restart
        self.assertEqual(read(log(waits=range(80, 500), forced=True, asked=100, save=(110, 150)), 'cout1')['after'], 261)
        # a stretch that ended is told too
        got = read(log(waits=[*range(40, 90), *range(105, 500)], forced=True), 'cout1')['waiting']
        self.assertIn('; before that in 50 samples over 49 s, at most 51 s, and then none, begun after "E0 SETUP start"', got)
        # and a single sample beside a long stretch is counted
        self.assertIn('in 16 of 111 samples: in 15 samples over 14 s', read(log(waits=[5, *range(35, 50)]), 'cout1')['waiting'])
        # a break starts it anew
        self.assertIn('after "E0 POWEROFF"',
                      read(log(waits=[*range(40, 90), *range(105, 500)], forced=True), 'cout1')['waiting'])

    def test_holes(self):
        def hole(text):
            got = read(text, 'cout1')
            self.assertTrue(got.get('open', True), got)
            return got['waiting']

        self.assertIn('no; NOT KNOWN for 11 s after "E0 SETUP start"', hole(log(hole=(40, 50))))
        self.assertEqual(hole(log(hole=(1, 500))), 'not known; no sample after the host had read the marker of the request')
        self.assertEqual(hole(log(hole=(1, 500), end=90, drop=('E0 END', 'E0 POWEROFF'))), 'not known')
        self.assertIn('NOT KNOWN', hole(log(hole=(390, 402), forced=True)))
        # what the samples show beside a hole is told
        got = hole(log(waits=[*range(35, 55), *range(105, 500)], hole=(70, 80), forced=True))
        self.assertIn('to the last sample (after "E0 POWEROFF"), begun after "E0 POWEROFF"; before that in 20 samples over 19 s, at most 21 s, and then none, begun after "E0 SETUP start"', got)
        self.assertIn('NOT KNOWN for 11 s after "E0 EXIT setup =3"', got)
        # one that begins in a hole or ends in one says so
        self.assertIn('its begin not known: nothing was read just before', hole(log(waits=range(45, 500), hole=(40, 50), forced=True)))
        self.assertIn('and then a hole', hole(log(waits=range(35, 60), hole=(50, 60))))
        # events on both sides of a hole can be one waiting: no longest time is said of either
        self.assertNotIn('at most', hole(log(waits=range(35, 90), hole=(50, 70), asked=100)))
        # a hole while the guest stood still for a part of it: that part is no time
        self.assertIn('NOT KNOWN for 11 s after', hole(log(hole=(40, 60), save=(45, 55))))
        # the guest stood still: no hole, and no longer waiting
        got = read(log(waits=range(35, 500), hole=(46, 60), save=(46, 60), forced=True), 'cout1')
        self.assertFalse(got['open'])
        self.assertIn('begun after "E0 SETUP start"', got['waiting'])
        self.assertIn('NOT KNOWN', hole(log(waits=range(35, 500), hole=(46, 60), save=(46, 50), forced=True)))
        self.assertIn(', none 10 s after the first of its row', read(log(waits=range(103, 500), hole=(104, 109), save=(104, 109)), 'cout1')['waiting'])
        self.assertEqual(hole(log(hole=(1, 12))), 'no; NOT KNOWN for the first 12 s')
        # the first sample has events already: they can be as old as the start
        lines = 'mark E0 BEGIN cout1', 'events 6', 'events 6', 'events 0'
        text = '\n'.join(f'{t:.2f} {x}' for t, x in zip((1, 4, 9, 13), lines))
        self.assertIn('in 2 samples over 5 s, and then none, its begin not known', read(text + '\n14.00 exit 0', 'cout1')['waiting'])
        # nor is it known how long before the end of a hole they came, or how long into one they stayed
        self.assertIn('over 10 s, and then none, its begin not known', hole(log(waits=range(50, 61), hole=(40, 50))))
        self.assertIn('over 10 s, and then a hole', hole(log(waits=range(50, 61), hole=(61, 71))))
        # the review's case: 99 and 103 s with events, none at 95 and 108
        lines = 'mark E0 BEGIN cout1', 'mark E0 SETUP start', 'events 0', 'events 6', 'events 6', 'events 0'
        text = '\n'.join(f'{t:.2f} {x}' for t, x in zip((90, 91, 95, 99, 103, 108), lines))
        self.assertEqual(read(text + '\n109.00 mark E0 END cout1\n110.00 mark E0 POWEROFF\n111.00 exit 0', 'cout1')['waiting'],
                         'in 2 of 4 samples: in 2 samples over 4 s, at most 13 s, and then none, begun after "E0 SETUP start" or after a later step'
                         '; no sample after the host had read the marker of the request')

    def test_restart_boundary(self):
        lines = ['1.00 mark E0 BEGIN cout1', '2.00 mark E0 SETUP start', '2.50 events 0', '2.60 read',
                 *(f'{t}.00 events 6\n{t}.10 read' for t in range(3, 17)), '17.00 mark E0 END cout1',
                 '18.00 mark E0 POWEROFF']
        for end, open_ in (('20.00 exit 0', False), ('400.00 forced', True), ('20.00 exit 3', True)):
            for waits in (True, False):             # said whether there is a stretch to tell or none
                text = '\n'.join([*lines, end])
                got = read(text if waits else text.replace('events 6', 'events 0'), 'cout1')
                self.assertIn('no sample after the host had read the marker of the request', got['waiting'])
                self.assertEqual('to the last sample (after "E0 SETUP start")' in got['waiting'], waits and end[0] == '2')
                self.assertEqual(got['open'], open_)
        got = read('\n'.join([*lines, '19.00 events 6', '20.00 exit 0']), 'cout1')
        self.assertIn('to the last sample (after "E0 POWEROFF"), begun after "E0 SETUP start"', got['waiting'])
        self.assertNotIn('no sample after', got['waiting'])

        # one clock tick for the sample and the marker: their order in the log counts
        text = '\n'.join([*lines[:-1], '18.00 events 0', lines[-1], '20.00 exit 0'])
        self.assertIn('no sample after', read(text, 'cout1')['waiting'])
        text = '\n'.join([*lines, '18.00 events 0', '20.00 exit 0'])
        self.assertNotIn('no sample after', read(text, 'cout1')['waiting'])
        # no word on how far the markers were read: no later step is named
        text = '\n'.join(['1.00 mark E0 BEGIN cout1', '2.00 events 0', '3.00 events 6', '6.00 mark E0 NEW',
                          *(f'{t}.00 events 6' for t in range(7, 18)), '18.00 exit 0'])
        got = read(text, 'cout1')['waiting']
        self.assertIn('begun after "E0 BEGIN cout1" or after a later step', got)
        self.assertNotIn('NEW" or', got)
        self.assertNotIn('or after "E0 NEW"', got)

    def test_checks_made_again(self):
        # what result.json says of System Restore is not taken: the start's own log is
        folder = self.whole(False)
        (folder / 'result.json').write_text(json.dumps({
            'control': False, 'removals': True, 'norestore': False, 'played': {}, 'exits': {}, 'error': None,
            'checks': {'cout1.system-restore': {'status': 'PASS', 'detail': 'on'}}}))
        export = 'E0 LOG-BEGIN {}\nREGEDIT4\n\n[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\RunServices]\n"*StateMgr"="{}"\n\nE0 LOG-END {}\n'
        for began, later, said, status in (('', 'x.exe', 'off', 'FAIL'), ('x.exe', '', 'on', 'PASS')):
            (folder / 'serial-cout1.log').write_bytes(('E0 BEGIN cout1\n' + ''.join(
                export.format(name, value, name) for name, value in (('was-runservices', began), ('runservices', later)))
                ).replace('\n', '\r\n').encode())
            got = again(folder, json.loads((folder / 'result.json').read_text()))['cout1.system-restore']
            self.assertEqual((got['detail'], got['status']), (said, status))
            self.assertIn(f'System Restore as it began: {said};', next(x for x in series(folder)[0] if x.startswith('cout1:')))
        (folder / 'serial-cout1.log').write_bytes(b'E0 BEGIN cout1\r\n')
        self.assertIn('System Restore as it began: not read', next(x for x in series(folder)[0] if x.startswith('cout1:')))

    def test_no_setup(self):
        """A control start is one only when nothing of RDC was there, as Me lists it."""
        import run_usbtouch9x
        def listing(folder, rows=''):
            return f' Volume in drive C has no label\n Directory of C:\\{folder}\n{rows}\n                    3,648,360,448 bytes free'
        clean = {'was-drivers': listing('WINDOWS\\SYSTEM32\\DRIVERS'), 'was-system': listing('WINDOWS\\SYSTEM'),
                 'was-inf': listing('WINDOWS\\INF'), 'was-folder': listing(''), 'was-system-ini': '[boot]\n[386Enh]\nmouse=*vmouse',
                 'class-mouse': '[HKEY_LOCAL_MACHINE\\System\\Class\\Mouse\\0000]\n"DriverDesc"="Standard PS/2 Port Mouse"', 'was-runservices': 'REGEDIT4\n\n[HKEY_LOCAL_MACHINE\\Software\\RunServices]\n"*StateMgr"="x"'}
        both = 'E0 LOG-MISSING was-record C:\\RDCHID\\RDCH9X.REC\nE0 LOG-MISSING record C:\\RDCHID\\RDCH9X.REC\n'
        def shown(tag='cin1', pause='E0 SETUP start\nE0 EXIT setup =none \n', missing='E0 LOG-MISSING was-record C:\\RDCHID\\RDCH9X.REC\nE0 LOG-MISSING record C:\\RDCHID\\RDCH9X.REC\n', **changed):
            blocks = {**clean, **{k.replace('_', '-'): v for k, v in changed.items()}}
            text = f'E0 BOOT 9x\nE0 BEGIN {tag}\n' + ''.join(f'E0 LOG-BEGIN {k}\n{v}\n\nE0 LOG-END {k}\n' for k, v in blocks.items() if v is not None) + pause + missing
            return run_usbtouch9x.judge({tag: text + f'E0 END {tag}\nE0 POWEROFF\n'}, {}, {tag: 0}, True, False, None, {tag: 1},
                                        True, False, False)[f'{tag}.no-setup']['status'] == 'PASS'
        self.assertTrue(shown())
        self.assertTrue(shown(was_inf=listing('WINDOWS\\INF', 'File not found').rsplit('\n', 1)[0]))
        self.assertTrue(shown(was_inf=listing('WINDOWS\\INF\\OTHER', 'OEM      INF         3,594  OEM.INF')))
        for name, rows in (('was_drivers', 'RDCTOUCH SYS       212,928  RDCTOUCH.SYS'), ('was_system', 'RDCHID   VXD       314,144  RDCHID.VXD')):
            self.assertFalse(shown(**{name: listing('WINDOWS\\SYSTEM' + ('32\\DRIVERS' if name == 'was_drivers' else ''), rows)}), name)
        self.assertFalse(shown(was_inf=listing('WINDOWS\\INF\\OTHER', 'RETROD~1 INF         3,594  Retro Driver ConsortiumRDCMOU.INF')))
        self.assertFalse(shown(was_folder=listing('RDCHID', 'SETUP    EXE       205,824  SETUP.EXE')))
        self.assertFalse(shown(was_folder=listing('', 'RDCHID         <DIR>  RDCHID')))
        self.assertFalse(shown(was_system_ini='[386Enh]\ndevice=rdchid.vxd'))
        self.assertFalse(shown(was_runservices=clean['was-runservices'] + '\n"RDCHMON"="x"'))
        self.assertFalse(shown(missing='', was_record='[Setup]'))
        self.assertFalse(shown(missing=''))
        self.assertFalse(shown(missing=both.replace('RDCH9X', 'WRONG')))
        self.assertFalse(shown(missing=both.split('\n')[0] + '\n'))           # Setup ran after the listings
        self.assertFalse(shown(missing=both, record='Phase=restart'))
        self.assertFalse(shown(missing=both + 'E0 EXIT setup =3\n'))
        self.assertFalse(shown(missing=both, setup_log='Result: 3'))
        self.assertFalse(shown(was_record='[Setup]\nPhase=done'))
        self.assertFalse(shown(class_mouse=clean['class-mouse'] + '\n"ProviderName"="Retro Driver Consortium"'))
        self.assertFalse(shown(was_folder=listing('RDCHID', 'PKG            <DIR>  PKG')))
        self.assertFalse(shown(missing=both, system_ini='[386Enh]\ndevice=rdchid.vxd'))        # later in the start
        for tag in ('cin1', 'cend', 'inbox'):
            for pause in ('', 'E0 SETUP start\n', 'E0 SETUP start\nE0 EXIT setup =none \n', 'E0 SETUP start\nE0 EXIT setup =3\n'):
                self.assertEqual(shown(tag=tag, pause=pause), 'none' in pause if tag == 'cin1' else not pause, (tag, pause))
        self.assertFalse(shown(tag='inbox', pause='', missing='', record='[Setup]\nPhase=done'))
        self.assertFalse(shown(tag='inbox', pause='', missing=both, record='[Setup]\nPhase=done'))
        self.assertFalse(shown(tag='inbox', pause='', missing=''))
        self.assertFalse(shown(tag='inbox', pause='', record='Path=C:\\RDCHID\\PKG'))
        for name in clean:                          # not read is not clean
            self.assertFalse(shown(**{name.replace('-', '_'): None}), name)

    def whole(self, control, drop=(), checks=None, result=True, starts=None):
        folder = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: [x.unlink() for x in folder.iterdir()] and folder.rmdir())
        for tag in ['inbox', *TAGS, 'cend']:
            if tag not in drop:
                (folder / f'events-{tag}.log').write_text(log().replace('cout1', tag))
        rows = {f'{tag}.{"no-setup" if control else "setup"}': {'status': 'PASS'} for tag in ['inbox', *TAGS, 'cend']}
        rows.update({f'{tag}.system-restore': {'status': 'PASS', 'detail': 'on'} for tag in TAGS})
        rows.update(checks or {})
        if result:
            (folder / 'result.json').write_text(json.dumps({'control': control, 'checks': rows, 'starts': {**{tag: 1 for tag in ('inbox', *TAGS, 'cend')}, **(starts or {})}}))
        return folder

    def test_series_with_a_stop(self):
        for samples in (True, False):
            folder = self.whole(False)
            text = log(forced=True, hole=None if samples else (1, 500)).replace('cout1', 'cout2')
            (folder / 'events-cout2.log').write_text(text)
            self.assertEqual(series_of(folder)[1:], (0 if samples else 1, 1))
        # a run that ended with the request still open is told apart
        for end, cut in (('timeout', 1), ('exit 3', 1), ('exit 0', 0)):
            folder = self.whole(False)
            (folder / 'events-cout2.log').write_text(log(exit=end).replace('cout1', 'cout2'))
            self.assertEqual(series(folder, lambda _, result: result['checks'])[1:], (cut, 0, cut))
        # also when the first try of the same file had ended well
        for end, cut in (('timeout', 1), ('exit 0', 0)):
            (folder / 'events-cout2.log').write_text('0.00 mark E0 BEGIN cout2\n5.00 exit 0\n' + log(exit=end).replace('cout1', 'cout2'))
            self.assertEqual(series(folder, lambda _, result: result['checks'])[1:], (1, 0, cut))
        # the first try had asked, the second had not
        (folder / 'events-cout2.log').write_text(log().replace('cout1', 'cout2') + '\n200.00 mark E0 BEGIN cout2\n300.00 timeout')
        self.assertEqual(series(folder, lambda _, result: result['checks'])[1:], (1, 0, 0))
        # the second try stopped in a sample, with its request in the log
        (folder / 'events-cout2.log').write_text('0.00 mark E0 BEGIN cout2\n5.00 exit 0\n' + log(drop=('exit 0',)).replace('cout1', 'cout2'))
        self.assertEqual(series(folder, lambda _, result: result['checks'])[1:], (1, 0, 1))
        # an earlier try in a file of its own is told
        folder = self.whole(False, starts={'cout2': 2})
        (folder / 'events-cout2-try1.log').write_text(log(waits=range(35, 50), drop=('E0 END',)).replace('cout1', 'cout2'))
        self.assertIn('next start came up', next(x for x in series_of(folder)[0] if x.startswith('cin2:')))
        (folder / 'events-cout2.log').write_text('')
        self.assertIn('next start came up', next(x for x in series_of(folder)[0] if x.startswith('cin2:')))
        told = [x for x in series_of(folder)[0] if x.startswith('cout2-try1: an earlier try; the restart: Windows ended')]
        self.assertTrue(told and 'in 15 samples over 14 s' in told[0], told)
        # the first and the last start too, and a second try in the same file
        for tag in ('inbox', 'cend'):
            for hole, unknown in ((None, 0), ((1, 500), 1)):
                folder = self.whole(False)
                (folder / f'events-{tag}.log').write_text(log(forced=True, hole=hole).replace('cout1', tag))
                self.assertEqual(series_of(folder)[1:], (unknown, 1))
        folder = self.whole(False)
        for first in ('mark E0 BEGIN cout2', 'mark E0 BOOT 9x'):
            (folder / 'events-cout2.log').write_text(f'0.00 {first}\n5.00 exit 0\n' + log(forced=True).replace('cout1', 'cout2'))
            self.assertEqual(series_of(folder)[1:], (1, 1))

    def test_series(self):
        for control in (True, False):
            self.assertEqual(series_of(self.whole(control))[1], 0)
            self.assertEqual(series_of(self.whole(control, drop=('cout3',)))[1], 2)     # it, and the one before saw no next start
            self.assertEqual(series_of(self.whole(control, drop=('cend',)))[1], 1)
            self.assertEqual(series_of(self.whole(control, drop=('inbox',)))[1], 1)
            self.assertEqual(series_of(self.whole(control, drop=[*TAGS, 'cend']))[1], 10)
            for tag in ('inbox', 'cend'):
                self.assertEqual(series_of(self.whole(control, checks={f'{tag}.no-setup': {'status': 'FAIL'}}))[1], int(control))
            name = f'cout2.{"no-setup" if control else "setup"}'
            self.assertEqual(series_of(self.whole(control, checks={name: {'status': 'FAIL'}}))[1], 1)
            self.assertEqual(series_of(self.whole(control, checks={'cout2.system-restore': {'status': 'FAIL'}}))[1], 1)
            for tag in ('inbox', 'cout2', 'cend'):
                self.assertEqual(series_of(self.whole(control, starts={tag: 2}))[1], 1)
            self.assertEqual(series_of(self.whole(control, result=False))[1], 13)
        self.assertEqual(main([]), 1)


if __name__ == '__main__':
    unittest.main()
