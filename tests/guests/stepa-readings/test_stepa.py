# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the Step A evidence judge and frame retries without a guest."""

import importlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import types
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, call, patch


def without_a_rig():
    """run_i2c.py imports the guest rig's modules, which this repository does
    not hold (run-host.sh takes the folder of a real one). The judge and the
    batches are tested without them: empty modules stand in for the rig's, and
    a call that would reach a guest fails as an unknown name."""
    try:
        import qemuguest
    except ModuleNotFoundError as error:
        if error.name != 'qemuguest':
            raise
    else:
        return
    guest = types.ModuleType('qemuguest')
    guest.QmpError = type('QmpError', (Exception,), {})
    for name in ('qmp', 'serial_lines'):
        setattr(guest, name, Mock(side_effect=AssertionError('no guest rig: ' + name)))
    shared = types.ModuleType('run_e0')
    shared.PROFILES = {}

    class Reading:
        def __init__(self, args, profile=None):
            raise AssertionError('no guest rig: Reading')

        def qemu_args(self):
            raise AssertionError('no guest rig: qemu_args')
    shared.Reading = Reading
    shared.screens = types.ModuleType('screens')
    parts = types.ModuleType('rigcore')
    parts.dialogs, parts.wizard9x = types.ModuleType('rigcore.dialogs'), types.ModuleType('rigcore.wizard9x')
    sys.modules.update({'qemuguest': guest, 'run_e0': shared, 'screens': shared.screens, 'rigcore': parts,
                        'rigcore.dialogs': parts.dialogs, 'rigcore.wizard9x': parts.wizard9x})


without_a_rig()
import run_stepa as step
from dump_hold import fixtures


def log(name, content):
    return f'E0 LOG-BEGIN {name}\n{content}\nE0 LOG-END {name}\n'


def checkpoint(debug_lines, reports=0):
    return {'debug_lines': debug_lines, 'model': {'reports': reports}}


class EarlySetupTests(unittest.TestCase):
    def test_setup_matches_working_i2c_rig(self):
        configured = os.environ.get('STEPA_RIG95')
        if not configured or not (Path(configured) / 'run_i2c95.py').is_file():
            self.skipTest('set STEPA_RIG95 to the staged working rig95')
        rig = Path(configured).resolve()
        runner = step.HERE / 'rig95'
        with (patch.object(sys, 'path', [str(runner), str(rig), *sys.path]),
              patch.dict(sys.modules)):
            # Import the reference with its own shared I2C and E0 modules.
            for name in ('run_i2c', 'run_e0', 'qemuguest', 'screens', 'rigcore', 'rigcore.dialogs',
                         'rigcore.wizard9x'):
                sys.modules.pop(name, None)
            early = importlib.import_module('run_i2c95')
            stepa95 = importlib.import_module('run_stepa95')

        profiles = early.plat.run_e0.PROFILES
        with TemporaryDirectory() as temp, patch.dict(profiles):
            root = Path(temp)
            package = root / 'pkg'
            package.mkdir()
            for name in step.PACKAGE:
                (package / name).write_bytes(name.encode('ascii'))
            for guest, base in (('95', 'dos-win95-osr2.img'), ('98fe', 'w98fe-pci.img')):
                fe = guest == '98fe'
                options = dict(guest=guest, fe=fe, base=root / base, pkg=package,
                               qemu=str(root / 'qemu-system-x86_64.exe'), port=47400,
                               work=root / 'work', ssdt=root / 'touch.aml',
                               capture_95=False, capture_98=False)
                with self.subTest(guest=guest):
                    # Construct Step A first so the reference can't register its profile.
                    profiles.pop('98fe', None)
                    actual = stepa95.StepA95Reading(SimpleNamespace(**options, rdcmouse=False))
                    if fe:
                        profiles['98fe'] = dict(profiles['98se'], hw=early.plat.FE_HARDWARE,
                                                host_poweroff=True)
                    reference = early.I2C95Reading(SimpleNamespace(**options))
                    self.assertEqual(actual.p, reference.p)
                    self.assertEqual(actual.layout, reference.layout)
                    self.assertEqual(actual.wizard_data, reference.wizard_data)
                    for rdcmouse in (False, True):
                        actual.a.rdcmouse = rdcmouse
                        for tag in ('setup', 'setup-2'):
                            with self.subTest(rdcmouse=rdcmouse, boot=tag):
                                self.assertEqual(actual.qemu_args(tag), reference.qemu_args(tag))

                    reference = early.I2C95Reading(SimpleNamespace(**(options | {'work': root / 'reference'})))
                    with (patch.object(early.q, 'image_format', return_value='raw'),
                          patch.object(early.q, 'new_overlay') as overlay,
                          patch.object(early.plat, 'supported_reset_traces', return_value=()),
                          patch.object(stepa95, 'HERE', rig)):
                        # Step A brings its own pointer driver, the I2C rig one by an earlier name.
                        kept = tuple(name for name in early.i2c.PACKAGES['9x']
                                     if name not in early.i2c.PLATMOU_PACKAGE)
                        with patch.dict(early.i2c.PACKAGES, {'9x': kept}):
                            reference.prepare()
                        # The queue's shared Step A I2C module has extra package entries.
                        with patch.object(early, 'i2c', step.i2c):
                            actual.prepare()
                        self.assertEqual(overlay.call_args_list, [
                            call(reference.qimg, options['base'], 'raw', reference.disk),
                            call(actual.qimg, options['base'], 'raw', actual.disk),
                        ])
                        expected, staged = (Path(reading.medium) for reading in (reference, actual))
                        self.assertEqual({p.relative_to(staged): p.read_bytes()
                                          for p in staged.rglob('*') if p.is_file()},
                                         {p.relative_to(expected): p.read_bytes()
                                          for p in expected.rglob('*') if p.is_file()})


class AbsentTests(unittest.TestCase):
    dynamic_load = 'vxd: dynamic load, VMM 40a'
    tch0_start = 'i2c: TCH0: touch screen (5 contacts), engine host'

    def setUp(self):
        self.serial = (log('rdchid-before', r'\\.\RDCHID absent error=2') +
                       log('rdchid-loaded', r'\\.\RDCHID present') +
                       log('events-absent', 'end 36000') +
                       log('events', 'end 36000') +
                       'E0 END b3\nE0 POWEROFF\n')
        self.steps = dict(zip(('probe-start', 'absent-end', 'loaded', 'loaded-end'),
                              (checkpoint(1, 3), checkpoint(2, 3), checkpoint(3, 4), checkpoint(4, 10))))
        self.debug = ['PLAT: error before probe', 'vxd: Appy',
                      'PLAT: error between phases', 'loaded']

    def judge(self, serial=None, rdcmouse=False):
        return step.judge_absent(self.serial if serial is None else serial, self.debug, self.steps, rdcmouse)

    def test_no_absent_reads_and_loaded_reads_pass(self):
        result = self.judge()
        self.assertEqual(result['status'], 'PASS')
        self.assertIs(result['dynamic_load_client_started'], True)

    def test_unclassified_plat_banner_is_reported(self):
        self.debug[1] = 'PLAT: I2C bus initialized'
        result = self.judge()
        self.assertEqual(result['status'], 'PASS')
        self.assertEqual(result['plat_lines'], [self.debug[1]])

    def test_plat_fault_while_absent_fails(self):
        self.debug[1] = 'PLAT: error handling interrupt'
        self.assertEqual(self.judge()['status'], 'FAIL')

    def test_pointer_event_while_absent_fails(self):
        for event in ('48 WM_MOUSEMOVE 10 10', '49 WM_MOUSEMOVE 320 240',
                      '50 WM_LBUTTONDOWN 320 240', '51 WM_LBUTTONUP 320 240',
                      '52 WM_LBUTTONDBLCLK 320 240', '53 WM_RBUTTONDOWN 320 240'):
            with self.subTest(event=event):
                serial = self.serial.replace('events-absent\nend',
                                             f'events-absent\n47 WM_MOUSEMOVE 320 240\n{event}\nend')
                self.assertEqual(self.judge(serial)['status'], 'FAIL')

    def test_startup_center_move_is_ignored_with_zero_reads(self):
        self.steps['probe-start'] = checkpoint(1)
        self.steps['absent-end'] = checkpoint(2)
        serial = self.serial.replace('events-absent\nend', 'events-absent\n47 WM_MOUSEMOVE 320 240\nend')
        result = self.judge(serial)
        self.assertEqual(result['status'], 'PASS')
        self.assertIn('47 WM_MOUSEMOVE 320 240', result['probe'])

        self.steps['absent-end'] = checkpoint(2, 1)
        self.assertIn('model was read while RDCHID was absent', self.judge(serial)['reason'])

    def test_missing_absent_probe_is_not_observed(self):
        serial = self.serial.replace(log('events-absent', 'end 36000'), '')
        self.assertEqual(self.judge(serial)['status'], 'NOT-OBSERVED')

    def test_rdchid_not_present_after_load_fails(self):
        serial = self.serial.replace(r'\\.\RDCHID present', r'\\.\RDCHID absent error=2')
        self.assertEqual(self.judge(serial)['status'], 'FAIL')

    def test_fault_fails(self):
        self.assertEqual(self.judge(self.serial + 'FATAL-EXCEPTION 0E\n')['status'], 'FAIL')

    def test_reads_while_absent_fail(self):
        self.steps['absent-end'] = checkpoint(2, 4)
        result = self.judge()
        self.assertEqual(result['status'], 'FAIL')
        self.assertIn('model was read while RDCHID was absent', result['reason'])

    def test_no_reads_in_either_phase_pass(self):
        self.steps['loaded-end'] = checkpoint(4, 4)
        result = self.judge()
        self.assertEqual(result['status'], 'PASS')
        self.assertIs(result['dynamic_load_client_started'], False)

    def test_rdcmouse_passes_with_advance_and_start_after_load(self):
        serial = self.serial + log('rdchid-log3', self.dynamic_load + '\n' + self.tch0_start)
        result = self.judge(serial, rdcmouse=True)
        self.assertEqual(result['status'], 'PASS')
        self.assertIs(result['dynamic_load_client_started'], True)
        self.assertEqual(result['tch0_start'], self.tch0_start)

    def test_rdcmouse_requires_report_advance(self):
        self.steps['loaded-end'] = checkpoint(4, 4)
        serial = self.serial + log('rdchid-log3', self.dynamic_load + '\n' + self.tch0_start)
        result = self.judge(serial, rdcmouse=True)
        self.assertEqual(result['status'], 'FAIL')
        self.assertIs(result['dynamic_load_client_started'], False)

    def test_rdcmouse_requires_tch0_start_after_dynamic_load_in_rdchid_log(self):
        for content in ('', self.dynamic_load, self.tch0_start,
                        self.tch0_start + '\n' + self.dynamic_load,
                        self.dynamic_load + '\n' + self.tch0_start.replace('TCH0', 'TPD0')):
            with self.subTest(content=content):
                serial = self.serial + log('rdchid-log3', content) + log('other', self.tch0_start)
                result = self.judge(serial, rdcmouse=True)
                self.assertEqual(result['status'], 'FAIL')
                self.assertIsNone(result['tch0_start'])

    def test_rdcmouse_still_rejects_absent_pointer_input(self):
        serial = self.serial.replace('events-absent\nend', 'events-absent\n47 WM_LBUTTONDOWN 320 240\nend')
        serial += log('rdchid-log3', self.dynamic_load + '\n' + self.tch0_start)
        result = self.judge(serial, rdcmouse=True)
        self.assertEqual(result['status'], 'FAIL')
        self.assertIn('pointer events while RDCHID was absent', result['reason'])


