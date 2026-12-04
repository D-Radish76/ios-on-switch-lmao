"""T3-W's package: the Bazel target is T3's with the T3-W define, two more sources, one more header and four labels changed, and the tools that build and check a package accept the image.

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
from diag_loader_inspect import inspect_image

ROOT = Path('.')
LOADER = ROOT / 'boot/diag/loader'
TOOLS = ('clang', 'ld.lld', 'llvm-objcopy', 'llvm-objdump')
PACKAGE_TOOL = ROOT / 'tools/package'
BUILD = (ROOT / 'boot/BUILD.bazel').read_text()


def block(name: str) -> str:
    text = BUILD[BUILD.index(f'name = "{name}"') :]
    return text[: text.index('\n)\n')]


class Target(unittest.TestCase):
    def test_the_target_is_t3_s_with_the_t3w_define_two_sources_and_four_labels_changed(self):
        w = block('diag_t3w')
        w = w.replace('name = "diag_t3w"', 'name = "diag_t3"').replace(
            'defines = [\n        "-DSWITCH_DIAG_T3=1",\n        "-DSWITCH_DIAG_T3W=1",\n    ]', 'defines = ["-DSWITCH_DIAG_T3=1"]'
        ).replace('    t3w = True,\n', '')
        for gone in ('        ":diag/loader/t3w.c",\n', '        ":diag/loader/t3w_wdt.c",\n', '        ":diag/loader/t3w.h",\n'):
            self.assertIn(gone, w)
            w = w.replace(gone, '')
        for new, old in (('ios-diag-t3w', 'ios-diag-t3'), ('iDiagW3', 'iDiagT3F'), ('iOS Diag T3W', 'iOS Diag T3')):
            self.assertIn(new, w)
            w = w.replace(new, old)
        t3 = block('diag_t3')
        self.assertEqual(w, t3)

    def test_the_idents_are_unique(self):
        idents = re.findall(r'ident = "(\w+)"', BUILD)
        self.assertEqual(len(idents), len(set(idents)))

    def test_the_host_image_and_the_target_define_the_same_two_macros(self):
        self.assertEqual(diag_images.DERIVED['diag_t3w'][1], ('-DSWITCH_DIAG_T3=1', '-DSWITCH_DIAG_T3W=1'))


@unittest.skipUnless(all(shutil.which(t) for t in TOOLS), 'the host LLVM tools are not on PATH')
class Package(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory()
        cls.dir = Path(cls.scratch.name)
        tools = argparse.Namespace(clang='clang', ld_lld='ld.lld', objcopy='llvm-objcopy', objdump='llvm-objdump')
        diag_images.build('diag_t3w', tools, cls.dir)
        cls.out = cls.dir / 'pkg'
        cls.out.mkdir()
        objects = sorted(cls.dir.glob('diag_t3w-*.o'), key=lambda p: int(p.stem.rsplit('-', 1)[1]))
        run = lambda *args: subprocess.run([sys.executable, str(PACKAGE_TOOL / 'diag_loader.py'), *args], check=True, capture_output=True, text=True)
        run('link', '--ld-lld', 'ld.lld', '--objcopy', 'llvm-objcopy', '--objdump', 'llvm-objdump', '--linker-script', str(LOADER / 'link.ld'),
            '--map', str(cls.out / 'loader.map'), '--disassembly', str(cls.out / 'loader.dis'), '--report', str(cls.out / 'inspection.txt'),
            '--elf', str(cls.out / 'loader.elf'), '--out', str(cls.out / 'loader.uboot.bin'), '--t3', '--t3w', *map(str, objects))  # fmt: skip
        run('build', '--template', str(LOADER / 'u-boot-script.txt'), '--boards', 'kits/SwitchBoard/SwitchBoard.h', '--board', 'erista',
            '--loader', str(cls.out / 'loader.uboot.bin'), '--dtb', 'bazel/pinned/firmware/erista-sku0.dtb', '--bl31', 'bazel/pinned/firmware/bl31.bin',
            '--bl33', 'bazel/pinned/firmware/bl33.bin', '--dwell', '15', '--entry', 'ios-diag-t3w', '--title', 'iOS Diag T3W',
            '--ident', 'iDiagW3', '--out', str(cls.out / 'package'))  # fmt: skip

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def test_the_image_inspection_holds_the_six_timer_words_and_no_other_in_the_tke_page(self):
        flat = (self.dir / 'diag_t3w.bin').read_bytes()
        self.assertEqual(inspect_image(flat, t3=True, t3w=True), [])
        for old, new in ((0x60005060, 0x60005064), (0x6000510C, 0x60005110)):
            word = old.to_bytes(4, 'little')
            self.assertIn(word, flat)
            problems = inspect_image(flat.replace(word, new.to_bytes(4, 'little')), t3=True, t3w=True)
            self.assertTrue(any(f'{old:#x}' in p for p in problems) and any(f'{new:#x}' in p for p in problems), problems)

    def test_the_package_has_the_four_files_under_its_own_names(self):
        names = sorted(str(p.relative_to(self.out / 'package')) for p in (self.out / 'package').rglob('*') if p.is_file())
        self.assertEqual(names, ['bootloader/ini/ios-diag-t3w.ini', 'switchroot/ios-diag-t3w/bl31.bin', 'switchroot/ios-diag-t3w/bl33.bin', 'switchroot/ios-diag-t3w/script.txt'])  # fmt: skip
        self.assertIn('[iOS Diag T3W]', (self.out / 'package/bootloader/ini/ios-diag-t3w.ini').read_text())

    def test_the_package_check_says_identical(self):
        done = subprocess.run(
            [sys.executable, str(PACKAGE_TOOL / 'diag_package_check.py'), '--package', str(self.out / 'package'), '--loader', str(self.out / 'loader.uboot.bin'),
             '--entry', 'ios-diag-t3w', '--title', 'iOS Diag T3W', '--ident', 'iDiagW3'],
            capture_output=True, text=True,
        )  # fmt: skip
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn('IDENTICAL', done.stdout)

    def test_the_object_audit_of_the_packaged_loader_passes_with_the_six_timer_words(self):
        done = subprocess.run(
            [sys.executable, str(PACKAGE_TOOL / 'diag_mmio_audit.py'), '--disassembly', str(self.out / 'loader.dis'), '--uboot-image',
             str(self.out / 'loader.uboot.bin'), '--t3', '--t3w'],
            capture_output=True, text=True,
        )  # fmt: skip
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn('AUDIT PASSED (T3-W)', done.stdout)


if __name__ == '__main__':
    unittest.main()
