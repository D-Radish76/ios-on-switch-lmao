"""C2's package: the Bazel target is T4-A1's with the C2 define and four labels changed, and the tools that build and check a package accept the image.

Linux objects from diag_images stand in for Bazel's, so bl33.bin and loader.uboot.bin here are not the Mac's. Not approved to run.
"""

import argparse
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import diag_images

ROOT = Path('.')
LOADER = ROOT / 'boot/diag/loader'
TOOLS = ('clang', 'ld.lld', 'llvm-objcopy', 'llvm-objdump')
PACKAGE_TOOL = ROOT / 'tools/package'
BUILD = (ROOT / 'boot/BUILD.bazel').read_text()


def block(name: str) -> str:
    text = BUILD[BUILD.index(f'name = "{name}"') :]
    return text[: text.index('\n)\n')]


class Target(unittest.TestCase):
    def test_the_target_is_t4a1_s_with_the_c2_define_and_four_labels_changed(self):
        c2 = block('diag_t4a3')
        c2 = c2.replace('name = "diag_t4a3"', 'name = "diag_t4a1"').replace(
            'defines = [\n        "-DSWITCH_DIAG_T4A1=1",\n        "-DSWITCH_DIAG_T4A3=1",\n    ]', 'defines = ["-DSWITCH_DIAG_T4A1=1"]'
        ).replace('    t4a3 = True,\n', '')
        for new, old in (('ios-diag-t4a3', 'ios-diag-t4a1'), ('iDiagA3', 'iDiagA1'), ('iOS Diag T4A3', 'iOS Diag T4A1')):
            self.assertIn(new, c2)
            c2 = c2.replace(new, old)
        self.assertEqual(c2, block('diag_t4a1'))

    def test_the_idents_are_unique(self):
        idents = re.findall(r'ident = "(\w+)"', BUILD)
        self.assertEqual(len(idents), len(set(idents)))

    def test_the_host_image_and_the_target_define_the_same_two_macros(self):
        self.assertEqual(diag_images.DERIVED['diag_t4a3'][1], ('-DSWITCH_DIAG_T4A1=1', '-DSWITCH_DIAG_T4A3=1'))


@unittest.skipUnless(all(shutil.which(t) for t in TOOLS), 'the host LLVM tools are not on PATH')
class Package(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory()
        cls.dir = Path(cls.scratch.name)
        tools = argparse.Namespace(clang='clang', ld_lld='ld.lld', objcopy='llvm-objcopy', objdump='llvm-objdump')
        diag_images.build('diag_t4a3', tools, cls.dir)
        cls.out = cls.dir / 'pkg'
        cls.out.mkdir()
        objects = sorted(cls.dir.glob('diag_t4a3-*.o'), key=lambda p: int(p.stem.rsplit('-', 1)[1]))
        run = lambda *args: subprocess.run([sys.executable, str(PACKAGE_TOOL / 'diag_loader.py'), *args], check=True, capture_output=True, text=True)
        run('link', '--ld-lld', 'ld.lld', '--objcopy', 'llvm-objcopy', '--objdump', 'llvm-objdump', '--linker-script', str(LOADER / 'link.ld'),
            '--map', str(cls.out / 'loader.map'), '--disassembly', str(cls.out / 'loader.dis'), '--report', str(cls.out / 'inspection.txt'),
            '--elf', str(cls.out / 'loader.elf'), '--out', str(cls.out / 'loader.uboot.bin'), '--t4a1', '--t4a3', *map(str, objects))  # fmt: skip
        run('build', '--template', str(LOADER / 'u-boot-script.txt'), '--boards', 'kits/SwitchBoard/SwitchBoard.h', '--board', 'erista',
            '--loader', str(cls.out / 'loader.uboot.bin'), '--dtb', 'bazel/pinned/firmware/erista-sku0.dtb', '--bl31', 'bazel/pinned/firmware/bl31.bin',
            '--bl33', 'bazel/pinned/firmware/bl33.bin', '--dwell', '15', '--entry', 'ios-diag-t4a3', '--title', 'iOS Diag T4A3',
            '--ident', 'iDiagA3', '--out', str(cls.out / 'package'))  # fmt: skip

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def test_the_package_has_the_four_files_under_its_own_names(self):
        names = sorted(str(p.relative_to(self.out / 'package')) for p in (self.out / 'package').rglob('*') if p.is_file())
        self.assertEqual(names, ['bootloader/ini/ios-diag-t4a3.ini', 'switchroot/ios-diag-t4a3/bl31.bin', 'switchroot/ios-diag-t4a3/bl33.bin', 'switchroot/ios-diag-t4a3/script.txt'])  # fmt: skip
        self.assertIn('[iOS Diag T4A3]', (self.out / 'package/bootloader/ini/ios-diag-t4a3.ini').read_text())

    def test_the_package_check_says_identical(self):
        done = subprocess.run(
            [sys.executable, str(PACKAGE_TOOL / 'diag_package_check.py'), '--package', str(self.out / 'package'), '--loader', str(self.out / 'loader.uboot.bin'),
             '--entry', 'ios-diag-t4a3', '--title', 'iOS Diag T4A3', '--ident', 'iDiagA3'],
            capture_output=True, text=True,
        )  # fmt: skip
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn('IDENTICAL', done.stdout)

    def test_the_object_audit_of_the_packaged_loader_passes_as_t4a1_s_does(self):
        done = subprocess.run(
            [sys.executable, str(PACKAGE_TOOL / 'diag_mmio_audit.py'), '--disassembly', str(self.out / 'loader.dis'), '--uboot-image',
             str(self.out / 'loader.uboot.bin'), '--t4a1', '--t4a3'],
            capture_output=True, text=True,
        )  # fmt: skip
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn('AUDIT PASSED (T4-A1)', done.stdout)


if __name__ == '__main__':
    unittest.main()
