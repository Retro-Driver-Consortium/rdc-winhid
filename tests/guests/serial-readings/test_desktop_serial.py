# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the desktop poller medium and judge saved serial playback."""

import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, call, patch

import struct

import run_desktop_serial
from run_desktop_serial import (BOOTS, COM1_BOOTCONFIG, COM1_REG, DISK95_AUTOEXEC, EXPLORER_2000, EXPLORER_2000_KIND, PHASES,
                                PROFILES, INACTIVE_EXPLORER_2000, INACTIVE_EXPLORER_2000_KIND,
                                RESTART_2000, RESTART_2000_KIND, RESTART_2000_PROMPT,
                                SETUP95_BATCH, SYSTEMS, W95, W95_HARDWARE, WINDOW_2000_LIMIT, Fat12,
                                clear_2000_windows, com2_reg, crlf, desktop_qemu_args, judge, judge_ports, limits,
                                register_2000_windows, setup95_args, setup95_floppy,
                                stage_poller, stage_probe_leg, stage_setup95, stream)

CONTROL = """begin tap 80 60
end tap 80 60
begin drag 80 60
end drag 80 60
"""
READING = """begin tap 80 60
WM_MOUSEMOVE 234 199
WM_LBUTTONDOWN 234 199
WM_LBUTTONUP 234 199
end tap 234 199
begin drag 234 199
WM_MOUSEMOVE 156 129
WM_LBUTTONDOWN 156 129
WM_MOUSEMOVE 310 221
WM_MOUSEMOVE 437 292
WM_LBUTTONUP 437 292
end drag 437 292
"""
VXD = """vxd-log-begin
sertouch: COM1: auto at 9600 baud
vxd-log-end
"""


class Desktop2000(unittest.TestCase):
    def test_registers_serial_variants_with_shared_matcher(self):
        original = object()
        screens = SimpleNamespace(WINDOW_TEMPLATES={EXPLORER_2000_KIND: (original,)})
        register_2000_windows(screens)
        register_2000_windows(screens)
        self.assertEqual(screens.WINDOW_TEMPLATES[EXPLORER_2000_KIND],
                         (original, EXPLORER_2000))
        self.assertEqual(screens.WINDOW_TEMPLATES[INACTIVE_EXPLORER_2000_KIND],
                         (INACTIVE_EXPLORER_2000,))
        self.assertEqual(screens.WINDOW_TEMPLATES[RESTART_2000_KIND], (RESTART_2000,))

    def setUp(self):
        self.reading = Mock()
        self.watcher = Mock()
        self.screens = Mock()
        matches = {
            'restart': (RESTART_2000_KIND, INACTIVE_EXPLORER_2000_KIND),
            'inactive': (INACTIVE_EXPLORER_2000_KIND,),
            'active': (EXPLORER_2000_KIND,),
        }
        self.screens.window_match.side_effect = (
            lambda screen, kind: (0, 0) if kind in matches.get(screen, ()) else None)
        self.screens.fixed_match.side_effect = (
            lambda screen, kind: screen == 'old-restart' and kind == RESTART_2000_PROMPT)

    @patch('run_desktop_serial.time.sleep')
    def test_defers_restart_before_focusing_and_closing_explorer(self, sleep):
        for prompt in ('restart', 'old-restart'):
            with self.subTest(prompt=prompt):
                self.reading.reset_mock()
                self.watcher.capture.side_effect = ['inactive', 'active', 'desktop']
                self.assertEqual(clear_2000_windows(
                    self.reading, self.screens, self.watcher, prompt), 'desktop')
                self.assertEqual(self.reading.send_input.call_args_list,
                                 [call('alt-n'), call('alt-esc'), call('alt-f4')])

    def test_unknown_screen_receives_no_input(self):
        for screen in (None, 'unknown'):
            with self.subTest(screen=screen):
                self.assertEqual(clear_2000_windows(
                    self.reading, self.screens, self.watcher, screen), screen)
        self.reading.send_input.assert_not_called()
        self.watcher.keep.assert_not_called()

    @patch('run_desktop_serial.time.sleep')
    def test_stuck_inactive_window_stops_without_closing_other_windows(self, sleep):
        self.watcher.capture.return_value = 'inactive'
        self.assertIsNone(clear_2000_windows(
            self.reading, self.screens, self.watcher, 'inactive'))
        self.assertEqual(self.reading.send_input.call_args_list,
                         [call('alt-esc')] * WINDOW_2000_LIMIT)


