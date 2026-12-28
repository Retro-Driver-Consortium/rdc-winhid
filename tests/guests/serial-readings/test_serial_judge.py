# SPDX-License-Identifier: GPL-2.0-or-later
"""No-guest checks for playback bytes and the NT serial reading judge."""

import json
import os
from pathlib import Path
import re
import subprocess
import sys
import unittest
from tempfile import TemporaryDirectory
from unittest.mock import Mock, patch

import run_serial
from run_serial import (PROFILES, SAFE_SCREENS, Screen, check, glyphs, medium_files, packets,
                        read_ppm, safe_screen, smartset, wait_poweroff, write_ppm)
from serial_judge import PHASES, POWEROFF_LIMITS, POWEROFF_SECONDS, judge

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
NT3 = ('nt31', 'nt35', 'nt351')


CONTROL = r"""service-error 1060
devices-end
serial-service 1 4
serialcomm type=1 size=5 [\Device\Serial0] [COM1]
serialcomm type=1 size=5 [\Device\Serial1] [COM2]
serialcomm-status 259
link COM1 [\Device\Serial0]
link COM2 [\Device\Serial1]
screen 640 480
begin tap 80 60
end tap 80 60
begin drag 80 60
end drag 80 60
com1-open ok
final-service-error 1060
probe-end
E0 SERIAL INSTALLED
E0 SERIAL POWEROFF
"""
READING = r"""service 1 4
device PointerPort1
device KeyboardPort1
device PointerClass0
devices-end
map PointerPort \Device\PointerPort1 \Registry\Machine\System\CurrentControlSet\Services\RDCTSER
map KeyboardPort \Device\KeyboardPort1 \Registry\Machine\System\CurrentControlSet\Services\RDCTSER
map PointerClass \Device\PointerClass0 \Registry\Machine\System\CurrentControlSet\Services\Mouclass
serial-service 1 4
serialcomm type=1 size=5 [\Device\Serial0] [COM1]
serialcomm type=1 size=5 [\Device\Serial1] [COM2]
serialcomm-status 259
link COM1 [\Device\Serial0]
link COM2 [\Device\Serial1]
screen 640 480
begin tap 80 60
WM_MOUSEMOVE 234 199
WM_LBUTTONDOWN 234 199
WM_LBUTTONUP 234 199
end tap 234 199
begin drag 234 199
WM_MOUSEMOVE 156 129
WM_LBUTTONDOWN 156 129
WM_MOUSEMOVE 300 200
WM_LBUTTONUP 437 292
end drag 437 292
com1-open error 5
final-service 1 4
probe-end
E0 SERIAL POWEROFF
"""
PLAYED = {'control': PHASES, 'reading': PHASES}
EXITED = {'outcome': 'exited', 'exit_code': 0, 'elapsed_seconds': 10}
SAFE_SCREEN = {'outcome': 'safe-screen', 'elapsed_seconds': 20}
POWEROFF = {'control': EXITED, 'reading': SAFE_SCREEN}


