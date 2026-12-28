# SPDX-License-Identifier: GPL-2.0-or-later
import struct
import unittest

from judge import CASES, judge, seed_marker

FIT = (-8192, 0, 8192, 0, 8192, 0)


def sample(case):
    state, inverted = CASES[case]
    fixture = f'{case} USB_1209_0005_I00_STW0001' + ('' if case == 'absent' else ' ab')
    install = [seed_marker(fixture), 'E0 WANT plug mtouch', 'E0 CAL installed', 'E0 POWEROFF']
    left, right = (479, 160) if inverted else (160, 479)
    measure = ['E0 PHASE 2 measure', 'E0 CAL cursor before 320 240 640 480',
               f'E0 CAL cursor left {left} 180 640 480',
               f'E0 CAL cursor right {right} 299 640 480']
    cal = bytearray(92)
    struct.pack_into('<7I', cal, 0, 2 if inverted else 0, 4 if inverted else 0,
                     0, 0, 0, 6 if inverted else 0, state)
    if inverted:
        struct.pack_into('<6i', cal, 28, *FIT)
    usb = bytearray(18)
    struct.pack_into('<HH', usb, 8, 0x1209, 5)
    blocks = struct.pack('<II', 14, len(usb)) + usb + struct.pack('<II', 22, len(cal)) + cal
    data = struct.pack('<8I', 0x4e534852, 1, 32 + len(blocks), 7, 0, 4, 0, 1) + blocks
    measure += [f'E0 CAL snapshot C310958B.R0 {len(data)}', 'E0 CAL hex ' + data.hex(),
                'E0 CAL snapshot-end', 'E0 END']
    return install, measure, fixture, ['left', 'right'], FIT


class JudgeTest(unittest.TestCase):
    def test_all_cases(self):
        for case in CASES:
            with self.subTest(case=case):
                checks, _, block, _ = judge(*sample(case))
                self.assertTrue(all(checks.values()), checks)
                self.assertEqual(block['store_state'], CASES[case][0])

    def test_pointer_must_match_the_fit(self):
        args = sample('canonical')
        args[1][2] = 'E0 CAL cursor left 160 180 640 480'
        self.assertFalse(judge(*args)[0]['cursor left'])

    def test_store_state_must_match(self):
        args = list(sample('canonical'))
        args[2] = args[2].replace('canonical', 'backup')
        args[0][0] = seed_marker(args[2])
        self.assertFalse(judge(*args)[0]['block 22 store state'])

    def test_backup_requires_applied_fit_even_with_damaged_state(self):
        args = list(sample('damaged'))
        args[2] = args[2].replace('damaged', 'backup')
        args[0][0] = seed_marker(args[2])
        self.assertFalse(judge(*args)[0]['block 22 fit'])

    def test_snapshot_truncation(self):
        args = sample('canonical')
        args[1].remove('E0 CAL snapshot-end')
        self.assertFalse(judge(*args)[0]['block 22'])

    def test_seed_after_plug_fails(self):
        args = sample('canonical')
        args[0][:2] = args[0][:2][::-1]
        self.assertFalse(judge(*args)[0]['seed before first plug'])

    def test_guest_abort_fails(self):
        args = sample('canonical')
        args[1].append('E0 CAL failed')
        self.assertFalse(judge(*args)[0]['installed and restarted'])


if __name__ == '__main__':
    unittest.main()
