import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path('tools/package')))
import card_stash as c

INIS = {
    'ios-diag-t1.ini': b'[t1]\n', 'ios-diag-t2.ini': b'[t2]\n', 'ios-diag-t4r.ini': b'[t4r]\n',
    'ios-diag-t4a1r.ini': b'[t4a1r]\n', 'ios-diag-t4a1.ini': b'[t4a1]\n', 'ios.ini': b'[ios]\n', 'other.ini': b'[o]\n',
}  # fmt: skip


class CardStashTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        base = Path(self.tmp.name)
        self.card, self.manifest = base / 'card', base / 'stash.txt'
        (self.card / 'bootloader/ini').mkdir(parents=True)
        for name, data in INIS.items():
            (self.card / 'bootloader/ini' / name).write_bytes(data)

    def tearDown(self):
        self.tmp.cleanup()

    def ini_names(self):
        return sorted(p.name for p in (self.card / 'bootloader/ini').iterdir())

    def run_cli(self, *args):
        return c.main([*args, '--card', str(self.card), '--manifest', str(self.manifest)])

    def test_without_apply_nothing_moves_and_nothing_is_written(self):
        before = self.ini_names()
        self.assertEqual(self.run_cli('stash'), 0)
        self.assertEqual(self.ini_names(), before)
        self.assertFalse(self.manifest.exists())
        self.assertFalse((self.card / '_ini_stash').exists())

    def test_stash_moves_the_diagnostics_but_not_the_entry_nor_the_others(self):
        self.assertEqual(self.run_cli('stash', '--apply'), 0)
        self.assertEqual(self.ini_names(), ['ios-diag-t4a1.ini', 'ios.ini', 'other.ini'])
        self.assertEqual(sorted(p.name for p in (self.card / '_ini_stash').iterdir()),
                         ['ios-diag-t1.ini', 'ios-diag-t2.ini', 'ios-diag-t4a1r.ini', 'ios-diag-t4r.ini'])  # fmt: skip
        self.assertEqual(len(c.read_manifest(self.manifest)), 4)

    def test_also_adds_a_named_file_and_the_entry_is_refused(self):
        self.assertEqual(self.run_cli('stash', '--apply', '--also', 'ios.ini'), 0)
        self.assertNotIn('ios.ini', self.ini_names())
        with self.assertRaises(SystemExit):
            self.run_cli('stash', '--also', 'ios-diag-t4a1.ini')
        with self.assertRaises(SystemExit):
            self.run_cli('stash', '--also', 'nope.ini')

    def test_restore_puts_every_file_back_and_removes_only_the_empty_stash(self):
        self.run_cli('stash', '--apply')
        self.assertEqual(self.run_cli('restore', '--apply'), 0)
        self.assertEqual(self.ini_names(), sorted(INIS))
        for name, data in INIS.items():
            self.assertEqual((self.card / 'bootloader/ini' / name).read_bytes(), data)
        self.assertFalse((self.card / '_ini_stash').exists())

    def test_restore_refuses_a_changed_stash_file_or_an_occupied_place(self):
        self.run_cli('stash', '--apply')
        (self.card / '_ini_stash/ios-diag-t4r.ini').write_bytes(b'changed')
        self.assertEqual(self.run_cli('restore', '--apply'), 1)
        self.assertFalse((self.card / 'bootloader/ini/ios-diag-t2.ini').exists())  # nothing moved before the check passed
        (self.card / '_ini_stash/ios-diag-t4r.ini').write_bytes(INIS['ios-diag-t4r.ini'])
        (self.card / 'bootloader/ini/ios-diag-t2.ini').write_bytes(b'new')
        self.assertEqual(self.run_cli('restore', '--apply'), 1)

    def test_a_dry_restore_moves_nothing(self):
        self.run_cli('stash', '--apply')
        self.assertEqual(self.run_cli('restore'), 0)
        self.assertEqual(len(list((self.card / '_ini_stash').iterdir())), 4)

    def test_a_stash_that_is_not_empty_blocks_a_second_stash_and_the_manifest_stays_off_the_card(self):
        self.run_cli('stash', '--apply')
        self.assertEqual(self.run_cli('stash', '--apply'), 2)

    def test_a_manifest_on_the_card_is_refused_before_anything_moves(self):
        self.manifest = self.card / 'm.txt'
        self.assertEqual(self.run_cli('stash', '--apply'), 2)
        self.assertIn('ios-diag-t1.ini', self.ini_names())

    def test_the_wrong_volume_is_exit_two(self):
        self.assertEqual(c.main(['stash', '--card', str(self.card / 'nope'), '--manifest', str(self.manifest)]), 2)


if __name__ == '__main__':
    unittest.main()