class DesktopMedium(unittest.TestCase):
    def test_bootstrap_and_probe_media(self):
        for guest, ext, wait, helpers in (
                ('2000', 'CMD', '/wait', ('E0RUN.VBS', 'E0SETNT.REG', 'E0OFF.VBS')),
                ('xp', 'CMD', '/wait', ('E0RUN.VBS', 'E0SETNT.REG', 'E0OFF.VBS')),
                ('98se', 'BAT', '/w', ('E0SETUP.REG',)),
                ('me', 'BAT', '/w', ('E0SETUP.REG',)),
                ('95rtm', 'BAT', None, ('E0SETUP.REG',)),
                ('95osr2', 'BAT', None, ('E0SETUP.REG',))):
            with self.subTest(guest=guest), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                source = root / 'guest'
                medium = root / 'medium'
                source.mkdir()
                medium.mkdir()
                setup = f'E0SETUP.{ext}'
                poller = f'E0POLL.{ext}'
                leg = f'E0LEG.{ext}'
                for name in (setup, *helpers):
                    (source / name).write_bytes(b'bootstrap data\r\n')
                dispatch = f'%XC%:\\{leg} %XC%\r\n'.encode('ascii')
                (source / poller).write_bytes(
                    b'echo E0 BOOT>COM1\r\n' + dispatch +
                    (b'mode COM1: BAUD=115200 >NUL 2>&1\r\n' if ext == 'CMD' else b''))

                stage_poller(root, medium, guest)
                self.assertEqual({p.name for p in medium.iterdir()}, {setup, poller, *helpers})
                self.assertEqual((medium / setup).read_bytes(), b'bootstrap data\r\n')
                self.assertEqual((medium / poller).read_bytes(), b'echo E0 BOOT>NUL\r\n' + dispatch)
                self.assertIn(b'>COM1', (source / poller).read_bytes())

                for tag in BOOTS:
                    stage_probe_leg(medium, guest, tag)
                    # Windows 95: the poller's console ends before the probe restarts Windows.
                    start = f'start {wait} ' if wait else 'start '
                    mark = '' if wait else f'echo {tag}>>C:\\E0\\LEG.TXT\r\n'
                    self.assertEqual((medium / leg).read_bytes(),
                                     f'@echo off\r\n{mark}{start}%1:\\SDESK.EXE {tag}\r\n'.encode('ascii'))
                self.assertEqual({p.name for p in medium.glob('E0LEG.*')}, {leg})


class DesktopPorts(unittest.TestCase):
    def test_qemu_ports(self):
        folder = Path('capture')
        touch = 'socket,id=touch,host=127.0.0.1,port=42002,server=on,wait=off'
        debug = 'isa-debugcon,iobase=0xe9,chardev=dbg'
        for guest in PROFILES:
            for tag in ('setup', *BOOTS):
                with self.subTest(guest=guest, tag=tag):
                    serial = f'file:{folder / f"serial-{tag}.log"}'
                    dbg_file = f'file,id=dbg,path={folder / f"debugcon-{tag}.log"}'
                    command = desktop_qemu_args([
                        '-parallel', 'none', '-serial', serial,
                        '-chardev', dbg_file, '-device', debug,
                        '-device', 'qemu-xhci,id=xh,p2=4,p3=0',
                    ], folder, guest, tag, 42002)
                    if tag == 'setup':
                        ports = ['-parallel', 'none', '-serial', serial]
                    elif guest in ('2000', 'xp'):
                        ports = ['-parallel', 'none', '-chardev', touch,
                                 '-serial', 'chardev:touch', '-serial', serial]
                    else:
                        parallel = f'file:{folder / f"parallel-{tag}.log"}'
                        ports = ['-parallel', parallel, '-chardev', touch,
                                 '-serial', 'chardev:touch']
                    self.assertEqual(command, ports + ['-chardev', dbg_file, '-device', debug])


