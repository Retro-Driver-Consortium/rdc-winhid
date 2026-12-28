# SPDX-License-Identifier: GPL-2.0-or-later
"""Host test of the Setup reading's batches and judge: python -B test_setup9x.py"""
import contextlib
import io
from pathlib import Path
import re
import tempfile
import threading
import unittest

import cff3emu
import run_setup9x as rig

STOCK = '[HKEY]\n"DevLoader"="*vmouse"'
NODE = r'''[HKEY_LOCAL_MACHINE\Enum\ACPI\*PNP0F13\0]
"HardwareID"="*PNP0F13"
"DeviceDesc"="Standard PS/2 Port Mouse"
"Class"="Mouse"'''
OURS = '[HKEY]\n"DevLoader"="RDCHID.VXD"'


def log(name, text):
    return f'E0 LOG-BEGIN {name}\n{text}\n\nE0 LOG-END {name}\n'


# as a removal leaves it: no key of the driver at all, the others still there
NO_KEY = 'E0 LOG-MISSING vxd C:\\E0\\KEY.REG\n'
OTHERS = 'REGEDIT4\n\n[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\VxD\\VMM]'


def good():
    """The serial text of a reading in which everything is as it should be."""
    kit_at = {'before': 0, 'install': 0, 'installed': 1, 'upgrade': 1, 'upgraded': 2, 'cut-package': 2,
              'after-package': 2, 'cut-staged': 1, 'after-staged': 2, 'cut-placed': 2, 'after-placed': 1,
              'recovered': 1, 'cut-removing': 1, 'after-removing': 0, 'removed-once': 0, 'again': 0, 'repair': 1,
              'cut-removed': 1, 'removed': 0}
    serials = {}
    for tag, (kit, cut) in rig.BOOTS.items():
        have = kit_at[tag]
        text = f'E0 BOOT 9x\nE0 BEGIN {tag}\n'
        if tag != 'before':
            for name in rig.FILES:
                for number in (1, 2):
                    text += log(f'file-{name[3:6]}-{number}', 'absent' if not have else 'same' if have == number else 'differs')
        text += log('system-ini', '[boot]\nmouse.drv=' + ('rdcmou.drv' if have else 'mouse.drv'))
        text += 'E0 LOG-MISSING wininit C:\\WINDOWS\\WININIT.INI\n'
        if tag == 'after-staged':
            text += log('wininit-bak', '[rename]\n' + '\n'.join(
                rf'C:\WINDOWS\SYSTEM\{name}=C:\WINDOWS\SYSTEM\{name[:7]}~{name[7:9]}' for name in rig.FILES))
        text += log('mouse', OURS if have else STOCK) + log('runonce', 'REGEDIT4')
        text += NO_KEY if tag in rig.REMOVED else log('vxd', 'REGEDIT4')
        if tag == 'removed-once':
            text += log('vxd-keys', OTHERS)
        text += log('system-dir', 'File not found') + log('record', 'Phase=done')
        if cut:
            serials[tag] = text + ('E0 EXIT setup =3\n' if cut == rig.DONE else 'E0 DONE cut-armed\n')
            continue
        text += 'E0 WANT drag\nE0 PROBE-BEGIN drag\n' + log('drag', 'DRAG')
        if tag in rig.NODES:
            text += log('enum-acpi', NODE)
        if tag in rig.CHECKED:
            text += log('report', 'Synaptics 7.2')
        if tag in rig.CHECKED or tag in rig.REMOVED:
            text += log('startup', 'RDCHMON.LNK' if tag in rig.CHECKED else 'E0POLL.LNK')
        if tag in rig.REMOVED:
            text += log('system-ini-back', 'same') + log('win-ini-back', 'same') + log('folder', '.\n..')
        if kit:
            text += 'E0 EXIT setup =3\n'
        serials[tag] = text + f'E0 END {tag}\nE0 POWEROFF\n'
    return serials


