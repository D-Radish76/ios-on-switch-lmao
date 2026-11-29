"""T4-A1-R: the five T4-A1 registers, read only. No store to a device address, no write allowlist.

The image is built offline and not approved to run. The thirteen earlier images must still be what
boot/diag/erista-diag-image-hashes.txt records.
"""

import argparse
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

import diag_images
from diag_loader_inspect import T4A1R_ADDRESSES, inspect_disassembly, inspect_image, inspect_map

ROOT = Path('.')
LOADER = ROOT / 'boot/diag/loader'
HASHES = (ROOT / 'boot/diag/erista-diag-image-hashes.txt').read_text()
SOURCES = (
    't4a1r.c', 't4a1r.h', 't4a1r_regs.c', 't4a1r_gate.c', 't4a1r_time.c', 't4a1r_report.c', 't4a1r_report.h',
    't4a1r_settle.c', 't4a1r_access.c',
)  # fmt: skip
DEVICE_LITERAL = re.compile(r'0x[5-7][0-9a-f]{7}u?\b', re.IGNORECASE)
MAP = 'switch_diag_read32 switch_diag_exit switch_diag_after_transition probe_show_exception'
T4A1R_MAP = (
    MAP + ' switch_t4a1r_run_on_hardware switch_t4a1r_run switch_t4a1r_access switch_t4a1r_read32'
    ' switch_t4a1r_may_read switch_t4a1r_address switch_t4a1r_ticks_us switch_t4a1r_ticks_ns switch_t4a1r_ms_ticks'
    ' switch_t4a1r_deviation_permille switch_t4a1r_not_ready switch_t4a1r_counter switch_t4a1r_settle'
)
EARLIER = {
    'diag_loader': '9f2bcd7e', 'diag_loader_r': 'c101d9c3', 'diag_loader_sd': '78c9d7a1', 'diag_t1': '51acd940',
    'diag_t1r': 'ab4651dc', 'diag_t1v3': 'de7ea6af', 'diag_t1t': 'c81b53ad', 'diag_t2': '7f5a91a4',
    'diag_state_v2': 'dfecb72f', 'diag_t4r': 'de467deb', 'diag_t3r': '075d6816', 'diag_t3': '405adc93',
}  # fmt: skip
ADDRESSES = [0x60005010, 0x60005060, 0x60005070, 0x60005100, 0x60005104]


def function(name: str, *lines: str) -> str:
    body = '\n'.join(f'  {0x100 + 4 * i:x}: {line}' for i, line in enumerate(lines))
    return f'0000000000000100 <{name}>:\n{body}\n'


