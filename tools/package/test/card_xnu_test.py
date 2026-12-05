"""card_xnu.sh on a scratch package and card: the record, the approval, the stash of an existing iOS entry, the re-insert check, the restore."""

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path('tools/package/card_xnu.sh').resolve()
APPROVED = ('--approved', 'ios-first-xnu')
PKG_FILES = {
    'bootloader/ini/ios.ini': b'[iOS]\nl4t=1\nboot_prefixes=/switchroot/ios/\nid=iOS\n',
    'bootloader/res/icon_ios_hue.bmp': b'icon',
    'switchroot/ios/bl31.bin': b'bl31',
    'switchroot/ios/bl33.bin': b'bl33',
    'switchroot/ios/bootlogo.bmp': b'logo',
    'overlay/usr/x': b'overlay',
    'bootstrap/payload.tar': b'tar',
}
OLD = {
    'bootloader/ini/ios.ini': b'old ios',
    'bootloader/ini/ios-diag-t3w.ini': b'old diag',
    'bootloader/ini/hekate_keys.ini': b'other',
    'bootloader/res/icon_ios_hue.bmp': b'old icon',
    'switchroot/ios/bl33.bin': b'old bl33',
    'switchroot/ios/old.bin': b'old',
}


def put(root, files):
    for name, data in files.items():
        (root / name).parent.mkdir(parents=True, exist_ok=True)
        (root / name).write_bytes(data)


class CardXnu(unittest.TestCase):
    def setUp(self):
        self.scratch = tempfile.TemporaryDirectory()
        root = Path(self.scratch.name)
        self.pkg, self.card, self.home = root / 'pkg', root / 'card', root / 'home'
        self.home.mkdir()
        put(self.pkg, PKG_FILES)
        put(self.card, OLD)
        (self.card / 'switchroot').mkdir(exist_ok=True)

    def tearDown(self):
        self.scratch.cleanup()

    extra = ''

    def run_script(self, *args):
        env = dict(os.environ, HOME=str(self.home), EXTRA_FILES=self.extra)
        return subprocess.run(['bash', str(SCRIPT), *map(str, args)], capture_output=True, text=True, env=env)

    def card_state(self):
        return {str(p.relative_to(self.card)): p.read_bytes() for p in sorted(self.card.rglob('*')) if p.is_file()}

    def ready(self):
        self.assertEqual(self.run_script('record', self.pkg).returncode, 0)
        self.assertEqual(self.run_script('check', self.pkg, self.card).returncode, 0)

    def test_record_hashes_the_five_card_files_only_and_is_not_overwritten(self):
        self.assertEqual(self.run_script('record', self.pkg).returncode, 0)
        lines = (self.home / 'first-xnu-record.txt').read_text().splitlines()
        self.assertEqual(sorted(l.split()[1] for l in lines), sorted([n for n in PKG_FILES if n.split('/')[0] in ('bootloader', 'switchroot')] + self.extra.split()))
        self.assertNotEqual(self.run_script('record', self.pkg).returncode, 0)

    def test_check_reads_only_and_a_changed_package_is_refused(self):
        before = self.card_state()
        self.ready()
        self.assertEqual(self.card_state(), before)
        (self.pkg / 'switchroot/ios/bl33.bin').write_bytes(b'other')
        self.assertNotEqual(self.run_script('check', self.pkg, self.card).returncode, 0)

    def test_apply_needs_the_approval_and_a_check_first(self):
        self.assertEqual(self.run_script('record', self.pkg).returncode, 0)
        before = self.card_state()
        self.assertNotEqual(self.run_script('apply', self.pkg, self.card, *APPROVED).returncode, 0)  # no check yet
        self.run_script('check', self.pkg, self.card)
        self.assertNotEqual(self.run_script('apply', self.pkg, self.card).returncode, 0)
        self.assertNotEqual(self.run_script('apply', self.pkg, self.card, '--approved', 'ios').returncode, 0)
        self.assertEqual(self.card_state(), before)

    def test_apply_moves_the_old_ios_entry_aside_and_leaves_other_inis(self):
        self.ready()
        done = self.run_script('apply', self.pkg, self.card, *APPROVED)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        state = self.card_state()
        for name in ('bootloader/ini/ios.ini', 'switchroot/ios/bl33.bin', 'bootloader/res/icon_ios_hue.bmp'):
            self.assertEqual(state[name], PKG_FILES[name])
        self.assertNotIn('switchroot/ios/old.bin', state)
        self.assertEqual(state['_first_xnu_stash/switchroot-ios/old.bin'], b'old')
        self.assertEqual(state['_first_xnu_stash/ini/ios-diag-t3w.ini'], b'old diag')
        self.assertEqual(state['bootloader/ini/hekate_keys.ini'], b'other')
        self.assertNotIn('overlay/usr/x', state)
        self.assertEqual(self.run_script('verify', self.card).returncode, 0)

    def test_verify_refuses_a_changed_file_or_a_second_ios_ini(self):
        self.ready()
        self.run_script('apply', self.pkg, self.card, *APPROVED)
        (self.card / 'bootloader/ini/ios-extra.ini').write_text('x')
        self.assertNotEqual(self.run_script('verify', self.card).returncode, 0)
        (self.card / 'bootloader/ini/ios-extra.ini').unlink()
        (self.card / 'switchroot/ios/bl33.bin').write_bytes(b'bad')
        self.assertNotEqual(self.run_script('verify', self.card).returncode, 0)

    def test_an_existing_stash_is_never_moved_over(self):
        self.ready()
        (self.card / '_first_xnu_stash').mkdir()
        self.assertNotEqual(self.run_script('apply', self.pkg, self.card, *APPROVED).returncode, 0)

    def test_restore_gives_the_old_card_back_byte_for_byte(self):
        before = self.card_state()
        self.ready()
        self.run_script('apply', self.pkg, self.card, *APPROVED)
        self.assertNotEqual(self.run_script('restore', self.card).returncode, 0)
        done = self.run_script('restore', self.card, *APPROVED)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertEqual(self.card_state(), before)
        self.assertIn('changed or went missing: 0', done.stdout)

    def test_restore_does_not_remove_a_file_that_is_not_the_recorded_one(self):
        self.ready()
        self.run_script('apply', self.pkg, self.card, *APPROVED)
        (self.card / 'switchroot/ios/bl33.bin').write_bytes(b'someone else')
        self.assertNotEqual(self.run_script('restore', self.card, *APPROVED).returncode, 0)
        self.assertEqual((self.card / 'switchroot/ios/bl33.bin').read_bytes(), b'someone else')


class CardXnuExtra(CardXnu):
    extra = 'bootloader/payloads/install-ios.bin'

    def setUp(self):
        super().setUp()
        put(self.pkg, {'bootloader/payloads/install-ios.bin': b'installer'})

    def test_an_extra_file_is_copied_recorded_and_removed_again(self):
        before = self.card_state()
        self.ready()
        self.assertEqual(self.run_script('apply', self.pkg, self.card, *APPROVED).returncode, 0)
        self.assertEqual(self.card_state()['bootloader/payloads/install-ios.bin'], b'installer')
        self.assertEqual(self.run_script('verify', self.card).returncode, 0)
        self.assertEqual(self.run_script('restore', self.card, *APPROVED).returncode, 0)
        self.assertEqual(self.card_state(), before)

    def test_an_extra_file_already_on_the_card_refuses_the_check(self):
        put(self.card, {'bootloader/payloads/install-ios.bin': b'other'})
        self.assertEqual(self.run_script('record', self.pkg).returncode, 0)
        self.assertNotEqual(self.run_script('check', self.pkg, self.card).returncode, 0)