class DesktopJudge(unittest.TestCase):
    def read(self, guest='xp', control=CONTROL, reading=READING, log=VXD, corrupt=False,
             agent='agent-active', channels=('parallel',), system=None, extra='',
             setup='E0 SETUP OK 95\n', restarts={'control': 0, 'reading': 0}):
        system = system or 'os {} {} {} []\n'.format(*SYSTEMS[guest])
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            expected = b''.join(packet for phase in PHASES for packet in stream(phase))
            for tag in BOOTS:
                before = tag == 'control'
                trace = control if before else reading
                if guest in ('2000', 'xp'):
                    identity = 'agent-absent' if before else agent
                else:
                    identity = 'vxd-absent 2' if before else log
                for channel in ('parallel', 'debugcon'):
                    (root / f'{channel}-{tag}.log').touch()
                for channel in ('serial',) if guest in ('2000', 'xp') else channels:
                    (root / f'{channel}-{tag}.log').write_text(
                        f'boot {tag}\n{system}desktop-shell\nscreen 640 480\n{identity}\n{trace}'
                        + 'probe-end\n' + ('installed\n' if before else '') + 'reboot\n' + extra,
                        encoding='ascii')
                (root / f'com1-{tag}.bin').write_bytes(
                    expected[:-1] if corrupt and before else expected)
            if setup is not None:
                (root / 'serial-setup.log').write_text(setup, encoding='ascii')
            return judge(root, guest, restarts)

    def test_agent_and_vxd(self):
        for guest in PROFILES:
            checks = self.read(guest)
            self.assertTrue(all(checks.values()), checks)

    def test_9x_parallel_capture(self):
        checks = self.read('me', channels=('parallel',))
        self.assertTrue(all(checks.values()), checks)

    def test_9x_debugcon_capture(self):
        checks = self.read('98se', channels=('debugcon',))
        self.assertTrue(all(checks.values()), checks)

    def test_9x_requires_exactly_one_nonempty_capture(self):
        for channels in ((), ('serial',), ('parallel', 'debugcon')):
            with self.subTest(channels=channels):
                checks = self.read('98se', channels=channels)
                self.assertFalse(checks['control-complete'])
                self.assertFalse(checks['reading-complete'])

    def test_control_detects_input(self):
        self.assertFalse(self.read(control=READING)['control-no-input'])

    def test_control_stationary_cursor(self):
        for guest in PROFILES:
            for tap_tail, allowed in (
                    ('WM_MOUSEMOVE 80 60\nend tap 80 60', True),
                    ('WM_MOUSEMOVE 81 60\nend tap 80 60', False),
                    ('WM_LBUTTONDOWN 80 60\nend tap 80 60', False),
                    ('end tap 81 60', False)):
                with self.subTest(guest=guest, tap_tail=tap_tail):
                    control = CONTROL.replace('end tap 80 60', tap_tail)
                    checks = self.read(guest, control=control)
                    self.assertEqual(checks['control-no-input'], allowed)

    def test_wrong_playback(self):
        self.assertFalse(self.read(corrupt=True)['control-playback'])

    def test_missing_agent(self):
        self.assertFalse(self.read(agent='')['agent-on-desktop'])

    def test_refused_vcomm(self):
        refused = VXD.replace('vxd-log-end', 'sertouch: COM1: VCOMM open failed (error -2)\nvxd-log-end')
        self.assertFalse(self.read('98se', log=refused)['no-port-refusal'])

    def test_missing_button_up(self):
        self.assertFalse(self.read(reading=READING.replace('WM_LBUTTONUP 234 199\n', ''))['tap'])

    def test_no_motion_while_down(self):
        trace = READING.replace('WM_MOUSEMOVE 310 221\nWM_MOUSEMOVE 437 292\n', '')
        self.assertFalse(self.read(reading=trace)['drag'])

    def test_wrong_target(self):
        self.assertFalse(self.read(reading=READING.replace('437 292', '500 300'))['drag'])


