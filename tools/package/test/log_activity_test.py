"""log_activity.py: the times, the stall anchor and what is left after the last status record."""

import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path('tools/package').resolve()))
import log_activity as la  # noqa: E402

STALL = 'SwitchStall: SpringBoard[26] main thread 0x114 blocked 2.0 s (since 63.4 s of uptime, pri 47)'
WRITER = 'SwitchStatusFile: requests 3 ok 3 failed 0 short 0 records 4 in a row 0 errno 0 stage 0 fsync 0 io 554 ms (longest 554) writer idle 0 ms'


def stamp(s):
    return '1970-01-01T00:%02d:%09.6f+0000' % (int(s // 60), s % 60)


BOOT = '984304C2-97B5-4E1D-8F19-F6DA22AB5A08'
OLD = '5B5F2A87-EE05-491E-BB8E-2C9841254747'


def csv_text(rows, boot=BOOT):
    lines = ['Timestamp,Process,Message,Boot UUID']
    lines += ['%s,%s,"%s",%s' % (stamp(at), proc, text, boot) for at, proc, text in rows]
    return '\n'.join(lines) + '\n'


class LogActivityTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.root = Path(self.dir.name)

    def run_tool(self, name, text, *argv):
        path = self.root / name
        path.write_text(text)
        out = io.StringIO()
        rows = la.select(la.read_rows(path), BOOT, out)
        args = la.argparse.Namespace(stop=95.1, bucket=10, offset=None)
        for key, value in zip(('stop', 'bucket', 'offset'), argv):
            setattr(args, key, value)
        la.report(rows, args.stop, args.bucket, args.offset, out)
        return out.getvalue()

    def test_the_stall_line_anchors_the_log_to_uptime(self):
        rows = [(10.0, 'kernel', 'boot'), (70.0, 'kernel', STALL), (130.0, 'lsd', 'seeding')]
        out = self.run_tool('a.csv', csv_text(rows))
        self.assertIn('uptime s (anchored', out)
        self.assertIn('last record at 125.4 s', out)
        self.assertIn('1 records after 95.1 s', out)

    def test_records_after_the_last_status_record_are_counted_by_process(self):
        rows = [(1.0, 'kernel', 'a'), (70.0, 'kernel', STALL), (100.0, 'lsd', 'b'), (110.0, 'lsd', 'c'), (120.0, 'kernel', 'd')]
        out = self.run_tool('b.csv', csv_text(rows))
        self.assertIn('3 records after 95.1 s', out)
        self.assertIn('after 95.1 s by process: lsd 2, kernel 1', out)

    def test_the_status_lines_show_their_gaps_to_check_the_clock(self):
        rows = [(2.0, 'kernel', WRITER), (32.0, 'kernel', WRITER), (62.5, 'kernel', WRITER)]
        out = self.run_tool('c.csv', csv_text(rows))
        self.assertIn('SwitchStatusFile gaps (s, 30 expected): 30.0 30.5', out)

    def test_json_lines_and_an_explicit_offset(self):
        rows = [{'timestamp': stamp(5.0), 'processImagePath': '/usr/libexec/lsd', 'eventMessage': 'x', 'bootUUID': BOOT.lower()},
                {'timestamp': stamp(105.0), 'processImagePath': '/usr/libexec/lsd', 'eventMessage': 'y', 'bootUUID': BOOT}]
        out = self.run_tool('d.json', '\n'.join(json.dumps(r) for r in rows) + '\n', 95.1, 10, 0.0)
        self.assertIn('last record at 100.0 s', out)
        self.assertIn('after 95.1 s by process: lsd 1', out)

    def test_without_an_anchor_times_stay_log_times(self):
        out = self.run_tool('e.csv', csv_text([(1.0, 'kernel', 'a'), (9.0, 'kernel', 'b')]))
        self.assertIn('log s from the first record', out)

    def test_a_file_without_times_is_a_usage_error(self):
        path = self.root / 'f.csv'
        path.write_text('Message\nhello\n')
        self.assertEqual(la.main([str(path), '--boot-uuid', BOOT]), 1)

    def test_a_log_of_an_older_boot_is_refused_and_names_what_it_holds(self):
        path = self.root / 'old.csv'
        path.write_text(csv_text([(1.0, 'kernel', 'a'), (20.0, 'kernel', 'b')], OLD))
        out = io.StringIO()
        self.assertIsNone(la.select(la.read_rows(path), BOOT, out))
        self.assertIn('refused: no record of Boot UUID ' + BOOT, out.getvalue())
        self.assertIn(OLD + ': 2 records', out.getvalue())
        self.assertEqual(la.main([str(path), '--boot-uuid', BOOT]), 2)

    def test_a_log_with_no_boot_uuid_field_cannot_be_checked_and_is_refused(self):
        path = self.root / 'bare.jsonl'
        path.write_text(json.dumps({'timestamp': stamp(1.0), 'eventMessage': 'x', 'process': None}) + '\n')
        out = io.StringIO()
        self.assertIsNone(la.select(la.read_rows(path), BOOT, out))
        self.assertIn('(no Boot UUID field): 1 records', out.getvalue())

    def test_records_of_other_boots_are_left_out_and_counted(self):
        path = self.root / 'mixed.csv'
        path.write_text(csv_text([(1.0, 'kernel', 'a')], OLD) + csv_text([(2.0, 'kernel', 'b')]).split('\n', 1)[1])
        out = io.StringIO()
        kept = la.select(la.read_rows(path), BOOT, out)
        self.assertEqual(len(kept), 1)
        self.assertIn('1 records of other boots left out', out.getvalue())

    def test_the_boot_uuid_is_required(self):
        with self.assertRaises(SystemExit):
            la.main([str(self.root / 'none.csv')])


if __name__ == '__main__':
    unittest.main()
