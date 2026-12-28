# SPDX-License-Identifier: GPL-2.0-or-later
import struct
import sys
import unittest
import zlib
from pathlib import Path

if not (Path(__file__).parent / 'client_judge.py').is_file():
    import importlib.util

    spec = importlib.util.spec_from_file_location(
        'client_judge', Path(__file__).parent.parent / 'calib-client-readings/judge.py')
    sys.modules[spec.name] = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sys.modules[spec.name])

from judge import COMPLETE, OFFER, judge


class SetupReading(unittest.TestCase):
    def setUp(self):
        body = struct.pack('<4s6H6i8H4H2I', b'RDC1', 1, 64, 1, 64, 2, 4,
                           -8192, 0, 8192, 0, 8192, 0, *([0] * 12), 0, 1)
        fit = body + struct.pack('<I', zlib.crc32(body))
        self.install = ['E0 SETUP ' + item for item in
                        ('install', 'nonce absent', 'apply', 'runonce', 'restart')]
        self.resumed = ['E0 SETUP resumed', OFFER, 'E0 SETUP nonce 3a',
                        'E0 SETUP accept-fit', COMPLETE, 'E0 SETUP result 0',
                        'E0 SETUP service running', 'E0 SETUP fit ' + fit.hex(),
                        'E0 CAL cursor fitted 479 180 640 480']
        self.cold = ['E0 SETUP cold', 'E0 SETUP nonce absent']
        self.played = [0, 1, 2, 3, 'tap']

    def checks(self):
        return judge(self.install, self.resumed, self.cold, self.played)[0]

    def test_complete(self):
        self.assertTrue(all(self.checks().values()))

    def test_pre_restart_offer_cannot_count(self):
        self.resumed.remove(OFFER)
        self.install.append(OFFER)
        self.assertFalse(self.checks()['continuation offer and Complete'])

    def test_runonce_and_restart_are_required(self):
        self.install.remove('E0 SETUP runonce')
        self.assertFalse(self.checks()['interactive install and restart'])

    def test_completion_requires_verified_setup_result(self):
        self.resumed[-4] = 'E0 SETUP result 3'
        self.assertFalse(self.checks()['continuation offer and Complete'])

    def test_bad_nonce_or_persistent_key(self):
        self.cold[-1] = 'E0 SETUP nonce 3a'
        self.assertFalse(self.checks()['volatile nonce'])
        self.cold[-1] = 'E0 SETUP nonce absent'
        self.resumed[2] = 'E0 SETUP nonce 0'
        self.assertFalse(self.checks()['volatile nonce'])

    def test_bad_seal_and_default_pointer(self):
        self.resumed[-2] = self.resumed[-2][:-8] + '00000000'
        self.resumed[-1] = 'E0 CAL cursor fitted 80 180 640 480'
        checks = self.checks()
        self.assertFalse(checks['sealed four-point fit'])
        self.assertFalse(checks['live pointer after Apply'])

    def test_missing_target(self):
        self.played.remove(2)
        self.assertFalse(self.checks()['four targets and live tap'])


if __name__ == '__main__':
    unittest.main()
