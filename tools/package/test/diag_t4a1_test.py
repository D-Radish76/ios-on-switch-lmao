"""T4-A1: timer 5 and WDT0 as a counter only. Five reads, six reviewed writes, no expiry action bit.

The image is built offline and not approved to run. The twelve earlier images must still be what
boot/diag/erista-diag-image-hashes.txt records.
"""

import argparse
import ctypes
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from typing import ClassVar

import diag_images
from diag_loader_inspect import T4A1_ADDRESSES, inspect_disassembly, inspect_image, inspect_map

ROOT = Path('.')
LOADER = ROOT / 'boot/diag/loader'
HASHES = (ROOT / 'boot/diag/erista-diag-image-hashes.txt').read_text()
SOURCES = (
    't4a1.c', 't4a1.h', 't4a1_regs.c', 't4a1_gate.c', 't4a1_time.c', 't4a1_report.c', 't4a1_report.h', 't4a1_settle.c',
    't4a1_access.c',
)  # fmt: skip
DEVICE_LITERAL = re.compile(r'0x[5-7][0-9a-f]{7}u?\b', re.IGNORECASE)
MAP = 'switch_diag_read32 switch_diag_exit switch_diag_after_transition probe_show_exception'
T4A1_MAP = (
    MAP + ' switch_t4a1_run_on_hardware switch_t4a1_run switch_t4a1_access switch_t4a1_read32 switch_t4a1_write32'
    ' switch_t4a1_may_read switch_t4a1_may_write switch_t4a1_address switch_t4a1_read_cap switch_t4a1_clocks_agree'
    ' switch_t4a1_ticks_us switch_t4a1_ms_ticks switch_t4a1_counter switch_t4a1_settle'
)
EARLIER = {
    'diag_loader': '9f2bcd7e', 'diag_loader_r': 'c101d9c3', 'diag_loader_sd': '78c9d7a1', 'diag_t1': '51acd940',
    'diag_t1r': 'ab4651dc', 'diag_t1v3': 'de7ea6af', 'diag_t1t': 'c81b53ad', 'diag_t2': '7f5a91a4',
    'diag_state_v2': 'dfecb72f', 'diag_t4r': 'de467deb', 'diag_t3r': '075d6816', 'diag_t3': '405adc93',
}  # fmt: skip
ADDRESSES = [0x60005010, 0x60005060, 0x60005070, 0x60005100, 0x60005104, 0x60005108, 0x6000510C]
WRITES = {
    (1, 0xC003D090), (3, 0x00000785), (5, 0x00000001), (6, 0x0000C45A), (5, 0x00000002), (1, 0x00000000),
}  # (register index, value)


def function(name: str, *lines: str) -> str:
    body = '\n'.join(f'  {0x100 + 4 * i:x}: {line}' for i, line in enumerate(lines))
    return f'0000000000000100 <{name}>:\n{body}\n'


