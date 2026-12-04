import hashlib
import json
import tempfile
import unittest
from pathlib import Path

from tools.emu import verify_run


def sha(b):
    return hashlib.sha256(b).hexdigest()


class VerifyRunTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        (self.dir / 'a.bin').write_bytes(b'one')
        (self.dir / 'b.log').write_bytes(b'two')
        self.manifest = {'files': {'a.bin': {'sha256': sha(b'one')}, 'b.log': {'sha256': sha(b'two')}}}

    def tearDown(self):
        self.tmp.cleanup()

    def test_identical(self):
        r = verify_run.compare(self.dir, self.manifest)
        self.assertEqual((r['match'], r['mismatch'], r['absent']), (['a.bin', 'b.log'], [], []))

    def test_one_flipped_byte_is_a_mismatch(self):
        (self.dir / 'a.bin').write_bytes(b'onf')
        self.assertEqual(verify_run.compare(self.dir, self.manifest)['mismatch'], ['a.bin'])

    def test_a_missing_file_is_absent_not_a_match(self):
        (self.dir / 'b.log').unlink()
        r = verify_run.compare(self.dir, self.manifest)
        self.assertEqual((r['absent'], r['match']), (['b.log'], ['a.bin']))

    def test_a_size_that_disagrees_is_a_mismatch(self):
        self.manifest['files']['a.bin']['bytes'] = 99
        self.assertEqual(verify_run.compare(self.dir, self.manifest)['mismatch'], ['a.bin'])

    def test_extras_are_listed_and_the_pin_file_is_not(self):
        (self.dir / 'new.txt').write_text('x')
        (self.dir / 'known-good.json').write_text('{}')
        self.assertEqual(verify_run.compare(self.dir, self.manifest)['extra'], ['new.txt'])

    def test_exit_codes_and_nothing_written(self):
        manifest = self.dir.parent / 'm-verify.json'
        manifest.write_text(json.dumps(self.manifest))
        before = sorted(p.name for p in self.dir.iterdir())
        self.assertEqual(verify_run.main([str(self.dir), '--manifest', str(manifest)]), 0)
        (self.dir / 'a.bin').write_bytes(b'x')
        self.assertEqual(verify_run.main([str(self.dir), '--manifest', str(manifest)]), 1)
        self.assertEqual(verify_run.main([str(self.dir / 'nope'), '--manifest', str(manifest)]), 2)
        (self.dir / 'a.bin').write_bytes(b'one')
        self.assertEqual(before, sorted(p.name for p in self.dir.iterdir()))
        manifest.unlink()

    def test_the_checked_in_reference_has_the_given_facts(self):
        m = json.loads(verify_run.DEFAULT.read_text())
        self.assertEqual(m['commit'], 'a88406efa79a3ce25f1e0d193d513ffdc3128fd0')
        self.assertEqual(m['bootargs'], 'switch-no-gpu switch-no-bt')
        self.assertEqual(m['files']['screen.png'], m['files']['shot-boot-complete.png'])
        self.assertEqual(m['files']['kernel.log']['sha256'][:8], '4e23e6a5')
        self.assertEqual(len(m['files']), 6)
        for e in m['files'].values():
            self.assertRegex(e['sha256'], r'^[0-9a-f]{64}$')


if __name__ == '__main__':
    unittest.main()