class SerialJudgeTest(unittest.TestCase):
    def test_smartset(self):
        self.assertEqual(smartset(2048, 2048, True),
                         bytes.fromhex('55 54 01 00 08 00 08 80 00 e4'))
        self.assertEqual(smartset(2048, 2048, False),
                         bytes.fromhex('55 54 04 00 08 00 08 80 00 e7'))
        drag = list(packets('drag'))
        self.assertEqual(drag[-1], smartset(2800, 2500, False))
        self.assertTrue(all(packet[2] == 1 for packet in drag[:-1]))

    def test_complete(self):
        self.assertTrue(all(judge(CONTROL, READING, PLAYED, POWEROFF).values()))
        self.assertTrue(all(judge(CONTROL, READING, PLAYED,
                                  {'control': SAFE_SCREEN, 'reading': EXITED}).values()))

    def test_shutdown_observation(self):
        screen = Mock()
        for code, sample, expected in (
                (0, None, EXITED | {'elapsed_seconds': 0}),
                (2, None, EXITED | {'exit_code': 2, 'elapsed_seconds': 0}),
                (None, screen, SAFE_SCREEN | {'elapsed_seconds': 0}),
                (None, None, {'outcome': 'timeout', 'elapsed_seconds': POWEROFF_SECONDS})):
            with self.subTest(code=code, expected=expected):
                clock = Mock()
                clock.monotonic.side_effect = lambda: clock.sleep.call_count
                proc = Mock(poll=Mock(return_value=code))
                save = Mock()
                with patch('run_serial.time', clock), patch('run_serial.safe_screen', return_value=True):
                    self.assertEqual(wait_poweroff(proc, 0, Mock(return_value=sample), save), expected)
                if expected['outcome'] == 'safe-screen':
                    save.assert_called_once_with(screen)
                else:
                    save.assert_not_called()

    def test_control_activity(self):
        control = CONTROL.replace('end drag 80 60', 'WM_MOUSEMOVE 100 60\nend drag 100 60')
        result = judge(control, READING, PLAYED)
        self.assertFalse(result['control-no-input'])
        self.assertFalse(result['pointer-class-delivery'])

    def test_port_registry_without_object(self):
        result = judge(CONTROL, READING.replace('device PointerPort1\n', ''), PLAYED)
        self.assertFalse(result['pointer-port'])
        self.assertFalse(result['pointer-class-delivery'])

    def test_serial_ports(self):
        # Either stored form of the device name counts; a missing part does not.
        for old, new in ((r'[\Device\Serial0] [COM1]', '[Serial0] [COM1]'),):
            self.assertTrue(all(judge(CONTROL.replace(old, new), READING.replace(old, new),
                                      PLAYED, POWEROFF).values()))
        for old, new in (('serial-service 1 4', 'serial-service 1 1'), ('serialcomm-status 259', 'serialcomm-status 2'),
                         (r'[\Device\Serial0] [COM1]', r'[\Device\Serial0] [COM3]'), ('link COM1', 'link-error COM1'),
                         (r'link COM1 [\Device\Serial0]', r'link COM1 [\Device\Serial1]'),
                         (r'link COM1 [\Device\Serial0]', r'link COM1 [\??\Serial0]')):
            with self.subTest(fault=old):
                self.assertIn(old, CONTROL)
                self.assertFalse(judge(CONTROL.replace(old, new), READING, PLAYED)['control-serial-ports'])
                self.assertFalse(judge(CONTROL, READING.replace(old, new), PLAYED)['reading-serial-ports'])
        both = READING.replace('com1-open error 5', 'com1-open ok\ncom1-open error 5')
        self.assertFalse(judge(CONTROL, both, PLAYED)['port-owner'])
        self.assertFalse(judge(CONTROL.replace('com1-open ok', 'com1-open error 5'), READING, PLAYED)['port-owner'])
        self.assertFalse(judge(CONTROL, READING.replace('com1-open error 5', 'com1-open ok'), PLAYED)['port-owner'])

    def test_input_without_class_map(self):
        result = judge(CONTROL, READING.replace('map PointerClass ', 'other '), PLAYED)
        self.assertTrue(result['drag'])
        self.assertFalse(result['pointer-class-delivery'])

    def test_drag_without_held_motion(self):
        result = judge(CONTROL, READING.replace('WM_MOUSEMOVE 300 200\n', ''), PLAYED)
        self.assertFalse(result['drag'])

    def test_unclean_poweroff(self):
        for boot in PLAYED:
            for observation in (None, EXITED | {'exit_code': 1},
                                SAFE_SCREEN | {'elapsed_seconds': 61},
                                SAFE_SCREEN | {'exit_code': 1},
                                {'outcome': 'timeout', 'elapsed_seconds': 60},
                                {'exit_code': 0, 'elapsed_seconds': 10}):
                with self.subTest(boot=boot, observation=observation):
                    result = judge(CONTROL, READING, PLAYED, POWEROFF | {boot: observation})
                    self.assertFalse(result['clean-poweroff'])
        for line in ('final-service 1 4', 'E0 SERIAL POWEROFF'):
            with self.subTest(missing=line):
                result = judge(CONTROL, READING.replace(line, ''), PLAYED, POWEROFF)
                self.assertFalse(result['clean-poweroff'])

    def test_saved_captures(self):
        # QEMU's own exit needs no shutdown screen; test_saved_safe_screen has those.
        ended = {'control': EXITED, 'reading': EXITED}
        stream = b''.join(packet for phase in PHASES for packet in packets(phase))
        with TemporaryDirectory() as temp:
            folder = Path(temp)
            (folder / 'serial-control.log').write_text(CONTROL, encoding='ascii')
            (folder / 'serial-reading.log').write_text(READING, encoding='ascii')
            captures = {tag: folder / f'com1-{tag}.bin' for tag in PLAYED}
            for capture in captures.values():
                capture.write_bytes(stream)
            self.assertTrue(all(check(folder, PLAYED, ended).values()))
            command = [sys.executable, '-B', str(Path(__file__).with_name('run_serial.py')),
                       'check', str(folder)]
            result = {'played': PLAYED, 'error': None, 'checks': {'clean-poweroff': True}}
            for evidence, expected in (({'poweroff': ended}, 0), ({'poweroff': POWEROFF}, 1), ({}, 1),
                                       ({'poweroff': {'control': EXITED}}, 1),
                                       ({'poweroff': {'reading': EXITED}}, 1)):
                with self.subTest(evidence=evidence):
                    (folder / 'result.json').write_text(json.dumps(result | evidence), encoding='ascii')
                    checked = subprocess.run(command, capture_output=True, text=True)
                    self.assertEqual(checked.returncode, expected, checked.stderr)
                    self.assertEqual(json.loads(checked.stdout)['clean-poweroff'], expected == 0)
            for tag, capture in captures.items():
                with self.subTest(tag=tag, damage='missing'):
                    capture.unlink()
                    self.assertFalse(all(check(folder, PLAYED, ended).values()))
                with self.subTest(tag=tag, damage='truncated'):
                    capture.write_bytes(stream[:-1])
                    self.assertFalse(all(check(folder, PLAYED, ended).values()))
                capture.write_bytes(stream)

    def test_incomplete_playback(self):
        result = judge(CONTROL, READING, {'control': PHASES, 'reading': ['tap']})
        self.assertFalse(result['reading-complete'])
        self.assertFalse(result['pointer-class-delivery'])