@unittest.skipUnless(shutil.which('clang'), 'no clang on PATH')
class Model(unittest.TestCase):
    lib: ClassVar[ctypes.CDLL]
    scratch: ClassVar[tempfile.TemporaryDirectory[str]]

    @classmethod
    def setUpClass(cls) -> None:
        cls.scratch = tempfile.TemporaryDirectory()
        out = f'{cls.scratch.name}/t4a1.so'
        sources = [LOADER / n for n in ('t4a1_regs.c', 't4a1_time.c')]
        done = subprocess.run(
            ['clang', '-shared', '-fPIC', '-O1', f'-I{LOADER}', *map(str, sources), '-o', out],
            capture_output=True, text=True, check=False,
        )  # fmt: skip
        if done.returncode:
            raise unittest.SkipTest(f'the host library did not build: {done.stderr}')
        cls.lib = ctypes.CDLL(out)
        cls.lib.switch_t4a1_address.restype = ctypes.c_uint32
        cls.lib.switch_t4a1_address.argtypes = [ctypes.c_uint]
        cls.lib.switch_t4a1_may_read.argtypes = [ctypes.c_uint, ctypes.c_uint]
        cls.lib.switch_t4a1_may_write.argtypes = [ctypes.c_uint, ctypes.c_uint32]
        cls.lib.switch_t4a1_ms_ticks.restype = ctypes.c_uint64
        cls.lib.switch_t4a1_ms_ticks.argtypes = [ctypes.c_uint64, ctypes.c_uint]
        cls.lib.switch_t4a1_read_cap.restype = ctypes.c_uint32
        cls.lib.switch_t4a1_read_cap.argtypes = [ctypes.c_uint32, ctypes.c_uint64, ctypes.c_uint64]

    @classmethod
    def tearDownClass(cls) -> None:
        cls.scratch.cleanup()

    def test_the_read_allowlist_is_five_words_at_32_bits_and_the_command_and_unlock_words_are_write_only(self) -> None:
        allowed = []
        for reg in range(64):
            for width in range(65):
                if self.lib.switch_t4a1_may_read(reg, width):
                    self.assertEqual(32, width)
                    allowed.append(self.lib.switch_t4a1_address(reg))
        self.assertEqual(sorted(ADDRESSES[:5]), sorted(allowed))
        self.assertEqual(sorted(ADDRESSES), sorted(self.lib.switch_t4a1_address(r) for r in range(7)))
        for reg in range(7, 64):
            self.assertEqual(0, self.lib.switch_t4a1_address(reg))

    def test_the_write_allowlist_is_the_six_pairs_and_nothing_else(self) -> None:
        probes = {0, 1, 2, 3, 0x785, 0x1785, 0x2785, 0x4785, 0x8785, 0xF785, 0xC003D090, 0xC45A, 0xFFFFFFFF, 0x80000000}
        allowed = {(r, v) for r in range(64) for v in probes if self.lib.switch_t4a1_may_write(r, v)}
        self.assertEqual(WRITES, allowed)

    def test_no_config_value_with_an_expiry_action_bit_may_be_written(self) -> None:
        for bits in range(1, 16):
            for base in (0x785, 0, 0xFF, 0xFFF):
                self.assertFalse(self.lib.switch_t4a1_may_write(3, base | bits << 12), (bits, base))

    def test_the_time_helpers_give_no_time_for_any_other_counter_frequency(self) -> None:
        self.assertEqual(192000, self.lib.switch_t4a1_ms_ticks(19_200_000, 10))
        for frequency in (0, 1, 19_199_999, 19_200_001, 24_000_000):
            self.assertEqual(0, self.lib.switch_t4a1_ms_ticks(frequency, 10), frequency)
            self.assertEqual(0, self.lib.switch_t4a1_read_cap(1000, 192000, frequency), frequency)

    def test_the_read_cap_comes_from_the_reads_per_second_and_is_not_64(self) -> None:
        self.assertEqual(384000, self.lib.switch_t4a1_read_cap(1920, 192000, 19_200_000))
        self.assertEqual(384, self.lib.switch_t4a1_read_cap(2, 200000, 19_200_000))


