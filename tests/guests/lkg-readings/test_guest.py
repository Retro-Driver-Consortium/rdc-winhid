# SPDX-License-Identifier: GPL-2.0-or-later
"""Host checks of the LKG leg's line parser and set attribution."""
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('lkg_guest', Path(__file__).with_name('guest.py'))
guest = importlib.util.module_from_spec(spec)
spec.loader.exec_module(guest)


def line(tag, current, default, failed, lkg, marker, lkg_marker='absent', mark=''):
    return (f'LKG tag={tag}{mark} Current={current:08X} Default={default:08X} '
            f'Failed={failed} LastKnownGood={lkg:08X} Marker={marker} LkgMarker={lkg_marker}')


def fields(text, tag='t1', mark=False):
    return guest.parse(text, tag, mark)


class Attribution(unittest.TestCase):
    def baseline(self, current=1, default=1, lkg=2):
        return fields(line('t1', current, default, 'absent', lkg, guest.MARKER))

    def test_saved_set_selected(self):
        after = fields(line('t1', 2, 2, '00000001', 3, 'absent', 'absent'))
        self.assertTrue(guest.baseline_distinct(self.baseline()))
        self.assertIsNone(guest.classify(self.baseline(), after))

    def test_marker_outside_default_is_not_distinct(self):
        # The marker landed in set 1 while Default names set 3.
        self.assertFalse(guest.baseline_distinct(self.baseline(current=1, default=3, lkg=2)))

    def test_unexplained_set_is_inconclusive(self):
        # Default booted under a new number without the marker: not set 2.
        before = self.baseline(current=1, default=1, lkg=2)
        after = fields(line('t1', 3, 3, '00000001', 4, 'absent'))
        self.assertEqual(guest.classify(before, after),
                         'the booted set is not the saved Last Known Good set')

    def test_zero_set_is_not_distinct(self):
        # Zero names no control set, so it cannot establish the default set.
        before = self.baseline(current=0, default=0, lkg=2)
        self.assertFalse(guest.baseline_distinct(before))
        after = fields(line('t1', 2, 2, '00000000', 3, 'absent'))
        self.assertIsNotNone(guest.classify(before, after))

    def test_out_of_range_set_is_not_distinct(self):
        self.assertFalse(guest.baseline_distinct(self.baseline(current=1000, default=1000, lkg=2)))
        self.assertFalse(guest.baseline_distinct(self.baseline(current=1, default=1, lkg=1000)))
        self.assertTrue(guest.baseline_distinct(self.baseline(current=999, default=999, lkg=1)))

    def test_invalid_post_boot_sets_are_not_success(self):
        before = self.baseline()
        for default, lkg in ((0, 3), (2, 1000)):
            after = fields(line('t1', 2, default, '00000001', lkg, 'absent'))
            self.assertIsNotNone(guest.classify(before, after))

    def test_default_booted(self):
        before = self.baseline()
        after = fields(line('t1', 1, 1, 'absent', 2, guest.MARKER))
        self.assertEqual(guest.classify(before, after), 'the default configuration booted')

    def test_unchanged(self):
        before = self.baseline()
        after = fields(line('t1', 1, 1, 'absent', 2, 'absent'))
        self.assertEqual(guest.classify(before, after),
                         'Select values did not change after the loader selection')

    def test_other_tag_rejected(self):
        with self.assertRaises(RuntimeError):
            fields(line('t2', 1, 1, 'absent', 2, 'absent'))

    def test_mark_line(self):
        marked = fields(line('m1', 1, 1, 'absent', 2, guest.MARKER, mark=' Mark=written'), 'm1', True)
        self.assertEqual(marked['Marker'], guest.MARKER)


if __name__ == '__main__':
    unittest.main()