def blank(shade=255):
    return Screen(640, 480, bytes([shade]) * 640 * 480 * 3)


def lettered(shade=255):
    """A screen with a dark bar in the NT 4.0 message box."""
    rgb = bytearray(blank(shade).rgb)
    for y in range(168, 172):
        for x in range(250, 300):
            rgb[(y * 640 + x) * 3:(y * 640 + x) * 3 + 3] = b'\0\0\0'
    return Screen(640, 480, bytes(rgb))


SPEC = {'rows': (164, 180), 'columns': (242, 430), 'sha256': glyphs(lettered(), (164, 180), (242, 430))}


class SystemsTest(unittest.TestCase):
    def test_profiles(self):
        self.assertEqual(sorted(PROFILES), ['nt31', 'nt35', 'nt351', 'nt4'])
        self.assertEqual(PROFILES['nt4']['hw'], ['-machine', 'pc', '-cpu', 'pentium', '-m', '128',
                                                 '-rtc', 'base=localtime'])
        self.assertEqual(PROFILES['nt4']['boot_seconds'], 105)
        self.assertEqual(PROFILES['nt31']['hw'][3:6], ['486', '-m', '32'])
        self.assertEqual(PROFILES['nt351']['hw'][-2:], ['-icount', 'shift=auto,sleep=on'])
        self.assertEqual(medium_files('nt4'), (('SERIAL.REG', 'SPROBE.EXE', 'RDCOFF.EXE'),
                                               ('RDCTSER.SYS', 'RDCTSER.REG', 'RDCTSER.INI')))
        for system in NT3:
            self.assertEqual(medium_files(system), (('SPROBE.EXE',), ('RDCTSER.SYS', 'RDCTSER.INI')))
            self.assertEqual(PROFILES[system]['family'], 'nt3')

    def test_complete_per_system(self):
        for system in NT3:
            with self.subTest(system=system):
                self.assertTrue(all(judge(CONTROL, READING, PLAYED, POWEROFF, system=system).values()))
                result = judge(CONTROL, READING.replace('device PointerPort1\n', ''), PLAYED,
                               POWEROFF, system=system)
                self.assertFalse(result['pointer-port'])
                result = judge(CONTROL.replace('service-error 1060\n', 'service 1 4\n'), READING,
                               PLAYED, POWEROFF, system=system)
                self.assertFalse(result['control-no-driver'])
                result = judge(CONTROL, READING.replace('Services\\Mouclass', 'Services\\Other'),
                               PLAYED, POWEROFF, system=system)
                self.assertFalse(result['pointer-class-map'])
                result = judge(CONTROL, READING.replace('WM_LBUTTONUP 234 199\n', ''), PLAYED,
                               POWEROFF, system=system)
                self.assertFalse(result['tap'])
        with self.assertRaises(ValueError):
            judge(CONTROL, READING, PLAYED, POWEROFF, system='nt5')

    def test_poweroff_limits(self):
        self.assertEqual(POWEROFF_LIMITS['nt4'], POWEROFF_SECONDS)
        late = SAFE_SCREEN | {'elapsed_seconds': 100}
        self.assertFalse(judge(CONTROL, READING, PLAYED, POWEROFF | {'reading': late})['clean-poweroff'])
        for system in NT3:
            with self.subTest(system=system):
                self.assertTrue(judge(CONTROL, READING, PLAYED, POWEROFF | {'reading': late},
                                      system=system)['clean-poweroff'])
                too_late = SAFE_SCREEN | {'elapsed_seconds': POWEROFF_LIMITS[system] + 1}
                self.assertFalse(judge(CONTROL, READING, PLAYED, POWEROFF | {'reading': too_late},
                                       system=system)['clean-poweroff'])

    def test_safe_screen_per_system(self):
        self.assertEqual(sorted(SAFE_SCREENS), sorted(PROFILES))
        screen = lettered()
        for system in PROFILES:
            self.assertFalse(safe_screen(screen, system))
            self.assertFalse(safe_screen(blank(), system))
        with patch.dict(SAFE_SCREENS, {'nt31': SPEC}):
            self.assertTrue(safe_screen(screen, 'nt31'))
            self.assertFalse(safe_screen(blank(), 'nt31'))
            self.assertFalse(safe_screen(Screen(800, 600, bytes(800 * 600 * 3)), 'nt31'))
            self.assertFalse(safe_screen(screen, 'nt4'))

    def test_shutdown_wait(self):
        desktop, message = blank(128), lettered()
        for name, frames, outcome, saved in (
                ('message at once', [message], 'safe-screen', message),
                ('message later', [desktop, desktop, message], 'safe-screen', message),
                ('another settled screen', [desktop], 'timeout', desktop),
                ('no capture', [None], 'timeout', None)):
            with self.subTest(name=name), patch.dict(SAFE_SCREENS, {'nt31': SPEC}):
                clock = Mock()
                clock.monotonic.side_effect = lambda: clock.sleep.call_count
                shots = iter(frames)
                save = Mock()
                with patch('run_serial.time', clock):
                    observation = wait_poweroff(Mock(poll=Mock(return_value=None)), 0,
                                                lambda deadline: next(shots, frames[-1]), save, 'nt31')
                self.assertEqual(observation['outcome'], outcome)
                if saved is None:
                    save.assert_not_called()
                else:
                    save.assert_called_once_with(saved)

    def test_saved_safe_screen(self):
        stream = b''.join(packet for phase in PHASES for packet in packets(phase))
        with TemporaryDirectory() as temp, patch.dict(SAFE_SCREENS, {'nt31': SPEC}):
            folder = Path(temp)
            (folder / 'screens').mkdir()
            (folder / 'serial-control.log').write_text(CONTROL, encoding='ascii')
            (folder / 'serial-reading.log').write_text(READING, encoding='ascii')
            for tag in PLAYED:
                (folder / f'com1-{tag}.bin').write_bytes(stream)
                write_ppm(folder / 'screens' / f'{tag}-shutdown.ppm', lettered())
            evidence = {'control': SAFE_SCREEN, 'reading': SAFE_SCREEN}
            shot = folder / 'screens' / 'reading-shutdown.ppm'
            self.assertEqual(read_ppm(shot).rgb, lettered().rgb)
            self.assertTrue(all(check(folder, PLAYED, evidence, 'nt31').values()))
            early = {tag: dict(SAFE_SCREEN, outcome='safe-screen-unverified') for tag in PLAYED}
            self.assertTrue(check(folder, PLAYED, early, 'nt31')['clean-poweroff'])
            self.assertFalse(check(folder, PLAYED, evidence, 'nt4')['clean-poweroff'])
            write_ppm(shot, blank())
            self.assertFalse(check(folder, PLAYED, early, 'nt31')['clean-poweroff'])
            self.assertFalse(check(folder, PLAYED, evidence, 'nt31')['clean-poweroff'])
            shot.write_bytes(b'P6 640 480 255\n')
            self.assertFalse(check(folder, PLAYED, evidence, 'nt31')['clean-poweroff'])
            shot.unlink()
            self.assertFalse(check(folder, PLAYED, evidence, 'nt31')['clean-poweroff'])
            self.assertTrue(check(folder, PLAYED, evidence | {'reading': EXITED}, 'nt31')['clean-poweroff'])
            glyph = subprocess.run([sys.executable, '-B', str(HERE / 'run_serial.py'), 'glyphs',
                                    str(folder / 'screens' / 'control-shutdown.ppm'),
                                    '164', '180', '242', '430'], capture_output=True, text=True)
            self.assertEqual(glyph.returncode, 0, glyph.stderr)
            self.assertTrue(glyph.stdout.strip().endswith(SPEC['sha256']))


