#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""What a restart series asks of each start, and how the end of the emulator
is heard."""
import json
import socket
import tempfile
import threading
import unittest
from pathlib import Path

from run_usbtouch9x import AFTER_INSTALL, AFTER_REMOVE, CHAIN_END, restart_checks, watch_end

WANTED = ('inbox', 'install', *AFTER_INSTALL, 'remove', *AFTER_REMOVE)


class Restarts(unittest.TestCase):
    def checks(self, control=False, starts=(), shutdowns=(), lists=(), missing=(), cut=()):
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            for tag in WANTED:
                if tag not in missing:
                    text = 'c0 id 0001 v1.00 VMM      services 1\n'
                    if dict(lists).get(tag, tag not in AFTER_REMOVE and not control):
                        text += 'c1 id 6d42 v1.00 RDCHID   services 3\n'
                    if tag not in cut:
                        text += CHAIN_END
                    (folder / f'vxds-{tag}.txt').write_text(text, encoding='ascii')
            result = {'control': control, 'starts': {**{tag: 1 for tag in WANTED}, **dict(starts)},
                      'shutdowns': {**{tag: ['guest-reset'] for tag in WANTED}, **dict(shutdowns)}}
            rows = restart_checks(folder, result, WANTED, dict.fromkeys(WANTED, ''))
        return sorted(name for name, row in rows.items() if row['status'] != 'PASS'), rows

    def test_a_good_series(self):
        bad, rows = self.checks()
        self.assertEqual(bad, [])
        self.assertEqual(sum(name.endswith('.reset') for name in rows), 12)
        self.assertEqual(sum(name.endswith('.vxd') for name in rows), 12)
        self.assertEqual(self.checks(control=True)[0], [])

    def test_each_fault(self):
        self.assertEqual(self.checks(starts={'ins2': 2})[0], ['ins2.one-start'])
        for reasons in (['guest-shutdown'], [], ['guest-reset', 'host-qmp-quit']):
            self.assertEqual(self.checks(shutdowns={'rem5': reasons})[0], ['rem5.reset'])
        self.assertEqual(self.checks(lists={'ins3': False})[0], ['ins3.vxd'])
        self.assertEqual(self.checks(lists={'install': False})[0], ['install.vxd'])
        self.assertEqual(self.checks(lists={'rem1': True})[0], ['rem1.vxd'])
        self.assertEqual(self.checks(missing=('ins4',))[0], ['ins4.vxd'])
        self.assertEqual(self.checks(cut=('rem2',))[0], ['rem2.vxd'])

    def test_the_end_is_heard(self):
        server = socket.socket()
        server.bind(('127.0.0.1', 0))
        server.listen(1)

        def emulator():
            link = server.accept()[0]
            with link, link.makefile('rb') as lines:
                link.sendall(b'{"QMP": {}}\r\n')
                assert json.loads(lines.readline())['execute'] == 'qmp_capabilities'
                link.sendall(b'{"return": {}}\r\n{"event": "STOP"}\r\n'
                             b'{"event": "SHUTDOWN", "data": {"guest": true, "reason": "guest-reset"}}\r\n')

        thread = threading.Thread(target=emulator)
        thread.start()
        reasons = []
        watch_end(server.getsockname()[1], reasons)
        thread.join()
        server.close()
        self.assertEqual(reasons, ['guest-reset'])


if __name__ == '__main__':
    unittest.main()
