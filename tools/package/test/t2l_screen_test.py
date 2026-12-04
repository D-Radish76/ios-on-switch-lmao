"""t2l_screen.py against the screen the real T2-L report code draws (tools/package/test/t2l_screen_driver.c, scripted results)."""

import contextlib
import io
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path('.')
LOADER = ROOT / 'boot/diag/loader'
sys.path.insert(0, str(ROOT / 'tools/package'))
import t2l_params
import t2l_screen

SOURCES = (LOADER / 't2l_report.c', LOADER / 'report.c', LOADER / 't2_report.c', ROOT / 'boot/diag/t2/t2.c')


@unittest.skipUnless(shutil.which('cc'), 'no C compiler on PATH')
class T2lScreenTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory()
        cls.driver = Path(cls.scratch.name) / 'driver'
        cls.status, cls.params = t2l_params.load()
        defines = [d for d in t2l_params.defines(cls.params) if 'SWITCH_T2L_' in d]
        done = subprocess.run(
            ['cc', '-std=gnu11', '-O1', f'-I{LOADER}', *defines, *map(str, SOURCES),
             str(ROOT / 'tools/package/test/t2l_screen_driver.c'), '-o', str(cls.driver)],
            capture_output=True, text=True, check=False,
        )  # fmt: skip
        if done.returncode:
            raise unittest.SkipTest(done.stderr)

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def screen(self, scenario='normal'):
        return subprocess.run([str(self.driver), scenario], capture_output=True, text=True, check=True).stdout.splitlines()

    def problems(self, lines, params=None):
        return t2l_screen.judge(lines, params or self.params)[1]

    def edited(self, old, new, scenario='normal'):
        lines = self.screen(scenario)
        hit = [i for i, line in enumerate(lines) if old in line]
        self.assertEqual(len(hit), 1, (old, hit))
        lines[hit[0]] = lines[hit[0]].replace(old, new)
        return lines

    def test_the_normal_screen_is_a_clean_pass_with_ten_lines(self):
        lines = self.screen()
        self.assertEqual(len(lines), 10)
        record, problems = t2l_screen.judge(lines, self.params)
        self.assertEqual(problems, [])
        self.assertEqual(record['verdict'], 'CLEAN_PASS')
        self.assertEqual((record['first_c'], record['highest_c'], record['highest_duty']), ('34.312', '35.562', '0'))
        self.assertEqual(record['code'], '0000')

    def test_a_warm_run_must_show_the_curve_duty_of_its_highest_reading(self):
        record, problems = t2l_screen.judge(self.screen('warm'), self.params)
        self.assertEqual(problems, [])
        self.assertEqual(record['highest_duty'], '76')
        wrong = self.edited('ASK 76 OF', 'ASK 51 OF', 'warm')
        self.assertTrue(any('curve gives' in p for p in self.problems(wrong)))

    def test_the_python_curve_is_the_c_curve_over_the_standard_range(self):
        source = (
            '#include <stdio.h>\n#include "kits/SwitchFan/SwitchFan.h"\n'
            'int main(void){for(int c=0;c<=127;++c)printf("%u\\n",switch_fan_curve(c,0));return 0;}'
        )
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / 'c.c').write_text(source)
            subprocess.run(['cc', f'-I{ROOT}', str(Path(d) / 'c.c'), '-o', str(Path(d) / 'c')], check=True)
            out = subprocess.run([str(Path(d) / 'c')], capture_output=True, text=True, check=True).stdout.split()
        self.assertEqual([int(v) for v in out], [t2l_screen.curve(c) for c in range(128)])

    def test_refused_passes_a_stop_a_time_cap_and_a_short_run_are_not_clean(self):
        cases = {
            'refused': 'not a reading',
            'hot': 'stop limit',
            'cap': 'code 0C03',
            'short': 'passes ran',
        }
        for scenario, text in cases.items():
            found = self.problems(self.screen(scenario))
            self.assertTrue(any(text in p for p in found), (scenario, found))

    def test_the_screen_must_carry_the_build_parameters(self):
        for params in (self.params | {'STOP_MILLICELSIUS': 70000}, self.params | {'PASSES': 5}, self.params | {'PERIOD_US': 2000000, 'MAX_RUNTIME_US': 40000000}):
            self.assertTrue(self.problems(self.screen(), params), params)

    def test_transcription_errors_are_caught(self):
        normal = self.screen()
        cases = [
            (self.edited('SRC_I2C1 00000003', 'SRC_I2C1 00000000'), 'CAR words'),
            (self.edited('AFTER DIV 00FF0001', 'AFTER DIV 00FF0000'), 'divisor words'),
            (self.edited('FIRST 34.312', 'FIRST 34.313'), '1/16 C grid'),
            (self.edited('HIGHEST 35.562', 'HIGHEST 33.562'), 'under the first'),
            (self.edited('LONGEST PASS US 61000', 'LONGEST PASS US 0'), 'longest pass'),
            (self.edited('ELAPSED US 9400000', 'ELAPSED US 100'), 'shorter than its own waits'),
            (self.edited('ELAPSED US 9400000', 'ELAPSED US 90000000'), 'time cap by more'),
            ([l for l in normal if not l.startswith('PLAN PASSES')], 'PLAN PASSES'),
            ([l for l in normal if not l.startswith('T2L ')], 'T2L'),
        ]
        for lines, text in cases:
            found = self.problems(lines)
            self.assertTrue(any(text in p for p in found), (text, found))

    def test_a_placeholder_build_is_flagged_on_the_command_line_and_exits_clean_on_a_clean_screen(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'screen.txt'
            path.write_text('\n'.join(self.screen()) + '\n')
            params = Path(d) / 'p.bzl'
            params.write_text(f'T2L_PARAMS_STATUS = "PLACEHOLDER"\nT2L_PARAMS = {t2l_params.load()[1]!r}\n')
            with contextlib.redirect_stdout(io.StringIO()) as out, contextlib.redirect_stderr(io.StringIO()) as err:
                status = t2l_screen.main([str(path), '--params', str(params)])
        self.assertEqual(status, 0)
        self.assertIn('verdict=CLEAN_PASS', out.getvalue())
        self.assertIn('placeholders', err.getvalue())


if __name__ == '__main__':
    unittest.main()