class Sources(unittest.TestCase):
    def test_every_device_address_literal_is_in_the_register_table_only(self) -> None:
        for name in SOURCES:
            if name == 't4a1_regs.c':
                continue
            lines = [ln for ln in (LOADER / name).read_text().splitlines() if DEVICE_LITERAL.search(ln)]
            self.assertEqual([], lines, name)
        found = {int(m.rstrip('uU'), 16) for m in DEVICE_LITERAL.findall((LOADER / 't4a1_regs.c').read_text())}
        self.assertEqual(set(ADDRESSES), found)

    def test_the_config_word_has_no_expiry_action_bit_and_the_other_words_are_the_designed_ones(self) -> None:
        text = (LOADER / 't4a1.h').read_text()
        for line in (
            '#define SWITCH_T4A1_PTV_WORD     0xc003d090u',
            '#define SWITCH_T4A1_CONFIG_WORD  0x00000785u',
            '#define SWITCH_T4A1_START_WORD   0x00000001u',
            '#define SWITCH_T4A1_UNLOCK_WORD  0x0000c45au',
            '#define SWITCH_T4A1_DISABLE_WORD 0x00000002u',
            '#define SWITCH_T4A1_ACTION_BITS  0x0000f000u',
        ):
            self.assertIn(line, text)
        self.assertEqual(0, 0x785 & 0xF000)
        self.assertEqual(250000, 0xC003D090 & 0x1FFFFFFF)
        regs = (LOADER / 't4a1_regs.c').read_text()
        self.assertIn('_Static_assert(!(SWITCH_T4A1_CONFIG_WORD & SWITCH_T4A1_ACTION_BITS)', regs)

    def test_the_only_device_stores_and_loads_are_the_two_raw_functions_in_t4a1_access(self) -> None:
        sites = [
            ln.strip()
            for ln in (LOADER / 't4a1_access.c').read_text().splitlines()
            if '(uintptr_t)' in ln and 'volatile' in ln
        ]
        self.assertEqual(
            [
                'return *(const volatile uint32_t *)(uintptr_t)address;',
                '*(volatile uint32_t *)(uintptr_t)address = value;',
            ],
            sites,
        )
        for name in SOURCES:
            if name not in ('t4a1_access.c', 't4a1_settle.c'):
                self.assertNotRegex((LOADER / name).read_text(), r'\(uintptr_t\)|\*\(volatile', name)
        gate = (LOADER / 't4a1_gate.c').read_text()
        self.assertLess(gate.index('switch_t4a1_may_write(reg, value)'), gate.index('switch_t4a1_write32(address, value)'))
        self.assertLess(gate.index('switch_t4a1_may_read(reg, T4A1_WIDTH)'), gate.index('switch_t4a1_read32(address)'))

    def test_the_logic_never_uses_cpu_registers_or_the_libc_copies(self) -> None:
        for name in ('t4a1.c', 't4a1_time.c', 't4a1_report.c', 't4a1_regs.c', 't4a1_gate.c'):
            self.assertNotRegex((LOADER / name).read_text(), r'\bwfe\b|\bwfi\b|\bsmc\b|\bmsr\b|\bmrs\b|\bmemcpy\(|\bmemset\(', name)

    def test_no_reset_enabled_variant_and_no_other_register_is_in_the_image(self) -> None:
        for name in SOURCES:
            text = (LOADER / name).read_text()
            for banned in ('PMC_SCRATCH0', '0x7000e450', 'T4A2', 'reset_output', '0x60005180', 'allow_reset'):
                self.assertNotIn(banned, text, (name, banned))

    def test_a_write_is_checked_then_sent_then_read_back_and_the_stop_never_waits_on_a_stop_code(self) -> None:
        text = (LOADER / 't4a1.c').read_text()
        write = text[text.index('static int write_checked(') : text.index('/* TMRUS and CNTPCT are read')]
        self.assertLess(write.index('switch_t4a1_may_write'), write.index('io->write('))
        self.assertLess(write.index('io->write('), write.index('io->read('))
        self.assertLess(write.index('io->read('), write.index('SWITCH_T4A1_READBACK'))
        self.assertEqual(2, len(re.findall(r'io->write\(', text)))
        send = text[text.index('static void send_stop(') : text.index('/* A read for the stop check')]
        self.assertLess(send.index('switch_t4a1_may_write'), send.index('io->write('))
        self.assertNotRegex(send, r'T4A1_W_(PTV|CONFIG|START)')
        stop = text[text.index('static int stop_attempts(') : text.index('/* A failed stop is STOP_FAILED')]
        self.assertLess(stop.index('T4A1_O_UNLOCK'), stop.index('T4A1_O_DISABLE'))
        self.assertLess(stop.index('T4A1_O_DISABLE'), stop.index('T4A1_O_PTV_ZERO'))
        self.assertIn('SWITCH_T4A1_STOP_ATTEMPTS', stop)
        self.assertNotRegex(stop[stop.index('for ('): stop.index('result->stop_ran = 1;')], r'\breturn\b|\bif\b')
        self.assertLess(stop.index('result->stop_confirmed = 1;'), stop.index('return 1;'))
        run = text[text.index('void switch_t4a1_run(') :]
        self.assertLess(run.index('if (result->issued) {'), run.index('stop_sequence(io, result);'))

    def test_every_write_is_a_named_one_and_the_start_is_last_of_the_arming_writes(self) -> None:
        text = (LOADER / 't4a1.c').read_text()
        run = text[text.index('void switch_t4a1_run(') :]
        for write in ('T4A1_W_PTV', 'T4A1_W_CONFIG', 'T4A1_W_START'):
            self.assertEqual(1, text.count(f'write_checked(io, result, {write})'), write)
        self.assertLess(run.index('T4A1_W_PTV'), run.index('T4A1_W_CONFIG'))
        self.assertLess(run.index('T4A1_W_CONFIG'), run.index('T4A1_W_START'))
        self.assertLess(run.index('calibrate(io, result)'), run.index('T4A1_W_PTV'))
        self.assertLess(run.index('precheck(io, result)'), run.index('T4A1_W_PTV'))

    def test_the_wait_has_a_cntpct_deadline_a_calibrated_cap_and_no_fixed_read_count(self) -> None:
        text = (LOADER / 't4a1.c').read_text()
        wait = text[text.index('static int wait_interval(') : text.index('static void confirm(')]
        for needle in ('read_cap', 'deadline', 'io->ticks', '0x80000000u', 'SWITCH_T4A1_TARGET_US'):
            self.assertIn(needle, wait)
        self.assertNotRegex(wait, r'<\s*64\b|WAIT_READS_MAX')

    def test_the_diag_exit_halts_after_a_failed_stop_and_the_screen_draws_then_settles(self) -> None:
        diag = (LOADER / 'diag.c').read_text()
        tail = diag[diag.index('r[R_STAGE] = 0xd0;') :]
        halt = tail[tail.index('#ifdef SWITCH_DIAG_T4A1') :]
        self.assertLess(halt.index('>> 60'), halt.index('probe_halt();'))
        self.assertLess(halt.index('>> 32'), halt.index('probe_halt();'))
        self.assertLess(halt.index('probe_halt();'), halt.index('switch_diag_exit(say);'))
        show = diag[diag.index('static int show_t4a1(') : diag.index('static void report_t4a1(')]
        self.assertLess(show.index('!diag.screen'), show.index('put(LEFT'))
        self.assertLess(show.index('put(LEFT'), show.index('return switch_t4a1_settle()'))
        report = diag[diag.index('static void report_t4a1(') :]
        report = report[: report.index('\n}\n')]
        self.assertLess(report.index('NO NEW LINE FOR 30 S'), report.index('switch_t4a1_run_on_hardware'))
        self.assertIn('NOT LEFT BY ANY SOFTWARE LIMIT', report)

    def test_an_exception_stops_the_timer_before_anything_is_drawn_and_never_resets_from_an_unconfirmed_stop(self) -> None:
        diag = (LOADER / 'diag.c').read_text()
        handler = diag[diag.index('void probe_show_exception(') :]
        handler = handler[: handler.index('\n}\n')]
        self.assertLess(handler.index('switch_t4a1_exception_stop()'), handler.index('if (diag.screen)'))
        self.assertLess(handler.index('T4A1_EXC_HALT_NO_DRAW'), handler.index('if (diag.screen)'))
        self.assertLess(handler.index('T4A1_EXC_HALT)'), handler.index('switch_diag_exit(say)'))
        halt = handler[handler.index('T4A1_EXC_HALT)') :]
        self.assertLess(halt.index('probe_halt();'), halt.index('switch_diag_exit(say)'))

    def test_every_screen_string_uses_only_glyphs_the_font_has(self) -> None:
        font = set('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-.=/()_? ')
        for name in ('t4a1_report.c', 't4a1.c'):
            source = re.sub(r'__attribute__\(\(section\("[^"]*"\)\)\)', '', (LOADER / name).read_text())
            for literal in re.findall(r'"([^"\\\n]*)"', source):
                if literal.endswith('.h'):
                    continue
                self.assertFalse(set(literal) - font, (name, literal))
        diag = (LOADER / 'diag.c').read_text()
        report = diag[diag.index('static void report_t4a1(') :]
        for literal in re.findall(r'put_text\(\d+, "([^"]*)"', report[: report.index('\n}\n')]):
            self.assertFalse(set(literal) - font, literal)

    def test_files_stay_short_and_dash_free(self) -> None:
        for name in SOURCES:
            text = (LOADER / name).read_text()
            # t4a1.c also holds C2's wait: it uses the file's static helpers, and making them external would change T4-A1's object.
            self.assertLess(len(text.splitlines()), 450 if name == 't4a1.c' else 400, name)
            self.assertNotRegex(text, '[–—]')