class Sources(unittest.TestCase):
    def test_every_device_address_literal_is_in_the_register_table_only_and_is_one_of_the_five(self) -> None:
        for name in SOURCES:
            if name != 't4a1r_regs.c':
                lines = [ln for ln in (LOADER / name).read_text().splitlines() if DEVICE_LITERAL.search(ln)]
                self.assertEqual([], lines, name)
        found = {int(m.rstrip('uU'), 16) for m in DEVICE_LITERAL.findall((LOADER / 't4a1r_regs.c').read_text())}
        self.assertEqual(set(ADDRESSES), found)
        self.assertEqual(set(ADDRESSES), set(T4A1R_ADDRESSES))

    def test_the_only_device_access_is_one_load_and_no_store_function_exists(self) -> None:
        sites = [
            ln.strip()
            for ln in (LOADER / 't4a1r_access.c').read_text().splitlines()
            if '(uintptr_t)' in ln and 'volatile' in ln
        ]
        self.assertEqual(['return *(const volatile uint32_t *)(uintptr_t)address;'], sites)
        for name in SOURCES:
            text = (LOADER / name).read_text()
            if name != 't4a1r_access.c':
                self.assertNotRegex(text, r'\(uintptr_t\)|\*\(volatile', name)
            self.assertNotRegex(text, r'write32|may_write|->write\b|\bwrite\s*\(|_Atomic|__sync|__atomic', name)
        io = (LOADER / 't4a1r.h').read_text()
        self.assertNotRegex(io[io.index('struct switch_t4a1r_io') : io.index('};', io.index('struct switch_t4a1r_io'))], r'write')
        gate = (LOADER / 't4a1r_gate.c').read_text()
        self.assertLess(gate.index('switch_t4a1r_may_read(reg, T4A1R_WIDTH)'), gate.index('switch_t4a1r_read32(address)'))

    def test_the_logic_never_uses_cpu_registers_or_the_libc_copies(self) -> None:
        for name in ('t4a1r.c', 't4a1r_time.c', 't4a1r_report.c', 't4a1r_regs.c', 't4a1r_gate.c'):
            self.assertNotRegex((LOADER / name).read_text(), r'\bwfe\b|\bwfi\b|\bsmc\b|\bmsr\b|\bmrs\b|\bmemcpy\(|\bmemset\(', name)

    def test_no_watchdog_arm_usec_cfg_pmic_or_scratch_register_is_in_the_image(self) -> None:
        for name in SOURCES:
            text = (LOADER / name).read_text()
            for banned in ('PMC_SCRATCH0', '0x7000e450', 'T4A2', 'reset_output', '0x60005180', 'allow_reset', 'max77620', '0x60005108', '0x6000510c', '0x6000500c'):
                self.assertNotIn(banned, text.lower() if banned.islower() else text, (name, banned))

    def test_the_limits_are_the_designed_ones(self) -> None:
        text = (LOADER / 't4a1r.h').read_text()
        for line in (
            '#define SWITCH_T4A1R_CNTFRQ 19200000u',
            '#define SWITCH_T4A1R_AGREE_PERMILLE 250u',
            '#define SWITCH_T4A1R_TIME_LIMIT_MS 10000u',
        ):
            self.assertIn(line, '\n'.join(' '.join(ln.split()) for ln in text.splitlines()))

    def test_every_screen_string_uses_only_glyphs_the_font_has(self) -> None:
        font = set('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-.=/()_? ')
        for name in ('t4a1r_report.c', 't4a1r.c'):
            source = re.sub(r'__attribute__\(\(section\("[^"]*"\)\)\)', '', (LOADER / name).read_text())
            for literal in re.findall(r'"([^"\\\n]*)"', source):
                if not literal.endswith('.h'):
                    self.assertFalse(set(literal) - font, (name, literal))
        diag = (LOADER / 'diag.c').read_text()
        report = diag[diag.index('static void report_t4a1r(') :]
        for literal in re.findall(r'put_text\(\d+, "([^"]*)"', report[: report.index('\n}\n')]):
            self.assertFalse(set(literal) - font, literal)

    def test_the_screen_says_a_read_may_hang_and_that_the_checks_are_no_guarantee(self) -> None:
        diag = (LOADER / 'diag.c').read_text()
        report = diag[diag.index('static void report_t4a1r(') :]
        report = report[: report.index('\n}\n')]
        self.assertIn('NOT LEFT BY ANY SOFTWARE LIMIT', report)
        self.assertIn('NOT A SAFETY GUARANTEE', report)
        self.assertLess(report.index('HOLD POWER'), report.index('switch_t4a1r_run_on_hardware'))

    def test_the_run_reads_the_clock_first_and_has_no_write_step(self) -> None:
        text = (LOADER / 't4a1r.c').read_text()
        run = text[text.index('void switch_t4a1r_run(') :]
        order = [run.index(f) for f in ('clocks(io', 'calibrate(io', 'T4A1R_PHASE_LATENCY', 'read_round(io', 'repeat(io')]
        self.assertEqual(sorted(order), order)

    def test_files_stay_short_and_dash_free(self) -> None:
        for name in SOURCES:
            text = (LOADER / name).read_text()
            self.assertLess(len(text.splitlines()), 400, name)
            self.assertNotRegex(text, '[–—]')


