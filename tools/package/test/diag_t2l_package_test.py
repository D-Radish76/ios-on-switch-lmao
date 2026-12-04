"""T2-L's package: the Bazel target is T2's shape with the loop sources, and the tools that build and check a package accept the image.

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
    def test_the_target_is_t2s_with_the_loop_sources_and_the_parameters_file(self):
        t2l, t2 = block('diag_t2l'), block('diag_t2')
        for expected in ('entry = "ios-diag-t2l"', 'ident = "iDiagT2L"', 'title = "iOS Diag T2L"', 't2 = True', 'defines = T2L_DEFINES'):
            self.assertIn(expected, t2l)
        for source in ('diag/t2/t2_loop.c', 'diag/loader/t2l.c', 'diag/loader/t2l_report.c'):
            self.assertIn(f'":{source}"', t2l)
            self.assertNotIn(f'":{source}"', t2)
        self.assertEqual(len(re.findall(r'ident = "(\w+)"', BUILD)), len(set(re.findall(r'ident = "(\w+)"', BUILD))))

    def test_every_source_the_host_image_links_is_in_the_bazel_target(self):
        sources = diag_images.DERIVED['diag_t2l'][0]
        for source in sources:
            if source.startswith('diag/') or source.startswith('loader/'):
                self.assertIn(f'":{source}"', block('diag_t2l'), source)


@unittest.skipUnless(all(shutil.which(t) for t in TOOLS), 'the host LLVM tools are not on PATH')
class Package(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory()
        cls.dir = Path(cls.scratch.name)
        tools = argparse.Namespace(clang='clang', ld_lld='ld.lld', objcopy='llvm-objcopy', objdump='llvm-objdump')
        diag_images.build('diag_t2l', tools, cls.dir)
        cls.out = cls.dir / 'pkg'
        cls.out.mkdir()
        objects = sorted(cls.dir.glob('diag_t2l-*.o'), key=lambda p: int(p.stem.rsplit('-', 1)[1]))
        run = lambda *args: subprocess.run([sys.executable, str(PACKAGE_TOOL / 'diag_loader.py'), *args], check=True, capture_output=True, text=True)
        run('link', '--ld-lld', 'ld.lld', '--objcopy', 'llvm-objcopy', '--objdump', 'llvm-objdump', '--linker-script', str(LOADER / 'link.ld'),
            '--map', str(cls.out / 'loader.map'), '--disassembly', str(cls.out / 'loader.dis'), '--report', str(cls.out / 'inspection.txt'),
            '--elf', str(cls.out / 'loader.elf'), '--out', str(cls.out / 'loader.uboot.bin'), '--t2', *map(str, objects))  # fmt: skip
        run('build', '--template', str(LOADER / 'u-boot-script.txt'), '--boards', 'kits/SwitchBoard/SwitchBoard.h', '--board', 'erista',
            '--loader', str(cls.out / 'loader.uboot.bin'), '--dtb', 'bazel/pinned/firmware/erista-sku0.dtb', '--bl31', 'bazel/pinned/firmware/bl31.bin',
            '--bl33', 'bazel/pinned/firmware/bl33.bin', '--dwell', '15', '--entry', 'ios-diag-t2l', '--title', 'iOS Diag T2L',
            '--ident', 'iDiagT2L', '--out', str(cls.out / 'package'))  # fmt: skip

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def test_the_package_has_the_four_files_under_its_own_names(self):
        names = sorted(str(p.relative_to(self.out / 'package')) for p in (self.out / 'package').rglob('*') if p.is_file())
        self.assertEqual(names, ['bootloader/ini/ios-diag-t2l.ini', 'switchroot/ios-diag-t2l/bl31.bin', 'switchroot/ios-diag-t2l/bl33.bin', 'switchroot/ios-diag-t2l/script.txt'])  # fmt: skip
        self.assertIn('[iOS Diag T2L]', (self.out / 'package/bootloader/ini/ios-diag-t2l.ini').read_text())

    def test_the_package_check_says_identical(self):
        done = subprocess.run(
            [sys.executable, str(PACKAGE_TOOL / 'diag_package_check.py'), '--package', str(self.out / 'package'), '--loader', str(self.out / 'loader.uboot.bin'),
             '--entry', 'ios-diag-t2l', '--title', 'iOS Diag T2L', '--ident', 'iDiagT2L'],
            capture_output=True, text=True,
        )  # fmt: skip
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn('IDENTICAL', done.stdout)

    def test_the_object_audit_of_the_packaged_loader_passes_as_t2s_does(self):
        done = subprocess.run(
            [sys.executable, str(PACKAGE_TOOL / 'diag_mmio_audit.py'), '--disassembly', str(self.out / 'loader.dis'), '--uboot-image',
             str(self.out / 'loader.uboot.bin'), '--t2', '--t2-sources', str(LOADER)],
            capture_output=True, text=True,
        )  # fmt: skip
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn('AUDIT PASSED (T2)', done.stdout)
        self.assertIn('the 13 listed CAR and I2C1 addresses', done.stdout)


if __name__ == '__main__':
    unittest.main()
