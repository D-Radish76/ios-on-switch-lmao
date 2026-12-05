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
    approved = APPROVED
    stash = '_first_xnu_stash'
    record = 'first-xnu-record.txt'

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
        lines = (self.home / self.record).read_text().splitlines()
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
        self.assertNotEqual(self.run_script('apply', self.pkg, self.card, *self.approved).returncode, 0)  # no check yet
        self.run_script('check', self.pkg, self.card)
        self.assertNotEqual(self.run_script('apply', self.pkg, self.card).returncode, 0)
        self.assertNotEqual(self.run_script('apply', self.pkg, self.card, '--approved', 'ios').returncode, 0)
        self.assertEqual(self.card_state(), before)

    def test_apply_moves_the_old_ios_entry_aside_and_leaves_other_inis(self):
        self.ready()
        done = self.run_script('apply', self.pkg, self.card, *self.approved)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        state = self.card_state()
        for name in ('bootloader/ini/ios.ini', 'switchroot/ios/bl33.bin', 'bootloader/res/icon_ios_hue.bmp'):
            self.assertEqual(state[name], PKG_FILES[name])
        self.assertNotIn('switchroot/ios/old.bin', state)
        self.assertEqual(state[self.stash + '/switchroot-ios/old.bin'], b'old')
        self.assertEqual(state[self.stash + '/ini/ios-diag-t3w.ini'], b'old diag')
        self.assertEqual(state['bootloader/ini/hekate_keys.ini'], b'other')
        self.assertNotIn('overlay/usr/x', state)
        self.assertEqual(self.run_script('verify', self.card).returncode, 0)

    def test_verify_refuses_a_changed_file_or_a_second_ios_ini(self):
        self.ready()
        self.run_script('apply', self.pkg, self.card, *self.approved)
        (self.card / 'bootloader/ini/ios-extra.ini').write_text('x')
        self.assertNotEqual(self.run_script('verify', self.card).returncode, 0)
        (self.card / 'bootloader/ini/ios-extra.ini').unlink()
        (self.card / 'switchroot/ios/bl33.bin').write_bytes(b'bad')
        self.assertNotEqual(self.run_script('verify', self.card).returncode, 0)

    def test_an_existing_stash_is_never_moved_over(self):
        self.ready()
        (self.card / self.stash).mkdir()
        self.assertNotEqual(self.run_script('apply', self.pkg, self.card, *self.approved).returncode, 0)

    def test_restore_gives_the_old_card_back_byte_for_byte(self):
        before = self.card_state()
        self.ready()
        self.run_script('apply', self.pkg, self.card, *self.approved)
        self.assertNotEqual(self.run_script('restore', self.card).returncode, 0)
        done = self.run_script('restore', self.card, *self.approved)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertEqual(self.card_state(), before)
        self.assertIn('changed or went missing: 0', done.stdout)

    def test_restore_does_not_remove_a_file_that_is_not_the_recorded_one(self):
        self.ready()
        self.run_script('apply', self.pkg, self.card, *self.approved)
        (self.card / 'switchroot/ios/bl33.bin').write_bytes(b'someone else')
        self.assertNotEqual(self.run_script('restore', self.card, *self.approved).returncode, 0)
        self.assertEqual((self.card / 'switchroot/ios/bl33.bin').read_bytes(), b'someone else')


class CardXnuExtra(CardXnu):
    extra = 'bootloader/payloads/install-ios.bin'

    def setUp(self):
        super().setUp()
        put(self.pkg, {'bootloader/payloads/install-ios.bin': b'installer'})

    def test_an_extra_file_is_copied_recorded_and_removed_again(self):
        before = self.card_state()
        self.ready()
        self.assertEqual(self.run_script('apply', self.pkg, self.card, *self.approved).returncode, 0)
        self.assertEqual(self.card_state()['bootloader/payloads/install-ios.bin'], b'installer')
        self.assertEqual(self.run_script('verify', self.card).returncode, 0)
        self.assertEqual(self.run_script('restore', self.card, *self.approved).returncode, 0)
        self.assertEqual(self.card_state(), before)

    def test_an_extra_file_already_on_the_card_refuses_the_check(self):
        put(self.card, {'bootloader/payloads/install-ios.bin': b'other'})
        self.assertEqual(self.run_script('record', self.pkg).returncode, 0)
        self.assertNotEqual(self.run_script('check', self.pkg, self.card).returncode, 0)


