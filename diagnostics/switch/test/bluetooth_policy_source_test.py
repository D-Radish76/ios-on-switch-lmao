"""Both XNU trees and the overlay gate read the Bluetooth answer from one place, and the OLED's two uses are unchanged."""

import re
import unittest
from pathlib import Path

ROOT = Path('.')
TREES = ('xnu-10063.141.1', 'xnu-12377.121.6')
EXEC = {t: (ROOT / f'kernel/{t}/bsd/kern/kern_exec.c').read_text() for t in TREES}
MOUNT = (ROOT / 'diagnostics/switch/SwitchRawMount.h').read_text()
POLICY = (ROOT / 'diagnostics/switch/SwitchBluetoothPolicy.c').read_text()
KIT = (ROOT / 'kits/SwitchBoard/SwitchBluetoothPolicy.h').read_text()
BUILD = (ROOT / 'diagnostics/switch/BUILD.bazel').read_text()


class BluetoothPolicyTest(unittest.TestCase):
    def test_the_arg_is_parsed_only_in_the_helper(self):
        for tree, src in EXEC.items():
            with self.subTest(tree):
                self.assertEqual(src.count('native_switch_disabled("switch-no-bt")'), 2)
                helper = re.search(r'native_switch_bluetooth\(void\)\n\{(.*?)\n\}', src, re.S).group(1)
                self.assertIn('switch_bluetooth_wanted_now(native_switch_disabled("switch-no-bt"))', helper)
                self.assertIn('with_bluetooth = native_switch_bluetooth();', src)
                self.assertIn('bluetooth = native_switch_bluetooth();', src)
                self.assertNotIn('!native_switch_disabled("switch-no-bt")', src.replace(
                    '!native_switch_disabled("switch-no-bt")) printf', ''))

    def test_both_trees_agree(self):
        a, b = (re.findall(r'native_switch_bluetooth|switch_bluetooth_wanted_now|bluetoothd stays disabled', s)
                for s in EXEC.values())
        self.assertEqual(a, b)

    def test_the_gate_asks_the_board_for_this_arg_only(self):
        self.assertIn('!strcmp(name, "switch-no-bt")', MOUNT)
        self.assertIn('off = !switch_bluetooth_wanted_now(0);', MOUNT)
        self.assertEqual(MOUNT.count('switch_bluetooth_wanted_now'), 2)  # the declaration and the one call

    def test_the_answer_comes_from_the_resolved_board_and_the_pure_predicate(self):
        self.assertIn('switch_board_current()', POLICY)
        self.assertIn('switch_bluetooth_wanted(arg_set,', POLICY)
        self.assertIn('SWITCH_FEATURE_WIRELESS', KIT)
        self.assertIn('"SwitchBluetoothPolicy.c"', BUILD)


if __name__ == '__main__':
    unittest.main()
