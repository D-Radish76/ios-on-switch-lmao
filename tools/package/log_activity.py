#!/usr/bin/env python3
"""What a decoded card log shows after a given uptime.

Input is the decoded unified log, as CSV or one JSON object per line (macos-UnifiedLogs or `log show --style ndjson`).
The card keeps the logs of older boots, so the run's Boot UUID (read_status_file.py prints it) is required and a log
without a record of it is refused. The card's clock is not wall time, so times are seconds from the first record. A
SwitchStall line carries its own uptime and anchors the log to uptime within about its blocked time.
"""
import argparse
import csv
import datetime
import json
import re
import sys
from collections import Counter

TIME_KEYS = ('timestamp', 'time', 'date')
MESSAGE_KEYS = ('eventmessage', 'message')
PROCESS_KEYS = ('processimagepath', 'process', 'processname')
BOOT_KEYS = ('bootuuid',)
STALL = re.compile(r'blocked ([0-9.]+) s \(since ([0-9.]+) s of uptime')
WATCHED = ('SwitchStatusFile:', 'SwitchStall', 'SwitchSD:', 'SwitchDisplay')


def seconds(value):
    text = str(value).strip()
    if re.fullmatch(r'\d{15,}', text):
        return int(text) / 1e9
    if re.fullmatch(r'\d{12,14}', text):
        return int(text) / 1e6
    text = re.sub(r'([+-]\d\d)(\d\d)$', r'\1:\2', text.replace(' ', 'T', 1))
    text = re.sub(r'(\.\d{6})\d+', r'\1', text)
    stamp = datetime.datetime.fromisoformat(text)
    if stamp.tzinfo is None:
        stamp = stamp.replace(tzinfo=datetime.timezone.utc)
    return stamp.timestamp()


def pick(row, names):
    lowered = {k.lower().replace(' ', '').replace('_', ''): v for k, v in row.items()}
    for name in names:
        if name in lowered and lowered[name] not in (None, ''):
            return lowered[name]
    return ''


def read_rows(path):
    with open(path, newline='', encoding='utf-8', errors='replace') as f:
        head = f.read(1)
        f.seek(0)
        rows = (json.loads(line) for line in f if line.strip()) if head == '{' else csv.DictReader(f)
        out = []
        for row in rows:
            when = pick(row, TIME_KEYS)
            if when:
                out.append((seconds(when), str(pick(row, PROCESS_KEYS)).rsplit('/', 1)[-1], str(pick(row, MESSAGE_KEYS)),
                            str(pick(row, BOOT_KEYS)).upper()))
    out.sort(key=lambda r: r[0])
    return out


def anchor(rows):
    """Log seconds that correspond to uptime 0, from the first SwitchStall line, or None."""
    for at, _, text, _ in rows:
        m = STALL.search(text)
        if m:
            return at - (float(m.group(1)) + float(m.group(2)))
    return None


def report(rows, stop, bucket, offset, out):
    base = rows[0][0]
    rows = [(at - base, proc, text) for at, proc, text, _ in rows]
    if offset is None:
        found = anchor([(at + base, p, t, '') for at, p, t in rows])
        offset = None if found is None else found - base
    shift = 0.0 if offset is None else -offset
    unit = 'log s from the first record' if offset is None else 'uptime s (anchored on the first SwitchStall line)'
    out.write('%d records over %.1f s, times in %s\n' % (len(rows), rows[-1][0], unit))
    last = rows[-1][0] + shift
    out.write('last record at %.1f s; %d records after %.1f s\n' % (
        last, sum(1 for at, _, _ in rows if at + shift > stop), stop))
    buckets = Counter(int((at + shift) // bucket) for at, _, _ in rows)
    out.write('records per %d s: ' % bucket + ' '.join(
        '%d:%d' % (b * bucket, buckets[b]) for b in range(int(min(buckets)), int(max(buckets)) + 1)) + '\n')
    late = Counter(proc or '?' for at, proc, _ in rows if at + shift > stop)
    out.write('after %.1f s by process: %s\n' % (stop, ', '.join('%s %d' % kv for kv in late.most_common(8)) or 'none'))
    spans = []
    for at, proc, text in rows:
        if any(w in text for w in WATCHED):
            out.write('  %8.1f %s %s\n' % (at + shift, proc or '?', text[:200]))
            if 'SwitchStatusFile: requests' in text:
                spans.append(at)
    if len(spans) > 1:
        out.write('SwitchStatusFile gaps (s, 30 expected): %s\n' % ' '.join(
            '%.1f' % (b - a) for a, b in zip(spans, spans[1:])))


def select(rows, boot, out):
    """The records of `boot`, or None with the reason written to `out` when there are none."""
    held = Counter(r[3] or '(no Boot UUID field)' for r in rows)
    mine = [r for r in rows if r[3] == boot]
    if not mine:
        out.write('refused: no record of Boot UUID %s. The log holds %s\n' % (
            boot, ', '.join('%s: %d records' % kv for kv in held.most_common())))
        return None
    if len(mine) != len(rows):
        out.write('%d records of other boots left out (%s)\n' % (
            len(rows) - len(mine), ', '.join('%s: %d' % kv for kv in held.most_common() if kv[0] != boot)))
    return mine


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('log', help='decoded log, CSV or JSON lines')
    ap.add_argument('--boot-uuid', required=True, help='the run\'s Boot UUID, from read_status_file.py')
    ap.add_argument('--stop', type=float, default=95.1, help='uptime of the last status record, seconds')
    ap.add_argument('--bucket', type=int, default=10)
    ap.add_argument('--offset', type=float, help='log seconds from the first record at uptime 0, instead of the stall anchor')
    args = ap.parse_args(argv)
    rows = read_rows(args.log)
    if not rows:
        sys.stderr.write('no records with a time column\n')
        return 1
    rows = select(rows, args.boot_uuid.upper(), sys.stdout)
    if rows is None:
        return 2
    report(rows, args.stop, args.bucket, args.offset, sys.stdout)
    return 0


if __name__ == '__main__':
    sys.exit(main())
