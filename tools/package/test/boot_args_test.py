"""boot_args.py: the words the package bakes into the kernel's boot-args line."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import boot_args as b

TOOL = Path(b.__file__)


class BootArgs(unittest.TestCase):
    def test_the_plain_line_is_the_keystore_word_alone(self) -> None:
        self.assertEqual('-apfs_shared_datavolume', b.command_line(False))
        self.assertEqual('-apfs_shared_datavolume', b.command_line(False, release=True))

    def test_the_stop_word_is_unchanged_by_the_new_flag(self) -> None:
        self.assertEqual('-apfs_shared_datavolume switch_stop_after_vm=15', b.command_line(False, False, True))
        self.assertEqual('-apfs_shared_datavolume switch_stop_after_vm=9', b.command_line(False, False, 9))

    def test_no_sd_uhs_is_a_nonzero_value_because_the_driver_tests_the_value(self) -> None:
        self.assertEqual('-apfs_shared_datavolume switch-no-sd-uhs=1', b.command_line(False, no_sd_uhs=True))
        self.assertEqual('-apfs_shared_datavolume switch-no-sd-uhs=1', b.command_line(False, True, False, True))

    def test_both_words_come_in_a_fixed_order(self) -> None:
        self.assertEqual(
            '-apfs_shared_datavolume switch-no-sd-uhs=1 switch_stop_after_vm=15', b.command_line(False, False, True, True)
        )

    def test_the_status_file_word_is_off_unless_asked_for_and_never_in_a_release_line(self) -> None:
        self.assertNotIn('switch-status-file', b.command_line(False))
        self.assertNotIn('switch-status-file', b.command_line(False, False, False, True))
        self.assertEqual('-apfs_shared_datavolume switch-status-file=1', b.command_line(False, status_file=True))
        self.assertEqual(
            '-apfs_shared_datavolume switch-no-sd-uhs=1 switch-status-file=1',
            b.command_line(False, False, False, True, True),
        )
        with self.assertRaises(ValueError):
            b.command_line(False, release=True, status_file=True)

    def test_the_status_file_flag_is_exact_and_alone_it_changes_nothing_else(self) -> None:
        self.assertEqual((False, False, False, False, True), b.parse_flags(['--status-file']))
        self.assertEqual((False, False, False, False, False), b.parse_flags([]))
        with self.assertRaises(SystemExit):
            b.parse_flags(['--status-file=1'])
        with self.assertRaises(SystemExit):
            b.parse_flags(['--status-file', '--status-file'])
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / 'args.txt'
            done = subprocess.run([sys.executable, str(TOOL), str(out), '--status-file'], capture_output=True, check=False)
            self.assertEqual(0, done.returncode)
            self.assertEqual('-apfs_shared_datavolume switch-status-file=1\n', out.read_text())
            refused = subprocess.run([sys.executable, str(TOOL), str(out), '--release', '--status-file'], capture_output=True, check=False)
            self.assertNotEqual(0, refused.returncode)

    def test_the_command_line_accepts_the_flag_and_refuses_unknown_ones(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / 'args.txt'
            done = subprocess.run([sys.executable, str(TOOL), str(out), '--no-sd-uhs'], capture_output=True, check=False)
            self.assertEqual(0, done.returncode)
            self.assertEqual('-apfs_shared_datavolume switch-no-sd-uhs=1\n', out.read_text())
            self.assertNotEqual(0, subprocess.run([sys.executable, str(TOOL), str(out), '--no-sd-uhs=0'], capture_output=True, check=False).returncode)
            self.assertNotEqual(0, subprocess.run([sys.executable, str(TOOL), str(out), '--bogus'], capture_output=True, check=False).returncode)

    def test_the_line_fits_the_kernel_buffer(self) -> None:
        self.assertLessEqual(len(b.command_line(False, False, 60, True, True)), 1023)


if __name__ == '__main__':
    unittest.main()
