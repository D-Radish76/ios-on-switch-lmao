"""derived_check.py: C1 and T2-L audit as their parents do, and a changed register access is not hidden by the masking."""

import contextlib
import io
import shutil
import unittest

import derived_check

TOOLS = ('clang', 'ld.lld', 'llvm-objcopy', 'llvm-objdump')
REPORT = '1. Instructions\n   f a0000a58: movk w0, #0x7000, lsl #16  -> 0x70000804\n2. Where\n   f -> x\n3. The path\n   zz\n'


class RegisterAccessMasking(unittest.TestCase):
    def test_code_addresses_are_masked_and_register_values_are_not(self):
        moved = REPORT.replace('a0000a58', 'a0000b00')
        self.assertEqual(derived_check.register_accesses(REPORT), derived_check.register_accesses(moved))
        other = REPORT.replace('0x70000804', '0x7000a010')
        self.assertNotEqual(derived_check.register_accesses(REPORT), derived_check.register_accesses(other))

    def test_a_difference_after_section_two_is_set_aside_for_the_register_view_only(self):
        longer = REPORT + '4. Functions\n   switch_new: load pointer x4\n'
        self.assertEqual(derived_check.register_accesses(REPORT), derived_check.register_accesses(longer))
        self.assertNotEqual(derived_check.whole_audit(REPORT), derived_check.whole_audit(longer))


@unittest.skipUnless(all(shutil.which(t) for t in TOOLS), 'the host LLVM tools are not on PATH')
class DerivedCheckRun(unittest.TestCase):
    def test_the_run_passes_and_names_each_comparison(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            status = derived_check.main([])
        text = out.getvalue()
        self.assertEqual(status, 0, text)
        for line in (
            'diag_t4a2: register accesses equal diag_t4a1',
            'diag_t4a3: register accesses equal diag_t4a1',
            'diag_t2l: register accesses equal diag_t2',
            'diag_t4a2: whole audit equal diag_t4a1',
        ):
            self.assertIn(line, text)
        self.assertEqual(text.count('inspection and audit passed'), 5)


if __name__ == '__main__':
    unittest.main()