class Inspection(unittest.TestCase):
    def test_the_map_needs_the_t4a1_symbols_and_refuses_them_elsewhere(self) -> None:
        self.assertTrue(inspect_map(MAP, t4a1=True))
        self.assertEqual([], inspect_map(T4A1_MAP, t4a1=True))
        self.assertTrue(inspect_map(T4A1_MAP))
        self.assertTrue(inspect_map(T4A1_MAP, t3=True))

    def test_any_other_stage_in_a_t4a1_link_is_refused(self) -> None:
        for symbol in ('switch_t1_run', 'switch_t4r_run', 'switch_t2_run', 'switch_s2_run', 'switch_t3r_read32', 'switch_t3_run'):
            self.assertTrue(inspect_map(f'{T4A1_MAP} {symbol}', t4a1=True), symbol)

    def test_the_image_holds_exactly_the_seven_register_words_once(self) -> None:
        def flat(words: list[int]) -> bytes:
            return b''.join(w.to_bytes(4, 'little') for w in words)

        listed = sorted(T4A1_ADDRESSES)
        self.assertEqual(sorted(ADDRESSES), listed)
        self.assertEqual([], inspect_image(flat(listed), t4a1=True))
        for extra in (0x60005110, 0x60005180, 0x60005050, 0x60005014, 0x60005000, 0x6000511C):
            self.assertTrue(inspect_image(flat([*listed, extra]), t4a1=True), hex(extra))
        self.assertTrue(inspect_image(flat(listed[1:]), t4a1=True))
        self.assertTrue(inspect_image(flat([*listed, listed[0]]), t4a1=True))

    GOOD = (
        function('switch_diag_read32', 'ldr w0, [x0]', 'ret')
        + function('switch_t4a1_read32', 'ldr w0, [x0]', 'ret')
        + function('switch_t4a1_write32', 'str w1, [x0]', 'ret')
        + function('switch_t4a1_access', 'bl 0x100 <switch_t4a1_may_read>', 'bl 0x100 <switch_t4a1_may_write>',
                   'bl 0x100 <switch_t4a1_read32>', 'bl 0x100 <switch_t4a1_write32>')
    )  # fmt: skip

    def test_the_raw_pair_is_one_load_and_one_store_called_only_by_the_gate(self) -> None:
        self.assertEqual([], [p for p in inspect_disassembly(self.GOOD, t4a1=True) if 't4a1' in p])
        for call in ('switch_t4a1_read32', 'switch_t4a1_write32'):
            rogue = self.GOOD + function('rogue', f'b 0x100 <{call}>')
            self.assertTrue([p for p in inspect_disassembly(rogue, t4a1=True) if p.startswith('rogue: calls')], call)
        loaded = self.GOOD.replace('str w1, [x0]', 'ldr w1, [x0]')
        self.assertTrue([p for p in inspect_disassembly(loaded, t4a1=True) if 'write32' in p])
        for narrow in ('strh w1, [x0]', 'strb w1, [x0]', 'str x1, [x0]'):
            bad = self.GOOD.replace('str w1, [x0]', narrow)
            self.assertTrue([p for p in inspect_disassembly(bad, t4a1=True) if 'write32' in p], narrow)

    def test_a_gate_that_skips_an_allowlist_is_refused(self) -> None:
        for check in ('switch_t4a1_may_read', 'switch_t4a1_may_write'):
            bad = self.GOOD.replace(f'bl 0x100 <{check}>', 'nop')
            self.assertTrue([p for p in inspect_disassembly(bad, t4a1=True) if check in p], check)


