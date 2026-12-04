"""t2l_params.py: the placeholder file is consistent, and each relation it states is enforced."""

import contextlib
import io
import re
import tempfile
import unittest
from pathlib import Path

import t2l_params

GOOD = {
    'STOP_MILLICELSIUS': 60000, 'STALE_MS': 10000, 'MAX_DROP_MILLICELSIUS': 15000, 'MAX_BAD_READS': 3,
    'PASSES': 10, 'PERIOD_US': 1000000, 'MAX_RUNTIME_US': 20000000,
}  # fmt: skip


class T2lParams(unittest.TestCase):
    def test_the_file_in_the_tree_is_consistent_and_holds_candidate_a_in_either_status(self):
        status, params = t2l_params.load()
        self.assertEqual(t2l_params.problems(params), [])
        self.assertIn(status, ('PLACEHOLDER', 'OWNER_SET'))
        self.assertEqual((params['STOP_MILLICELSIUS'], params['PASSES'], params['PERIOD_US'], params['MAX_RUNTIME_US']), (50000, 10, 1000000, 20000000))

    def test_the_defines_the_build_uses_are_the_ones_this_tool_prints(self):
        namespace: dict = {}
        exec(compile(t2l_params.PARAMS_FILE.read_text(), str(t2l_params.PARAMS_FILE), 'exec'), namespace)
        self.assertEqual(namespace['T2L_DEFINES'], t2l_params.defines(t2l_params.load()[1]))

    def test_a_placeholder_is_refused_when_the_owner_must_have_set_it(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'p.bzl'
            path.write_text(f'T2L_PARAMS_STATUS = "PLACEHOLDER"\nT2L_PARAMS = {GOOD!r}\n')
            with contextlib.redirect_stderr(io.StringIO()) as err:
                self.assertEqual(t2l_params.main(['--require-owner-set', '--params', str(path)]), 1)
        self.assertIn('PLACEHOLDER', err.getvalue())

    def test_owner_set_values_pass_and_print_their_defines(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'p.bzl'
            path.write_text(f'T2L_PARAMS_STATUS = "OWNER_SET"\nT2L_PARAMS = {GOOD!r}\n')
            status, params = t2l_params.load(path)
        self.assertEqual((status, t2l_params.problems(params)), ('OWNER_SET', []))
        self.assertIn('-DSWITCH_T2L_MAX_RUNTIME_US=20000000', t2l_params.defines(params))

    def test_each_relation_is_enforced(self):
        cases = {
            'above the TMP451 standard range': {'STOP_MILLICELSIUS': 128000},
            'not under the stop limit': {'MAX_DROP_MILLICELSIUS': 60000},
            'under the one-shot conversion bound': {'PERIOD_US': 99999, 'MAX_RUNTIME_US': 20000000},
            'would read as stale': {'STALE_MS': 1100},
            'would always hit it': {'MAX_RUNTIME_US': 9999999},
            'fit 32 bits': {'MAX_RUNTIME_US': 2**32},
        }
        for text, change in cases.items():
            found = t2l_params.problems(GOOD | change)
            self.assertTrue(any(text in f for f in found), (text, found))

    def test_the_boundary_values_pass(self):
        for change in ({'STOP_MILLICELSIUS': 127000}, {'STALE_MS': 1101}, {'MAX_RUNTIME_US': 10000000}, {'PERIOD_US': 100000, 'STALE_MS': 201, 'MAX_RUNTIME_US': 1000000}):
            self.assertEqual(t2l_params.problems(GOOD | change), [], change)

    def test_a_missing_extra_zero_or_non_integer_value_is_refused(self):
        self.assertTrue(t2l_params.problems({k: v for k, v in GOOD.items() if k != 'PASSES'}))
        self.assertTrue(t2l_params.problems(GOOD | {'EXTRA': 1}))
        self.assertTrue(t2l_params.problems(GOOD | {'PASSES': 0}))
        self.assertTrue(t2l_params.problems(GOOD | {'PASSES': 1.5}))

    def test_the_candidate_sets_in_the_prep_page_pass_the_checks(self):
        text = Path('ERISTA_T2L_PREP.md').read_text()
        rows = {m[1]: m.groups()[1:] for m in re.finditer(r'^\| `(\w+)` \| (\d+) \| (\d+) \| (\d+) \|', text, re.M)}
        self.assertEqual(len(rows), 7)
        for column in range(3):
            candidate = {key: int(values[column]) for key, values in rows.items()}
            self.assertEqual(t2l_params.problems(candidate), [], candidate)


if __name__ == '__main__':
    unittest.main()
