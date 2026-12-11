#!/usr/bin/env python3
"""Reads the status files a debug kernel keeps on the Data volume (kernel/switch/diag/save.h has the layout).

    read_status_file.py OUT_DIR/Switch                 both files of a card run, as a timeline per boot
    read_status_file.py status-0.bin --body first-crash
    read_status_file.py OUT_DIR/Switch --body 12       the body of record 12 (--body all prints every body)

A file is 128 slots of 8 KiB. A slot that does not check out (bad CRC, cut short, not a record) is reported and skipped;
the records around it are still read. Exit status: 0 when a record was read, 1 when none was, 2 on a usage error.
"""

import argparse
import re
import struct
import sys
import zlib
from pathlib import Path

SLOT_BYTES = 8192
SLOTS = 128
HEADER_BYTES = 256
BODY_MAX = SLOT_BYTES - HEADER_BYTES
PINS = 4
MAGIC = b'SWSTAT01'
HEADER = struct.Struct('<8sII6I3Q2I8I3i3I40s40s7I20x')
CRC_OFFSET = 64

FIELDS = (
    'magic', 'version', 'header_bytes', 'seq', 'slot', 'body_bytes', 'reason', 'boot_no', 'flags',
    'uptime_ms', 'publish_ms', 'boot_complete_ms', 'crc', 'looks',
    'requests', 'ok', 'failed', 'shorts', 'event_writes', 'ring_wraps', 'dropped', 'consecutive_fails',
    'last_errno', 'last_fsync', 'last_stage', 'max_io_ms', 'last_io_ms', 'retry_ms', 'boot_uuid', 'kernel_uuid',
    'io_wait_us', 'io_open_us', 'io_write_us', 'io_fsync_us', 'io_close_us', 'io_cpu_us', 'io_runq_us',
)
VERSIONS = (1, 2)  # 1 is run 6's: the phase words are zero there and are shown as unknown

REASONS = ((0x01, 'first'), (0x02, 'first-crash'), (0x04, 'first-exit'), (0x08, 'boot-complete'), (0x10, 'periodic'),
           (0x20, 'crash'), (0x40, 'exit'))
PIN_BY_NAME = {'first': 0, 'first-crash': 1, 'first-exit': 2, 'boot-complete': 3}
STAGES = {0: '-', 1: 'read', 2: 'open', 3: 'write', 4: 'fsync', 5: 'close'}
assert HEADER.size == HEADER_BYTES


class Record:
    def __init__(self, file, index, raw, fields):
        self.file = file
        self.index = index
        self.__dict__.update(fields)
        self.body = raw[HEADER_BYTES:HEADER_BYTES + fields['body_bytes']].decode('utf-8', 'replace')

    @property
    def reasons(self):
        return '+'.join(name for bit, name in REASONS if self.reason & bit) or '?'


def check_slot(raw):
    """(verdict, fields): 'empty', 'ok', 'short', 'magic', 'length' or 'crc'."""
    if len(raw) < SLOT_BYTES:
        return ('empty' if not any(raw) else 'short'), None
    if not any(raw):
        return 'empty', None
    fields = dict(zip(FIELDS, HEADER.unpack_from(raw)))
    fields['boot_uuid'] = fields['boot_uuid'].split(b'\0', 1)[0].decode('ascii', 'replace')
    fields['kernel_uuid'] = fields['kernel_uuid'].split(b'\0', 1)[0].decode('ascii', 'replace')
    if fields['magic'] != MAGIC or fields['version'] not in VERSIONS:
        return 'magic', None
    if fields['header_bytes'] != HEADER_BYTES or fields['body_bytes'] > BODY_MAX:
        return 'length', None
    zeroed = raw[:CRC_OFFSET] + b'\0\0\0\0' + raw[CRC_OFFSET + 4:SLOT_BYTES]
    if zlib.crc32(zeroed) != fields['crc']:
        return 'crc', None
    return 'ok', fields


