"""t4a1_screen.py against the screen the real T4-A1 loader logic draws on a model console (boot/diag/t4a1-expected-screen.txt)."""

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path('.')
LOADER = ROOT / 'boot/diag/loader'
SOURCES = ('t4a1.c', 't4a1_regs.c', 't4a1_time.c', 't4a1_report.c', 'report.c')
sys.path.insert(0, str(ROOT / 'tools/package'))
import t4a1_screen

EXPECTED = (ROOT / 'boot/diag/t4a1-expected-screen.txt').read_text()


@unittest.skipUnless(shutil.which('cc'), 'no C compiler on PATH')
class T4a1ScreenTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory()
        cls.driver = Path(cls.scratch.name) / 'driver'
        done = subprocess.run(
            ['cc', '-std=gnu11', '-O1', f'-I{LOADER}', *[str(LOADER / s) for s in SOURCES],
             str(ROOT / 'tools/package/test/t4a1_screen_driver.c'), '-o', str(cls.driver)],
            capture_output=True, text=True, check=False,
        )  # fmt: skip
        if done.returncode:
            raise unittest.SkipTest(done.stderr)

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def screen(self, fault=''):
        out = subprocess.run([str(self.driver), fault], capture_output=True, text=True, check=True).stdout
        return out.splitlines()

    def test_the_fixture_is_what_the_loader_logic_draws(self):
        self.assertEqual(self.screen(), EXPECTED.splitlines())
        self.assertEqual(len(EXPECTED.splitlines()), 9)

    def test_the_normal_screen_is_a_clean_pass_with_six_writes(self):
        record, problems = t4a1_screen.judge(self.screen())
        self.assertEqual(problems, [])
        self.assertEqual(record['verdict'], 'CLEAN_PASS')
        self.assertEqual((record['count_before'], record['count_after']), ('120', '118'))
        self.assertEqual(record['screen_writes'], '6')
        self.assertEqual((record['ptv_readback'], record['config_readback']), ('C003D090', '00000785'))

    def test_a_count_that_does_not_fall_is_not_clean(self):
        _, problems = t4a1_screen.judge(self.screen('flat'))
        self.assertTrue(any('did not fall' in p for p in problems), problems)
        self.assertTrue(any('0B07' in p for p in problems), problems)

    def test_a_stop_that_does_not_take_is_not_clean_and_says_hold_power(self):
        _, problems = t4a1_screen.judge(self.screen('stuck'))
        self.assertTrue(any('did not read idle' in p for p in problems), problems)
        self.assertTrue(any('HOLD POWER' in p for p in problems), problems)
        self.assertTrue(any('0B0B' in p for p in problems), problems)

    def test_each_tamper_of_the_normal_screen_is_found(self):
        lines = self.screen()
        tampers = {
            'a row is missing': lambda ls: [x for x in ls if not x.startswith('5 START')],
            'no result line': lambda ls: [x for x in ls if not x.startswith('RESULT')],
            'config differs': lambda ls: [x.replace('READBACK 00000785 OK', 'READBACK 00000785 DIFFERS') for x in ls],
            'config with an action bit': lambda ls: [x.replace('00000785 OK', '00008785 OK') for x in ls],
            'ptv differs': lambda ls: [x.replace('C003D090', 'C003D091') for x in ls],
            'before not zero': lambda ls: [x.replace('STATUS 00000000', 'STATUS 00000001', 1) if x.startswith('2 ') else x for x in ls],
            'expiry counted': lambda ls: [x.replace('TO 00000761', 'TO 00001761') for x in ls],
            'interval too short': lambda ls: [x.replace('TMRUS 500000 US', 'TMRUS 400000 US') for x in ls],
            'clocks disagree': lambda ls: [x.replace('CNTPCT 10000 US', 'CNTPCT 20000 US') for x in ls],
            'extra writes': lambda ls: [x.replace('WRITES 6', 'WRITES 7') for x in ls],
            'stop not idle': lambda ls: [x.replace('PTV 00000000 STATUS 00000000', 'PTV 00000000 STATUS 00000001') for x in ls],
            'no start line': lambda ls: ls[1:],
            'stop words unreadable': lambda ls: [x.replace('PTV 00000000 STATUS 00000000', 'PTV NOT READ STATUS NOT READ') for x in ls],
        }
        for name, tamper in tampers.items():
            with self.subTest(name):
                self.assertNotEqual(t4a1_screen.judge(tamper(lines))[1], [], name)

    def test_the_cli_exit_codes(self):
        good = Path(self.scratch.name) / 'good.txt'
        bad = Path(self.scratch.name) / 'bad.txt'
        good.write_text(EXPECTED)
        bad.write_text(EXPECTED.replace('WRITES 6', 'WRITES 9'))
        self.assertEqual(t4a1_screen.main(['x', str(good)]), 0)
        self.assertEqual(t4a1_screen.main(['x', str(bad)]), 1)
        self.assertEqual(t4a1_screen.main(['x']), 2)


if __name__ == '__main__':
    unittest.main()