class SetFrameTests(unittest.TestCase):
    def setUp(self):
        self.reading = Mock(model_kind='mtouch')
        self.frame = step.frame((9000, 10000))

    def test_retries_twice_when_frame_queue_is_full(self):
        reply = {}
        with (patch.object(step.q, 'qmp', side_effect=[step.q.QmpError('no room for the frame'),
                                                      step.q.QmpError('no room for the frame'), reply]) as qmp,
              patch.object(step.time, 'time', side_effect=[100.0, 100.0, 100.1]),
              patch.object(step.time, 'sleep') as sleep):
            self.assertIs(step.StepAReading.set_frame(self.reading, self.frame), reply)

        frame_call = call(self.reading.qmp, 'qom-set', {
            'path': '/machine/peripheral/tp', 'property': 'frame', 'value': self.frame}, timeout=2)
        self.assertEqual(qmp.call_args_list, [frame_call] * 3)
        self.assertEqual(sleep.call_args_list, [call(0.1)] * 2)

    def test_full_frame_queue_raises_after_deadline(self):
        error = step.q.QmpError('no room for the frame')
        with (patch.object(step.q, 'qmp', side_effect=error) as qmp,
              patch.object(step.time, 'time', side_effect=[100.0, 106.0, 106.1]),
              patch.object(step.time, 'sleep') as sleep):
            with self.assertRaises(step.q.QmpError) as raised:
                step.StepAReading.set_frame(self.reading, self.frame)

        self.assertIs(raised.exception, error)
        self.assertEqual(qmp.call_count, 2)
        sleep.assert_called_once_with(0.1)


