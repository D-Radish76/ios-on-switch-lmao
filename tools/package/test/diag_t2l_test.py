"""T2-L's image (T2 plus the temperature loop): it links, passes T2's inspection and audit, and writes no fan register.

Not approved to run. The fourteen recorded images are not touched: diag_t2l is built only on request (diag_images.DERIVED).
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
RECORD = (ROOT / 'boot/diag/erista-t2l-image-hash.txt').read_text()
AUDIT = (ROOT / 'boot/diag/erista-t2l-mmio-audit.txt').read_text()
TOOLS = ('clang', 'ld.lld', 'llvm-objcopy', 'llvm-objdump')
FAN_AND_RAIL_ADDRESSES = (0x7000A010, 0x7000320C, 0x6000D020, 0x7000A000, 0x6000D000)


def aligned_words(flat: bytes) -> set[int]:
    return {struct.unpack_from('<I', flat, off)[0] for off in range(0, len(flat) - 3, 4)}


def same_clang() -> bool:
    return 'clang version 18.1.3' in subprocess.run(['clang', '--version'], capture_output=True, text=True).stdout


@unittest.skipUnless(all(shutil.which(t) for t in TOOLS), 'the host LLVM tools are not on PATH')
class DiagT2lTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory()
        cls.dir = Path(cls.scratch.name)
        tools = argparse.Namespace(clang='clang', ld_lld='ld.lld', objcopy='llvm-objcopy', objdump='llvm-objdump')
        cls.t2 = diag_images.build('diag_t2', tools, cls.dir)
        cls.t2l = diag_images.build('diag_t2l', tools, cls.dir)
        cls.flat = (cls.dir / 'diag_t2l.bin').read_bytes()

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def test_both_images_pass_the_t2_inspection(self):
        self.assertEqual(self.t2[1], [])
        self.assertEqual(self.t2l[1], [])

    def test_the_t2_image_is_what_it_was_before_t2l_existed(self):
        recorded = next(
            line.split()[1] for line in (ROOT / 'boot/diag/erista-diag-image-hashes.txt').read_text().splitlines()
            if line.startswith('diag_t2 ')
        )  # fmt: skip
        if not same_clang():
            self.skipTest('the recorded Linux hash is comparable only from the same clang')
        self.assertEqual(self.t2[0], recorded)

    def test_the_recorded_t2l_hash_is_comparable_only_from_the_same_clang(self):
        if not same_clang():
            self.skipTest('the recorded Linux hash is comparable only from the same clang')
        self.assertIn(self.t2l[0], RECORD)

    def test_the_screen_texts_are_in_the_t2l_image_only(self):
        t2 = (self.dir / 'diag_t2.bin').read_bytes()
        self.assertIn(b'LOAD DIAG T2L.', self.flat)
        self.assertNotIn(b'LOAD DIAG T2L.', t2)
        self.assertIn(b'LOAD DIAG T2. I2C1', t2)
        self.assertNotIn(b'LOAD DIAG T2. I2C1', self.flat)

    def test_no_fan_or_rail_address_is_in_the_image(self):
        words = aligned_words(self.flat)
        for address in FAN_AND_RAIL_ADDRESSES:
            self.assertNotIn(address, words, hex(address))

    def test_the_audit_is_the_t2_audit_with_only_pointer_accesses_added(self):
        dis = subprocess.run(
            ['llvm-objdump', '-d', '--no-show-raw-insn', str(self.dir / 'diag_t2l.elf')], capture_output=True, text=True, check=True
        ).stdout  # fmt: skip
        report, problems = audit(dis, self.flat, t2=True)
        self.assertEqual(problems, [])
        body = '\n'.join(report)
        self.assertIn('6. Flat image: register address words match the T2 list', body)
        self.assertIn('AUDIT PASSED (T2)', AUDIT)
        self.assertIn('the image holds exactly the 13 listed CAR and I2C1 addresses', AUDIT)
        def device_accesses(text):
            part = text.split('\n3. ')[0]
            return re.sub(r'(\w+) [0-9a-f]{8}:', r'\1 X:', part)

        self.assertEqual(device_accesses(body), device_accesses(AUDIT))
        self.assertEqual(device_accesses(body), device_accesses((ROOT / 'boot/diag/erista-t2-mmio-audit.txt').read_text().split('\n', 3)[3]))

    def test_the_build_refuses_to_run_without_the_owners_limits(self):
        for missing in diag_images.t2l_arguments()[2:]:
            arguments = [a for a in diag_images.t2l_arguments() if a != missing]
            result = subprocess.run(
                ['clang', *diag_images.COPTS, *arguments, '-Iboot/diag/loader', '-Iboot/handoff', '-Ikits/SwitchBoard', '-c',
                 'boot/diag/loader/t2_access.c', '-o', str(self.dir / 'refused.o')],
                capture_output=True, text=True,
            )  # fmt: skip
            self.assertNotEqual(result.returncode, 0, missing)
            self.assertIn('there is no default', result.stderr)


if __name__ == '__main__':
    unittest.main()
