"""C1's image (T4-A1's sources with the PMC reset bit, built from a patched copy of boot/): it links, passes T4-A1's inspection and audit, and carries its own word and no other.

Not approved to run. The fourteen recorded images are not touched: diag_t4a2 is built only on request (diag_images.DERIVED).
"""

import argparse
import re
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

import diag_images
from diag_mmio_audit import audit

ROOT = Path('.')
RECORD = (ROOT / 'boot/diag/erista-t4a2-image-hash.txt').read_text()
AUDIT = (ROOT / 'boot/diag/erista-t4a2-mmio-audit.txt').read_text()
TOOLS = ('clang', 'ld.lld', 'llvm-objcopy', 'llvm-objdump')


def aligned_words(flat: bytes) -> set[int]:
    return {struct.unpack_from('<I', flat, off)[0] for off in range(0, len(flat) - 3, 4)}


@unittest.skipUnless(all(shutil.which(t) for t in TOOLS), 'the host LLVM tools are not on PATH')
class DiagT4a2Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory()
        cls.dir = Path(cls.scratch.name)
        tools = argparse.Namespace(clang='clang', ld_lld='ld.lld', objcopy='llvm-objcopy', objdump='llvm-objdump')
        cls.t4a1 = diag_images.build('diag_t4a1', tools, cls.dir)
        cls.t4a2 = diag_images.build('diag_t4a2', tools, cls.dir)
        cls.flat1 = (cls.dir / 'diag_t4a1.bin').read_bytes()
        cls.flat2 = (cls.dir / 'diag_t4a2.bin').read_bytes()

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def test_both_images_pass_the_t4a1_inspection(self):
        self.assertEqual(self.t4a1[1], [])
        self.assertEqual(self.t4a2[1], [])

    def test_the_images_differ_and_each_holds_only_its_own_config_word(self):
        self.assertNotEqual(self.t4a1[0], self.t4a2[0])
        words1, words2 = aligned_words(self.flat1), aligned_words(self.flat2)
        self.assertIn(0x00000785, words1)
        self.assertNotIn(0x00008785, words1)
        self.assertIn(0x00008785, words2)
        self.assertNotIn(0x00000785, words2)

    def test_the_c1_screen_texts_are_in_the_c1_image_only(self):
        self.assertIn(b'T4A2 START.', self.flat2)
        self.assertNotIn(b'T4A1 START.', self.flat2)
        self.assertIn(b'T4A1 START.', self.flat1)
        self.assertNotIn(b'T4A2 START.', self.flat1)

    def test_the_t4a1_image_is_what_it_was_before_the_patch_existed(self):
        recorded = next(
            line.split()[1] for line in (ROOT / 'boot/diag/erista-diag-image-hashes.txt').read_text().splitlines()
            if line.startswith('diag_t4a1 ')
        )  # fmt: skip
        if 'clang version 18.1.3' not in subprocess.run(['clang', '--version'], capture_output=True, text=True).stdout:
            self.skipTest('the recorded Linux hash is comparable only from the same clang')
        self.assertEqual(self.t4a1[0], recorded)

    def test_the_recorded_c1_hash_is_comparable_only_from_the_same_clang(self):
        if 'clang version 18.1.3' not in subprocess.run(['clang', '--version'], capture_output=True, text=True).stdout:
            self.skipTest('the recorded Linux hash is comparable only from the same clang')
        self.assertIn(self.t4a2[0], RECORD)

    def test_the_audit_of_the_c1_image_is_the_t4a1_audit(self):
        dis = subprocess.run(
            ['llvm-objdump', '-d', '--no-show-raw-insn', str(self.dir / 'diag_t4a2.elf')], capture_output=True, text=True, check=True
        ).stdout  # fmt: skip
        report, problems = audit(dis, self.flat2, t4a1=True)
        self.assertEqual(problems, [])
        body = '\n'.join(report)
        self.assertIn('6. Flat image: register address words match the T4-A1 list', body)
        mask = lambda text: re.sub(r'\b[0-9a-f]{8}\b', 'X', text.split('AUDIT PASSED')[0].strip())
        self.assertEqual(mask(body), mask(AUDIT))
        self.assertEqual(mask(AUDIT), mask((ROOT / 'boot/diag/erista-t4a1-mmio-audit.txt').read_text()))
        self.assertIn('AUDIT PASSED (T4-A1)', AUDIT)

if __name__ == '__main__':
    unittest.main()