class StagingTests(unittest.TestCase):
    def test_stepa_batch_uses_numeric_win32_waits(self):
        batch = (step.HERE / 'ILEGA.BAT').read_text(encoding='ascii')
        self.assertNotRegex(batch, r'(?i)choice|e0nap')
        waits = [line for line in batch.splitlines() if re.search(r'\bsleep\b', line, re.I)]
        self.assertTrue(waits)
        for line in waits:
            self.assertRegex(line, r'^%XC%:\\STEPAUX\.EXE sleep [0-9]+$')

    def test_item2_waits_for_guest_uptime_before_home(self):
        batch = (step.HERE / 'ILEGA.BAT').read_bytes()
        self.assertNotIn(b'\n', batch.replace(b'\r\n', b''))
        batch = batch.decode('ascii').splitlines()
        b4 = batch.index('set BOOT=b4')
        heavy = batch.index(r'if exist %XC%:\PKG\HEAVY.ON goto home')
        wait = batch.index(r'%AT% uptime-wait 120 >C:\E0\UPTIME.TXT')
        self.assertEqual(batch[wait + 1], 'if errorlevel 1 goto failed')
        home = batch.index('echo E0 WANT home>COM1')
        self.assertEqual([b4, heavy, wait, batch.index(':home'), home,
                          batch.index(r'start %AT% probe C:\E0\HOLD.LOG')],
                         sorted([b4, heavy, wait, batch.index(':home'), home,
                                 batch.index(r'start %AT% probe C:\E0\HOLD.LOG')]))
        self.assertLess(wait, next(i for i, line in enumerate(batch)
                                   if 'position-before-home' in line))
        chain = (step.HERE / 'rig95' / 'ILEGA95.BAT').read_text(encoding='ascii')
        self.assertIn(r'%1:\E0STEP.BAT %1', chain.splitlines())

    def test_boot_markers_are_staged_only_for_their_boot(self):
        with TemporaryDirectory() as tmp:
            gate = Path(tmp) / 'PKG'
            gate.mkdir()
            for rdcmouse, diag, blocker, control in (
                    (False, False, False, None), (True, False, False, None),
                    (False, True, False, None), (False, True, True, None),
                    (False, True, False, 'heavy')):
                with self.subTest(rdcmouse=rdcmouse, diag=diag, blocker=blocker, control=control):
                    markers = {}
                    options = SimpleNamespace(rdcmouse=rdcmouse, diag=diag, old_package=None,
                                              block16=Path('BLOCK16.EXE') if blocker else None,
                                              control=control)
                    reading = Mock(medium=tmp, a=options)

                    def observe(tag, _boot, _boot_tag, _number):
                        markers[tag] = {path.name for path in gate.iterdir()}

                    reading.checked_boot.side_effect = observe
                    self.assertTrue(step.StepAReading.leg(reading))
                    b3 = {'B3.ON', 'B3R.ON'} if rdcmouse else {'B3.ON'}
                    diag_markers = {'DIAG.ON'} if diag else set()
                    b4 = {'B4.ON', 'BLOCKER.ON'} if blocker else {'B4.ON'}
                    if control == 'heavy':
                        b4.add('HEAVY.ON')
                    self.assertEqual(markers, {'b1': set(), 'b2': {'INSTALL.ON'},
                                               'b3': b3 | diag_markers, 'b4': b4 | diag_markers})
                    self.assertEqual(list(gate.iterdir()), [])

    def test_upgrade_has_an_extra_stage_between_wizard_and_readings(self):
        with TemporaryDirectory() as tmp:
            gate = Path(tmp) / 'PKG'
            gate.mkdir()
            reading = Mock(medium=tmp, a=SimpleNamespace(rdcmouse=False, diag=False, old_package=Path('old')))
            phases = []
            reading.checked_boot.side_effect = lambda tag, *args: phases.append(
                (tag, sorted(path.name for path in gate.iterdir())))
            self.assertTrue(step.StepAReading.leg(reading))
            self.assertEqual(phases, [('b1', []), ('b2', ['INSTALL.ON']), ('b2u', ['UPGRADE.ON']),
                                      ('b3', ['B3.ON']), ('b4', ['B4.ON'])])
            self.assertEqual(list(gate.iterdir()), [])

    def test_sidecar_in_shared_layout_only_controls_step_a(self):
        with TemporaryDirectory() as tmp:
            shared = Path(tmp)
            sidecar = shared / 'MODEL_KIND'
            with (patch.object(step, 'HERE', shared),
                  patch.object(step.i2c, 'HERE', shared),
                  patch.object(step.i2c.run_e0.Reading, '__init__', autospec=True,
                               side_effect=lambda reading, args, **kw: setattr(reading, 'a', args)),
                  patch.object(step.i2c.run_e0.Reading, 'qemu_args',
                               side_effect=lambda tag: ['-machine', 'pc', '-name', 'test',
                                                        '-device', 'qemu-xhci,id=xh,p2=4,p3=0'])):
                args = SimpleNamespace(guest='98se', pci_class=0x0c80, dev_id=0x9d61)
                self.assertEqual(step.StepAReading(args).model_kind, 'mtouch')
                sidecar.write_text('touch\n', encoding='ascii')
                for reader, kind in ((step.StepAReading, 'touch'), (step.i2c.I2CReading, 'mtouch')):
                    reading = reader(args)
                    self.assertIn(f'i2c-hid,id=tp,bus=i2c0.0,address=0x2c,kind={kind},desc-reg=0x20',
                                  reading.qemu_args('b4'))
                sidecar.write_text('invalid\n', encoding='ascii')
                with self.assertRaisesRegex(ValueError, 'expected mtouch or touch'):
                    step.StepAReading(args)
                self.assertEqual(step.i2c.I2CReading(args).model_kind, 'mtouch')

    def test_supported_guests_use_the_shared_9x_package(self):
        self.assertEqual(step.GUESTS, ('98se', 'me'))
        for guest in step.GUESTS:
            with self.subTest(guest=guest):
                self.assertEqual(step.StepAReading.package_files,
                                 ('PLAT.VXD', 'WIN4G.VXD', 'PLATDEV.INF', 'rdcprobe9x.exe',
                                  'RDCHID.VXD', 'RDCMOU.DRV', 'RDCWHL.EXE',
                                  'RDCHCF32.EXE', 'RDCSTAGE.EXE'))

    @unittest.skipUnless(step.i2c.run_e0.PROFILES, 'requires the guest rig')
    def test_supported_guests_are_9x_in_the_rig(self):
        for guest in step.GUESTS:
            self.assertEqual(step.i2c.run_e0.PROFILES[guest]['family'], '9x')

    @unittest.skipUnless(os.name == 'nt' and shutil.which('powershell.exe'),
                         'requires Windows PowerShell')
    def test_wrapper_selects_bases_and_requires_debug_package(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            paths = ('vm/winhidi2c/qemu/qemu-system-x86_64.exe',
                     'vm/winhidi2c/qemu/qemu-img.exe',
                     'vm/bases/w98se-nonusb.qcow2', 'vm/bases/winme-stock-base.qcow2',
                     'vm/win95/base/osr2/disk.img', 'vm/plats0/w98fe-plat.img',
                     'bases/dos-win95-osr2.img', 'bases/w98fe-pci.img',
                     'rig95/run_i2c95.py', 'rig95/plat9x_rig.py', 'rig95/ILEGA95.BAT',
                     'rig95/ILEG95.BAT',
                     'rig95/wizard95.json', 'rig95/wizard98.json', 'rig95/RDE9X.COM',
                     'rig95/E0CM.EXE', 'rig95/guests/run_e0.py', 'rig95/guests/qemuguest.py',
                     'rig95/guests/screens.py', 'rig95/guests/rig98/rig98_plan.py',
                     'rig95/ref95/desktop-95.png', 'rig95/ref95/closing-e0poll.png',
                     'rig95/ref95/terminated-e0poll.png',
                     'override.qcow2', 'ssdt-i2chid.aml', 'rig/bin/E0CM.EXE',
                     'rig/bin/STEPAUX.EXE', 'rig/i2c/run_i2c.py', 'rig/i2c/i2c_gestures.py',
                     'rig/i2c/ILEG.BAT', 'rig/i2c/ILEGA.BAT', 'rig/guests/run_e0.py',
                     'rig/guests/qemuguest.py', 'rig/guests/screens.py',
                     'rig/guests/rigcore/shake_ocr.ps1')
            paths += tuple(f'{rig}/guests/guest/{name}' for rig in ('rig', 'rig95') for name in
                           ('E0SETUP.BAT', 'E0SETUP.REG', 'E0POLL.BAT', 'E0SEND.BAT', 'E0NAP.BAT'))
            paths += ('pkg/block16/BLOCK16.EXE', 'rig/bin/IDLE.EXE', 'rig/i2c/IDLEBAT.BAT')
            paths += tuple(f'pkg/{kit}/{name}' for kit in ('9xd', '9xold', '9xtrace') for name in step.PACKAGE)
            for name in paths:
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
            (root / 'pkg/9xd/PLATDEV.INF').write_text('HKR,,Options,,"D"\n', encoding='ascii')
            shutil.copyfile(root / 'pkg/9xd/PLATDEV.INF', root / 'pkg/9xold/PLATDEV.INF')
            shutil.copyfile(root / 'pkg/9xd/PLATDEV.INF', root / 'pkg/9xtrace/PLATDEV.INF')
            runner = root / 'rig/i2c/run_stepa.py'
            runner.write_text('import sys\n'
                              'assert sys.flags.isolated and sys.flags.dont_write_bytecode\n'
                              'assert sys.argv[1:] == ["--help"]\n', encoding='ascii')
            early_runner = root / 'rig95/run_stepa95.py'
            shutil.copyfile(runner, early_runner)
            wrapper = root / 'legA.ps1'
            shutil.copyfile(Path(__file__).with_name(wrapper.name), wrapper)
            env = dict(os.environ, GUESTQ_RROOT='', GUESTQ_DRYRUN='1',
                       I2C_ME_BASE='', I2C_VM_ROOT=str(root / 'vm'), I2C_PYTHON=sys.executable)
            command = ['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy',
                       'Bypass', '-File', str(wrapper)]

            def dry_run(*reading):
                return subprocess.run([*command, *reading], env=env, text=True,
                                      stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

            for reading, guest, base in (((), '98se', 'w98se-nonusb.qcow2'),
                                         (('stepa-98se',), '98se', 'w98se-nonusb.qcow2'),
                                         (('me',), 'me', 'winme-stock-base.qcow2'),
                                         (('98se-rdcmouse',), '98se', 'w98se-nonusb.qcow2'),
                                         (('me-rdcmouse',), 'me', 'winme-stock-base.qcow2'),
                                         (('98se-diag',), '98se', 'w98se-nonusb.qcow2'),
                                         (('me-diag',), 'me', 'winme-stock-base.qcow2'),
                                         (('98se-trace',), '98se', 'w98se-nonusb.qcow2'),
                                         (('me-trace',), 'me', 'winme-stock-base.qcow2'),
                                         (('98se-blocker',), '98se', 'w98se-nonusb.qcow2'),
                                         (('me-blocker',), 'me', 'winme-stock-base.qcow2')):
                with self.subTest(reading=reading):
                    result = dry_run(*reading)
                    self.assertEqual(result.returncode, 0, result.stdout)
                    self.assertIn(f'guest {guest} port', result.stdout)
                    self.assertIn(f'/bases/{base} package ', result.stdout)
                    if reading and reading[0].endswith(('-trace', '-blocker')):
                        self.assertIn('/pkg/9xtrace', result.stdout)
                    self.assertIn('dry run ok', result.stdout)
            for mode in ('idle', 'dosbox', 'heavy'):
                with self.subTest(control=mode):
                    result = dry_run(f'98se-ctl-{mode}', 'whpx')
                    self.assertEqual(result.returncode, 0, result.stdout)
                    self.assertIn('/pkg/9xtrace', result.stdout)
                    self.assertIn(f'control {mode}', result.stdout)
                    self.assertIn('requested accelerator whpx', result.stdout)
            for reading in ('95', '98fe', '95-rdcmouse', '98fe-rdcmouse',
                            '95-upgrade', '98fe-upgrade', '98se-upgrade', 'me-upgrade'):
                guest = reading.split('-')[0]
                base = {'95': '/win95/base/osr2/disk.img', '98fe': '/plats0/w98fe-plat.img',
                        '98se': '/bases/w98se-nonusb.qcow2', 'me': '/bases/winme-stock-base.qcow2'}[guest]
                with self.subTest(reading=reading):
                    result = dry_run(reading)
                    self.assertEqual(result.returncode, 0, result.stdout)
                    self.assertIn(f'guest {guest} port', result.stdout)
                    self.assertIn(base + ' package ', result.stdout)
                    self.assertEqual('old package ' in result.stdout, reading.endswith('-upgrade'))
                    self.assertIn('dry run ok', result.stdout)

            env['GUESTQ_RROOT'] = str(root).replace(os.sep, '/')
            queued_py = root / 'tools/python/python.exe'
            queued_py.parent.mkdir(parents=True)
            queued_py.touch()
            for guest, base in (('95', 'dos-win95-osr2.img'), ('98fe', 'w98fe-pci.img')):
                # Hide the queued base to verify the exact missing path before Python starts.
                (root / 'bases' / base).unlink()
                result = dry_run(guest)
                self.assertEqual(result.returncode, 4, result.stdout)
                self.assertIn('/bases/' + base, result.stdout)
            env['GUESTQ_RROOT'] = ''

            (root / 'pkg/9xold/RDCHID.VXD').unlink()
            result = dry_run('98se-upgrade')
            self.assertEqual(result.returncode, 4, result.stdout)
            self.assertIn('/pkg/9xold/RDCHID.VXD', result.stdout)
            (root / 'rig95/RDE9X.COM').unlink()
            result = dry_run('98fe')
            self.assertEqual(result.returncode, 4, result.stdout)
            self.assertIn('/rig95/RDE9X.COM', result.stdout)
            self.assertEqual(dry_run('95').returncode, 0)

            invalid = dry_run('stepa-me-rdcmouse')
            self.assertNotEqual(invalid.returncode, 0, invalid.stdout)
            self.assertIn('ValidateSet', invalid.stdout)
            self.assertNotIn('dry run ok', invalid.stdout)
            env['I2C_ME_BASE'] = str(root / 'override.qcow2')
            result = dry_run('me')
            self.assertEqual(result.returncode, 0, result.stdout)
            self.assertIn('override.qcow2 package ', result.stdout)
            runner.write_text('raise SystemExit(7)\n', encoding='ascii')
            result = dry_run('me')
            self.assertEqual(result.returncode, 4, result.stdout)
            self.assertIn('--help failed (exit 7)', result.stdout)
            self.assertNotIn('dry run ok', result.stdout)
            (root / 'pkg/9xd/RDCSTAGE.EXE').unlink()
            result = dry_run('me')
            self.assertEqual(result.returncode, 4, result.stdout)
            self.assertIn('missing: ', result.stdout)
            self.assertIn('/pkg/9xd/RDCSTAGE.EXE', result.stdout)


class HolderControlTests(unittest.TestCase):
    def test_control_uses_debugcon_and_reports_ages_and_holders(self):
        debug = [
            'i2c-trace setup 10 0 polling 0 0 0 0',
            'i2c-trace read 100 0 no-gpio -1 0 64 0006 2',
            'i2c-trace poll event-entry 100 0',
            'i2c-trace poll event-entry 200 20',
            'i2c-trace holder 4000 3800 00002000 00001000 00002000 2 0 0',
            'i2c-trace holder 6000 5800 00002000 00001000 00002000 2 1 0',
            'i2c-trace holder 6500 6300 00002000 00001000 00002000 2 1 0',
            'i2c-trace holder 7000 6800 00001000 00001000 00000000 -1 -1 1',
            'i2c-trace poll event-entry 7100 6900',
            'i2c-trace read 7100 0 no-gpio -1 0 64 0006 2',
            'i2c-trace poll stage 7200 6900 0',
            'i2c-trace poll stage 7300 10 1100',
            'i2c-trace poll stage 8400 1000 1000',
        ]
        result = step.judge_control(debug, 'idle', True, 'tcg')
        self.assertEqual(result['status'], 'control')
        trace = result['trace']
        self.assertEqual(trace['event_entry'], dict(samples=3, max_ms=6900, p50_ms=20,
                                                    p90_ms=6900, p95_ms=6900, p99_ms=6900))
        self.assertEqual(trace['seconds_stage_max_over_1000_ms'], 1)
        self.assertEqual(trace['longest_read_gap_ms'], 7000)
        self.assertEqual(trace['holder']['counts'], dict(samples=4, system_vm=1, nested=2,
                                                        reentered=1, status_unavailable=1,
                                                        over_5000_ms=3))
        self.assertEqual(trace['holder']['dominant_curvm'], '00002000')
        self.assertEqual(trace['holder']['dominant_crit_owner'], '00002000')
        serial = ''.join(f'E0 LOG-BEGIN {name}\n' + '\n'.join(debug) + f'\nE0 LOG-END {name}\n'
                         for name in ('rdchid-log', 'rdchid-log-hold'))
        self.assertEqual(step.trace_evidence(serial)['holder'], trace['holder'])
        self.assertIsNone(step.judge_control([], 'dosbox', False, '')['trace']['longest_read_gap_ms'])

    def test_quiet_boot_plays_taps_without_serial_and_waits_for_exit(self):
        reading = step.StepAReading.__new__(step.StepAReading)
        reading.a = SimpleNamespace(control_seconds=150)
        reading.probes = {}
        clock = [0.0]
        taps = []
        proc = SimpleNamespace(returncode=0, poll=lambda: 0 if clock[0] >= 27 else None)
        reading.start = lambda tag: proc
        reading.stop_step_boot = lambda p: self.assertIs(proc, p)
        reading.debug = lambda tag: ['i2c-trace setup '] if clock[0] >= 3 else []
        reading.set_frame = lambda frame: taps.append((round(clock[0]), frame))

        def sleep(seconds):
            clock[0] += seconds

        with patch.object(step.time, 'monotonic', side_effect=lambda: clock[0]), \
                patch.object(step.time, 'sleep', side_effect=sleep), \
                patch.object(step.q, 'serial_lines', side_effect=AssertionError('serial read')):
            reading.quiet_control_boot('b4')
        self.assertEqual(taps, [(tick, value) for tick in (3, 13, 23)
                                for value in step.GESTURES['tap'] if isinstance(value, str)])


class HoldTests(unittest.TestCase):
    def play(self, name, delay, attempts=1, blocker=False):
        reading = object.__new__(step.StepAReading)
        reading.a = SimpleNamespace(block16=Path('BLOCK16.EXE') if blocker else None)
        reading.steps = {'b4': {'position-before-home': {'guest_tick': 20, 'host_time': 0},
                                'position-before-hold': {'guest_tick': 90, 'host_time': 1}}}
        reading.debug = Mock(return_value=[])
        now = 2
        submitted = []

        def sleep(seconds):
            nonlocal now
            now += seconds

        def send(value):
            submitted.append((now, value))

        def reports(prop, timeout=2):
            if prop != 'reports':
                return None
            return 10 + sum(now >= sent + delay(i) for i, (sent, _) in enumerate(submitted))

        reading.set_frame = Mock(side_effect=send)
        reading.model_property = Mock(side_effect=reports)
        with patch.object(step.time, 'sleep', side_effect=sleep), patch.object(
                step.time, 'monotonic', side_effect=lambda: now):
            for attempt in range(attempts):
                if attempt:
                    reading.release('b4')
                getattr(reading, name)('b4')
        entry = reading.steps['b4'][name]
        return reading, entry['attempts'][-1] if name == 'hold' else entry, submitted, now

    def test_home_gates_the_opening_frames_and_lifts(self):
        _, home, submitted, _ = self.play('home', lambda i: 0.24 if i < 2 else 0)
        self.assertEqual(len(submitted), 22)
        self.assertEqual([value for _, value in submitted[-2:]], [step.frame(step.HOLD_START), ''])
        self.assertEqual(home['frames'][0]['guest_tick'], 20)
        self.assertEqual([row['wait_ms'] for row in home['frames'][:3]], [240, 240, 0])
        self.assertGreaterEqual(submitted[1][0], submitted[0][0] + 0.24)
        self.assertGreaterEqual(submitted[2][0], submitted[1][0] + 0.24)

    def test_home_lifts_after_touch_down_timeout(self):
        _, home, submitted, _ = self.play('home', lambda i: float('inf'))
        self.assertEqual([value for _, value in submitted], [step.HOME[0], ''])
        self.assertTrue(home['frames'][0]['gate_timed_out'])
        self.assertEqual(home['frames'][0]['wait_ms'], 10000)
        self.assertFalse(home['frames'][1]['gate_timed_out'])

    def test_hold_crosses_slop_then_keeps_moving_until_release(self):
        reading, hold, submitted, ended = self.play('hold', lambda i: 0)
        self.assertEqual(hold['reports_before'], 10)
        self.assertEqual(len(hold['frames']), 47)
        first, jump = hold['frames'][:2]
        self.assertEqual(first['guest_tick'], 90)
        self.assertEqual(first['guest_tick_at'], 1)
        self.assertEqual(first['host_time'], 2)
        self.assertEqual((first['reports_before'], first['reports'], first['wait_ms']), (10, 11, 0))
        self.assertEqual((jump['reports_before'], jump['reports'], jump['wait_ms']), (11, 12, 0))
        self.assertEqual(jump['submitted_at'], first['host_time'])
        frames = [value for _, value in submitted]
        self.assertEqual(frames[:2], ['1:1:1125:1250', '1:1:1300:1250'])
        self.assertEqual(frames[2:], (['1:1:1320:1250', '1:1:1300:1250'] * 23)[:-1])
        self.assertEqual(ended, 2 + step.HOLD_SECONDS)
        reading.steps['b4']['disable'] = checkpoint(0)
        reading.release('b4')
        self.assertEqual(reading.set_frame.call_args_list[-1], call(''))
        self.assertNotIn('gate_timed_out', reading.steps['b4']['release'])

    def test_late_touch_down_does_not_delay_the_jump_after_ack(self):
        _, hold, _, ended = self.play('hold', lambda i: 12.7 if i == 0 else 0.04)
        first, jump = hold['frames'][:2]
        self.assertGreaterEqual(first['wait_ms'], 12700)
        self.assertFalse(first['gate_timed_out'])
        self.assertEqual(jump['submitted_at'], first['host_time'])
        self.assertEqual(jump['wait_ms'], 40)
        self.assertAlmostEqual(ended, first['host_time'] + step.HOLD_SECONDS)

    def test_blocker_does_not_wait_for_touch_down_until_appy_recovers(self):
        _, hold, submitted, _ = self.play('hold', lambda i: 8, blocker=True)
        self.assertEqual(len(submitted), 1)
        self.assertTrue(hold['frames'][0]['gate_timed_out'])
        self.assertEqual(hold['frames'][0]['wait_ms'], 2000)

    def test_touch_down_timeout_stops_hold_before_the_jump(self):
        _, hold, submitted, _ = self.play('hold', lambda i: float('inf'))
        self.assertEqual(len(submitted), 1)
        self.assertEqual(hold['frames'][0]['wait_ms'], 15000)
        self.assertTrue(hold['frames'][0]['gate_timed_out'])
        self.assertIsNone(hold['frame_error'])

    def test_jump_gets_five_seconds(self):
        _, hold, _, _ = self.play('hold', lambda i: 5.5 if i == 1 else 0)
        jump = hold['frames'][1]
        self.assertEqual(jump['wait_ms'], 5000)
        self.assertTrue(jump['gate_timed_out'])

    def test_retries_keep_each_hold_and_gate_each_lift(self):
        reading, _, submitted, _ = self.play('hold', lambda i: 0.2, attempts=3)
        attempts = reading.steps['b4']['hold']['attempts']
        self.assertEqual(len(attempts), 3)
        self.assertEqual(sum(value == '' for _, value in submitted), 2)
        for previous, following in zip(attempts, attempts[1:]):
            lift = previous['release']
            self.assertEqual(lift['reports'], previous['reports_before'] + len(previous['frames']) + 1)
            self.assertGreaterEqual(lift['wait_ms'], 200)
            self.assertLessEqual(lift['wait_ms'], 220)
            self.assertFalse(lift['gate_timed_out'])
            self.assertEqual(following['reports_before'], lift['reports'])
            self.assertEqual(following['frames'][0]['frame'], step.HOLD[0])
        self.assertNotIn('release', attempts[-1])

    def test_nudge_timeout_is_evidence_and_the_next_gate_waits_for_its_own_read(self):
        _, hold, _, ended = self.play('hold', lambda i: {2: 1.1, 3: 0.26}.get(i, 0))
        first, second = hold['frames'][2:4]
        self.assertTrue(first['gate_timed_out'])
        self.assertEqual(first['wait_ms'], 1000)
        self.assertFalse(second['gate_timed_out'])
        self.assertGreaterEqual(second['wait_ms'], 260)
        self.assertEqual(second['reports'], 14)
        self.assertIsNone(hold['frame_error'])
        self.assertEqual(ended, 2 + step.HOLD_SECONDS)

    def test_checked_in_frames_match(self):
        for name, contents in fixtures().items():
            with self.subTest(name=name):
                self.assertEqual(Path(__file__).with_name(name).read_bytes(),
                                 contents.encode('ascii'))

    def test_counter_poll_reads_the_model_reports_property(self):
        reading = object.__new__(step.StepAReading)
        reading.qmp = 47400
        with patch.object(step.q, 'qmp', return_value=11) as qmp:
            self.assertEqual(reading.model_property('reports', timeout=1), 11)
        qmp.assert_called_once_with(47400, 'qom-get',
                                    {'path': '/machine/peripheral/tp', 'property': 'reports'},
                                    timeout=1, transaction_timeout=1)

    def test_touch_frames_map_tip_and_release_to_left_button(self):
        reading = Mock(model_kind='touch')
        with patch.object(step.q, 'qmp') as qmp:
            step.StepAReading.set_frame(reading, step.frame(step.HOLD_START))
            step.StepAReading.set_frame(reading, '')

        self.assertEqual([entry.args[1] for entry in qmp.call_args_list], ['input-send-event'] * 2)
        touch, lift = [entry.args[2]['events'] for entry in qmp.call_args_list]
        self.assertEqual([event['type'] for event in touch], ['abs', 'abs', 'btn'])
        self.assertEqual(touch[-1]['data'], {'button': 'left', 'down': True})
        self.assertEqual(lift, [{'type': 'btn', 'data': {'button': 'left', 'down': False}}])


def position(name, tick, x, y, foreground='StepAHoldProbe', hit='StepAHoldProbe'):
    return log(name, f'cursor {tick} {x} {y}\nforeground {foreground}|Front window\n'
                     f'hit {hit}|Under pointer')


def playback(sequence):
    rows = []
    elapsed = 0
    for value in sequence:
        if isinstance(value, str):
            index = len(rows) + 1
            rows.append(dict(index=index, frame=value, submitted_at=elapsed,
                             host_time=elapsed + 0.005, reports=100 + index,
                             reports_before=99 + index, wait_ms=5, gate_timed_out=False))
        else:
            elapsed += value
    return dict(checkpoint(1, 100 + len(rows)), reports_before=100, frames=rows,
                host_time=elapsed + 0.010)


class DisableTests(unittest.TestCase):
    def setUp(self):
        self.positions = (
            position('position-before-home', 120000, 40, 45, 'Shell', 'Shell') +
            position('position-after-home', 400, 10, 10, 'Shell', 'Shell') +
            position('position-before-hold', 600, 10, 10) +
            position('position-after-hold', 999, 20, 20))
        self.serial = (self.positions +
                       log('rdchid-log-hold', 'vxd: RDCHID 1.0, log level 1') +
                       log('held', '980 WM_LBUTTONDOWN 10 10\n990 WM_MOUSEMOVE 20 20\n'
                                   'held 1000 left=down probe=1') +
                       log('disable', 'E0CM: CM_Disable_DevNode CR 0') +
                       log('hold-events', '980 WM_LBUTTONDOWN 10 10\n990 WM_MOUSEMOVE 20 20\n'
                                          '1020 WM_LBUTTONUP 20 20') +
                       log('samples', 'sample 1010 0 left=down probe_up=0\n'
                                      'sample 1200 190 left=up probe_up=1\n'
                                      'sample 11011 10001 left=up probe_up=1') +
                       log('enable', 'E0CM: CM_Enable_DevNode CR 0') + 'E0 STEP enabled\n')
        self.debug = ['vxd: before hold', 'pnp: config 2/0 devnode 00000123',
                      'vxd: Sys_Dynamic_Device_Exit', 'other trace', 'vxd: reboot']
        self.steps = {'home': playback(step.HOME), 'hold': playback(step.HOLD),
                      'position-after-home': {'reports': 122, 'host_time': 8},
                      'position-after-hold': {'reports': 147, 'host_time': 8},
                      'pre-enable': checkpoint(4),
                      'release': {'frame_error': 'controller disabled'}}

    def blocker_reading(self, old=False, spacing=100, stamps='700\n8700', bracket=True,
                        trace=None):
        serial = self.serial
        serial = re.sub(r'^(\d+)(?= WM_)', lambda m: str(int(m[1]) + 8000), serial, flags=re.M)
        serial = serial.replace('held 1000', 'held 9000')
        serial = serial.replace('sample 1010', 'sample 9010').replace('sample 1200', 'sample 9200')
        serial = serial.replace('sample 11011', 'sample 19011')
        serial = serial.replace('E0 LOG-BEGIN held\n', 'E0 LOG-BEGIN held-1\n')
        serial = serial.replace('E0 LOG-END held\n', 'E0 LOG-END held-1\n')
        serial = serial.replace('position-before-hold', 'position-before-hold-1')
        serial = serial.replace('position-after-hold', 'position-after-hold-1')
        serial = serial.replace('cursor 999 ', 'cursor 8999 ')
        serial = serial.replace('E0 LOG-BEGIN position-after-hold-1',
                                'E0 HOLD attempt 1\nE0 WANT hold\nE0 LOG-BEGIN position-after-hold-1')
        entry = playback(step.HOLD)
        if trace is None:
            times = [680, 8750] if old else [680, *range(740, 8700, spacing), 8750]
            if not bracket:
                times.pop()
            trace = [f'i2c-trace read {tick} 0 no-gpio -1 0 64 0006 2' for tick in times]
            trace.extend(['i2c-trace beat 670 0 100 20 24', 'i2c-trace beat 1700 0 100 20 24']
                         if not old else ['i2c-trace beat 670 0 100 20 24'])
        if old:
            entry['frames'] = entry['frames'][:1]
            entry['frames'][0].update(gate_timed_out=True, reports=100, wait_ms=2000)
            serial = serial.split('E0 LOG-BEGIN held-1', 1)[0]
            serial += log('held-1', 'held 9000 left=up probe=0') + 'E0 CHECK stepa-guest FAIL\n'
        serial = re.sub(r'^E0 LOG-BEGIN rdchid-log-hold\n.*?^E0 LOG-END rdchid-log-hold\n',
                        '', serial, flags=re.M | re.S)
        serial += log('blocker', stamps) + log('rdchid-log-hold', '\n'.join(trace))
        steps = dict(self.steps, hold={'attempts': [entry]},
                     **{'position-after-hold-1': {'reports': 101 if old else 147, 'host_time': 8}})
        return serial, steps

    def test_blocker_classifies_bracketed_stall_without_in_window_reads(self):
        serial, steps = self.blocker_reading(old=True)
        result = step.judge_disable(serial, self.debug, steps, blocker=True)
        self.assertEqual(result['status'], 'NOT-OBSERVED')
        self.assertEqual(result['classification'], 'blocker-control')
        self.assertEqual(result['blocker_longest_read_gap_ms'], 8070)
        self.assertEqual(result['blocker']['reads'], [])

    def test_blocker_classifies_me_old_kit_trace(self):
        capture = (Path(__file__).with_name('fixtures') / 'blocker-me-old.txt').read_text(
            encoding='ascii')
        stamps = step.block(capture, 'blocker')
        trace = step.block(capture, 'rdchid-log-hold').splitlines()
        serial, steps = self.blocker_reading(old=True, stamps=stamps, trace=trace)
        serial = serial.replace('cursor 600 ', 'cursor 486727 ').replace('held 9000 ', 'held 528802 ')
        steps['home']['frames'][1].update(gate_timed_out=True, wait_ms=2054)
        result = step.judge_disable(serial, self.debug, steps, blocker=True)
        self.assertEqual(result['status'], 'NOT-OBSERVED')
        self.assertEqual(result['classification'], 'blocker-control')
        self.assertEqual(result['blocker_longest_read_gap_ms'], 6491)
        self.assertEqual(result['blocker']['payload_reads'], 5)

    def test_blocker_old_kit_gap_threshold(self):
        for middle, expected in ((4699, 'rig-starved'), (4700, 'blocker-control')):
            with self.subTest(middle=middle):
                trace = [f'i2c-trace read {tick} 0 no-gpio -1 0 12 000c 1'
                         for tick in (680, middle, 8698, 8750)]
                serial, steps = self.blocker_reading(old=True, trace=trace)
                result = step.judge_disable(serial, self.debug, steps, blocker=True)
                self.assertEqual(result['blocker_longest_read_gap_ms'], middle - 700)
                self.assertEqual(result['classification'], expected)

    def test_blocker_zero_payload_gap_is_clipped_and_requires_both_reads(self):
        # The saved 98 SE trace ends before the block. Use its stamps and
        # read format to exercise a zero-payload window with both brackets.
        start, end = 552654, 560654
        before = 'i2c-trace read 551654 0 no-gpio -1 0 12 ffff 1'
        after = 'i2c-trace read 561654 0 no-gpio -1 0 12 ffff 1'
        failed = 'i2c-trace read 556654 0 no-gpio -1 -1 0 0000 1'
        serial = log('blocker', f'{start}\n{end}')
        for trace, gap in (([before, failed, after], 9000),
                           ([before, failed], None), ([failed, after], None),
                           (['i2c-trace read 310500 0 no-gpio -1 0 12 ffff 1'], None)):
            with self.subTest(trace=trace):
                result = step.blocker_evidence(serial, {'rdchid-log-hold': trace})
                self.assertEqual(result['payload_reads'], 0)
                self.assertEqual(result['blocker_longest_read_gap_ms'], gap)

    def test_blocker_pass_requires_in_window_reads_and_existing_release(self):
        serial, steps = self.blocker_reading()
        result = step.judge_disable(serial, self.debug, steps, blocker=True)
        self.assertEqual(result['status'], 'PASS', result['reason'])
        self.assertEqual(result['blocker_longest_read_gap_ms'], 100)
        self.assertEqual(result['blocker']['heartbeats'], ['i2c-trace beat 1700 0 100 20 24'])
        serial = serial.replace('9020 WM_LBUTTONUP 20 20\n', '')
        result = step.judge_disable(serial, self.debug, steps, blocker=True)
        self.assertEqual(result['status'], 'FAIL')

    def test_blocker_rejects_large_gaps_and_incomplete_control_evidence(self):
        for inputs, tail, status in (
                ({'spacing': 500}, '', 'FAIL'),
                ({'old': True, 'bracket': False}, '', 'NOT-OBSERVED'),
                ({'old': True, 'stamps': '700\n8600'}, '', 'NOT-OBSERVED'),
                ({}, 'E0 WANT hold\n', 'NOT-OBSERVED')):
            with self.subTest(inputs=inputs, tail=tail):
                serial, steps = self.blocker_reading(**inputs)
                result = step.judge_disable(serial + tail, self.debug, steps, blocker=True)
                self.assertEqual(result['status'], status, result['reason'])
                self.assertNotEqual(result.get('classification'), 'blocker-control')

    def test_release_and_unload(self):
        self.assertEqual(step.judge_disable(self.serial, self.debug, self.steps)['status'], 'PASS')

    def retry_reading(self, held_states, timeout=None, lag=None, completed=True, boot_log=None, drained=True):
        steps = dict(self.steps, hold={'attempts': []})
        serial = self.positions.split('E0 LOG-BEGIN position-before-hold', 1)[0]
        for number, held in enumerate(held_states, 1):
            serial += (f'E0 HOLD attempt {number}\n' +
                       position(f'position-before-hold-{number}', 600, 10, 10) +
                       'E0 WANT hold\n' +
                       position(f'position-after-hold-{number}', 999, 20, 20) +
                       log(f'held-{number}', 'held 1000 left=down probe=1' if held else
                           'held 1000 left=up probe=0'))
            entry = playback(step.HOLD)
            if number == timeout:
                entry['frames'][1].update(gate_timed_out=True, wait_ms=5000, reports=101)
            if number == lag:
                entry['frames'][0].update(wait_ms=4800)
            steps['hold']['attempts'].append(entry)
            reports = 101 if number == timeout and not drained else 147
            steps[f'position-after-hold-{number}'] = {'reports': reports, 'host_time': 8}
            if number < len(held_states):
                serial += 'E0 WANT release\n'
        if completed:
            serial += self.serial[self.serial.index('E0 LOG-BEGIN disable'):]
        else:
            serial += 'E0 CHECK stepa-guest FAIL\n'
        if boot_log is not None:
            serial += log('rdchid-log-boot', boot_log)
        return step.judge_disable(serial, self.debug, steps, diag=boot_log is not None)

    def test_diag_combines_boot_mode_and_late_report_evidence(self):
        banner = 'vxd: RDCHID 1.0, log level 2'
        follows = 'i2c: interrupt line \\_SB.GPO0 pin 14 follows the device'
        polling = 'i2c: interrupt line \\_SB.GPO0 pin 14 not readable, polling'
        for boot, drained, mode, classification in (
                (follows, True, 'follows', 'rig-starved'),
                (polling, True, 'polling', 'product-suspect'),
                (banner, True, 'unknown', 'product-suspect'),
                ('', True, 'unknown', 'rig-starved'),
                (polling, False, 'polling', 'rig-starved')):
            with self.subTest(boot=boot, drained=drained):
                result = self.retry_reading([False] * 4, timeout=1, completed=False,
                                            boot_log=boot, drained=drained)
                self.assertEqual(result['status'], 'NOT-OBSERVED')
                self.assertEqual(result['classification'], classification)
                self.assertEqual(result['rdchid_log_boot'], boot.splitlines())
                evidence = result['classification_evidence']
                self.assertEqual(evidence['irq_mode'], mode)
                self.assertIsNone(evidence['hold_report_lines'])
                self.assertEqual(evidence['late_model_irq_attempts'], [1] if drained else [])
                self.assertEqual(result['attempts'][0]['cadence']['gate_timeouts'], [2])

    def test_diag_keeps_cadence_evidence_on_pass(self):
        boot = log('rdchid-log-boot', 'i2c: interrupt line GPO0 pin 14 follows the device')
        result = step.judge_disable(boot + self.serial, self.debug, self.steps, diag=True)
        self.assertEqual(result['status'], 'PASS')
        evidence = result['classification_evidence']
        self.assertEqual(evidence['irq_mode'], 'follows')
        self.assertEqual(evidence['cadence']['hold']['state'], 'on-time')
        self.assertIsNone(evidence['hold_report_lines'])

    def test_trace_keeps_setup_and_counts_overlapping_captures(self):
        setup = 'i2c-trace setup 100 0 follows 1 14 1 1'
        irq = 'i2c-trace read 900 0 irq 1 0 64 0006 2'
        burst = 'i2c-trace read 900 0 irq 1 0 64 0006 0'
        watchdog = 'i2c-trace read 2900 0 watchdog 0 0 64 ffff 100'
        beat = 'i2c-trace beat 1900 0 100 0 24'
        other_beat = 'i2c-trace beat 2850 1 10 0 24'
        late_beat = 'i2c-trace beat 11900 0 100 0 28'
        zero = 'i2c-trace timer arm-zero 901'
        recovery = 'i2c-trace timer recover 901 timer-queued rearmed'
        gap = 'i2c-trace timer entry-gap 11900 8999'
        short_gap = 'i2c-trace timer entry-gap 1001 101'
        pending = 'i2c-trace timer queue-pending 11900 1200'
        queue_failed = 'i2c-trace timer queue-failed 12000'
        deferred = 'i2c-trace timer recover 12000 timer-queue-failed deferred'
        serial = log('rdchid-log-boot', setup + '\nRing (oldest first)\n' + irq)
        serial += log('rdchid-log', '\n'.join([irq, burst, burst, zero, zero, recovery, short_gap,
                                               beat, other_beat, watchdog,
                                               'i2c-trace poll event-entry 1900 500',
                                               'i2c-trace poll stage 2900 300 600']))
        serial += log('rdchid-log-hold', '\n'.join([zero, recovery, watchdog, gap, pending,
                                                    late_beat, queue_failed, deferred,
                                                    'i2c-trace poll appy-entry 11900 4500',
                                                    'i2c-trace poll stage 12000 35 200']))
        result = step.judge_disable(serial + self.serial, self.debug, self.steps,
                                    diag=True, trace=True)
        evidence = result['classification_evidence']
        self.assertEqual(evidence['irq_mode'], 'follows')
        trace = evidence['i2c_trace']
        self.assertEqual(trace['captures']['rdchid-log-boot'], [setup, irq])
        self.assertIn(beat, trace['captures']['rdchid-log'])
        self.assertIn(gap, trace['captures']['rdchid-log-hold'])
        self.assertEqual(trace['timer'],
                         dict(counts={'arm-zero': 2, 'queue-failed': 1, 'entry-gap': 2,
                                      'queue-pending': 1, 'recover': 2},
                              recovery_by_reason={'timer-queued': {'rearmed': 1},
                                                  'timer-queue-failed': {'deferred': 1}},
                              longest_entry_gap_ms=8999, longest_poll_pending_ms=1200))
        self.assertEqual(trace['longest_poll_gap_ms'],
                         {'rdchid-log-boot': {0: None}, 'rdchid-log': {0: 1000, 1: None},
                          'rdchid-log-hold': {0: 9000}})
        self.assertEqual(trace['stage'],
                         {'rdchid-log-boot': dict(max_event_age_ms=None, max_appy_age_ms=None,
                                                  longest_gap_stage='unknown'),
                          'rdchid-log': dict(max_event_age_ms=500, max_appy_age_ms=600,
                                             longest_gap_stage='event'),
                          'rdchid-log-hold': dict(max_event_age_ms=35, max_appy_age_ms=4500,
                                                  longest_gap_stage='appy')})
        self.assertEqual(trace['devices'][0],
                         dict(reads_per_second={0: 3, 2: 1}, longest_read_gap_ms=2000,
                              reads_by_reason={'irq': 3, 'watchdog': 1, 'no-gpio': 0}))

    def test_hold_succeeds_on_first_attempt(self):
        result = self.retry_reading([True])
        self.assertEqual(result['status'], 'PASS')
        self.assertEqual([row['attempt'] for row in result['attempts']], [1])

    def test_hold_succeeds_on_third_attempt_after_a_timeout(self):
        result = self.retry_reading([False, False, True], timeout=1)
        self.assertEqual(result['status'], 'PASS')
        self.assertIn('held after 3 attempts', result['reason'])
        self.assertEqual([row['attempt'] for row in result['attempts']], [1, 2, 3])
        self.assertEqual(result['attempts'][0]['cadence']['gate_timeouts'], [2])
        self.assertEqual(result['held'], ['held 1000 left=down probe=1'])

    def test_hold_never_succeeds(self):
        for timing, classification in (({'timeout': 1}, 'rig-starved'),
                                       ({'lag': 2}, 'rig-starved'),
                                       ({}, 'product-suspect')):
            with self.subTest(timing=timing):
                result = self.retry_reading([False] * 4, completed=False, **timing)
                self.assertEqual(result['status'], 'NOT-OBSERVED')
                self.assertEqual(result['classification'], classification)
                self.assertEqual([row['attempt'] for row in result['attempts']], [1, 2, 3, 4])

    def test_earlier_held_down_cannot_satisfy_the_final_attempt(self):
        result = self.retry_reading([True, False])
        self.assertNotEqual(result['status'], 'PASS')
        self.assertEqual(result['held'], ['held 1000 left=up probe=0'])

    def failed_hold(self):
        return (self.serial[:self.serial.index('E0 LOG-BEGIN held')] +
                log('held', '700 WM_MOUSEMOVE 10 10\nheld 1000 left=up probe=0') +
                'E0 CHECK stepa-guest FAIL\n')

    def test_item2_rejects_home_inside_startup_window(self):
        serial = self.serial.replace('cursor 120000 ', 'cursor 119999 ')
        for mode in ({}, {'diag': True}, {'trace': True}, {'blocker': True}):
            with self.subTest(mode=mode):
                result = step.judge_disable(serial, self.debug, self.steps, **mode)
                self.assertEqual(result['guest_uptime_at_home_ms'], 119999)
                self.assertEqual(result['status'], 'NOT-OBSERVED')
                self.assertEqual(result['classification'], 'startup-window')
                self.assertEqual(result['reason'],
                                 'rig: stimulus started inside the startup window (uptime < 120 s)')
        result = step.judge_disable(self.serial, self.debug, self.steps)
        self.assertEqual(result['guest_uptime_at_home_ms'], 120000)
        self.assertEqual(result['status'], 'PASS')

    def test_post_startup_trace_uses_gate_snapshot_instead_of_clock_offset(self):
        def read(tick):
            return f'i2c-trace read {tick} 0 no-gpio -1 0 64 0006 2'

        anchor = 'i2c-trace poll event-entry 95000 8000'
        early = [read(85000), anchor, read(95001)]
        later = ['i2c-trace poll event-entry 95060 6000', read(95061), read(95101),
                 'i2c-trace poll stage 95150 8000 0',
                 'i2c-trace poll event-entry 95200 25', read(95200)]
        serial = self.serial + log('uptime-wait', 'uptime-before 119000\nuptime-after 120000')
        serial += log('rdchid-log-uptime', '\n'.join(early))
        serial = serial.replace('vxd: RDCHID 1.0, log level 1', '\n'.join(early + later))
        result = step.judge_disable(serial, self.debug, self.steps, trace=True)
        trace = result['classification_evidence']['i2c_trace']
        self.assertEqual(trace['devices'][0]['longest_read_gap_ms'], 10001)
        self.assertEqual(trace['post_startup'], dict(longest_read_gap_ms=99, max_event_age_ms=25))
        unanchored = serial.replace('uptime-after 120000', 'uptime-after 119999')
        result = step.judge_disable(unanchored, self.debug, self.steps, trace=True)
        self.assertEqual(result['classification_evidence']['i2c_trace']['post_startup'],
                         dict(longest_read_gap_ms=None, max_event_age_ms=None))

    def test_position_and_rdchid_blocks_are_retained(self):
        result = step.judge_disable(self.serial, self.debug, self.steps)
        self.assertEqual(result['positions']['position-before-home']['xy'], [40, 45])
        self.assertEqual(result['positions']['position-after-hold']['guest_tick'], 999)
        self.assertEqual(result['positions']['position-before-hold']['foreground'],
                         {'class': 'StepAHoldProbe', 'title': 'Front window'})
        self.assertEqual(result['positions']['position-after-hold']['hit']['title'], 'Under pointer')
        self.assertEqual(result['rdchid_log_hold'], ['vxd: RDCHID 1.0, log level 1'])

    def test_home_without_movement_is_not_observed_even_on_guest_failure(self):
        serial = self.failed_hold().replace('cursor 400 10 10', 'cursor 400 40 45')
        result = step.judge_disable(serial, self.debug, self.steps)
        self.assertEqual(result['status'], 'NOT-OBSERVED')
        self.assertEqual(result['reason'], 'rig: HOME did not move the pointer')
        self.assertIsNone(result['classification'])

    def test_missing_home_position_is_not_observed(self):
        result = step.judge_disable(self.serial.removeprefix(self.positions), self.debug, self.steps)
        self.assertEqual(result['status'], 'NOT-OBSERVED')
        self.assertIn('HOME position evidence', result['reason'])
        self.assertIsNone(result['guest_uptime_at_home_ms'])

    def test_window_classification_checks_foreground_and_hit(self):
        for label in ('foreground', 'hit'):
            with self.subTest(window=label):
                serial = self.failed_hold().replace(f'{label} StepAHoldProbe', f'{label} Shell', 1)
                result = step.judge_disable(serial, self.debug, self.steps)
                self.assertEqual(result['classification'], 'rig-window')

    def test_late_jump_is_classified_even_if_hold_eventually_drains(self):
        hold = self.steps['hold']
        hold['frames'][1]['host_time'] += 0.91
        result = step.judge_disable(self.failed_hold(), self.debug, self.steps)
        self.assertEqual(result['classification'], 'rig-starved')
        self.assertEqual(result['classification_evidence']['cadence']['hold']['hold_jump_ms'], 910)

    def test_touch_down_timeout_overrides_guest_verdict_and_missing_positions(self):
        for name in ('home', 'hold'):
            with self.subTest(name=name):
                self.steps[name]['frames'] = [dict(self.steps[name]['frames'][0],
                                                   gate_timed_out=True, wait_ms=10000)]
                result = step.judge_disable('', self.debug, self.steps)
                self.assertEqual(result['status'], 'NOT-OBSERVED')
                self.assertEqual(result['reason'], 'rig: guest did not read touch-down')
                self.assertEqual(result['classification'], 'rig-starved')
                self.assertEqual(result['classification_evidence']['cadence'][name]['gate_timeouts'], [1])
                self.steps[name] = playback(getattr(step, name.upper()))

    def test_nudge_timeout_classifies_starvation_with_successful_guest_check(self):
        self.steps['hold']['frames'][2].update(gate_timed_out=True, wait_ms=1000)
        result = step.judge_disable(self.serial, self.debug, self.steps)
        self.assertEqual(result['status'], 'PASS')
        self.assertEqual(result['classification'], 'rig-starved')

    def test_last_home_frame_can_drain_after_playback(self):
        home = self.steps['home']
        home['model']['reports'] -= 1
        home['frames'][-1]['reports'] -= 1
        self.steps['position-after-home']['host_time'] = home['host_time'] + 0.05
        result = step.judge_disable(self.failed_hold(), self.debug, self.steps)
        self.assertEqual(result['classification'], 'product-suspect')

    def test_missing_reads_are_evidence_of_lag_with_partial_progress(self):
        hold = self.steps['hold']
        self.steps['position-after-hold']['reports'] -= 1
        hold['frames'][-1]['reports'] -= 1
        result = step.judge_disable(self.failed_hold(), self.debug, self.steps)
        self.assertEqual(result['classification'], 'rig-starved')
        self.assertEqual(result['classification_evidence']['cadence']['hold']['read'], 46)

    def test_product_suspect_when_probe_receives_no_button_down(self):
        result = step.judge_disable(self.failed_hold(), self.debug, self.steps)
        self.assertEqual(result['classification'], 'product-suspect')
        self.assertTrue(result['classification_evidence']['no_probe_button_down'])

    def test_product_suspect_when_button_stays_down_after_disable(self):
        serial = self.serial.replace('sample 11011 10001 left=up probe_up=1',
                                     'sample 11011 10001 left=down probe_up=1')
        result = step.judge_disable(serial, self.debug, self.steps)
        self.assertEqual(result['classification'], 'product-suspect')
        self.assertTrue(result['classification_evidence']['left_down_after_disable'])

    def test_no_product_classification_with_missing_cadence_or_unrelated_failure(self):
        serial = self.serial.replace('CM_Enable_DevNode CR 0', 'CM_Enable_DevNode CR 1')
        self.assertIsNone(step.judge_disable(serial, self.debug, self.steps)['classification'])
        del self.steps['hold']['frames']
        self.assertIsNone(step.judge_disable(self.failed_hold(), self.debug,
                                             self.steps)['classification'])

    def test_priming_tap_release_is_ignored(self):
        serial = self.serial.replace('980 WM_LBUTTONDOWN',
                                     '900 WM_LBUTTONDOWN 10 10\n950 WM_LBUTTONUP 10 10\n980 WM_LBUTTONDOWN')
        self.assertEqual(step.judge_disable(serial, self.debug, self.steps)['status'], 'PASS')
        self.assertEqual(step.judge_disable(serial.replace('1020 WM_LBUTTONUP', '5020 WM_LBUTTONUP'),
                                           self.debug, self.steps)['status'], 'FAIL')

    def test_late_left_up(self):
        serial = self.serial.replace('1020 WM_LBUTTONUP', '5020 WM_LBUTTONUP')
        self.assertEqual(step.judge_disable(serial, self.debug, self.steps)['status'], 'FAIL')

    def test_late_driver_trace_fails(self):
        self.debug[3] = 'PLAT: callback after exit'
        self.assertEqual(step.judge_disable(self.serial, self.debug, self.steps)['status'], 'FAIL')

    def test_no_exit_marker(self):
        self.debug[1] = self.debug[2] = 'pnp: device stopped'
        self.assertEqual(step.judge_disable(self.serial, self.debug, self.steps)['status'], 'NOT-OBSERVED')

    def test_release_measured_from_predisable_tick(self):
        late = self.serial.replace('1020 WM_LBUTTONUP', '5020 WM_LBUTTONUP')
        self.assertEqual(step.judge_disable(late, self.debug, self.steps)['status'], 'FAIL')
        timed = late + log('predisable', 'held 1500 left=down probe=1')
        self.assertEqual(step.judge_disable(timed, self.debug, self.steps)['status'], 'PASS')

    def test_pnp_stop_image_kept(self):
        self.debug[2] = 'pnp: device stopped'
        result = step.judge_disable(self.serial, self.debug, self.steps)
        self.assertEqual(result['status'], 'PASS')
        self.assertIn('image kept loaded', result['reason'])

    def test_pnp_stop_and_fresh_dynamic_load(self):
        self.debug[2] = 'pnp: device stopped'
        self.debug[4] = 'vxd: dynamic load, VMM 40a'
        self.assertEqual(step.judge_disable(self.serial, self.debug, self.steps)['status'], 'PASS')


class UpgradeTests(unittest.TestCase):
    def setUp(self):
        self.serial = {'b2u': step.UPGRADE_STAGED + '\n'}
        self.debug = {boot: ['vxd: marker version 0122 caps 80000062'] for boot in ('b3', 'b4')}
        self.items = {item: {'status': 'PASS'} for item in ('1', '2', '3')}

    def judge(self, completed=True):
        return step.judge_upgrade(self.serial, self.debug, self.items, completed)['status']

    def test_replacement_and_all_checks_pass(self):
        self.assertEqual(self.judge(), 'PASS')

    def test_missing_boot_banner_and_incomplete_run(self):
        self.assertEqual(self.judge(completed=False), 'NOT-OBSERVED')
        self.debug['b4'] = ['PLAT: caps 80000062']
        self.assertEqual(self.judge(), 'NOT-OBSERVED')

    def test_wrong_caps_or_failed_step(self):
        self.items['2']['status'] = 'FAIL'
        self.assertEqual(self.judge(), 'FAIL')
        self.items['2']['status'] = 'PASS'
        self.debug['b3'].append('vxd: marker version 0122 caps 80000462')
        self.assertEqual(self.judge(), 'FAIL')

    def test_replacement_marker_is_required(self):
        self.serial.clear()
        self.assertEqual(self.judge(), 'NOT-OBSERVED')
        self.serial['b2u'] = 'E0 CHECK upgrade-staged FAIL\n'
        self.assertEqual(self.judge(), 'FAIL')


class JudgeTests(unittest.TestCase):
    def test_only_three_items_and_gesture_footer_required(self):
        result = step.judge({'b4': log('events', 'ready')}, {}, {}, {}, 'mtouch')
        self.assertEqual(list(result), ['1', '2', '3'])
        self.assertEqual(result['1']['status'], 'NOT-OBSERVED')
        self.assertIn('Pointer through the RDCHID I2C client over PLAT 0.3.x', result['1']['reason'])

    def test_finish_logs_each_verdict_and_requires_all_pass(self):
        reading = Mock(boots=[], step_faults={}, retries=[], steps={}, probes={}, package_hashes={},
                       a=Mock(guest='98se', rdcmouse=False, diag=False, old_package=None, control=None),
                       model_kind='mtouch', pci_id='fixture', error=None, kit=None)
        reading.dir = '.'
        items = {item: step.verdict('PASS', 'fixture') for item in ('1', '2', '3')}
        with patch.object(step, 'judge', return_value=items), patch.object(step.Path, 'write_text'):
            self.assertTrue(step.StepAReading.finish(reading, True))
            self.assertEqual([call.args[0] for call in reading.note.call_args_list],
                             [f'item {item} PASS: fixture' for item in items])
            self.assertFalse(step.StepAReading.finish(reading, False))
            for item in items:
                with self.subTest(item=item):
                    items[item]['status'] = 'NOT-OBSERVED'
                    self.assertFalse(step.StepAReading.finish(reading, True))
                    items[item]['status'] = 'PASS'


if __name__ == '__main__':
    unittest.main()