def registry_file(path):
    """The values of a REGEDIT4 file, by key below HKEY_LOCAL_MACHINE."""
    values, key = {}, None
    for line in path.read_text(encoding='ascii').splitlines():
        line = line.strip()
        if line.startswith('['):
            key = line.strip('[]').split('\\', 1)[1].casefold()
            continue
        match = re.fullmatch(r'"([^"]+)"=(?:"((?:[^"\\]|\\.)*)"|dword:([0-9a-fA-F]{8}))', line)
        if match:
            name, text, number = match.groups()
            value = ('REG_SZ', text.replace('\\\\', '\\')) if number is None else ('REG_DWORD', int(number, 16))
            values[(key, name.casefold())] = value
    return values


@unittest.skipUnless(os.environ.get('RDCTSER_SPROBE'),
                     'set RDCTSER_SPROBE to a built SPROBE.EXE to run its install parser')
class InstallParserTest(unittest.TestCase):
    """SPROBE.EXE install ... dry on this host: the INI's writes are those of
    the NT 4.0 registry files, and altered INIs are refused."""
    ini = ROOT / 'src/nt/inf/RDCTSER.INI'

    def dry(self, ini):
        return subprocess.run([os.environ['RDCTSER_SPROBE'], 'install', str(ini), 'COM1 9600 elo', 'dry'],
                              capture_output=True, text=True)

    def test_same_as_registry_files(self):
        done = self.dry(self.ini)
        self.assertEqual(done.returncode, 0, done.stdout)
        writes = {}
        for line in done.stdout.splitlines():
            match = re.fullmatch(r'would-set (\S+) (\S+) (REG_SZ|REG_DWORD) ?(.*)', line)
            if match:
                key, name, kind, data = match.groups()
                writes[(key.casefold(), name.casefold())] = (kind, int(data, 16) if kind == 'REG_DWORD' else data)
        self.assertRegex(done.stdout, r'install-done 4 keys \d+ values')
        expected = registry_file(ROOT / 'src/nt/inf/RDCTSER.REG') | registry_file(HERE / 'SERIAL.REG')
        self.assertEqual(writes, expected)

    def test_altered_ini_refused(self):
        text = self.ini.read_text(encoding='ascii')
        with TemporaryDirectory() as temp:
            for name, altered in (
                    ('type', text.replace('Type = REG_DWORD', 'Type = REG_BINARY')),
                    ('number', text.replace('Start = REG_DWORD 0x00000001', 'Start = REG_DWORD 0x1g')),
                    ('overflow', text.replace('Start = REG_DWORD 0x00000001', 'Start = REG_DWORD 0x100000000')),
                    ('root', text.replace('\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RDCTSER\n',
                                          '\\Registry\\User\\RDCTSER\n', 1)),
                    ('value first', '    Start = REG_DWORD 0x00000001\n' + text),
                    ('no equals', text.replace('Start = REG_DWORD', 'Start REG_DWORD')),
                    ('empty', '; nothing\n')):
                with self.subTest(fault=name):
                    self.assertNotEqual(altered, text)
                    path = Path(temp) / f'{name.replace(" ", "-")}.ini'
                    path.write_text(altered, encoding='ascii')
                    refused = self.dry(path)
                    self.assertEqual(refused.returncode, 1, refused.stdout)
                    self.assertIn('install-error', refused.stdout)
                    self.assertNotIn('install-done', refused.stdout)


if __name__ == '__main__':
    unittest.main()