@unittest.skipUnless(
    shutil.which('clang') and shutil.which('ld.lld') and shutil.which('llvm-objdump') and shutil.which('llvm-objcopy'),
    'no LLVM on PATH',
)
class RealLink(unittest.TestCase):
    def test_it_links_passes_the_inspection_and_matches_the_recorded_hash(self) -> None:
        tools = argparse.Namespace(clang='clang', ld_lld='ld.lld', objcopy='llvm-objcopy', objdump='llvm-objdump')
        with tempfile.TemporaryDirectory() as scratch:
            try:
                digest, problems = diag_images.build('diag_t4a1', tools, Path(scratch))
            except subprocess.CalledProcessError as error:
                self.skipTest(f'this toolchain does not build the image: {error}')
            self.assertEqual([], problems)
            self.assertIn(f'diag_t4a1 {digest} inspection passed', HASHES)
            dis = subprocess.run(
                ['llvm-objdump', '-d', '--no-show-raw-insn', f'{scratch}/diag_t4a1.elf'], capture_output=True, text=True, check=True
            ).stdout
            self.assertEqual([], inspect_disassembly(dis, t4a1=True))
            gate = dis[dis.index('<switch_t4a1_access>:') :]
            gate = gate[: gate.index('\n\n')]
            skipped = dis.replace(gate, gate.replace('<switch_t4a1_may_write>', '<switch_t4a1_address>'))
            self.assertTrue([p for p in inspect_disassembly(skipped, t4a1=True) if 'may_write' in p])