def blank_floppy(files):
    """A 1.44 MB FAT12 image with each (name, data) in its root."""
    image = bytearray(512 * 2880)
    struct.pack_into('<HBHBHHBH', image, 11, 512, 1, 1, 2, 224, 2880, 0xf0, 9)
    image[510:512] = b'\x55\xaa'
    for copy in range(2):
        image[512 * (1 + 9 * copy):512 * (1 + 9 * copy) + 3] = b'\xf0\xff\xff'
    fat = Fat12(image)
    for name, data in files:
        fat.add(name, data)
    return bytes(fat.img)


BOOT_FILES = (('IO.SYS', b'io' * 300), ('MSDOS.SYS', b'[Options]\r\n'), ('COMMAND.COM', b'cc' * 700),
              ('JO.SYS', b'jo'), ('AUTOEXEC.BAT', b'@ECHO OFF\r\nset EXPAND=YES\r\n'),
              ('CONFIG.SYS', b'[menu]\r\nmenudefault=CD,30\r\n'), ('EBD.CAB', bytes(range(256)) * 9))


class Desktop95(unittest.TestCase):
    def setUp(self):
        self.boot = blank_floppy(BOOT_FILES)
        patcher = patch.object(run_desktop_serial, 'BOOT95_SHA256',
                               __import__('hashlib').sha256(self.boot).hexdigest())
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_setup_floppy(self):
        image = Fat12(setup95_floppy(self.boot))
        self.assertNotIn('JO.SYS', image.names())
        self.assertEqual(image.read('AUTOEXEC.BAT'), crlf(SETUP95_BATCH))
        self.assertEqual(image.read('CONFIG.SYS'), b'FILES=30\r\n')
        original = Fat12(self.boot)
        for name in ('IO.SYS', 'MSDOS.SYS', 'COMMAND.COM', 'EBD.CAB'):
            self.assertEqual(image.read(name), original.read(name))
        self.assertEqual(image.names()[:3], ['IO.SYS', 'MSDOS.SYS', 'COMMAND.COM'])

    def test_setup_batch(self):
        lines = SETUP95_BATCH.splitlines()
        # Every copy is checked before OK, which is the only success line.
        for name in (r'C:\E0\E0POLL.BAT', r'C:\E0\E0SETUP.REG', r'C:\AUTOEXEC.BAT'):
            self.assertLess(lines.index(f'IF NOT EXIST {name} GOTO copy'),
                            lines.index('ECHO E0 SETUP OK 95>COM1'))
        # Both bases have an AUTOEXEC.BAT. The targets go first, so their presence proves the copies.
        for name, source in ((r'C:\AUTOEXEC.BAT', 'E0AUTO.BAT'), (r'C:\E0\E0POLL.BAT', 'E0POLL.BAT'),
                             (r'C:\E0\E0SETUP.REG', 'E0SETUP.REG'), (r'C:\E0\E0COM1.REG', 'E0COM1.REG')):
            self.assertLess(lines.index(f'IF EXIST {name} DEL {name}'), lines.index(f'IF EXIST {name} GOTO copy'))
            self.assertLess(lines.index(f'IF EXIST {name} GOTO copy'), lines.index(f'COPY /Y D:\\{source} {name}'))
        self.assertEqual(sum('SETUP OK' in line for line in lines), 1)
        self.assertTrue(all(len(line) < 127 for line in lines))

    def test_planted_floppy_faults(self):
        altered = bytearray(self.boot)
        altered[-1] ^= 1
        with self.assertRaisesRegex(ValueError, 'not the OSR2 Boot.img'):
            setup95_floppy(bytes(altered))
        truncated = self.boot[:-512]
        with patch.object(run_desktop_serial, 'BOOT95_SHA256',
                          __import__('hashlib').sha256(truncated).hexdigest()):
            with self.assertRaisesRegex(ValueError, 'not a FAT12'):
                setup95_floppy(truncated)
        full = Fat12(self.boot)
        with self.assertRaisesRegex(ValueError, 'no room'):
            full.add('BIG.BIN', bytes(512 * 2880))
        with self.assertRaisesRegex(ValueError, '8.3'):
            full.add('TOOLONGNAME.BAT', b'')

    def test_readback_fault(self):
        real_add = Fat12.add

        def drop_tail(fat, name, data):
            real_add(fat, name, data[:-1] if name == 'AUTOEXEC.BAT' else data)
        with patch.object(Fat12, 'add', drop_tail):
            with self.assertRaisesRegex(ValueError, 'read back'):
                setup95_floppy(self.boot)

    def test_disk_autoexec(self):
        with tempfile.TemporaryDirectory() as temporary:
            medium = Path(temporary)
            stage_setup95(medium)
            data = (medium / 'E0AUTO.BAT').read_bytes()
            self.assertEqual((medium / 'E0COM1.REG').read_bytes(), crlf(COM1_REG))
        self.assertEqual(data, crlf(DISK95_AUTOEXEC))
        lines = DISK95_AUTOEXEC.splitlines()
        self.assertEqual(lines[1], r'IF EXIST C:\E0\REG.DON GOTO end')
        steps = [r'REGEDIT /L:SYSTEM.DAT /R:USER.DAT \E0\E0SETUP.REG',
                 r'REGEDIT /L:SYSTEM.DAT /R:USER.DAT \E0\E0COM1.REG',
                 r'IF NOT EXIST C:\E0\RUN.TXT GOTO end', 'IF ERRORLEVEL 1 GOTO end', r'ECHO done>C:\E0\REG.DON']
        places = [lines.index(step) for step in steps]
        self.assertEqual(places, sorted(places))
        self.assertIn('E0POLL.BAT', lines[places[3] - 1])
        self.assertTrue(all(len(line) < 127 for line in lines))

    def test_com1_device(self):
        # Header, an I/O range 3F8h-3FFh, IRQ 4 and the end mark.
        self.assertEqual(COM1_BOOTCONFIG.hex(' '),
                         '00 04 00 00 00 00 00 00 '
                         '14 00 00 00 02 00 00 00 00 00 0c 00 f8 03 ff 03 00 00 00 03 '
                         '10 00 00 00 04 00 00 00 00 00 04 00 00 00 00 00 00 00 00 00')
        self.assertTrue(COM1_REG.startswith('REGEDIT4\n\n['))
        self.assertIn('"PortName"="COM1"', COM1_REG)
        self.assertIn(r'"Driver"="Ports\\0001"', COM1_REG)
        self.assertTrue(all(len(line) < 250 for line in COM1_REG.splitlines()))

    def test_machine_and_boot_order(self):
        self.assertIn('-icount', W95_HARDWARE)
        command = ['-m', '64', '-serial', 'file:s', '-boot', 'order=c']
        setup = setup95_args(command, Path('a.img'))
        self.assertEqual(setup[:-2], ['-m', '64', '-serial', 'file:s', '-boot', 'order=a'])
        self.assertEqual(setup[-2:], ['-drive', f'file={Path("a.img")},format=raw,if=floppy,index=0,readonly=on'])
        self.assertEqual(command[-1], 'order=c')
        for guest in W95:
            self.assertEqual(limits(guest), (900, 300, 300))
        self.assertEqual(limits('98se'), (300, 100, 100))