class CardIos17(CardXnu):
    """tools/package/card_ios17.sh: the same steps under its own approval word, record and stash."""

    approved = ('--approved', 'ios-ios17-boot')
    stash = '_ios17_stash'
    record = 'ios17-record.txt'

    def run_script(self, *args):
        env = dict(os.environ, HOME=str(self.home), EXTRA_FILES=self.extra)
        wrapper = SCRIPT.with_name('card_ios17.sh')
        return subprocess.run(['bash', str(wrapper), *map(str, args)], capture_output=True, text=True, env=env)

    def test_the_first_xnu_approval_word_does_not_open_it(self):
        self.ready()
        self.assertNotEqual(self.run_script('apply', self.pkg, self.card, '--approved', 'ios-first-xnu').returncode, 0)
        self.assertEqual(self.run_script('apply', self.pkg, self.card, '--approved', 'ios-ios17-boot').returncode, 0)
        self.assertEqual(self.run_script('restore', self.card, '--approved', 'ios-ios17-boot').returncode, 0)

    def test_its_record_and_stash_are_its_own(self):
        self.ready()
        self.assertTrue((self.home / 'ios17-record.txt').is_file())
        self.assertFalse((self.home / 'first-xnu-record.txt').exists())
        self.assertEqual(self.run_script('apply', self.pkg, self.card, '--approved', 'ios-ios17-boot').returncode, 0)
        self.assertTrue((self.card / '_ios17_stash').is_dir())
        self.assertFalse((self.card / '_first_xnu_stash').exists())


