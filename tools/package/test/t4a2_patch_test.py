"""C1 (the T4-A1 sources with the PMC reset bit set) on a model console: it must stop long before the reset it enables, and its allowlist must take that one CONFIG word."""

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path('.')
LOADER = ROOT / 'boot/diag/loader'
sys.path.insert(0, str(ROOT / 'tools/package'))
import t4a1_screen
import t4a2_patch

SOURCES = ('t4a1.c', 't4a1_regs.c', 't4a1_time.c', 't4a1_report.c', 'report.c')
RESET_AT_US = 4 * 120 * 250000

CHECK = r'''
#include <stdio.h>
#include "t4a1.h"
int main(void) {
    unsigned allowed = 0, word = 0;
    for (uint32_t v = 0; v < 0x10000u; ++v)
        if (switch_t4a1_may_write(T4A1_WDT0_CONFIG, v)) { ++allowed; word = v; }
    for (uint32_t hi = 1; hi < 0x10000u; ++hi)
        if (switch_t4a1_may_write(T4A1_WDT0_CONFIG, hi << 16 | 0x8785u)) { ++allowed; word = 0xdead; }
    for (int b = 16; b < 32; ++b)
        if (switch_t4a1_may_write(T4A1_WDT0_CONFIG, 1u << b)) { ++allowed; word = 0xbeef; }
    printf("%u %x\n", allowed, word);
    return 0;
}
'''


@unittest.skipUnless(shutil.which('cc'), 'no C compiler on PATH')
class T4a2PatchTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory()
        tree = Path(cls.scratch.name)
        for path in list(LOADER.glob('*.c')) + list(LOADER.glob('*.h')):
            shutil.copy(path, tree / path.name)
        subprocess.run([sys.executable, str(ROOT / 'tools/package/t4a2_patch.py'), '--out', str(tree)], check=True)
        cls.driver = tree / 'driver'
        built = subprocess.run(
            ['cc', '-std=gnu11', '-O1', f'-I{tree}', *[str(tree / s) for s in SOURCES],
             str(ROOT / 'tools/package/test/t4a1_screen_driver.c'), '-o', str(cls.driver)],
            capture_output=True, text=True, check=False,
        )  # fmt: skip
        if built.returncode:
            raise AssertionError(built.stderr)
        (tree / 'check.c').write_text(CHECK)
        subprocess.run(['cc', '-std=gnu11', f'-I{tree}', str(tree / 'check.c'), str(tree / 't4a1_regs.c'), '-o', str(tree / 'check')], check=True)
        cls.check = tree / 'check'

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def run_driver(self, fault=''):
        out = subprocess.run([str(self.driver), fault, 'meta'], capture_output=True, text=True, check=True).stdout.splitlines()
        meta = dict(item.split('=') for item in out[-1].split()[1:])
        return out[:-1], {k: int(v) for k, v in meta.items()}

    def test_the_normal_run_is_a_clean_pass_stopped_far_before_the_reset(self):
        lines, meta = self.run_driver()
        record, problems = t4a1_screen.judge(lines, c1=True)
        self.assertEqual(problems, [])
        self.assertEqual(record['config_readback'], '00008785')
        self.assertTrue(lines[0].startswith('T4A2 START.'))
        self.assertEqual(meta['armed'], 0)
        self.assertEqual(meta['reset_fired'], 0)
        self.assertLess(meta['armed_us_max'], 5_000_000)  # the loader's own armed limit
        self.assertGreater(RESET_AT_US - meta['armed_us_max'], 100_000_000)

    def test_the_t4a1_judge_does_not_pass_the_c1_screen_and_the_reverse(self):
        lines, _ = self.run_driver()
        self.assertNotEqual(t4a1_screen.judge(lines)[1], [])
        t4a1_lines = (ROOT / 'boot/diag/t4a1-expected-screen.txt').read_text().splitlines()
        self.assertNotEqual(t4a1_screen.judge(t4a1_lines, c1=True)[1], [])

    def test_a_stop_that_does_not_take_halts_with_hold_power_and_the_timer_still_far_from_its_reset(self):
        lines, meta = self.run_driver('stuck')
        record, problems = t4a1_screen.judge(lines, c1=True)
        self.assertEqual(record['verdict'], 'NOT_CLEAN')
        self.assertTrue(any('HOLD POWER' in p for p in problems), problems)
        self.assertEqual(meta['armed'], 1)  # still counting: the person holds POWER
        self.assertEqual(meta['reset_fired'], 0)
        self.assertGreater(RESET_AT_US - meta['armed_us_max'], 100_000_000)

    def test_a_count_that_does_not_fall_ends_with_the_timer_stopped(self):
        lines, meta = self.run_driver('flat')
        self.assertNotEqual(t4a1_screen.judge(lines, c1=True)[1], [])
        self.assertEqual(meta['armed'], 0)
        self.assertEqual(meta['reset_fired'], 0)

    def test_the_config_allowlist_takes_the_one_c1_word_and_not_the_t4a1_word(self):
        out = subprocess.run([str(self.check)], capture_output=True, text=True, check=True).stdout.split()
        self.assertEqual(out, ['1', '8785'])  # 0x8785 once; 0x0785 and the other action bit words refused

    def test_the_patch_changes_three_files_by_the_listed_replacements_only(self):
        for name, pairs in t4a2_patch.PATCHES.items():
            original = (LOADER / name).read_text()
            changed = t4a2_patch.patched(name, original)
            rebuilt = original
            for old, new in pairs:
                rebuilt = rebuilt.replace(old, new)
            self.assertEqual(changed, rebuilt)
            self.assertNotEqual(changed, original)
        self.assertEqual(len(t4a2_patch.PATCHES), 3)

    def test_a_drifted_source_is_refused_not_patched_around(self):
        with self.assertRaises(SystemExit):
            t4a2_patch.patched('t4a1.h', (LOADER / 't4a1.h').read_text().replace('0x00000785u', '0x00000786u'))
        with self.assertRaises(SystemExit):
            t4a2_patch.patched('t4a1_report.c', (LOADER / 't4a1_report.c').read_text() * 2)

    def test_the_patched_allowlist_keeps_a_compile_time_guard_that_names_the_one_action_bit(self):
        text = t4a2_patch.patched('t4a1_regs.c', (LOADER / 't4a1_regs.c').read_text())
        self.assertIn('(SWITCH_T4A1_CONFIG_WORD & SWITCH_T4A1_ACTION_BITS) == 0x00008000u', text)
        self.assertIn('SWITCH_T4A1_CONFIG_WORD & 0xfu) == 5u', text)

    def test_the_rest_of_the_loader_is_untouched(self):
        for name in ('t4a1.c', 't4a1_time.c', 't4a1_access.c', 't4a1_gate.c', 't4a1_settle.c'):
            self.assertNotIn(name, t4a2_patch.PATCHES)


if __name__ == '__main__':
    unittest.main()