class Desktop95Judge(unittest.TestCase):
    read = DesktopJudge.read

    def test_saved_evidence(self):
        for guest in W95:
            with self.subTest(guest=guest):
                for setup in (None, '', 'E0 SETUP FAIL 95 copy\n', 'E0 SETUP FAIL 95 copy\nE0 SETUP OK 95\n',
                              'E0 SETUP FAIL\nE0 SETUP OK 95\n'):
                    self.assertFalse(self.read(guest, setup=setup)['dos-setup'])
                for restarts in (None, {}, {'control': 0}, {'control': 0, 'reading': 1}):
                    self.assertFalse(self.read(guest, restarts=restarts)['restarted'])
                for other in PROFILES:
                    if other != guest:
                        line = 'os {} {} {} []\n'.format(*SYSTEMS[other])
                        self.assertFalse(self.read(guest, system=line)['control-system'])
                self.assertFalse(self.read(guest, system='\n')['reading-system'])
                self.assertFalse(self.read(guest, extra='shutdown-error 5\n')['reading-complete'])
        # A capture of an earlier profile may predate the line, not contradict it.
        self.assertTrue(self.read('98se', system='\n', setup=None)['control-system'])
        self.assertFalse(self.read('98se', system='\n')['control-system'])
        self.assertFalse(self.read('98se', system='os 1 4.0 950 []\n')['control-system'])
        for bad in ('os-error 5\n', 'os 1 4.10 2222\n', 'os 1 4.10 2222 []\nos-error 5\n', 'os 1 4.10 2222 []\n' * 2):
            self.assertFalse(self.read('98se', system=bad)['control-system'])
        self.assertTrue(self.read('98se', system='\n', setup='E0 SETUP OK\n')['control-system'])

    def test_95_profiles(self):
        for guest in W95:
            with self.subTest(guest=guest):
                self.assertTrue(all(self.read(guest).values()))
                self.assertFalse(self.read(guest, log='')['vxd-log'])
                refused = VXD.replace('vxd-log-end', 'sertouch: COM1: port busy\nvxd-log-end')
                self.assertFalse(self.read(guest, log=refused)['no-port-refusal'])
                open_owner = 'sertouch: COM1: VCOMM open failed (error -2)\n'
                served = 'sertouch: COM1: auto at 9600 baud\n'
                between = VXD.replace(served, open_owner + 'vxd: mouse driven by RDCHID\n' + served)
                self.assertTrue(all(self.read(guest, log=between).values()))
                # Not recovered, lost again, refused twice, or another error.
                for rows in (open_owner, served + open_owner, open_owner * 2 + served,
                             open_owner.replace('-2', '-1') + served,
                             open_owner.replace('open', 'read') + served,
                             open_owner.replace('open', 'remove notification') + served):
                    self.assertFalse(self.read(guest, log=VXD.replace(served, rows))['no-port-refusal'], rows)
                    self.assertFalse(self.read(guest, log=VXD.replace(served, rows * 2))['no-port-refusal'], rows)
                # The log printed twice is one refusal. Two refusals are two,
                # whether or not the other lines between them differ.
                pair, banner = open_owner + served, 'vxd: RDCHID 1.0, log level 1\n'
                self.assertTrue(self.read(guest, log=VXD.replace(served, (banner + pair) * 2))['no-port-refusal'])
                for rows in (pair * 2, banner + pair * 2, (banner + pair) * 3, (banner + pair * 2) * 2,
                             banner + pair + 'sertouch: COM1: closed\n' + pair,
                             banner + pair + 'vxd: one\n' + pair + 'vxd: two\n',
                             banner + pair + banner + 'vxd: one\n' + pair):
                    self.assertFalse(self.read(guest, log=VXD.replace(served, rows))['no-port-refusal'], rows)
                silent = VXD.replace('auto at 9600 baud', 'closed')
                self.assertFalse(self.read(guest, log=silent)['vcomm-ready'])
                self.assertFalse(self.read(guest, control=READING)['control-no-input'])
                self.assertFalse(self.read(guest, reading=CONTROL)['tap'])

    def test_longer_live_log(self):
        """A stress run's live log goes on where the startup log ends."""
        served = 'sertouch: COM1: auto at 9600 baud\n'
        first = 'vxd: RDCHID 1.0, log level 1\nsertouch: COM1: VCOMM open failed (error -2)\n' + served
        more = 'sertouch: COM1: elo at 9600 baud\n'
        self.assertTrue(self.read('95osr2', log=VXD.replace(served, first + first + more))['no-port-refusal'])
        lost = more + 'sertouch: COM1: VCOMM read failed (error -3)\n'
        self.assertFalse(self.read('95osr2', log=VXD.replace(served, first + first + lost))['no-port-refusal'])