class Scan:
    def __init__(self, path):
        self.path = path
        self.records = []
        self.bad = []     # (slot, verdict)
        self.empty = 0
        self.notes = []
        data = path.read_bytes()
        if len(data) % SLOT_BYTES:
            self.notes.append('file ends inside a slot (%d bytes; a write was cut short)' % len(data))
        for slot in range((len(data) + SLOT_BYTES - 1) // SLOT_BYTES):
            raw = data[slot * SLOT_BYTES:(slot + 1) * SLOT_BYTES]
            verdict, fields = check_slot(raw)
            if verdict == 'ok':
                if fields['slot'] != slot:
                    self.notes.append('slot %d holds a record that says slot %d' % (slot, fields['slot']))
                self.records.append(Record(path.name, slot, raw, fields))
            elif verdict == 'empty':
                self.empty += 1
            else:
                self.bad.append((slot, verdict))
        if len(data) > SLOTS * SLOT_BYTES:
            self.notes.append('file is longer than %d slots' % SLOTS)
        self.records.sort(key=lambda r: (r.boot_uuid, r.seq))
        self.check_runs()

    def check_runs(self):
        boots = {(r.boot_no, r.boot_uuid) for r in self.records}
        if len({n for n, _ in boots}) > 1:
            self.notes.append('records of more than one boot number: %s' % sorted(boots))
        if len({u for _, u in boots}) > 1:
            self.notes.append('records of more than one boot UUID: %s' % sorted({u for _, u in boots}))
        seqs = sorted(r.seq for r in self.records)
        if len(seqs) != len(set(seqs)):
            self.notes.append('the same record number twice')
        if seqs:
            lost = sorted(set(range(seqs[0], seqs[-1] + 1)) - set(seqs))
            if lost:
                self.notes.append('records %s are missing (overwritten by the ring, or hurt)' % lost)


def load(paths):
    files = []
    for arg in paths:
        p = Path(arg)
        files += sorted(p.glob('status-*.bin')) if p.is_dir() else [p]
    return [Scan(p) for p in files]


def last_health(scan):
    last = max(scan.records, key=lambda r: r.seq)
    return ('writer as the last record saw it: %d requests, %d ok, %d failed, %d short, in a row %d, last errno %d at %s, '
            'fsync %d, io %d ms (longest %d), retry in %d ms, %d events dropped' %
            (last.requests, last.ok, last.failed, last.shorts, last.consecutive_fails, last.last_errno,
             STAGES.get(last.last_stage, str(last.last_stage)), last.last_fsync, last.last_io_ms, last.max_io_ms,
             last.retry_ms, last.dropped))


def print_scan(scan, out):
    out.write('%s: %d records, %d empty slots, %d unreadable\n' % (scan.path, len(scan.records), scan.empty, len(scan.bad)))
    for slot, verdict in scan.bad:
        out.write('  slot %3d unreadable: %s\n' % (slot, {'crc': 'CRC does not match (cut short or damaged)',
                                                          'short': 'cut short at the end of the file',
                                                          'magic': 'not a record', 'length': 'bad length'}[verdict]))
    for note in scan.notes:
        out.write('  note: %s\n' % note)
    if not scan.records:
        return
    first = scan.records[0]
    out.write('  boot %d, boot UUID %s, kernel UUID %s\n' % (first.boot_no, first.boot_uuid, first.kernel_uuid))
    out.write('  %s\n' % last_health(scan))
    out.write('  %4s %4s %9s %-22s %8s %8s %6s %s\n' % ('seq', 'slot', 'uptime s', 'reason', 'prev io', 'max io', 'lag', 'note'))
    for r in scan.records:
        flag = ' cut' if r.flags & 1 else ''
        done = ' boot complete at %.1f s' % (r.boot_complete_ms / 1000) if r.boot_complete_ms else ''
        out.write('  %4d %4d %9.1f %-22s %6d ms %6d ms %4d ms looks %d%s%s\n' %
                  (r.seq, r.slot, r.uptime_ms / 1000, r.reasons, r.last_io_ms, r.max_io_ms, r.uptime_ms - r.publish_ms, r.looks,
                   flag, done))
    print_phases(scan, out)
    print_load(scan, out)


def print_phases(scan, out):
    """How the request before each record divided, in ms. Version 1 records (run 6) do not have them."""
    rows = [r for r in scan.records if r.version >= 2]
    if not rows:
        return
    out.write('  the request before each record, ms: wait for the writer, open, writes, fsync, close; its own CPU time and time '
              'on a run queue (wall time not in any of these was sleeping)\n')
    out.write('  %4s %9s %8s %8s %8s %8s %8s %8s %8s\n' % ('seq', 'io', 'wait', 'open', 'write', 'fsync', 'close', 'cpu', 'runq'))
    for r in rows:
        out.write('  %4d %9d %8.1f %8.1f %8.1f %8.1f %8.1f %8.1f %8.1f\n' % (
            r.seq, r.last_io_ms, r.io_wait_us / 1000, r.io_open_us / 1000, r.io_write_us / 1000, r.io_fsync_us / 1000,
            r.io_close_us / 1000, r.io_cpu_us / 1000, r.io_runq_us / 1000))


PROC = re.compile(r'^PROC (\S+) (\d+) CPU (\d+)(?: MS \+(\d+) IN (\d+))? ?(FIRST )?MS$', re.M)
SD = re.compile(r'^SD RQ (\d+) MIB (\d+) BUSY (\d+) OF (\d+) MS MAXLAT (\d+) US ERR (\d+)$', re.M)
FEWHY = re.compile(r'^FEWHY (\d+)$', re.M)
WHY = ((1, 'vsync armed'), (2, 'flip pending'), (4, 'flip replaced'), (8, 'copy drawing'), (16, 'frame held'),
       (32, 'kick deferred'), (64, 'present deferred'))


def print_load(scan, out):
    """What each record's LOAD lines say: process CPU, the card's busy share, why the display wants its frame end."""
    shown = False
    for r in scan.records:
        procs = PROC.findall(r.body)
        sd = SD.search(r.body)
        why = FEWHY.search(r.body)
        if not (procs or sd or why):
            continue
        if not shown:
            out.write('  load at each record\n')
            shown = True
        parts = []
        for name, pid, cpu, delta, span, first in procs:
            parts.append('%s[%s] cpu %s ms%s' % (name, pid, cpu, ' (+%s in %s ms)' % (delta, span) if delta else ' (first look)'))
        if sd:
            rq, mib, busy, wall, lat, err = (int(x) for x in sd.groups())
            parts.append('SD %d requests %d MiB busy %d of %d ms (%d%%) longest %d us errors %d' % (
                rq, mib, busy, wall, busy * 100 // wall if wall else 0, lat, err))
        if why:
            bits = int(why.group(1))
            parts.append('frame end wanted by: %s' % (', '.join(n for b, n in WHY if bits & b) or 'nothing'))
        out.write('  %4d %5.1f s  %s\n' % (r.seq, r.uptime_ms / 1000, '; '.join(parts)))


def pick(scans, which):
    records = [r for s in scans for r in s.records]
    if which == 'all':
        return sorted(records, key=lambda r: (r.boot_uuid, r.seq))
    if which in PIN_BY_NAME:
        return [r for r in records if r.slot == PIN_BY_NAME[which]]
    if which.isdigit():
        return [r for r in records if r.seq == int(which)]
    return []


def main(argv=None, out=sys.stdout):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('paths', nargs='+', help='status files, or the folder that holds them')
    parser.add_argument('--body', metavar='WHICH', help='first, first-crash, first-exit, boot-complete, a record number or all')
    args = parser.parse_args(argv)
    scans = load(args.paths)
    if not scans:
        sys.stderr.write('no status-*.bin in %s\n' % ' '.join(args.paths))
        return 2
    if args.body is None:
        for scan in scans:
            print_scan(scan, out)
    else:
        chosen = pick(scans, args.body)
        if not chosen:
            sys.stderr.write('no such record: %s\n' % args.body)
            return 1
        for r in chosen:
            out.write('== %s record %d, slot %d, %s, boot %d (%s), %.1f s\n%s\n' %
                      (r.file, r.seq, r.slot, r.reasons, r.boot_no, r.boot_uuid, r.uptime_ms / 1000, r.body))
    return 0 if any(s.records for s in scans) else 1


if __name__ == '__main__':
    sys.exit(main())
