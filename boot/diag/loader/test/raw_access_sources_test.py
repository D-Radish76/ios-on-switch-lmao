"""Where the loaders touch a device address: raw 32 bit accesses live only in diag.c and the *_access.c files, and the T2 and T3 gates ask their allowlist before the raw call."""

import re
import unittest
from pathlib import Path

LOADER = Path('boot/diag/loader')
RAW = re.compile(r'volatile\s+uint32_t\s*\*\s*\)')


def sources() -> list[Path]:
    return sorted(LOADER.glob('*.c')) + sorted(Path('boot/diag').glob('t*/*.c'))


class RawAccessSourcesTest(unittest.TestCase):
    def test_raw_device_pointers_are_only_in_the_access_files_and_the_probe(self):
        holders = {p.name for p in sources() if RAW.search(p.read_text())}
        self.assertTrue(holders)
        for name in holders:
            self.assertTrue(name == 'diag.c' or name.endswith('_access.c'), name)

    def test_each_access_file_has_one_load_and_one_store_at_most(self):
        for p in sources():
            if not p.name.endswith('_access.c'):
                continue
            text = re.sub(r'/\*.*?\*/', '', p.read_text(), flags=re.S)
            loads = len(re.findall(r'return \*\(const volatile uint32_t \*\)', text))
            stores = len(re.findall(r'^\s*\*\(volatile uint32_t \*\)', text, flags=re.M))
            self.assertLessEqual(loads, 1, p.name)
            self.assertLessEqual(stores, 1, p.name)

    def test_the_t2_and_t3_gates_ask_the_allowlist_before_the_raw_call(self):
        for gate, may_read, may_write, raw in (
            ('t2_gate.c', 'switch_t2_may_read', 'switch_t2_may_write', r'switch_t2_(read|write)32\(address'),
            ('t3_gate.c', 'switch_t3_may_read', 'switch_t3_may_write', r'switch_t3_(read|write)32\(address'),
        ):
            text = (LOADER / gate).read_text()
            first_raw = re.search(raw, text).start()
            for may in (may_read, may_write):
                self.assertIn(may, text, gate)
                self.assertLess(text.index(may), first_raw, f'{gate}: {may} after the raw call')
            self.assertEqual(len(re.findall(raw, text)), 2, gate)

    def test_no_other_loader_source_calls_a_raw_accessor(self):
        names = {'t2_access.c', 't2_gate.c', 't3_access.c', 't3_gate.c'}
        for p in sources():
            if p.name in names:
                continue
            self.assertIsNone(re.search(r'switch_t[23]_(read|write)32\(', p.read_text()), p.name)


if __name__ == '__main__':
    unittest.main()