class CardIos17Update(unittest.TestCase):
    """A later package on a card that apply already did: only changed FAT files are written, the stash and the old record stay."""

    approved = ('--approved', 'ios-ios17-boot')

    def setUp(self):
        self.scratch = tempfile.TemporaryDirectory()
        root = Path(self.scratch.name)
        self.pkg, self.pkg2, self.card, self.home = root / 'pkg', root / 'pkg2', root / 'card', root / 'home'
        self.home.mkdir()
        self.old_record = self.home / 'ios17-record.txt'
        self.new_record = self.home / 'ios17-record-2.txt'
        put(self.pkg, PKG_FILES)
        put(self.pkg2, PKG_FILES)
        (self.pkg2 / 'switchroot/ios/bl33.bin').write_bytes(b'bl33 second build')
        (self.pkg2 / 'bootloader/ini/ios.ini').write_bytes(PKG_FILES['bootloader/ini/ios.ini'] + b'\n')
        put(self.card, OLD)
        (self.card / 'APFS-container-stand-in').write_bytes(b'untouched')
        self.original = self.card_state()
        self.assertEqual(self.script('record', self.pkg, record=self.old_record).returncode, 0)
        self.script('check', self.pkg, self.card, record=self.old_record)
        done = self.script('apply', self.pkg, self.card, *self.approved, record=self.old_record)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertEqual(self.script('record', self.pkg2, record=self.new_record).returncode, 0)

    def tearDown(self):
        self.scratch.cleanup()

    def script(self, *args, record):
        env = dict(os.environ, HOME=str(self.home), RECORD=str(record), EXTRA_FILES='')
        wrapper = SCRIPT.with_name('card_ios17.sh')
        return subprocess.run(['bash', str(wrapper), *map(str, args)], capture_output=True, text=True, env=env)

    def update_check(self):
        return self.script('update-check', self.pkg2, self.card, self.old_record, record=self.new_record)

    def update(self, *approval):
        return self.script('update', self.pkg2, self.card, self.old_record, *approval, record=self.new_record)

    def card_state(self):
        return {str(p.relative_to(self.card)): p.read_bytes() for p in sorted(self.card.rglob('*')) if p.is_file()}

    def test_update_check_reads_only_and_names_what_would_change(self):
        before = self.card_state()
        checked = self.update_check()
        self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)
        self.assertEqual(self.card_state(), before)
        self.assertIn('replaced  switchroot/ios/bl33.bin', checked.stdout)
        self.assertIn('replaced  bootloader/ini/ios.ini', checked.stdout)
        self.assertIn('kept      switchroot/ios/bl31.bin', checked.stdout)

    def test_update_needs_the_check_and_the_approval_word(self):
        before = self.card_state()
        self.assertNotEqual(self.update(*self.approved).returncode, 0)
        self.update_check()
        self.assertNotEqual(self.update().returncode, 0)
        self.assertNotEqual(self.update('--approved', 'ios-first-xnu').returncode, 0)
        self.assertEqual(self.card_state(), before)

    def test_update_replaces_only_the_changed_files_and_keeps_the_stash_and_the_old_record(self):
        before = self.card_state()
        kept = self.card / 'switchroot/ios/bl31.bin'
        kept_time = kept.stat().st_mtime_ns
        old_record = self.old_record.read_text()
        self.update_check()
        done = self.update(*self.approved)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        after = self.card_state()
        self.assertEqual(after['switchroot/ios/bl33.bin'], b'bl33 second build')
        self.assertEqual(after['bootloader/ini/ios.ini'], PKG_FILES['bootloader/ini/ios.ini'] + b'\n')
        changed = {name for name in after if before.get(name) != after[name]}
        self.assertEqual(changed, {'switchroot/ios/bl33.bin', 'bootloader/ini/ios.ini'})
        self.assertEqual({k: v for k, v in after.items() if k.startswith('_ios17_stash')}, {k: v for k, v in before.items() if k.startswith('_ios17_stash')})
        self.assertEqual(after['APFS-container-stand-in'], b'untouched')
        self.assertEqual(kept.stat().st_mtime_ns, kept_time)
        self.assertEqual(self.old_record.read_text(), old_record)
        self.assertFalse([n for n in after if n.endswith('.new')])
        self.assertEqual(self.script('verify', self.card, record=self.new_record).returncode, 0)
        self.assertNotEqual(self.script('verify', self.card, record=self.old_record).returncode, 0)

    def test_update_refuses_a_card_that_is_not_the_old_records(self):
        (self.card / 'switchroot/ios/bl31.bin').write_bytes(b'someone else')
        before = self.card_state()
        self.assertNotEqual(self.update_check().returncode, 0)
        self.assertNotEqual(self.update(*self.approved).returncode, 0)
        self.assertEqual(self.card_state(), before)

    def test_update_refuses_a_package_that_is_not_its_record_and_a_left_over_new_file(self):
        (self.pkg2 / 'switchroot/ios/bl33.bin').write_bytes(b'changed after the record')
        self.assertNotEqual(self.update_check().returncode, 0)
        (self.pkg2 / 'switchroot/ios/bl33.bin').write_bytes(b'bl33 second build')
        self.assertEqual(self.update_check().returncode, 0)
        (self.card / 'switchroot/ios/bl33.bin.new').write_bytes(b'half')
        self.assertNotEqual(self.update(*self.approved).returncode, 0)

    def test_update_needs_an_applied_card_and_two_different_records(self):
        (self.card / '_ios17_stash').rename(self.card / 'moved')
        self.assertNotEqual(self.update_check().returncode, 0)
        (self.card / 'moved').rename(self.card / '_ios17_stash')
        same = self.script('update-check', self.pkg, self.card, self.old_record, record=self.old_record)
        self.assertNotEqual(same.returncode, 0)

    def test_going_back_and_restoring_the_original_card_still_work(self):
        applied = self.card_state()
        self.update_check()
        self.assertEqual(self.update(*self.approved).returncode, 0)
        back = self.script('update-check', self.pkg, self.card, self.new_record, record=self.old_record)
        self.assertEqual(back.returncode, 0, back.stdout + back.stderr)
        done = self.script('update', self.pkg, self.card, self.new_record, *self.approved, record=self.old_record)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertEqual(self.card_state(), applied)
        self.update_check()
        self.update(*self.approved)
        restored = self.script('restore', self.card, *self.approved, record=self.new_record)
        self.assertEqual(restored.returncode, 0, restored.stdout + restored.stderr)
        self.assertEqual(self.card_state(), self.original)
        self.assertNotEqual(self.original, applied)
