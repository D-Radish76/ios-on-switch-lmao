"""card_run.sh on a scratch package and a scratch card: check writes nothing, apply needs the approval, restore puts the card back."""

import hashlib
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path('tools/package/card_run.sh').resolve()
ENTRY = 'ios-diag-t2l'
FILES = {
    f'bootloader/ini/{ENTRY}.ini': b'[iOS Diag T2L]\n',
    f'switchroot/{ENTRY}/bl31.bin': b'a',
    f'switchroot/{ENTRY}/bl33.bin': b'b',
    f'switchroot/{ENTRY}/script.txt': b'c',
}


class CardRun(unittest.TestCase):
    def setUp(self):
        self.scratch = tempfile.TemporaryDirectory()
        root = Path(self.scratch.name)
        self.pkg, self.card, self.home = root / 'pkg', root / 'card', root / 'home'
        for name, data in FILES.items():
            (self.pkg / name).parent.mkdir(parents=True, exist_ok=True)
            (self.pkg / name).write_bytes(data)
        (self.card / 'bootloader/ini').mkdir(parents=True)
        (self.card / 'switchroot').mkdir()
        (self.card / 'bootloader/ini/ios-diag-t4a1.ini').write_text('old')
        self.home.mkdir()
        self.records = root / 'records.txt'
        self.write_records(FILES)

    def tearDown(self):
        self.scratch.cleanup()

    def write_records(self, files):
        lines = ['# scratch'] + [f'{hashlib.sha256(d).hexdigest()}  {n}' for n, d in files.items()] + ['0' * 64 + '  loader.uboot.bin']
        self.records.write_text('\n'.join(lines) + '\n')

    def run_script(self, action, *extra):
        env = dict(os.environ, HOME=str(self.home), RECORDS=str(self.records))
        return subprocess.run(['bash', str(SCRIPT), ENTRY, action, str(self.pkg), str(self.card), *extra], capture_output=True, text=True, env=env)

    def card_files(self):
        return sorted(str(p.relative_to(self.card)) for p in self.card.rglob('*') if p.is_file())

    def test_check_passes_and_writes_nothing_to_the_card(self):
        before = self.card_files()
        done = self.run_script('check')
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertEqual(self.card_files(), before)
        self.assertIn('package matches the record', done.stdout)

    def test_a_changed_package_file_or_an_extra_one_is_refused(self):
        (self.pkg / f'switchroot/{ENTRY}/bl33.bin').write_bytes(b'x')
        self.assertNotEqual(self.run_script('check').returncode, 0)
        (self.pkg / f'switchroot/{ENTRY}/bl33.bin').write_bytes(b'b')
        (self.pkg / 'extra.txt').write_bytes(b'x')
        self.assertNotEqual(self.run_script('check').returncode, 0)

    def test_a_card_that_already_has_the_entry_is_refused(self):
        (self.card / f'switchroot/{ENTRY}').mkdir()
        self.assertNotEqual(self.run_script('check').returncode, 0)

    def test_the_t4a3_record_names_the_four_package_files_and_the_loader(self):
        lines = [l.split() for l in Path('boot/diag/erista-t4a3-package-hashes.txt').read_text().splitlines() if not l.startswith('#')]
        names = sorted(n for _, n in lines)
        want = sorted(f'{d}/ios-diag-t4a3{x}' for d, x in (('bootloader/ini', '.ini'),)) + [f'switchroot/ios-diag-t4a3/{f}' for f in ('bl31.bin', 'bl33.bin', 'script.txt')] + ['loader.uboot.bin']
        self.assertEqual(names, sorted(want))
        self.assertTrue(all(len(h) == 64 for h, _ in lines))

    def test_apply_without_the_approval_or_with_another_entry_writes_nothing(self):
        before = self.card_files()
        for extra in ((), ('--approved', 'ios-diag-t4a2')):
            self.assertNotEqual(self.run_script('apply', *extra).returncode, 0)
        self.assertEqual(self.card_files(), before)

    def test_apply_stashes_the_other_inis_and_copies_exactly_the_four_files_and_restore_undoes_the_stash(self):
        done = self.run_script('apply', '--approved', ENTRY)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertEqual(self.card_files(), sorted([*FILES, '_ini_stash/ios-diag-t4a1.ini']))
        self.assertTrue((self.card / '_ini_stash/ios-diag-t4a1.ini').exists())
        self.assertFalse((self.card / 'bootloader/ini/ios-diag-t4a1.ini').exists())
        for name, data in FILES.items():
            self.assertEqual((self.card / name).read_bytes(), data)
        done = self.run_script('restore')
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertFalse((self.card / '_ini_stash').exists())
        self.assertEqual((self.card / 'bootloader/ini/ios-diag-t4a1.ini').read_text(), 'old')
        self.assertIn('went missing: 0', done.stdout)

    def test_an_existing_stash_is_never_written_over(self):
        (self.card / '_ini_stash').mkdir()
        (self.card / '_ini_stash/ios-diag-t4a1.ini').write_text('older')
        before = self.card_files()
        for action in (('check',), ('apply', '--approved', ENTRY)):
            self.assertNotEqual(self.run_script(*action).returncode, 0)
        self.assertEqual(self.card_files(), before)
        self.assertEqual((self.card / '_ini_stash/ios-diag-t4a1.ini').read_text(), 'older')

    def test_a_check_after_apply_does_not_replace_the_record_of_the_old_card(self):
        self.run_script('check')
        recorded = (self.home / 't2l-before.txt').read_text()
        self.assertEqual(self.run_script('apply', '--approved', ENTRY).returncode, 0)
        self.assertNotEqual(self.run_script('check').returncode, 0)
        self.assertEqual((self.home / 't2l-before.txt').read_text(), recorded)

    def test_restore_refuses_a_stashed_ini_that_changed_and_one_that_was_not_on_the_card(self):
        self.assertEqual(self.run_script('apply', '--approved', ENTRY).returncode, 0)
        (self.card / '_ini_stash/ios-diag-t4a1.ini').write_text('changed')
        self.assertNotEqual(self.run_script('restore').returncode, 0)
        (self.card / 'bootloader/ini/ios-diag-t4a1.ini').unlink(missing_ok=True)
        (self.card / '_ini_stash/ios-diag-other.ini').write_text('x')
        (self.card / '_ini_stash/ios-diag-t4a1.ini').write_text('old')
        done = self.run_script('restore')
        self.assertNotEqual(done.returncode, 0)
        self.assertFalse((self.card / 'bootloader/ini/ios-diag-other.ini').exists())

    def test_restore_does_not_move_over_an_ini_that_is_back_already(self):
        self.assertEqual(self.run_script('apply', '--approved', ENTRY).returncode, 0)
        (self.card / 'bootloader/ini/ios-diag-t4a1.ini').write_text('new')
        self.assertNotEqual(self.run_script('restore').returncode, 0)
        self.assertEqual((self.card / 'bootloader/ini/ios-diag-t4a1.ini').read_text(), 'new')
        self.assertTrue((self.card / '_ini_stash/ios-diag-t4a1.ini').exists())

    def test_restore_without_a_record_of_the_old_card_refuses(self):
        self.assertEqual(self.run_script('apply', '--approved', ENTRY).returncode, 0)
        (self.home / 't2l-before.txt').unlink()
        self.assertNotEqual(self.run_script('restore').returncode, 0)
        self.assertTrue((self.card / '_ini_stash/ios-diag-t4a1.ini').exists())


if __name__ == '__main__':
    unittest.main()