class Judge(unittest.TestCase):
    def setUp(self):
        # The probe's log format has its own tests in rdchid-readings.
        self.events = rig.Capture.events
        rig.Capture.events = lambda boot, name: (True, [(i, 'WM_MOUSEMOVE', str(i), '1') for i in range(9)]
                                                 if boot.block('drag') == 'DRAG' else [])
        self.addCleanup(setattr, rig.Capture, 'events', self.events)

    def failures(self, change=None, exits=None, repaired=()):
        serials = good()
        if change:
            change(serials)
        codes = {tag: rig.CUT_EXIT if cut else 0 for tag, (_, cut) in rig.BOOTS.items()}
        codes.update(exits or {})
        rows = rig.judge_setup(serials, {}, codes, repaired)
        return {name for name, row in rows.items() if row['status'] != 'PASS'}

    def edit(self, tag, old, new, count=-1):
        def change(serials):
            self.assertIn(old, serials[tag])
            serials[tag] = serials[tag].replace(old, new, count)
        return self.failures(change)

    def test_good(self):
        self.assertEqual(self.failures(), set())

    def test_nothing_read(self):
        # No check may pass without evidence.
        self.assertEqual(self.failures(lambda serials: serials.clear()), set(rig.judge_setup({}, {}, {})))

    def test_mixed_files_after_a_cut(self):
        failed = self.edit('after-staged', log('file-MOU-2', 'same'), log('file-MOU-2', 'differs'))
        self.assertIn('after-staged.driver-set', failed)
        self.assertIn('cut-staged.new-set', failed)

    def test_binding_without_files(self):
        self.assertIn('after-placed.binding', self.edit('after-placed', '"RDCHID.VXD"', '"*vmouse"'))

    def test_torn_ini(self):
        self.assertIn('after-staged.binding', self.edit('after-staged', '[boot]\n', ''))

    def test_dead_pointer(self):
        self.assertIn('after-package.pointer', self.edit('after-package', 'DRAG', 'NONE'))

    def test_no_power_cut(self):
        self.assertIn('cut-staged.power', self.failures(exits={'cut-staged': 0}))

    def test_setup_result(self):
        self.assertIn('upgrade.setup', self.edit('upgrade', 'setup =3', 'setup =2'))

    def test_check_not_done(self):
        self.assertIn('installed.verified', self.edit('installed', 'Phase=done', 'Phase=restart'))

    def test_ini_not_restored(self):
        self.assertIn('removed.ini', self.edit('removed', log('win-ini-back', 'same'), log('win-ini-back', 'differs')))

    def test_binding_of_a_deleted_driver(self):
        # The registry on the disk still names the driver the cut removal deleted.
        self.assertIn('after-removing.binding', self.edit('after-removing', STOCK, OURS))
        self.assertIn('removed.binding', self.edit('removed', STOCK, OURS))

    def restored(self, change=None):
        # Windows put back the registry that names the deleted driver.
        def planted(serials):
            serials['after-removing'] = serials['after-removing'].replace(STOCK, OURS)
            if change:
                change(serials)
        return self.failures(planted, repaired=['after-removing'])

    def test_repaired_registry(self):
        self.assertEqual(self.restored(), set())
        self.assertIn('after-removing.binding', self.failures(
            lambda serials: serials.update({'after-removing': serials['after-removing'].replace(STOCK, OURS)})))
        # a start that a message held never completes
        self.assertIn('after-removing.complete', self.restored(lambda serials: serials.update(
            {'after-removing': serials['after-removing'].replace('E0 END after-removing', '')})))

        def planted(tag, old, new):
            def change(serials):
                self.assertIn(old, serials[tag])
                serials[tag] = serials[tag].replace(old, new)
            return self.restored(change)

        self.assertIn('after-removing.pointer', planted('after-removing', 'DRAG', 'NONE'))
        self.assertIn('after-removing.setup', planted('after-removing', 'setup =3', 'setup =1'))
        self.assertIn('after-removing.binding', planted('after-removing', '[boot]\n', ''))
        self.assertIn('removed-once.keys', planted('removed-once', STOCK, OURS))
        # a key of the driver that stays without its start value is left too
        def kept(serials):
            serials['removed-once'] = serials['removed-once'].replace(NO_KEY, log('vxd', 'REGEDIT4'))
        self.assertIn('after-removing.repair-removed', self.restored(kept))
        # the key among the others, and others that were not read
        for found in (OTHERS + '\n[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\VxD\\RDCHID]',
                      'REGEDIT4'):
            def among(serials, found=found):
                serials['removed-once'] = serials['removed-once'].replace(
                    log('vxd-keys', OTHERS), log('vxd-keys', found))
            self.assertIn('after-removing.repair-removed', self.restored(among))
        # the INI file still names Setup's driver: not excused by the repair
        self.assertIn('after-removing.binding', planted('after-removing', 'mouse.drv=mouse.drv', 'mouse.drv=rdcmou.drv'))
        self.assertIn('after-removing.binding', planted('after-removing', 'mouse.drv=mouse.drv', ''))
        self.assertIn('after-removing.binding', planted('after-removing', 'mouse.drv=mouse.drv',
                                                        '[other]\nmouse.drv=mouse.drv'))
        self.assertIn('after-removing.repair-removed', self.restored(lambda serials: serials.pop('removed-once')))
        self.assertIn('removed-once.files', planted('removed-once', log('folder', '.\n..'), log('folder', 'RDCH9X.REC')))
        # a repair in one boot excuses no other
        self.assertIn('removed.binding', planted('removed', STOCK, OURS))

    def test_boot_mouse_line(self):
        self.assertEqual(rig.boot_mouse('[boot]\n\n  mouse.drv=mouse.drv \n[other]\nmouse.drv=x'), ['mouse.drv=mouse.drv'])
        self.assertEqual(rig.boot_mouse('[boot]\n[other]\nmouse.drv=mouse.drv'), [])

    def test_screens_of_a_repair(self):
        class Screen:
            def __init__(self, w, h, lit=()):
                self.w, self.h, self.lit = w, h, set(lit)

            def px(self, x, y):
                return (168, 168, 168) if y // 16 in self.lit and x % 4 == 0 else (0, 0, 0)

        self.assertFalse(rig.registry_box(Screen(640, 480)))
        saved = rig.REGISTRY_BOX
        self.addCleanup(setattr, rig, 'REGISTRY_BOX', saved)
        rig.REGISTRY_BOX = (((0, 0, 4, 1), rig.sha256(bytes(12)).hexdigest()),)
        self.assertTrue(rig.registry_box(Screen(640, 480)))
        self.assertFalse(rig.registry_box(Screen(640, 480, [0])))
        # the box's own start is answered; the starts after it get no key
        self.assertTrue(rig.may_answer({}, 'after-removing', 2))
        self.assertTrue(rig.may_answer({'after-removing': 1}, 'after-removing', 1))
        self.assertFalse(rig.may_answer({'after-removing': 1}, 'after-removing', 2))
        self.assertTrue(rig.may_answer({'after-placed': 1}, 'after-placed', 2))
        self.assertFalse(rig.may_answer({'after-removing': 1}, 'removed-once', 1))
        self.assertFalse(rig.may_answer({'after-removing-3': 1}, 'removed-once-3', 1))
        self.assertTrue(rig.may_answer({'after-removing-3': 1}, 'removed-once-4', 1))
        self.assertTrue(rig.may_answer({}, 'removed-once', 1))
        self.assertTrue(rig.may_answer({'after-removing': 1}, 'again', 1))

    def test_removal_not_ended(self):
        self.assertIn('cut-removed.setup', self.edit('cut-removed', 'E0 EXIT setup =3\n', ''))

    def test_rename_not_run(self):
        self.assertIn('cut-staged.rename-ran', self.edit('after-staged', 'RDCWHL.~EX', 'OTHER.TMP'))

    def test_nameless_device(self):
        self.assertIn('removed.device', self.edit('removed', '"DeviceDesc"="Standard PS/2 Port Mouse"\n', ''))
        self.assertIn('removed.device', self.edit('removed', '"Class"="Mouse"', '"Other"="Mouse"'))

    def test_old_set_after_a_queued_cut(self):
        def change(serials):
            for name in ('HID', 'MOU', 'WHL'):
                serials['after-staged'] = serials['after-staged'].replace(
                    log(f'file-{name}-1', 'differs'), log(f'file-{name}-1', 'same')).replace(
                    log(f'file-{name}-2', 'same'), log(f'file-{name}-2', 'differs'))
        self.assertIn('cut-staged.new-set', self.failures(change))

    def test_folder_not_empty(self):
        for left in ('.\n..\nRDCJ46E4.PND', 'SAVE'):
            self.assertIn('removed.files', self.edit('removed', log('folder', '.\n..'), log('folder', left)))
        self.assertIn('removed.files', self.edit('removed', log('folder', '.\n..'), ''))
        self.assertEqual(self.edit('removed', log('folder', '.\n..'), log('folder', 'File not found')), set())

    def test_folder_left_behind(self):
        """The folder goes after the removal's restart; only a cut at the end may leave it."""
        listing = log('folder', '.\n..')
        there = log('folder', 'RDCHID-THERE')
        self.assertEqual(self.edit('removed', listing, there), set())
        self.assertIn('removed-once.files', self.edit('removed-once', listing, there))

    def test_lock_back_after_the_last_cut(self):
        listing = log('folder', '.\n..')
        back = log('folder', 'RDCHSET.LCK')
        self.assertEqual(self.edit('removed', listing, back), set())
        self.assertIn('removed-once.files', self.edit('removed-once', listing, back))

    def test_renames_the_next_start_ran(self):
        with tempfile.TemporaryDirectory() as folder:
            passed = {'after-staged.driver-set': {'status': 'PASS'}}
            text = good()['after-staged']
            Path(folder, 'serial-after-staged.log').write_bytes(text.encode('ascii'))
            self.assertEqual(rig.renamed_at_next_start(Path(folder), passed), list(rig.FILES))
            self.assertEqual(rig.renamed_at_next_start(Path(folder), {}), ())
            other = text.replace(rig.FILES[0][:7] + '~', 'OTHER~')
            Path(folder, 'serial-after-staged.log').write_bytes(other.encode('ascii'))
            self.assertEqual(rig.renamed_at_next_start(Path(folder), passed), list(rig.FILES[1:]))

    def repeated(self, tag, texts, **rows):
        result = dict(**rows, played={}, exits={each: rig.CUT_EXIT if each == tag else 0 for each in texts}, error=None, repeat=tag, nexts={f'{tag}-1': ''})
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(io.StringIO()):
            Path(folder, 'serial-before.log').write_bytes(good()['before'].encode('ascii'))
            for each, text in texts.items():
                Path(folder, f'serial-{each}-1.log').write_bytes(text.encode('ascii'))
            rig.finish(Path(folder), result, save=False)
        return {name for name, row in result['checks'].items()
                if name.split('.')[0].endswith('-1') and row['status'] != 'PASS'}

    def test_repeated_cut(self):
        cut = good()['cut-removing']
        removing = {'cut-removing': cut, 'after-removing': good()['after-removing'], 'removed-once': good()['removed-once']}
        self.assertEqual(self.repeated('cut-removing', removing), set())
        restart = dict(removing, **{'after-removing': removing['after-removing'].replace('setup =3', 'setup =1')})
        self.assertIn('after-removing-1.setup', self.repeated('cut-removing', restart))
        left = dict(removing, **{'removed-once': removing['removed-once'].replace(
            log('folder', '.\n..'), log('folder', 'RDCH9X.REC'))})
        self.assertIn('removed-once-1.files', self.repeated('cut-removing', left))
        self.assertIn('removed-once-1.files', self.repeated('cut-removing', {
            name: text for name, text in removing.items() if name != 'removed-once'}))

    def test_repeated_cut_with_a_repair(self):
        removing = {'cut-removing': good()['cut-removing'], 'removed-once': good()['removed-once'],
                    'after-removing': good()['after-removing'].replace(STOCK, OURS)}
        self.assertIn('after-removing-1.binding', self.repeated('cut-removing', removing))
        self.assertEqual(self.repeated('cut-removing', removing, repaired=['after-removing-1']), set())
        left = dict(removing, **{'removed-once': removing['removed-once'].replace(NO_KEY, log('vxd', 'REGEDIT4'))})
        self.assertIn('after-removing-1.repair-removed', self.repeated(
            'cut-removing', left, repaired=['after-removing-1']))

    def test_repeated_upgrade_cut(self):
        text = good()['after-package']
        cut = good()['cut-package']
        self.assertEqual(self.repeated('cut-package', {'cut-package': cut, 'after-package': text}), set())
        gone = text
        for name in rig.FILES:
            for number in (1, 2):
                gone = gone.replace(log(f'file-{name[3:6]}-{number}', 'same'), log(f'file-{name[3:6]}-{number}', 'absent'))
                gone = gone.replace(log(f'file-{name[3:6]}-{number}', 'differs'), log(f'file-{name[3:6]}-{number}', 'absent'))
        self.assertIn('after-package-1.kit', self.repeated('cut-package', {'cut-package': cut, 'after-package': gone}))

    def test_repeated_last_cut_and_staged_cut(self):
        texts = {'cut-removed': good()['cut-removed'], 'removed': good()['removed']}
        self.assertEqual(self.repeated('cut-removed', texts), set())
        texts['cut-removed'] = texts['cut-removed'].replace('setup =3', 'setup =1')
        self.assertIn('cut-removed-1.setup', self.repeated('cut-removed', texts))
        texts = {'cut-staged': good()['cut-staged'], 'after-staged': good()['after-staged']}
        self.assertEqual(self.repeated('cut-staged', texts), set())
        texts['after-staged'] = texts['after-staged'].replace('RDCWHL.~EX', 'OTHER.TMP')
        self.assertIn('cut-staged-1.rename-ran', self.repeated('cut-staged', texts))

    def test_rename_to_another_file(self):
        self.assertIn('cut-staged.rename-ran', self.edit(
            'after-staged', rf'SYSTEM\{rig.FILES[2]}=', r'SYSTEM\OTHER.EXE='))

    def test_loader_name_in_any_case(self):
        second = OURS.replace('"DevLoader"', '"DEVLOADER"')
        self.assertIn('removed.binding', self.edit('removed', STOCK, STOCK + '\n' + second))

    def test_start_of_a_deleted_driver(self):
        static = log('vxd', 'REGEDIT4\n"STATICVXD"="RDCHID.VXD"')
        self.assertIn('after-removing.binding', self.edit('after-removing', log('vxd', 'REGEDIT4'), static))

    def test_startup_item(self):
        self.assertIn('installed.startup', self.edit('installed', 'RDCHMON.LNK', 'OTHER.LNK'))
        self.assertIn('removed.startup', self.edit('removed', 'E0POLL.LNK', 'RDCHMON.LNK'))

    def test_disk_of_a_cut(self):
        def row(name, state, chain='1 clusters from 9'):
            return f'WINDOWS/SYSTEM/{name}: 9 bytes, date 1 1; {chain}; KIT1: {state}; KIT2: 1 of 2 bytes'
        whole = [row(name, 'whole') for name in rig.FILES]
        queued = [row(name[:7] + '~' + name[7:9], 'whole') for name in rig.FILES]
        lines = 'WINDOWS/WININIT.INI: 9 bytes, date 1 1; 1 clusters from 9'
        torn = [row(rig.FILES[0], '1 of 9 bytes')] + whole[1:]
        self.assertIsNone(rig.disk_fault(whole))
        self.assertIsNone(rig.disk_fault(torn + queued + [lines]))
        self.assertIsNotNone(rig.disk_fault(torn + queued))
        back = 'WINDOWS/WININIT.INI: 9 bytes, date 1 1; runs into a free cluster'
        self.assertIsNotNone(rig.disk_fault(whole + [back]))
        self.assertIsNone(rig.disk_fault(whole + [back + '; only blanks']))
        self.assertIsNotNone(rig.disk_fault(torn + queued + [back + '; only blanks']))
        self.assertIsNotNone(rig.disk_fault(torn + [lines]))
        # A live file over a free cluster is right only with its whole copy queued.
        free = [row(rig.FILES[0], '1 of 9 bytes', 'runs into a free cluster')] + whole[1:]
        self.assertIsNone(rig.disk_fault(free + queued + [lines], renamed=rig.FILES))
        self.assertIsNotNone(rig.disk_fault(free + queued + [lines]))
        self.assertIsNotNone(rig.disk_fault(free + queued + [lines], renamed=rig.FILES[1:]))
        self.assertIsNotNone(rig.disk_fault(free + queued, renamed=rig.FILES))
        self.assertIsNotNone(rig.disk_fault(free + [lines], renamed=rig.FILES))
        round_ = [row(rig.FILES[0], '1 of 9 bytes', 'goes round')] + whole[1:]
        self.assertIsNotNone(rig.disk_fault(round_ + queued + [lines], renamed=rig.FILES))
        self.assertIsNotNone(rig.disk_fault(whole + ['RDCHID/A: 9 bytes, date 1 1; runs into a free cluster']))
        empty = f'WINDOWS/SYSTEM/{rig.FILES[0]}: 0 bytes, date 1 1; 0 clusters from 0; KIT1: 0 of 9 bytes'
        self.assertIsNone(rig.disk_fault([empty] + whole[1:], removing=True))
        self.assertIsNotNone(rig.disk_fault([empty] + whole[1:]))
        self.assertIsNotNone(rig.disk_fault(torn, removing=True))
        self.assertFalse(rig.left_files('RDCMOU   ~DR             0  12-23-26 RDCMOU.~DR'))
        self.assertTrue(rig.left_files('RDCMOU   ~DR             0  12-23-26 RDCMOU.~DR\nRDCHID   VXD       285,964  12-23-26 RDCHID.VXD'))
        self.assertTrue(rig.left_files('RDCHID.VXD'))
        self.assertTrue(rig.left_files('RDCHID   VXD             0  12-23-26 RDCHID.VXD'))
        self.assertIsNotNone(rig.disk_fault(['not read: x']))
        self.assertIsNotNone(rig.disk_fault([]))

    def test_empty_driver_file(self):
        # Right only straight after a cut during a removal.
        rows = [f'WINDOWS/SYSTEM/{name}: 9 bytes, date 1 1; 1 clusters from 9; KIT1: whole; KIT2: 1 of 2 bytes' for name in rig.FILES]
        empty = [f'WINDOWS/SYSTEM/{rig.FILES[0]}: 0 bytes, date 1 1; 0 clusters from 0; KIT1: 0 of 9 bytes'] + rows[1:]
        for tag, right in (('cut-removing', True), ('cut-removing-3', True), ('cut-package', False), ('cut-staged', False),
                           ('cut-placed-2', False), ('cut-removed', False)):
            result = dict(played={}, exits={}, error=None, disks={tag: empty})
            with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(io.StringIO()):
                rig.finish(Path(folder), result, save=False)
            self.assertEqual(result['checks'][f'{tag}.disk']['status'] == 'PASS', right, tag)
        for tag in ('installed', 'upgraded'):   # an empty file is of neither kit
            old = log('file-HID-1', 'same') if tag == 'installed' else log('file-HID-2', 'same')
            self.assertIn(f'{tag}.driver-set', self.edit(tag, old, old.replace('same', 'differs')))

    def test_evidence_that_is_not_there(self):
        self.assertIn('installed.verified', self.edit('installed', log('runonce', 'REGEDIT4'), ''))
        self.assertIn('removed.keys', self.edit('removed', NO_KEY, ''))
        # a key that is still there is left, with or without its start value
        for tag in rig.REMOVED:
            self.assertIn(f'{tag}.keys', self.edit(tag, NO_KEY, log('vxd', 'REGEDIT4')))
        self.assertIn('after-removing.binding', self.edit('after-removing', log('vxd', 'REGEDIT4'), ''))
        self.assertIn('removed.device', self.edit('removed', 'Standard PS/2 Port Mouse', 'Another mouse'))
        self.assertIn('removed.device', self.edit('removed', r'*PNP0F13\0]', r'*PNP0F13\1]'))

        def new_set_before(serials):
            serials['cut-staged'] = serials['cut-staged'].replace(
                log('file-MOU-1', 'same'), log('file-MOU-1', 'differs'))
        self.assertIn('cut-staged.old-set', self.failures(new_set_before))

    def test_broken_entry_and_missing_disk(self):
        whole = [f'WINDOWS/SYSTEM/{name}: 9 bytes, date 1 1; 1 clusters from 9; KIT1: whole' for name in rig.FILES]
        for chain in ('0 clusters from 0', 'too few clusters (1)'):
            self.assertIsNotNone(rig.disk_fault(whole + [f'WINDOWS/SYSTEM.DAT: 4096 bytes, date 1 1; {chain}']))
        self.assertIsNotNone(rig.disk_fault(['3 sectors of the two tables differ']))
        # A whole queued copy does not excuse a broken entry.
        live = whole[0].replace('1 clusters from 9', '0 clusters from 0').replace('whole', '1 of 9 bytes')
        staged = f'WINDOWS/SYSTEM/{rig.FILES[0][:7]}~{rig.FILES[0][7:9]}: 9 bytes, date 1 1; 1 clusters from 9; KIT1: whole'
        ini = 'WINDOWS/WININIT.INI: 9 bytes, date 1 1; 1 clusters from 9'
        self.assertIsNotNone(rig.disk_fault([live, staged, ini] + whole[1:], renamed=rig.FILES))
        cut = live.replace('0 clusters from 0', 'runs into a free cluster; too few clusters (1)')
        self.assertIsNotNone(rig.disk_fault([cut, staged, ini] + whole[1:], renamed=rig.FILES))
        result = dict(played={}, exits={}, error=None)
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(io.StringIO()):
            (Path(folder) / 'serial-cut-placed.log').write_bytes(b'E0 BEGIN cut-placed\n')
            rig.finish(Path(folder), result, save=False)
        self.assertEqual(result['checks']['cut-placed.disk']['status'], 'FAIL')

    def test_file_left(self):
        self.assertIn('removed.files', self.edit('removed', 'File not found', 'RDCHID   VXD'))


