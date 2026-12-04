import json
import tempfile
import unittest
from pathlib import Path

from tools.emu import pin_run


def make_run(root: Path) -> Path:
    run = root / 'ios17-erista-1'
    run.mkdir()
    (run / 'kernel.log').write_text('System Boot Complete at 301.4\n')
    (run / 'bootargs.txt').write_text('switch-no-gpu switch-no-bt\n')
    (run / 'board.txt').write_text('erista\n')
    (run / 'gui.json').write_text(
        json.dumps({'boot-complete': ['direct', 'at 301 s'], 'pixels': ['direct', 'a frame'], 'other': ['x', 'y']})
    )
    (run / 'shot-pixels.png').write_bytes(b'png')
    return run


class PinRunTest(unittest.TestCase):
    def test_the_manifest_has_what_ran_and_what_it_showed(self):
        with tempfile.TemporaryDirectory() as d:
            run = make_run(Path(d))
            m = pin_run.manifest(run, 'n', 'abc123', [], Path(d))
            self.assertEqual(m['bootargs'], 'switch-no-gpu switch-no-bt')
            self.assertEqual(m['board'], 'erista')
            self.assertEqual(m['commit'], 'abc123')
            self.assertFalse(m['commit_assumed'])
            self.assertEqual(set(m['verdicts']), {'boot-complete', 'pixels'})
            self.assertEqual(m['verdicts']['pixels'], 'direct: a frame')
            self.assertIn('shot-pixels.png', m['files'])
            self.assertEqual(len(m['files']['shot-pixels.png']['sha256']), 64)

    def test_a_missing_commit_is_marked_as_assumed(self):
        with tempfile.TemporaryDirectory() as d:
            m = pin_run.manifest(make_run(Path(d)), 'n', None, [], Path(d))
            self.assertTrue(m['commit_assumed'])
            self.assertIn('assumed', pin_run.table(m))

    def test_a_hash_changes_with_the_file(self):
        with tempfile.TemporaryDirectory() as d:
            run = make_run(Path(d))
            first = pin_run.manifest(run, 'n', 'a', [], Path(d))['files']['kernel.log']['sha256']
            (run / 'kernel.log').write_text('other')
            self.assertNotEqual(first, pin_run.manifest(run, 'n', 'a', [], Path(d))['files']['kernel.log']['sha256'])

    def test_files_outside_the_run_are_hashed_and_the_manifest_is_not_its_own_input(self):
        with tempfile.TemporaryDirectory() as d:
            run = make_run(Path(d))
            kernel = Path(d) / 'kernel.bin'
            kernel.write_bytes(b'k')
            self.assertEqual(pin_run.main([str(run), '--commit', 'a', '--also', str(kernel)]), 0)
            m = json.loads((run / 'known-good.json').read_text())
            self.assertIn(str(kernel), m['outside_the_run'])
            self.assertNotIn('known-good.json', m['files'])
            pin_run.main([str(run), '--commit', 'a'])
            self.assertEqual(json.loads((run / 'known-good.json').read_text())['files'], m['files'])

    def test_the_archive_keeps_small_files_and_leaves_big_ones(self):
        with tempfile.TemporaryDirectory() as d:
            run = make_run(Path(d))
            big = run / 'card.img'
            with big.open('wb') as f:
                f.truncate(pin_run.SMALL + 1)
            where = pin_run.archive(run, 'n', Path(d) / 'keep')
            self.assertTrue((where / 'kernel.log').exists())
            self.assertFalse((where / 'card.img').exists())

    def test_a_directory_that_is_not_a_run_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(pin_run.main([d]), 2)
            self.assertFalse((Path(d) / 'known-good.json').exists())


if __name__ == '__main__':
    unittest.main()
