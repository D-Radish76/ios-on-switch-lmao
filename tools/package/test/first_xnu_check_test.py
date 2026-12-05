"""first_xnu_check on synthetic kernels and loader images, and the wiring that makes the package demand both."""

import re
import struct
import tempfile
import unittest
from pathlib import Path

import first_xnu_check as check

ROOT = Path('.')
DEFS = (ROOT / 'boot/defs.bzl').read_text()
BUILD = (ROOT / 'boot/BUILD.bazel').read_text()
PADDING = struct.pack('<I', 0xD503201F) * 8
PLAIN = struct.pack('<2I', 0xD280003C, 0xF900021C) + struct.pack('<I', 0xB4000000)


def uimage(size):
    header = struct.pack('>I8xI', check.UIMAGE_MAGIC, size).ljust(check.UIMAGE_HEADER, b'\0')
    return header + b'\0' * size


class FirstXnuCheckTest(unittest.TestCase):
    def kernel_check(self, body):
        with tempfile.TemporaryDirectory() as scratch:
            path = Path(scratch) / 'kernel'
            path.write_bytes(body)
            return check.main(['kernel', str(path)])

    def test_trace_kernel_passes(self):
        self.assertEqual(self.kernel_check(PADDING + check.TRACE_SEQUENCE + PADDING), 0)

    def test_plain_kernel_is_refused(self):
        self.assertEqual(self.kernel_check(PADDING + PLAIN + PADDING), 1)

    def test_kernel_without_the_early_path_is_refused(self):
        self.assertEqual(self.kernel_check(PADDING), 1)

    def test_stamp_is_written_only_on_success(self):
        with tempfile.TemporaryDirectory() as scratch:
            kernel, stamp = Path(scratch) / 'kernel', Path(scratch) / 'stamp'
            kernel.write_bytes(PLAIN)
            self.assertEqual(check.main(['kernel', str(kernel), '--stamp', str(stamp)]), 1)
            self.assertFalse(stamp.exists())
            kernel.write_bytes(check.TRACE_SEQUENCE)
            self.assertEqual(check.main(['kernel', str(kernel), '--stamp', str(stamp)]), 0)
            self.assertTrue(stamp.exists())

    def test_margin(self):
        margin = check.loader_margin(uimage(0x1E000))
        self.assertEqual(margin['to_stamps_slot'], 0xF00)
        self.assertEqual(margin['to_sd_reference'], 0x1000)
        self.assertLess(check.loader_margin(uimage(0x1EF80))['to_stamps_slot'], 0)

    def test_margin_refuses_a_truncated_image(self):
        with self.assertRaises(ValueError):
            check.loader_margin(uimage(0x1000)[:-1])

    def test_package_rule_runs_the_check(self):
        self.assertIn('require_early_trace', DEFS)
        self.assertIn('first_xnu_check', DEFS)
        for name in ('erista_first_xnu', 'erista_first_xnu_seeded', 'erista_ios17_boot'):
            block = re.search(rf'^boot_entry\(\n    name = "{name}",.*?^\)', BUILD, re.MULTILINE | re.DOTALL)
            self.assertIsNotNone(block, name)
            self.assertIn('require_early_trace = True', block.group(0), name)
        self.assertEqual(BUILD.count('require_early_trace = True'), 3)


class LoaderSlotTest(unittest.TestCase):
    def package(self, loader, at=None):
        at = check.LOADER_SLOT[0] - check.BL33_BASE if at is None else at
        bl33 = bytearray(b'\xaa' * (at + check.LOADER_SLOT[1] + 16))
        bl33[at : at + len(loader)] = loader
        return bytes(bl33)

    def test_the_slot_holding_the_loader_passes(self):
        loader = uimage(4096)
        self.assertIsNone(check.loader_slot(self.package(loader), loader))

    def test_another_loader_or_a_shifted_one_is_named(self):
        loader = uimage(4096)
        self.assertIn('does not hold', check.loader_slot(self.package(uimage(4097)), loader))
        self.assertIn('does not hold', check.loader_slot(self.package(loader, at=0x80004), loader))

    def test_a_loader_larger_than_the_slot_is_refused(self):
        self.assertIn('the slot', check.loader_slot(b'', b'\0' * (check.LOADER_SLOT[1] + 1)))

    def test_the_mode_exits_nonzero_on_a_mismatch(self):
        with tempfile.TemporaryDirectory() as scratch:
            loader, bl33 = Path(scratch) / 'loader', Path(scratch) / 'bl33'
            loader.write_bytes(uimage(4096))
            bl33.write_bytes(self.package(uimage(4096)))
            self.assertEqual(check.main(['slot', str(bl33), '--loader', str(loader)]), 0)
            bl33.write_bytes(self.package(uimage(8192)))
            self.assertEqual(check.main(['slot', str(bl33), '--loader', str(loader)]), 1)


class MacScriptTest(unittest.TestCase):
    def test_the_script_finds_the_loader_by_its_output_group_not_by_bazel_bin(self):
        text = (ROOT / 'tools/package/xnu_mac_all.sh').read_text()
        self.assertNotIn('bazel-bin/boot/erista_first_xnu_work', text)
        self.assertIn('--output_groups=+loader', text)
        self.assertIn('--output_groups=loader', text)
        self.assertIn('first_xnu_check.py slot', text)
        self.assertIn('first_xnu_check.py margin "$loader"', text)

    def test_a_failed_build_or_cquery_is_a_failure_and_skips_the_margin_and_slot_checks(self):
        text = (ROOT / 'tools/package/xnu_mac_all.sh').read_text()
        build = text.index('if ! bazel build')
        self.assertLess(build, text.index('else', build))
        self.assertLess(text.index('else', build), text.index('first_xnu_check.py margin'))
        self.assertIn('fail "erista_first_xnu build (full log', text)
        self.assertIn('fail "cquery of the loader output group', text)
        self.assertIn('fail "cquery of the package', text)
        self.assertIn('tail -n 60 "$log"', text)


if __name__ == '__main__':
    unittest.main()