class NotRun(unittest.TestCase):
    def test_boots_after_a_stop(self):
        serials = {'before': good()['before']}
        checks = rig.not_run(rig.judge_setup(serials, {}, {'before': 0}), serials)
        self.assertNotIn('NOT RUN', {row['status'] for name, row in checks.items() if name.startswith('before.')})
        self.assertEqual({row['status'] for name, row in checks.items() if not name.startswith('before.')}, {'NOT RUN'})


class EmulatorReports(unittest.TestCase):
    """No screen of cff3emu sends a packet longer than its interrupt IN
    endpoint takes: that stops the guest's reads after three errors."""

    def test_reports_fit_the_endpoint(self):
        models = {name: value for name, value in vars(cff3emu).items() if isinstance(value, dict) and 'config' in value}
        self.assertTrue({'CFF3', 'CFF3_PLAIN', 'P14S', 'UNLISTED'} <= set(models))
        for name, model in models.items():
            config, at, size = model['config'], 0, None
            while at < len(config):
                if config[at + 1] == 5 and config[at + 2] & 0x80:
                    size = config[at + 4] | config[at + 5] << 8
                at += config[at]
            panel = object.__new__(cff3emu.Panel)
            panel.model, panel.lock, panel.scan, panel.sent, panel.receiving = model, threading.RLock(), 0, 0, True
            packets = []
            panel._send = lambda kind, ident=0, data=b'': packets.append(len(data) - 4)     # behind the packet header
            panel._report(1, 100, 100)
            with self.subTest(name):
                self.assertEqual(model['packet'], size)
                self.assertTrue(packets)
                self.assertLessEqual(max(packets), size)


class Batch(unittest.TestCase):
    def test_labels(self):
        for guest in rig.GUESTS:
            for tag in rig.BOOTS:
                text = rig.batch(tag, guest)
                wanted = set(re.findall(r'goto (\w+)', text))
                self.assertEqual(wanted - set(re.findall(r'^:(\w+)$', text, re.M)), set(), (guest, tag))
                self.assertTrue(all(len(line) < 127 for line in text.splitlines()), (guest, tag))
                text.encode('ascii')


if __name__ == '__main__':
    unittest.main()