class Isolation(unittest.TestCase):
    def test_the_twelve_earlier_hashes_are_unchanged_and_t4a1_is_the_thirteenth(self) -> None:
        lines = [ln.split() for ln in HASHES.splitlines() if ln.startswith('diag_')]
        self.assertEqual([*EARLIER, 'diag_t4a1', 'diag_t4a1r'], [ln[0] for ln in lines])
        recorded = {ln[0]: ln[1] for ln in lines}
        for name, short in EARLIER.items():
            self.assertTrue(recorded[name].startswith(short), name)

    def test_no_t4a1_code_is_in_the_other_images(self) -> None:
        for name, (sources, defines, _flag) in diag_images.IMAGES.items():
            if name == 'diag_t4a1':
                continue
            self.assertFalse([s for s in sources if re.search(r'/t4a1(_|\.)', s)], name)
            self.assertNotIn('-DSWITCH_DIAG_T4A1=1', defines)

    def test_the_target_is_its_own_and_boots_nothing(self) -> None:
        text = (ROOT / 'boot/BUILD.bazel').read_text()
        block = text[text.index('name = "diag_t4a1"') :]
        block = block[: block.index('\n)\n')]
        for expected in ('entry = "ios-diag-t4a1"', 'ident = "iDiagA1"', 'title = "iOS Diag T4A1"', 't4a1 = True', '-DSWITCH_DIAG_T4A1=1', 'u-boot-script.txt'):
            self.assertIn(expected, block)
        for flag in ('t1 = True', 't1r = True', 't1t = True', 't1v3 = True', 't2 = True', 's2 = True', 't4r = True', 't3r = True', 't3 = True', 'reservations', 'boot = '):
            self.assertNotIn(flag, block)
        sources = block[block.index('srcs = [') : block.index('hdrs = [')]
        for source in diag_images.T4A1:
            self.assertIn(f'":{source}"', sources)
        idents = re.findall(r'ident = "(\w+)"', text)
        self.assertEqual(len(idents), len(set(idents)))

    def test_the_psci_reset_path_is_the_shared_exit(self) -> None:
        self.assertIn('diag/loader/exit.c', diag_images.IMAGES['diag_t4a1'][0])
        self.assertIn('switch_diag_exit(say);', (LOADER / 'diag.c').read_text())


class SavedAudit(unittest.TestCase):
    def test_the_saved_static_audit_passed_on_the_seven_words_and_nothing_else(self) -> None:
        text = (ROOT / 'boot/diag/erista-t4a1-mmio-audit.txt').read_text()
        self.assertIn('AUDIT PASSED (T4-A1)', text)
        self.assertIn('6. Flat image: register address words match the T4-A1 list', text)
        self.assertIn('switch_t4a1_read32: ldr w0, [x8]', text)
        self.assertIn('switch_t4a1_write32: str w1, [x8]', text)
        self.assertNotIn('PROBLEMS', text)
        self.assertNotIn('switch_t3', text)


class RunSheet(unittest.TestCase):
    TEXT = (ROOT / 'ERISTA_T4A1_RUN.md').read_text()

    def test_the_sheet_states_the_limits_of_the_evidence(self) -> None:
        for phrase in (
            'not approved to run',
            'not a safety guarantee',
            'hold power',
            'AUDIT PASSED (T4-A1)',
            'cannot be recovered by software',
            '0.6 s',
            '0.5 s',
            'does not prove',
            '030ada8c2',
            'stop_failed',
        ):
            self.assertIn(phrase.lower(), self.TEXT.lower())
        self.assertNotRegex(self.TEXT, '[–—]')

    def test_the_sheet_records_the_image_hash_of_the_hash_file(self) -> None:
        digest = next(ln.split()[1] for ln in HASHES.splitlines() if ln.startswith('diag_t4a1 '))
        self.assertIn(digest, self.TEXT)


if __name__ == '__main__':
    unittest.main()