class PortStressTest(unittest.TestCase):
    EXITS = {'force': 'restarted after 15 s', 'stop': 'qemu exit 0 after 30 s'}
    BIOS = 'SeaBIOS (version 1)\nBUILD: gcc\n'
    FORCE = BIOS + 'ports force\nserved\nopens 9 9, com2 refused 0 error 0\nalive 60 60\nexit 6 after 80 81 opens, com2 refused 0\nset VGA mode 3\n' + BIOS
    STOP = BIOS + 'ports stop\nserved\nopens 9 9, com2 refused 0 error 0\nalive 60 60\nexit 1 after 80 81 opens, com2 refused 0\nset VGA mode 13\n'

    def log(self, lpt1='lpt1 opened 79 refused 0 error 0', com2='com2 opened 79 refused 0 error 0',
            cycles='cycles 61', opens=(13, 25, 38, 50, 64, 77), extra=()):
        rows = [f'cycle {10 * n} opens {count}' for n, count in enumerate(opens, 1)]
        return '\n'.join(['ports reading', 'served', *rows, *extra, cycles, lpt1, com2,
                          'longest 40 ms', 'ports-end', ''])

    def probe(self, rows=None):
        rows = ['elo at 19200 baud', 'elo at 9600 baud'] * 30 if rows is None else rows
        live = '\n'.join('sertouch: COM1: ' + row for row in rows + ['auto at 9600 baud'])
        return ('vxd: RDCHID 1\nsertouch: COM1: auto at 9600 baud\n'
                f'vxd: RDCHID 1\nsertouch: COM1: auto at 9600 baud\n{live}\nvxd-log-end\n')

    def failed(self, reading=None, probe=None, force=FORCE, stop=STOP, exits=EXITS, guest='95osr2'):
        logs = {'ports-reading': self.log() if reading is None else reading, 'ports-force': force,
                'ports-stop': stop, 'parallel-reading': self.probe() if probe is None else probe}
        with tempfile.TemporaryDirectory() as temporary:
            for name, text in logs.items():
                if text:
                    (Path(temporary) / (name + '.log')).write_bytes(text.replace('\n', '\r\n').encode('ascii'))
            return [name for name, passed in judge_ports(Path(temporary), guest, exits).items() if not passed]

    def test_judge(self):
        self.assertEqual(self.failed(), [])
        self.assertEqual(self.failed(self.log(lpt1='lpt1 opened 0 refused 9 error 2')), [])
        self.assertEqual(self.failed(self.log(lpt1='lpt1 opened 0 refused 9 error 5')), ['ports-lpt1'])
        self.assertEqual(self.failed(self.log(com2='com2 opened 0 refused 9 error 2')), ['ports-com2'])
        self.assertEqual(self.failed(self.log(cycles='cycles 12')), ['ports-cycles'])
        self.assertEqual(self.failed(self.log(opens=(13, 13, 38, 50, 64, 77))), ['ports-progress'])
        self.assertEqual(self.failed(self.log(extra=['failed serve 4'])), ['ports-cycles'])
        self.assertEqual(len(self.failed('', '', '', '')), 7)

    def test_reopened(self):
        pair = ['elo at 19200 baud', 'elo at 9600 baud']
        for rows in ([], pair * 29, pair * 20 + pair[:1] + pair * 9, pair * 20 + pair[1:] + pair * 20):
            self.assertEqual(self.failed(probe=self.probe(rows)), ['ports-reopened'], rows)
        self.assertEqual(self.failed(probe=self.probe().replace('auto at 9600 baud\nvxd-log-end', 'x')),
                         ['ports-reopened'])

    def test_exits(self):
        for exits in ({'force': 'timeout', 'stop': 'did not start'}, {},
                      {'force': 'qemu exit 0 after 15 s', 'stop': 'restarted after 15 s'}):
            self.assertEqual(self.failed(exits=exits), ['ports-force', 'ports-stop'])
        # Another way out than the one asked for, a refused one, and no service or opens before it.
        for old, new in ((self.BIOS, None), ('served\n', ''), ('80 81 opens', '80 9 opens'),
                         ('opens 9 9, com2 refused 0 error 0\n', ''),
                         ('refused 0\n', 'refused 0\nfailed exit 5\n'), ('opens, com2 refused 0', 'opens, com2 refused 3')):
            force = self.FORCE[:-len(self.BIOS)] if new is None else self.FORCE.replace(old, new)
            stop = self.STOP + self.BIOS if new is None else self.STOP.replace(old, new)
            self.assertEqual(self.failed(force=force, stop=stop), ['ports-force', 'ports-stop'], old)

    def test_refusals_before_service(self):
        force, stop = (log.replace('refused 0', 'refused 5') for log in (self.FORCE, self.STOP))
        self.assertEqual(self.failed(force=force, stop=stop), [])

    def test_message_screen(self):
        exits = dict(self.EXITS, force='restarted after 75 s, 1 keys at the KERNEL32 fault')
        self.assertEqual(self.failed(exits=exits), ['ports-force'])
        self.assertEqual(self.failed(exits=exits, guest='95rtm'), [])
        for screen in (None, SimpleNamespace(w=640, h=480, rgb=bytes(640 * 480 * 3)),
                       SimpleNamespace(w=720, h=400, rgb=bytes(720 * 400 * 3))):
            self.assertFalse(run_desktop_serial.kernel32_fault(screen))

    def test_saved_stress_run_needs_its_logs(self):
        with tempfile.TemporaryDirectory() as temporary:
            for package, code in (({}, 0), ({'PORTS.EXE': 'x'}, 1)):
                result = {'guest': '95osr2', 'error': None, 'package_sha256': package}
                (Path(temporary) / 'result.json').write_text(json.dumps(result), encoding='ascii')
                with patch.object(run_desktop_serial, 'judge', return_value={}), \
                        patch('sys.argv', ['run', 'check', temporary]), patch('builtins.print'):
                    self.assertEqual(run_desktop_serial.main(), code)

    def test_exit_boots_keep_a_restart(self):
        base = ['-action', 'reboot=shutdown', '-chardev', 'file,id=dbg,path=x', '-device',
                'isa-debugcon,iobase=0xe9,chardev=dbg', '-parallel', 'none', '-serial', 'file:x',
                '-device', 'qemu-xhci,id=xh,p2=4,p3=0']
        for tag, kept in (('control', True), ('reading', True), ('force', False), ('stop', False)):
            command = desktop_qemu_args(list(base), Path('capture'), '98se', tag, 42002, True)
            self.assertEqual('reboot=shutdown' in command, kept)
            self.assertEqual('-action' in command, kept)

    def test_second_port(self):
        text = com2_reg(8)
        for part in ('*PNP0500\\0008', 'Ports\\\\0008', 'Ports\\0008', '"PortName"="COM2"', 'f8,02,ff,02'):
            self.assertIn(part, text)
        self.assertNotIn('COM1', text)
        self.assertNotIn('0001', text)


if __name__ == '__main__':
    unittest.main()
