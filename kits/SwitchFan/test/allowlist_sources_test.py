"""The union allowlist (SwitchFanAllowlist.h) against the T2 and T3 allowlists it unites: no address added, none dropped, no write widened."""

import re
import unittest
from pathlib import Path

ROOT = Path('.')
HEADER = (ROOT / 'kits/SwitchFan/SwitchFanAllowlist.h').read_text()
T2 = (ROOT / 'boot/diag/loader/t2_regs.c').read_text()
T3 = (ROOT / 'boot/diag/loader/t3_regs.c').read_text()
T2_HEADER = (ROOT / 'boot/diag/loader/t2_regs.h').read_text()
T3_HEADER = (ROOT / 'boot/diag/loader/t3.h').read_text()

CAR, I2C1 = 0x60006000, 0x7000C000


def union_rows() -> dict[int, int]:
    rows = re.findall(r'\{0x([0-9a-f]{8})u, (SWITCH_FANB_R(?: \| SWITCH_FANB_W)?|SWITCH_FANB_W)\}', HEADER)
    return {int(a, 16): (1 if 'FANB_R' in m else 0) | (2 if 'FANB_W' in m else 0) for a, m in rows}


def t2_rows() -> dict[int, int]:
    out = {}
    for base, off, mode in re.findall(r'\{(CAR|I2C1) \+ 0x([0-9a-f]+), ([RW| ]+)\}', T2):
        out[(CAR if base == 'CAR' else I2C1) + int(off, 16)] = (1 if 'R' in mode else 0) | (2 if 'W' in mode else 0)
    return out


def t3_addresses() -> dict[str, int]:
    return {name: int(a, 16) for name, a in re.findall(r'\[(T3_[A-Z0-9_]+)\] = 0x([0-9a-f]{8})u', T3)}


class AllowlistSourcesTest(unittest.TestCase):
    def test_the_union_is_exactly_the_t2_and_t3_addresses(self):
        t2, t3 = t2_rows(), t3_addresses()
        self.assertEqual((len(t2), len(t3)), (13, 20))
        self.assertEqual(set(union_rows()), set(t2) | set(t3.values()))
        self.assertEqual(len(union_rows()), 31)

    def test_no_register_is_writable_that_neither_run_wrote(self):
        t2_write = {a for a, m in t2_rows().items() if m & 2}
        t3 = t3_addresses()
        t3_write = {
            t3[reg]
            for reg in re.findall(r'\[T3_[WO]_[A-Z0-9_]+\] = \{(T3_[A-Z0-9_]+),', T3)
        }
        self.assertEqual({a for a, m in union_rows().items() if m & 2}, t2_write | t3_write)

    def test_the_t2_modes_are_kept(self):
        union = union_rows()
        for address, mode in t2_rows().items():
            self.assertEqual(union[address], mode, hex(address))

    def test_the_write_words_are_the_ones_the_t2_and_t3_sources_name(self):
        t3_words = {name: int(v, 16) for name, v in re.findall(r'#define (SWITCH_T3_[A-Z0-9_]+)\s+0x([0-9a-f]+)u', T3_HEADER)}
        for name in ('SWITCH_T3_RAIL_ON_WORD', 'SWITCH_T3_RAIL_OFF_WORD', 'SWITCH_T3_ROUTE_PWM_WORD', 'SWITCH_T3_PARK_PAD_WORD'):
            self.assertIn(f'value == 0x{t3_words[name]:08x}u', HEADER, name)
        self.assertEqual(t3_words['SWITCH_T3_PWM_DUTY51'], 0x80B90000)
        self.assertEqual(t3_words['SWITCH_T3_PWM_OFF_WORD'], 0x81000000)
        t2_body = re.sub(r'/\*.*?\*/', '', T2.split('int switch_t2_may_write')[1], flags=re.S)
        t2_literals = {int(v, 16) for v in re.findall(r'(?<![\w.])0x([0-9a-f]+)u?\b', t2_body)}
        i2c_body = HEADER.split('case 0x7000c004u')[1].split('default:')[0]
        header_literals = {int(v, 16) for v in re.findall(r'value == 0x([0-9a-f]+)u', i2c_body)}
        t2_named = {
            name: int(v, 16)
            for name, v in re.findall(r'#define (SWITCH_T2_[A-Z0-9_]+)\s+0x([0-9a-f]+)u', T2_HEADER)
        }
        named = {t2_named[n] for n in ('SWITCH_T2_DIVISOR_AFTER', 'SWITCH_T2_LOAD_APPLY', 'SWITCH_T2_LOAD_TRANSFER')}
        self.assertEqual(header_literals, t2_literals | named)

if __name__ == '__main__':
    unittest.main()
