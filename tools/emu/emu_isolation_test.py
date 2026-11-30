"""The emulator's Erista mode changes nothing a console is built from (read as text; Bazel is not run)."""

import re
import unittest
from pathlib import Path

HEADER = Path('kits/SwitchBoard/SwitchBoard.h').read_text()
BOOT_BUILD = Path('boot/BUILD.bazel').read_text()
BOOT_DEFS = Path('boot/defs.bzl').read_text()
EMU_BOOT = Path('tools/emu/boot.py').read_text()


def erista_target() -> str:
    match = re.search(r'^boot_entry\(\n    name = "erista_package",.*?^\)', BOOT_BUILD, re.MULTILINE | re.DOTALL)
    assert match
    return match.group(0)


class EmulatorIsolation(unittest.TestCase):
    def test_the_erista_row_still_does_not_boot_and_has_no_features(self):
        self.assertIn('X(ERISTA, "erista", 0, 0, 0, 0,', HEADER)

    def test_the_package_the_emulator_boots_is_the_real_one(self):
        self.assertIn("'erista': '//boot:erista_package'", EMU_BOOT)
        target = erista_target()
        self.assertNotIn('enable_boot_rows', target)
        self.assertNotIn('loader_defines', target)
        self.assertIn('smp = ":single_core"', target)

    def test_no_package_rule_knows_the_emulator(self):
        for name, text in (('boot/BUILD.bazel', BOOT_BUILD), ('boot/defs.bzl', BOOT_DEFS)):
            with self.subTest(file=name):
                self.assertNotRegex(text, r'tools/emu|emulator|qemu')

    def test_the_emulator_refuses_the_flag_that_boots_an_erista_console(self):
        self.assertIn("REFUSED_FLAGS = ('erista_boot_run',)", EMU_BOOT)
        self.assertIn('erista_boot_run', BOOT_BUILD)


if __name__ == '__main__':
    unittest.main()
