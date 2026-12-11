"""read_status_file.py: the records of a status file, the slots that do not check out, and the runs apart.

GOLDEN is a record built by kernel/switch/diag/save.h itself (the host harness, reason periodic, slot 5, boot 7, uptime
31000 ms), so a layout that drifts between the kernel's C and this reader fails here. GOLDEN is run 6's version 1 layout
(phase words zero); GOLDEN_V2 is the same record built with the phase times 250000, 1200, 3400, 4189000, 80, 6100 and
120000 us.
"""

import io
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path('tools/package').resolve()))
import read_status_file as rsf  # noqa: E402

GOLDEN = bytes.fromhex(
    '5357535441543031010000000001000001000000050000000f00000010000000070000000000000018790000000000000e79000000000000'
    'a86100000000000050aa6e710700000000000000000000000000000000000000000000000000000000000000000000000000000000000000'
    '0000000000000000000000000000000035423546324138372d454530352d343931452d424238452d32433938343132353437343700000000'
    '44364637323531442d424334362d333230372d414643342d4143343333304243463730310000000000000000000000000000000000000000'
    '00000000000000000000000000000000000000000000000000000000000000005041474520310a4c41554e4348440a'
)
GOLDEN_V2 = bytes.fromhex(
    '5357535441543031020000000001000001000000050000000f00000010000000070000000000000018790000000000000e79000000000000'
    'a8610000000000002a9643fa0700000000000000000000000000000000000000000000000000000000000000000000000000000000000000'
    '0000000000000000000000000000000035423546324138372d454530352d343931452d424238452d32433938343132353437343700000000'
    '44364637323531442d424334362d333230372d414643342d4143343333304243463730310000000090d00300b0040000480d000048eb3f00'
    '50000000d4170000c0d4010000000000000000000000000000000000000000005041474520310a4c41554e4348440a'
)
BOOT = 'AAAAAAAA-0000-0000-0000-000000000001'


def record(seq, slot, reason, uptime_ms=1000, boot_no=1, boot=BOOT, body='PAGE 1\nX\n', version=2, phases=(0,) * 7,
           **counters):
    """One slot as save.h builds it."""
    values = dict(requests=0, ok=0, failed=0, shorts=0, event_writes=0, ring_wraps=0, dropped=0, consecutive_fails=0,
                  last_errno=0, last_fsync=0, last_stage=0, max_io_ms=0, last_io_ms=0, retry_ms=0)
    values.update(counters)
    text = body.encode()
    head = rsf.HEADER.pack(rsf.MAGIC, version, 256, seq, slot, len(text), reason, boot_no, 0, uptime_ms, uptime_ms - 5, 0, 0, 3,
                           *[values[k] for k in ('requests', 'ok', 'failed', 'shorts', 'event_writes', 'ring_wraps',
                                                 'dropped', 'consecutive_fails', 'last_errno', 'last_fsync', 'last_stage',
                                                 'max_io_ms', 'last_io_ms', 'retry_ms')],
                           boot.encode(), b'D6F7251D-0000', *phases)
    raw = bytearray(head + text)
    raw.extend(bytes(rsf.SLOT_BYTES - len(raw)))
    raw[64:68] = struct.pack('<I', zlib.crc32(bytes(raw)))
    return bytes(raw)


def image(slots):
    """A file of 128 slots with `slots` ({index: bytes}) in place."""
    data = bytearray(rsf.SLOT_BYTES * rsf.SLOTS)
    for index, raw in slots.items():
        data[index * rsf.SLOT_BYTES:(index + 1) * rsf.SLOT_BYTES] = raw
    return bytes(data)


class ReadStatusFileTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.root = Path(self.dir.name)

    def write(self, name, data):
        path = self.root / name
        path.write_bytes(data)
        return path

    def scan(self, data):
        return rsf.Scan(self.write('status-0.bin', data))

    def run_tool(self, *argv):
        out = io.StringIO()
        status = rsf.main([str(a) for a in argv], out)
        return status, out.getvalue()

    def test_the_layout_is_the_one_the_kernels_c_writes(self):
        verdict, fields = rsf.check_slot(GOLDEN + bytes(rsf.SLOT_BYTES - len(GOLDEN)))
        self.assertEqual(verdict, 'ok')
        self.assertEqual((fields['seq'], fields['slot'], fields['boot_no'], fields['reason'], fields['uptime_ms']),
                         (1, 5, 7, 0x10, 31000))
        self.assertEqual(fields['boot_uuid'], '5B5F2A87-EE05-491E-BB8E-2C9841254747')
        self.assertEqual(fields['kernel_uuid'], 'D6F7251D-BC46-3207-AFC4-AC4330BCF701')
        self.assertEqual(fields['boot_complete_ms'], 25000)

    def test_run_sixs_version_one_record_still_reads_and_has_no_phases(self):
        raw = GOLDEN + bytes(rsf.SLOT_BYTES - len(GOLDEN))
        scan = self.scan(image({5: raw}))
        self.assertEqual(scan.records[0].version, 1)
        self.assertEqual(scan.records[0].io_fsync_us, 0)
        status, out = self.run_tool(self.write('status-0.bin', image({5: raw})))
        self.assertEqual(status, 0)
        self.assertNotIn('the request before each record', out)

    def test_the_version_two_layout_is_the_one_the_kernels_c_writes(self):
        verdict, fields = rsf.check_slot(GOLDEN_V2 + bytes(rsf.SLOT_BYTES - len(GOLDEN_V2)))
        self.assertEqual(verdict, 'ok')
        self.assertEqual(fields['version'], 2)
        self.assertEqual([fields[k] for k in ('io_wait_us', 'io_open_us', 'io_write_us', 'io_fsync_us', 'io_close_us',
                                              'io_cpu_us', 'io_runq_us')],
                         [250000, 1200, 3400, 4189000, 80, 6100, 120000])
        self.assertEqual(fields['boot_uuid'], '5B5F2A87-EE05-491E-BB8E-2C9841254747')

    def test_a_version_this_reader_does_not_know_is_not_a_record(self):
        for version in (0, 3):
            self.assertEqual(rsf.check_slot(record(1, 0, 1, version=version))[0], 'magic')

    def test_the_phases_print_per_record_and_a_mixed_file_prints_only_the_new_ones(self):
        old = record(1, 0, 1, version=1)
        new = record(2, 4, 0x10, uptime_ms=63300, requests=1, ok=1, last_io_ms=4189, max_io_ms=4189,
                     phases=(250000, 1200, 3400, 4100000, 80, 6100, 120000))
        status, out = self.run_tool(self.write('status-0.bin', image({0: old, 4: new})))
        self.assertEqual(status, 0)
        self.assertIn('the request before each record', out)
        self.assertRegex(out, r'\n\s+2\s+4189\s+250\.0\s+1\.2\s+3\.4\s+4100\.0\s+0\.1\s+6\.1\s+120\.0\n')
        self.assertNotRegex(out, r'\n\s+1\s+0\s+0\.0\s+0\.0\s+0\.0')

    def test_the_load_lines_are_summarised_for_each_record(self):
        body = ('PAGE 1\nX\nLOAD\nPROC lsd 100 CPU 64653 MS +40 IN 30100 MS\nPROC datamigrator 104 CPU 55 FIRST MS\n'
                'SD RQ 12345 MIB 456 BUSY 5200 OF 95000 MS MAXLAT 5000 US ERR 0\nFEWHY 0\nNAMES\n')
        status, out = self.run_tool(self.write('status-0.bin', image({0: record(1, 0, 1, uptime_ms=95100, body=body)})))
        self.assertEqual(status, 0)
        self.assertIn('lsd[100] cpu 64653 ms (+40 in 30100 ms)', out)
        self.assertIn('datamigrator[104] cpu 55 ms (first look)', out)
        self.assertIn('SD 12345 requests 456 MiB busy 5200 of 95000 ms (5%) longest 5000 us errors 0', out)
        self.assertIn('frame end wanted by: nothing', out)

    def test_the_display_reasons_are_named(self):
        body = 'LOAD\nSD NONE\nFEWHY 6\n'
        status, out = self.run_tool(self.write('status-0.bin', image({0: record(1, 0, 1, body=body)})))
        self.assertIn('frame end wanted by: flip pending, flip replaced', out)

    def test_the_golden_body_and_our_own_builder_agree_on_the_crc(self):
        mine = record(1, 5, 0x10, uptime_ms=31000, boot_no=7, body='PAGE 1\nLAUNCHD\n',
                      boot='5B5F2A87-EE05-491E-BB8E-2C9841254747')
        self.assertEqual(rsf.check_slot(mine)[0], 'ok')

    def test_records_are_read_in_order_and_empty_slots_are_not_damage(self):
        scan = self.scan(image({0: record(1, 0, 1), 1: record(2, 1, 2), 4: record(3, 4, 0x10)}))
        self.assertEqual([r.seq for r in scan.records], [1, 2, 3])
        self.assertEqual(scan.empty, rsf.SLOTS - 3)
        self.assertEqual(scan.bad, [])
        self.assertEqual(scan.notes, [])
        self.assertEqual(scan.records[1].reasons, 'first-crash')

    def test_a_flipped_bit_loses_that_record_and_no_other(self):
        damaged = bytearray(record(3, 2, 4))
        damaged[300] ^= 1
        scan = self.scan(image({0: record(1, 0, 1), 1: record(2, 1, 2), 2: bytes(damaged), 3: record(4, 3, 8)}))
        self.assertEqual([r.seq for r in scan.records], [1, 2, 4])
        self.assertEqual(scan.bad, [(2, 'crc')])
        self.assertTrue(any('[3]' in n for n in scan.notes), scan.notes)

    def test_a_write_cut_short_leaves_the_records_before_it(self):
        cut = bytearray(record(3, 4, 0x10, body='PAGE 1\n' + 'x' * 3000 + '\n'))
        cut[1000:] = bytes(len(cut) - 1000)
        scan = self.scan(image({0: record(1, 0, 1), 1: record(2, 1, 2), 4: bytes(cut)}))
        self.assertEqual([r.seq for r in scan.records], [1, 2])
        self.assertEqual(scan.bad, [(4, 'crc')])

    def test_a_file_that_ends_inside_a_slot_reports_the_cut_and_keeps_the_whole_slots(self):
        data = image({0: record(1, 0, 1), 1: record(2, 1, 2)})[:rsf.SLOT_BYTES * 2 + 5000]
        scan = self.scan(data)
        self.assertEqual([r.seq for r in scan.records], [1, 2])
        self.assertTrue(any('ends inside a slot' in n for n in scan.notes), scan.notes)

    def test_a_cut_slot_at_the_end_of_the_file_is_unreadable_not_a_crash(self):
        whole = record(3, 2, 0x10, body='PAGE 1\n' + 'y' * 4000 + '\n')
        data = image({0: record(1, 0, 1), 1: record(2, 1, 2)})[:rsf.SLOT_BYTES * 2] + whole[:3000]
        scan = self.scan(data)
        self.assertEqual([r.seq for r in scan.records], [1, 2])
        self.assertEqual(scan.bad, [(2, 'short')])

    def test_something_that_is_not_a_record_and_a_bad_length_are_named(self):
        junk = bytes([0xa5]) * rsf.SLOT_BYTES
        length = bytearray(record(2, 1, 2))
        length[24:28] = struct.pack('<I', 9000)
        scan = self.scan(image({0: junk, 1: bytes(length), 2: record(3, 2, 4)}))
        self.assertEqual(scan.bad, [(0, 'magic'), (1, 'length')])
        self.assertEqual([r.seq for r in scan.records], [3])

    def test_a_record_in_the_wrong_slot_is_noted(self):
        scan = self.scan(image({7: record(1, 0, 1)}))
        self.assertTrue(any('slot 7' in n for n in scan.notes), scan.notes)

    def test_records_of_two_boots_in_one_file_are_flagged(self):
        scan = self.scan(image({0: record(1, 0, 1, boot_no=1), 1: record(2, 1, 2, boot_no=2, boot='BBBBBBBB-0000')}))
        self.assertTrue(any('more than one boot number' in n for n in scan.notes), scan.notes)
        self.assertTrue(any('more than one boot UUID' in n for n in scan.notes), scan.notes)

    def test_a_ring_that_wrapped_reports_the_missing_numbers(self):
        slots = {i: record(i + 1, i, 1 << i) for i in range(4)}
        slots.update({4 + n: record(5 + n, 4 + n, 0x10) for n in range(124)})
        slots.update({4: record(129, 4, 0x10)})
        scan = self.scan(image(slots))
        self.assertTrue(any('[5]' in n for n in scan.notes), scan.notes)
        self.assertEqual(len(scan.records), 128)

    def test_the_writer_health_comes_from_the_newest_record(self):
        old = record(1, 0, 1, requests=1, ok=1)
        new = record(2, 4, 0x10, requests=7, ok=5, failed=2, shorts=1, consecutive_fails=2, last_errno=28, last_stage=3,
                     last_fsync=5, retry_ms=4000, dropped=3, last_io_ms=40, max_io_ms=900)
        status, out = self.run_tool(self.write('status-0.bin', image({0: old, 4: new})))
        self.assertEqual(status, 0)
        self.assertIn('7 requests, 5 ok, 2 failed, 1 short, in a row 2, last errno 28 at write, fsync 5, io 40 ms (longest 900), '
                      'retry in 4000 ms, 3 events dropped', out)

    def test_every_record_shows_the_io_time_it_carries_and_how_late_it_was_built(self):
        first = record(1, 0, 1, uptime_ms=2300)
        second = record(2, 4, 2, uptime_ms=32900, requests=1, ok=1, last_io_ms=89, max_io_ms=89)
        third = record(3, 5, 2, uptime_ms=63300, requests=2, ok=2, last_io_ms=554, max_io_ms=554)
        status, out = self.run_tool(self.write('status-0.bin', image({0: first, 4: second, 5: third})))
        self.assertEqual(status, 0)
        self.assertRegex(out, r'32\.9 .*\s+89 ms\s+89 ms\s+5 ms')
        self.assertRegex(out, r'63\.3 .*\s+554 ms\s+554 ms\s+5 ms')

    def test_a_folder_reads_both_files_and_the_body_options_pick_records(self):
        self.write('status-0.bin', image({0: record(1, 0, 1, body='PAGE 1\nA\n'), 1: record(2, 1, 2, body='PAGE 1\nCRASH\n')}))
        self.write('status-1.bin', image({0: record(1, 0, 1, boot_no=2, boot='BBBBBBBB-0000', body='PAGE 1\nB\n')}))
        status, out = self.run_tool(self.root)
        self.assertEqual(status, 0)
        self.assertIn('status-0.bin: 2 records', out)
        self.assertIn('status-1.bin: 1 records', out)
        self.assertIn('boot 2, boot UUID BBBBBBBB-0000', out)
        status, out = self.run_tool(self.root, '--body', 'first-crash')
        self.assertEqual(status, 0)
        self.assertIn('CRASH', out)
        self.assertNotIn('\nA\n', out)
        status, out = self.run_tool(self.root, '--body', 'all')
        self.assertEqual(out.count('== status-'), 3)

    def test_nothing_readable_is_not_a_success(self):
        status, _ = self.run_tool(self.write('status-0.bin', bytes(rsf.SLOT_BYTES * rsf.SLOTS)))
        self.assertEqual(status, 1)
        status, _ = self.run_tool(self.write('status-1.bin', b''))
        self.assertEqual(status, 1)

    def test_an_empty_folder_is_a_usage_error(self):
        err = io.StringIO()
        old, sys.stderr = sys.stderr, err
        try:
            status, _ = self.run_tool(self.root)
        finally:
            sys.stderr = old
        self.assertEqual(status, 2)
        self.assertIn('no status-*.bin', err.getvalue())


if __name__ == '__main__':
    unittest.main()
