"""C1's Bazel target and package: the target is T4-A1's with four labels changed, the generated sources are T4-A1's with three files patched, and
the package the same tools build from them is T4-A1's package with its own entry and loader.

Linux part: the loader objects come from diag_images (host clang), not from Bazel, so bl33.bin and loader.uboot.bin here are not the Mac's.
Not approved to run.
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
import t4a2_patch

ROOT = Path('.')
LOADER = ROOT / 'boot/diag/loader'
BUILD = (ROOT / 'boot/BUILD.bazel').read_text()
TOOLS = ('clang', 'ld.lld', 'llvm-objcopy', 'llvm-objdump')
PACKAGE_TOOL = ROOT / 'tools/package'


def block(name: str) -> str:
    text = BUILD[BUILD.index(f'name = "{name}"') :]
    return text[: text.index('\n)\n')]


def labels(text: str, key: str) -> list[str]:
    part = text[text.index(f'{key} = [') :]
    return re.findall(r'"([^"]+)"', part[: part.index(']')])


def t4a1_files() -> set[str]:
    names = set()
    for path in LOADER.iterdir():
        if path.suffix not in ('.c', '.h'):
            continue
        text = path.read_text()
        if re.match(r't4a1(_|\.)', path.name) or re.search(r'#include "t4a1(_report)?\.h"', text):
            names.add(path.name)
    return names


class StaticChecks(unittest.TestCase):
    def test_the_generated_files_are_every_file_that_sees_t4a1_s_header(self):
        genrule = block('diag_t4a2_sources')
        sources = [label.split('/')[-1] for label in labels(genrule, 'srcs')]
        outs = [label.split('/')[-1] for label in labels(genrule, 'outs')]
        self.assertEqual(sources, outs)
        self.assertEqual(set(sources), t4a1_files())
        self.assertEqual(len(sources), len(set(sources)))

    def test_the_target_is_t4a1_s_with_the_source_labels_and_the_names_changed(self):
        c1 = block('diag_t4a2')
        c1 = c1.replace('name = "diag_t4a2"', 'name = "diag_t4a1"').replace('":diag_t4a2_src/', '":diag/loader/')
        for new, old in (('ios-diag-t4a2', 'ios-diag-t4a1'), ('iDiagA2', 'iDiagA1'), ('iOS Diag T4A2', 'iOS Diag T4A1')):
            self.assertEqual(c1.count(new), 1, new)
            c1 = c1.replace(new, old)
        self.assertEqual(c1, block('diag_t4a1'))
        self.assertEqual(len(re.findall(r'ident = "(\w+)"', BUILD)), len(set(re.findall(r'ident = "(\w+)"', BUILD))))

    def test_no_file_that_sees_t4a1_s_header_is_taken_from_the_original_directory(self):
        c1 = block('diag_t4a2')
        for key in ('srcs', 'hdrs'):
            listed = {label for label in labels(c1, key) if label.split('/')[-1] in t4a1_files()}
            self.assertTrue(all(label.startswith(':diag_t4a2_src/') for label in listed), (key, listed))
        generated = {label.split('/')[-1] for label in labels(c1, 'srcs') + labels(c1, 'hdrs') if label.startswith(':diag_t4a2_src/')}
        self.assertEqual(generated, t4a1_files())

    def copy(self, names, source=LOADER):
        out = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, out)
        argv = ['--out', str(out), '--copy', *[str(source / n) for n in names]]
        return out, argv

    def test_the_copy_step_patches_three_files_and_copies_the_rest_byte_for_byte(self):
        names = sorted(t4a1_files())
        out, argv = self.copy(names)
        self.assertEqual(t4a2_patch.main(argv), 0)
        for name in names:
            original = (LOADER / name).read_bytes()
            if name in t4a2_patch.PATCHES:
                self.assertEqual((out / name).read_text(), t4a2_patch.patched(name, original.decode()), name)
                self.assertNotEqual((out / name).read_bytes(), original, name)
            else:
                self.assertEqual((out / name).read_bytes(), original, name)

    def test_the_copy_step_matches_the_tree_diag_images_builds(self):
        names = sorted(t4a1_files())
        out, argv = self.copy(names)
        t4a2_patch.main(argv)
        with tempfile.TemporaryDirectory() as scratch:
            root = diag_images.patched_boot(Path(scratch), 'diag_t4a2')
            for name in names:
                self.assertEqual((out / name).read_bytes(), (root / 'diag/loader' / name).read_bytes(), name)

    def test_a_missing_patch_target_or_a_drifted_source_stops_the_copy(self):
        names = [n for n in sorted(t4a1_files()) if n != 't4a1_regs.c']
        _, argv = self.copy(names)
        with self.assertRaises(SystemExit) as raised:
            t4a2_patch.main(argv)
        self.assertIn('t4a1_regs.c', str(raised.exception))
        drift = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, drift)
        for name in t4a1_files():
            text = (LOADER / name).read_text()
            if name == 't4a1.h':
                text = text.replace('0x00000785u', '0x00000786u')
            (drift / name).write_text(text)
        out, argv = self.copy(sorted(t4a1_files()), source=drift)
        with self.assertRaises(SystemExit):
            t4a2_patch.main(argv)


@unittest.skipUnless(all(shutil.which(t) for t in TOOLS), 'the host LLVM tools are not on PATH')
class PackageFromHostObjects(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory()
        cls.dir = Path(cls.scratch.name)
        tools = argparse.Namespace(clang='clang', ld_lld='ld.lld', objcopy='llvm-objcopy', objdump='llvm-objdump')
        for name in ('diag_t4a1', 'diag_t4a2'):
            diag_images.build(name, tools, cls.dir)
            out = cls.dir / name
            out.mkdir()
            objects = sorted(cls.dir.glob(f'{name}-*.o'), key=lambda p: int(p.stem.rsplit('-', 1)[1]))
            subprocess.run(
                [sys.executable, str(PACKAGE_TOOL / 'diag_loader.py'), 'link', '--ld-lld', 'ld.lld', '--objcopy', 'llvm-objcopy',
                 '--objdump', 'llvm-objdump', '--linker-script', str(LOADER / 'link.ld'), '--map', str(out / 'loader.map'),
                 '--disassembly', str(out / 'loader.dis'), '--report', str(out / 'inspection.txt'), '--elf', str(out / 'loader.elf'),
                 '--out', str(out / 'loader.uboot.bin'), '--t4a1', *map(str, objects)],
                check=True, capture_output=True, text=True,
            )  # fmt: skip
            entry, title, ident = ('ios-diag-t4a2', 'iOS Diag T4A2', 'iDiagA2') if name.endswith('a2') else ('ios-diag-t4a1', 'iOS Diag T4A1', 'iDiagA1')
            cls.build_package(name, entry, title, ident)

    @classmethod
    def build_package(cls, name, entry, title, ident):
        out = cls.dir / name
        subprocess.run(
            [sys.executable, str(PACKAGE_TOOL / 'diag_loader.py'), 'build', '--template', str(LOADER / 'u-boot-script.txt'),
             '--boards', 'kits/SwitchBoard/SwitchBoard.h', '--board', 'erista', '--loader', str(out / 'loader.uboot.bin'),
             '--dtb', 'bazel/pinned/firmware/erista-sku0.dtb', '--bl31', 'bazel/pinned/firmware/bl31.bin',
             '--bl33', 'bazel/pinned/firmware/bl33.bin', '--dwell', '15', '--entry', entry, '--title', title, '--ident', ident,
             '--out', str(out / 'package')],
            check=True, capture_output=True, text=True,
        )  # fmt: skip

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def files(self, name):
        package = self.dir / name / 'package'
        return {str(p.relative_to(package)): p.read_bytes() for p in sorted(package.rglob('*')) if p.is_file()}

    def test_the_package_has_the_four_files_under_its_own_names(self):
        self.assertEqual(
            sorted(self.files('diag_t4a2')),
            ['bootloader/ini/ios-diag-t4a2.ini', 'switchroot/ios-diag-t4a2/bl31.bin', 'switchroot/ios-diag-t4a2/bl33.bin', 'switchroot/ios-diag-t4a2/script.txt'],
        )  # fmt: skip
        ini = self.files('diag_t4a2')['bootloader/ini/ios-diag-t4a2.ini'].decode()
        self.assertIn('[iOS Diag T4A2]', ini)
        self.assertIn('boot_prefixes=/switchroot/ios-diag-t4a2/', ini)
        self.assertIn('id=iDiagA2', ini)

    def test_only_the_ini_and_the_loader_differ_from_t4a1_s_package(self):
        one, two = self.files('diag_t4a1'), self.files('diag_t4a2')
        rename = lambda files: {k.replace('t4a1', 't4a2'): v for k, v in files.items()}
        one = rename(one)
        self.assertEqual(one['switchroot/ios-diag-t4a2/bl31.bin'], two['switchroot/ios-diag-t4a2/bl31.bin'])
        self.assertEqual(one['switchroot/ios-diag-t4a2/script.txt'], two['switchroot/ios-diag-t4a2/script.txt'])
        self.assertNotEqual(one['switchroot/ios-diag-t4a2/bl33.bin'], two['switchroot/ios-diag-t4a2/bl33.bin'])
        self.assertEqual(len(one['switchroot/ios-diag-t4a2/bl33.bin']), len(two['switchroot/ios-diag-t4a2/bl33.bin']))

    def test_the_compiler_independent_files_are_the_recorded_ones_and_t4a1_s_are_the_verified_ones(self):
        import hashlib

        def sums(path):
            return {
                line.split()[1]: line.split()[0]
                for line in (ROOT / path).read_text().splitlines()
                if line.strip() and not line.startswith('#')
            }

        recorded = sums('boot/diag/erista-t4a2-package-hashes.txt')
        verified = sums('boot/diag/erista-t4a1-package-hashes.txt')
        for name, files in (('diag_t4a2', recorded),):
            for path, digest in files.items():
                self.assertEqual(hashlib.sha256(self.files(name)[path]).hexdigest(), digest, path)
        for path, digest in verified.items():
            if path.endswith(('.ini', 'bl31.bin', 'script.txt')):
                self.assertEqual(hashlib.sha256(self.files('diag_t4a1')[path]).hexdigest(), digest, path)

    def test_the_package_check_says_identical_for_the_c1_package(self):
        done = subprocess.run(
            [sys.executable, str(PACKAGE_TOOL / 'diag_package_check.py'), '--package', str(self.dir / 'diag_t4a2/package'),
             '--loader', str(self.dir / 'diag_t4a2/loader.uboot.bin'), '--entry', 'ios-diag-t4a2', '--title', 'iOS Diag T4A2',
             '--ident', 'iDiagA2'],
            capture_output=True, text=True,
        )  # fmt: skip
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn('IDENTICAL', done.stdout)

    def test_the_object_audit_of_the_packaged_loader_passes_as_t4a1_s_does(self):
        def audit(name):
            done = subprocess.run(
                [sys.executable, str(PACKAGE_TOOL / 'diag_mmio_audit.py'), '--disassembly', str(self.dir / name / 'loader.dis'),
                 '--uboot-image', str(self.dir / name / 'loader.uboot.bin'), '--t4a1'],
                capture_output=True, text=True,
            )  # fmt: skip
            self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
            return re.sub(r'\b[0-9a-f]{8}\b', 'X', done.stdout)

        self.assertEqual(audit('diag_t4a2'), audit('diag_t4a1'))
        self.assertIn('6. Flat image: register address words match the T4-A1 list', audit('diag_t4a2'))


if __name__ == '__main__':
    unittest.main()
