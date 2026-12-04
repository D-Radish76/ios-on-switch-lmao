import hashlib
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path('tools/package')))
import card_precheck as c

FILES = {
    'bootloader/ini/ios-diag-t4a1.ini': b'[iOS Diag T4A1]\nid=iDiagA1\n',
    'switchroot/ios-diag-t4a1/bl31.bin': b'bl31',
    'switchroot/ios-diag-t4a1/bl33.bin': b'bl33' * 100,
    'switchroot/ios-diag-t4a1/script.txt': b'script',
}


def sha(b):
    return hashlib.sha256(b).hexdigest()


class CardPrecheckTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        base = Path(self.tmp.name)
        self.package, self.card, self.out = base / 'package', base / 'card', base / 'before.txt'
        for name, data in FILES.items():
            (self.package / name).parent.mkdir(parents=True, exist_ok=True)
            (self.package / name).write_bytes(data)
        (self.card / 'bootloader/ini').mkdir(parents=True)
        (self.card / 'switchroot').mkdir()
        (self.card / 'bootloader/ini/hekate.ini').write_text('[config]\nautoboot=0\n')
        self.hashes = base / 'hashes.txt'
        self.hashes.write_text('# recorded\n' + ''.join(f'{sha(d)}  {n}\n' for n, d in FILES.items()) + f'{"0" * 64}  loader.uboot.bin\n')

    def tearDown(self):
        self.tmp.cleanup()

    def run_check(self, *extra):
        return c.main(['--card', str(self.card), '--package', str(self.package), '--hashes', str(self.hashes), *extra])

    def card_state(self):
        return {str(p.relative_to(self.card)): p.read_bytes() for p in sorted(self.card.rglob('*')) if p.is_file()}

    def test_a_clean_card_and_the_recorded_package_are_ready_and_nothing_is_written_to_the_card(self):
        before = self.card_state()
        self.assertEqual(self.run_check('--before', str(self.out)), 0)
        self.assertEqual(self.card_state(), before)
        self.assertIn('bootloader/ini/hekate.ini', self.out.read_text())

    def test_the_hash_list_may_not_go_onto_the_card(self):
        self.assertEqual(self.run_check('--before', str(self.card / 'before.txt')), 2)
        self.assertFalse((self.card / 'before.txt').exists())

    def test_a_changed_or_missing_or_extra_package_file_blocks(self):
        (self.package / 'switchroot/ios-diag-t4a1/bl33.bin').write_bytes(b'other')
        self.assertEqual(self.run_check(), 1)
        (self.package / 'switchroot/ios-diag-t4a1/bl33.bin').write_bytes(FILES['switchroot/ios-diag-t4a1/bl33.bin'])
        (self.package / 'switchroot/ios-diag-t4a1/script.txt').unlink()
        self.assertEqual(self.run_check(), 1)
        (self.package / 'switchroot/ios-diag-t4a1/script.txt').write_bytes(b'script')
        (self.package / 'extra.bin').write_bytes(b'x')
        self.assertEqual(self.run_check(), 1)

    def test_an_existing_entry_or_a_mention_blocks(self):
        (self.card / 'switchroot/ios-diag-t4a1').mkdir()
        self.assertEqual(self.run_check(), 1)
        (self.card / 'switchroot/ios-diag-t4a1').rmdir()
        (self.card / 'bootloader/ini/ios-diag-t4a1.ini').write_text('x')
        self.assertEqual(self.run_check(), 1)
        (self.card / 'bootloader/ini/ios-diag-t4a1.ini').unlink()
        (self.card / 'bootloader/ini/other.ini').write_text('[x]\nboot_prefixes=/switchroot/ios-diag-t4a1/\n')
        self.assertEqual(self.run_check(), 1)

    def test_a_card_without_room_blocks(self):
        real = c.shutil.disk_usage
        c.shutil.disk_usage = lambda path: c.shutil._ntuple_diskusage(100, 100, 100)
        self.addCleanup(setattr, c.shutil, 'disk_usage', real)
        self.assertEqual(self.run_check(), 1)

    def test_the_wrong_volume_blocks(self):
        (self.card / 'switchroot').rmdir()
        self.assertEqual(self.run_check(), 1)

    def test_other_diagnostics_and_ios_entries_are_for_the_owner_to_decide_and_do_not_block(self):
        (self.card / 'bootloader/ini/ios-diag-t4a1r.ini').write_text('[iOS Diag T4A1R]\n')
        (self.card / 'bootloader/ini/ios.ini').write_text('[iOS]\nboot_prefixes=/switchroot/ios/\n')
        self.assertEqual(self.run_check(), 0)

    def test_a_missing_directory_is_exit_two(self):
        self.assertEqual(c.main(['--card', str(self.card / 'nope'), '--package', str(self.package)]), 2)

    def test_the_checked_in_record_has_the_verified_hashes(self):
        want = c.recorded(c.DEFAULT_HASHES)
        self.assertEqual(len(want), 5)
        self.assertEqual(want['switchroot/ios-diag-t4a1/bl31.bin'][:8], 'dea0ecd4')
        self.assertEqual(want['switchroot/ios-diag-t4a1/bl33.bin'][:8], '7fca8c42')
        self.assertEqual(want['loader.uboot.bin'][:8], '6294963c')


if __name__ == '__main__':
    unittest.main()
