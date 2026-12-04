import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path('tools/package')))
import diag_hash_compare as c

CLANG = 'clang: Homebrew clang version 23.1.7'
BASE = f'{CLANG}\ndiag_a {"a" * 64} inspection passed\ndiag_b {"b" * 64} inspection passed\ndiag_t4a1 {"1" * 64} inspection passed\n'


class HashCompareTest(unittest.TestCase):
    def test_the_same_hashes_and_one_named_change_pass(self):
        head = BASE.replace('1' * 64, '2' * 64)
        self.assertEqual(c.compare(BASE, head, {'diag_t4a1'}), [])

    def test_an_unnamed_change_is_found(self):
        head = BASE.replace('b' * 64, 'c' * 64)
        self.assertEqual(len(c.compare(BASE, head, {'diag_t4a1'})), 1)

    def test_a_changed_inspection_result_is_found(self):
        head = BASE.replace('diag_a ' + 'a' * 64 + ' inspection passed', 'diag_a ' + 'a' * 64 + ' inspection failed')
        self.assertEqual(len(c.compare(BASE, head, set())), 1)

    def test_another_compiler_is_not_compared(self):
        head = BASE.replace(CLANG, 'clang: Apple clang version 17')
        self.assertIn('not comparable', c.compare(BASE, head, set())[0])

    def test_an_image_that_appears_or_vanishes_is_found(self):
        head = BASE + f'diag_new {"d" * 64} inspection passed\n'
        self.assertEqual(len(c.compare(BASE, head, set())), 1)
        self.assertEqual(len(c.compare(head, BASE, set())), 1)

    def test_a_name_in_neither_run_is_found(self):
        self.assertEqual(len(c.compare(BASE, BASE, {'diag_typo'})), 1)

    def test_a_missing_compiler_line_is_refused(self):
        with self.assertRaises(SystemExit):
            c.parse('diag_a ' + 'a' * 64 + ' ok\n')


if __name__ == '__main__':
    unittest.main()