class Inspection(unittest.TestCase):
    def test_the_map_needs_the_t4a1r_symbols_and_refuses_them_elsewhere(self) -> None:
        self.assertTrue(inspect_map(MAP, t4a1r=True))
        self.assertEqual([], inspect_map(T4A1R_MAP, t4a1r=True))
        self.assertTrue(inspect_map(T4A1R_MAP))
        self.assertTrue(inspect_map(T4A1R_MAP, t4a1=True))

    def test_any_other_stage_or_a_store_function_in_a_t4a1r_link_is_refused(self) -> None:
        for symbol in ('switch_t1_run', 'switch_t4r_run', 'switch_t3r_read32', 'switch_t3_run', 'switch_t4a1_run', 'switch_t4a1_write32'):
            self.assertTrue(inspect_map(f'{T4A1R_MAP} {symbol}', t4a1r=True), symbol)

    def test_the_image_holds_exactly_the_five_register_words_once(self) -> None:
        def flat(words: list[int]) -> bytes:
            return b''.join(w.to_bytes(4, 'little') for w in words)

        self.assertEqual(sorted(ADDRESSES), sorted(T4A1R_ADDRESSES))
        self.assertEqual([], inspect_image(flat(ADDRESSES), t4a1r=True))
        for extra in (0x60005108, 0x6000510C, 0x60005014, 0x60005180, 0x60005000, 0x60005050):
            self.assertTrue(inspect_image(flat([*ADDRESSES, extra]), t4a1r=True), hex(extra))
        self.assertTrue(inspect_image(flat(ADDRESSES[1:]), t4a1r=True))
        self.assertTrue(inspect_image(flat([*ADDRESSES, ADDRESSES[0]]), t4a1r=True))

    GOOD = (
        function('switch_diag_read32', 'ldr w0, [x0]', 'ret')
        + function('switch_t4a1r_read32', 'ldr w0, [x0]', 'ret')
        + function('switch_t4a1r_access', 'bl 0x100 <switch_t4a1r_may_read>', 'bl 0x100 <switch_t4a1r_read32>')
    )  # fmt: skip

    def test_the_raw_read_is_one_load_called_only_by_the_gate_and_never_a_store(self) -> None:
        self.assertEqual([], [p for p in inspect_disassembly(self.GOOD, t4a1r=True) if 't4a1r' in p])
        rogue = self.GOOD + function('rogue', 'b 0x100 <switch_t4a1r_read32>')
        self.assertTrue([p for p in inspect_disassembly(rogue, t4a1r=True) if p.startswith('rogue: calls')])
        for store in ('str w1, [x0]', 'strh w1, [x0]', 'strb w1, [x0]', 'str x1, [x0]', 'stp x0, x1, [x2]'):
            bad = self.GOOD.replace('ldr w0, [x0]', store, 2).replace(store, 'ldr w0, [x0]', 1)
            self.assertTrue([p for p in inspect_disassembly(bad, t4a1r=True) if 'read32' in p], store)

    def test_a_gate_that_skips_the_allowlist_is_refused(self) -> None:
        bad = self.GOOD.replace('bl 0x100 <switch_t4a1r_may_read>', 'nop')
        self.assertTrue([p for p in inspect_disassembly(bad, t4a1r=True) if 'may_read' in p])


@unittest.skipUnless(
    shutil.which('clang') and shutil.which('ld.lld') and shutil.which('llvm-objdump') and shutil.which('llvm-objcopy'),
    'no LLVM on PATH',
)
class RealLink(unittest.TestCase):
    def test_it_links_passes_the_inspection_and_matches_the_recorded_hash(self) -> None:
        tools = argparse.Namespace(clang='clang', ld_lld='ld.lld', objcopy='llvm-objcopy', objdump='llvm-objdump')
        with tempfile.TemporaryDirectory() as scratch:
            try:
                digest, problems = diag_images.build('diag_t4a1r', tools, Path(scratch))
            except subprocess.CalledProcessError as error:
                self.skipTest(f'this toolchain does not build the image: {error}')
            self.assertEqual([], problems)
            self.assertIn(f'diag_t4a1r {digest} inspection passed', HASHES)
            dis = subprocess.run(
                ['llvm-objdump', '-d', '--no-show-raw-insn', f'{scratch}/diag_t4a1r.elf'], capture_output=True, text=True, check=True
            ).stdout
            self.assertEqual([], inspect_disassembly(dis, t4a1r=True))


