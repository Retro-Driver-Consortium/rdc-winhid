# SPDX-License-Identifier: GPL-2.0-or-later
import struct
import unittest
import zlib

from judge import TARGETS, decode, judge, target_sample
from run_legs import packet


TERMS = (-8192, 0, 8192, 0, 8192, 0)
FULL = (0, 65535, 0, 65535)


def record(mode=2, points=4, terms=TERMS, bounds=(0,) * 8, protocol=0, baud=0, revision=1, flags=0):
    raw = b'RDC1' + struct.pack('<6H6i8H4H2I', 1, 64, 1, 64, mode, points, *terms,
                                *bounds, flags, protocol, 0, 0, baud, revision)
    return raw + struct.pack('<I', zlib.crc32(raw))


def line(key, raw):
    return f'E0 CLIENT {key} {raw.hex()}'


def block():
    return struct.pack('<7I6i40x', 2, 4, 0, 0, 0, 6, 1, *TERMS)


class JudgeTests(unittest.TestCase):
    def setUp(self):
        self.install = ['E0 CLIENT installed', 'E0 POWEROFF']
        self.measure = ['E0 END', 'E0 POWEROFF', 'E0 PHASE 2 measure', 'E0 CLIENT exit CALIBRATE 0',
                        line('captured', record()), 'E0 CAL cursor fitted 599 225 800 600']

    def test_xp_live_usb(self):
        checked, _ = judge('xp', self.install, self.measure, [0, 1, 2, 3, 'tap'], block())
        self.assertTrue(all(checked.values()), checked)
        self.assertFalse(judge('xp', self.install, self.measure, [0, 1, 2, 3, 'tap'])[0]
                         ['block 22 same and live'])

    def test_wrong_cursor_or_restart_fails(self):
        self.measure[-1] = 'E0 CAL cursor fitted 200 225 800 600'
        self.measure[3] = 'E0 CLIENT exit CALIBRATE 4'
        checked, _ = judge('xp', self.install, self.measure, [0, 1, 2, 3, 'tap'], block())
        self.assertFalse(checked['live USB pointer'])
        self.assertFalse(checked['live calibration exit'])

    def test_repair_and_reset(self):
        original = record()
        self.measure.extend([
            line('backup', original), line('damaged', original[:-1] + bytes([original[-1] ^ 1])),
            line('repaired', record(revision=2)), line('reset', record(0, 0, (0,) * 6, revision=3)),
            'E0 CLIENT exit REPAIR 0', 'E0 CLIENT exit RESET 0',
            'E0 CAL cursor mouse-before 599 225 800 600', 'E0 CAL cursor mouse-after 510 145 800 600',
            'E0 CAL cursor reset 200 225 800 600',
        ])
        order = [0, 1, 2, 3, 'tap', 'mouse', 'tap']
        reset_block = struct.pack('<7I6i40x', 0, 0, 0, 0, 0, 4, 1, *((0,) * 6))
        checked, _ = judge('98se', self.install, self.measure, order, block(), reset_block)
        self.assertTrue(all(checked.values()), checked)
        checked, _ = judge('98se', self.install, self.measure, order, block(), block())
        self.assertFalse(checked['reset block 22 matches canonical'])
        self.measure[-1] = self.measure[-2].replace('mouse-after', 'reset')
        checked, _ = judge('98se', self.install, self.measure, order, block(), reset_block)
        self.assertFalse(checked['reset cleared the live fit'])
        self.measure[7] = line('damaged', original)
        self.assertFalse(judge('98se', self.install, self.measure, order, block())[0]['bit flip and repair'])

    def test_missing_98se_install_job_reports_the_first_boot_failure(self):
        missing = r'E0 LOG-MISSING jobfile-1 C:\E0\J1.TXT'
        install = ['E0 BOOT 9x', 'E0 PHASE 1 install', 'E0 EXIT job-1 0', missing,
                   'E0 CLIENT failed install-job', 'E0 END', 'E0 POWEROFF']
        checked, evidence = judge('98se', install, [], [])
        self.assertFalse(checked['installed then cold started'])
        self.assertFalse(checked['complete evidence'])
        self.assertEqual(evidence['error'], 'E0 CLIENT failed install-job')
        self.assertEqual(evidence['missing_install_logs'], [missing])

    def test_serial_requires_verified_backup_and_live_tuple(self):
        measure = ['E0 END', 'E0 POWEROFF', 'E0 CLIENT exit CALIBRATE 0',
                   'E0 CAL cursor fitted 599 225 800 600',
                   line('stream-record', record(0, 0, (0,) * 6, (0,) * 8, 2, 9600)),
                   line('serial-fit', record(2, 4, TERMS, (0,) * 8, 2, 9600, 2))]
        order = ['stream', 0, 1, 2, 3, 'tap']
        checked, _ = judge('serial', [], measure, order)
        self.assertTrue(all(checked.values()), checked)
        measure[4] = line('stream-record', record(0, 0, (0,) * 6, (0,) * 8, 2, 0))
        self.assertFalse(judge('serial', [], measure, order)[0]['verified stream publication'])

    def test_seal_and_duplicate(self):
        original = record()
        for raw in (original[:-1], original[:-1] + bytes([original[-1] ^ 1]), record(revision=0)):
            with self.assertRaises(ValueError):
                decode(raw)
        self.measure.append(line('captured', original))
        self.assertFalse(judge('xp', self.install, self.measure, [0, 1, 2, 3, 'tap'], block())[0]
                         ['complete evidence'])

    def test_display_targets_and_wire_packet(self):
        for width, height in ((640, 480), (800, 600), (1024, 768)):
            for step in range(4):
                x = (TARGETS[step & 1] * (width - 1) + 32767) // 65535
                y = (TARGETS[step >> 1] * (height - 1) + 32767) // 65535
                ix, iy = target_sample(step, x, y, width, height, 32767)
                self.assertAlmostEqual(ix / 32767 + x / (width - 1), 1, places=4)
                self.assertAlmostEqual(iy / 32767, y / (height - 1), places=4)
        with self.assertRaises(ValueError):
            target_sample(0, 1, 2, 800, 600, 32767)
        self.assertEqual(packet(0x3fff, 0x1234, True), b'\xc0\x7f\x7f\x34\x24')
        self.assertEqual(packet(0, 0, False), b'\x80\0\0\0\0')


if __name__ == '__main__':
    unittest.main()
