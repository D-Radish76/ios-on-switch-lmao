"""diag_package_check.py: a package built from the pinned inputs and a loader passes, and each kind of difference fails."""

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path('.')
sys.path.insert(0, str(ROOT / 'tools/package'))
import diag_package_check as check


class DiagPackageCheckTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory()
        base = Path(cls.scratch.name)
        cls.loader = base / 'loader.uboot.bin'
        cls.loader.write_bytes(b'\x27\x05\x19\x56' + bytes(range(256)) * 20)
        cls.package = base / 'package'
        cls.args = ['--loader', str(cls.loader)]
        args = check.argparse.Namespace(
            template=ROOT / 'boot/diag/loader/u-boot-script.txt', boards=ROOT / 'kits/SwitchBoard/SwitchBoard.h',
            board='erista', loader=cls.loader, dtb=ROOT / 'bazel/pinned/firmware/erista-sku0.dtb',
            bl31=ROOT / 'bazel/pinned/firmware/bl31.bin', bl33=ROOT / 'bazel/pinned/firmware/bl33.bin', dwell=15,
            entry='ios-diag-t4a1', title='iOS Diag T4A1', ident='iDiagA1',
        )  # fmt: skip
        check.rebuild(args, cls.package)

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def run_check(self, package):
        return check.main(['--package', str(package), *self.args])

    def copy(self):
        target = Path(tempfile.mkdtemp(dir=self.scratch.name)) / 'package'
        shutil.copytree(self.package, target)
        return target

    def test_the_four_files_are_the_entrys(self):
        names = sorted(str(p.relative_to(self.package)) for p in self.package.rglob('*') if p.is_file())
        self.assertEqual(names, ['bootloader/ini/ios-diag-t4a1.ini', 'switchroot/ios-diag-t4a1/bl31.bin',
                                 'switchroot/ios-diag-t4a1/bl33.bin', 'switchroot/ios-diag-t4a1/script.txt'])  # fmt: skip

    def test_an_identical_package_passes(self):
        self.assertEqual(self.run_check(self.package), 0)

    def test_one_changed_byte_in_any_file_fails(self):
        for name in ('bootloader/ini/ios-diag-t4a1.ini', 'switchroot/ios-diag-t4a1/bl31.bin',
                     'switchroot/ios-diag-t4a1/bl33.bin', 'switchroot/ios-diag-t4a1/script.txt'):  # fmt: skip
            with self.subTest(name):
                package = self.copy()
                path = package / name
                data = bytearray(path.read_bytes())
                data[len(data) // 2] ^= 1
                path.write_bytes(bytes(data))
                self.assertEqual(self.run_check(package), 1)

    def test_a_missing_or_extra_file_fails(self):
        package = self.copy()
        (package / 'switchroot/ios-diag-t4a1/script.txt').unlink()
        self.assertEqual(self.run_check(package), 1)
        package = self.copy()
        (package / 'switchroot/extra.bin').write_bytes(b'x')
        self.assertEqual(self.run_check(package), 1)

    def test_another_loader_than_the_one_in_bl33_fails(self):
        other = Path(self.scratch.name) / 'other.uboot.bin'
        other.write_bytes(self.loader.read_bytes()[:-1] + b'\x00')
        self.assertEqual(check.main(['--package', str(self.package), '--loader', str(other)]), 1)

    def test_the_loader_slot_is_named(self):
        self.assertIsNone(check.loader_slot(self.package, 'ios-diag-t4a1', self.loader.read_bytes()))
        self.assertIsNotNone(check.loader_slot(self.package, 'ios-diag-t4a1', b'not the loader'))

    def test_a_package_for_another_entry_fails(self):
        done = subprocess.run([sys.executable, 'tools/package/diag_package_check.py', '--package', str(self.package),
                               *self.args, '--entry', 'ios-diag-t4a1r'], capture_output=True, text=True, check=False)  # fmt: skip
        self.assertNotEqual(done.returncode, 0)


if __name__ == '__main__':
    unittest.main()