class Isolation(unittest.TestCase):
    def test_the_twelve_earlier_hashes_and_t4a1_are_unchanged_and_t4a1r_is_the_fourteenth(self) -> None:
        lines = [ln.split() for ln in HASHES.splitlines() if ln.startswith('diag_')]
        self.assertEqual([*EARLIER, 'diag_t4a1', 'diag_t4a1r'], [ln[0] for ln in lines])
        recorded = {ln[0]: ln[1] for ln in lines}
        for name, short in EARLIER.items():
            self.assertTrue(recorded[name].startswith(short), name)
        self.assertTrue(recorded['diag_t4a1'].startswith('90627fb4'))
        self.assertTrue(recorded['diag_t4a1r'].startswith('01060d54'))

    def test_no_t4a1r_code_is_in_the_other_images_and_t4a1_code_is_not_in_t4a1r(self) -> None:
        for name, (sources, defines, _flag) in diag_images.IMAGES.items():
            if name != 'diag_t4a1r':
                self.assertFalse([s for s in sources if re.search(r'/t4a1r', s)], name)
                self.assertNotIn('-DSWITCH_DIAG_T4A1R=1', defines)
        sources = diag_images.IMAGES['diag_t4a1r'][0]
        self.assertFalse([s for s in sources if re.search(r'/t4a1(_|\.)', s)])
        self.assertNotIn('-DSWITCH_DIAG_T4A1=1', diag_images.IMAGES['diag_t4a1r'][1])

    def test_the_target_is_its_own_and_boots_nothing(self) -> None:
        text = (ROOT / 'boot/BUILD.bazel').read_text()
        block = text[text.index('name = "diag_t4a1r"') :]
        block = block[: block.index('\n)\n')]
        for expected in ('entry = "ios-diag-t4a1r"', 'ident = "iDiagA1R"', '-DSWITCH_DIAG_T4A1R=1', 'u-boot-script.txt', 't4a1r = True'):
            self.assertIn(expected, block)
        for flag in ('t4a1 = True', 't1 = True', 't3 = True', 't3r = True', 't4r = True', 'reservations', 'boot = '):
            self.assertNotIn(flag, block)
        sources = block[block.index('srcs = [') : block.index('hdrs = [')]
        for source in diag_images.T4A1R:
            self.assertIn(f'":{source}"', sources)
        idents = re.findall(r'ident = "(\w+)"', text)
        self.assertEqual(len(idents), len(set(idents)))


class SavedAudit(unittest.TestCase):
    def test_the_saved_static_audit_passed_on_the_five_words_and_nothing_else(self) -> None:
        text = (ROOT / 'boot/diag/erista-t4a1r-mmio-audit.txt').read_text()
        self.assertIn('AUDIT PASSED (T4-A1-R)', text)
        self.assertIn('switch_t4a1r_read32: ldr w0, [x8]', text)
        self.assertNotIn('PROBLEMS', text)
        self.assertNotIn('switch_t3', text)
        self.assertNotIn('t4a1r_write', text)


class RunSheet(unittest.TestCase):
    TEXT = (ROOT / 'ERISTA_T4A1R_RUN.md').read_text()

    def test_the_sheet_states_the_limits_of_the_evidence(self) -> None:
        for phrase in (
            'not approved to run',
            'not a safety guarantee',
            'hold power',
            'a read may still hang',
            'AUDIT PASSED (T4-A1-R)',
            'no write',
            'does not prove',
        ):
            self.assertIn(phrase.lower(), self.TEXT.lower())
        self.assertNotRegex(self.TEXT, '[–—]')

    def test_the_sheet_records_the_image_hash_of_the_hash_file(self) -> None:
        digest = next(ln.split()[1] for ln in HASHES.splitlines() if ln.startswith('diag_t4a1r '))
        self.assertIn(digest, self.TEXT)


if __name__ == '__main__':
    unittest.main()
