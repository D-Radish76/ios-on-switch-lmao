"""wdt_wait_budget.py: the projection arithmetic and each refusal."""

import contextlib
import io
import tempfile
import unittest
from pathlib import Path

import wdt_wait_budget as budget

RECORD = {'verdict': 'CLEAN_PASS', 'first_c': '34.312', 'highest_c': '35.562', 'elapsed_us': '10000000'}


class WaitBudget(unittest.TestCase):
    def test_the_rate_is_the_rise_plus_one_sensor_step_over_the_elapsed_time(self):
        rate, projected = budget.projection(RECORD, wait_s=100, margin=2)
        self.assertAlmostEqual(rate, (1.25 + 0.0625) / 10)
        self.assertAlmostEqual(projected, 35.562 + rate * 100 * 2)

    def test_a_flat_run_still_has_a_floor_rate(self):
        rate, _ = budget.projection(RECORD | {'highest_c': '34.312'}, wait_s=100, margin=1)
        self.assertAlmostEqual(rate, 0.0625 / 10)

    def test_a_projection_under_the_limit_passes_and_at_the_limit_does_not(self):
        _, projected = budget.projection(RECORD, 100, 2)
        self.assertEqual(budget.problems(RECORD, 100, projected + 0.001, 2, 0.1), [])
        self.assertTrue(budget.problems(RECORD, 100, projected, 2, 0.1))

    def test_each_refusal(self):
        self.assertTrue(budget.problems(RECORD | {'verdict': 'NOT_CLEAN'}, 100, 99, 2, 0.1))
        self.assertTrue(any('margin' in p for p in budget.problems(RECORD, 100, 99, 0.5, 0.1)))
        self.assertTrue(any('covered less' in p for p in budget.problems(RECORD, 200, 99, 2, 0.1)))
        self.assertEqual(budget.problems(RECORD, 100, 99, 2, 0.1), [])

    def test_the_command_line_has_no_defaults_and_reads_the_judge_output(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'record.txt'
            path.write_text('# header\n' + ''.join(f'{k}={v}\n' for k, v in RECORD.items()))
            with contextlib.redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit):
                    budget.main(['--record', str(path), '--wait-s', '100'])
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                status = budget.main(['--record', str(path), '--wait-s', '20', '--limit-c', '60', '--margin', '2', '--min-observation-ratio', '0.1'])
        self.assertEqual(status, 0)
        self.assertIn('projected_c=', out.getvalue())


if __name__ == '__main__':
    unittest.main()
