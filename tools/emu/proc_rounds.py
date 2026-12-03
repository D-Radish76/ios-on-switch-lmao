"""SwitchProc's rounds read back from a kernel log: CPU by round, which processes came and went, cut lines, one thread.

os_log writes into the msgbuf with no newline, so the records of one log run together: SwitchProc's lines, other
messages and, when the msgbuf has been read twice, the same records again. A record here starts at `SwitchProc: ` and
ends at a newline, a timestamp, the next record, another Switch* message, or the ` [cut]` mark that ends a cut line.
Any other message run straight onto a record that was not cut stays at its end; it changes no field read here unless it
begins with a hex digit right after a frame.
"""

import argparse
import re
from collections import defaultdict
from pathlib import Path

PREFIX = 'SwitchProc: '
CUT = ' [cut]'
BOUNDARY = re.compile(
    r'\n|\[\s*\d+\.\d+\]: |' + re.escape(PREFIX) + r'|Switch(?:Stall|Crash|CPU|Sched|Busy|Display)\b'
)
ROUND = re.compile(r'SwitchProc: round (\d+) at ([\d.]+) s \(([^)]*)\): (\d+) of (\d+) processes')
TASK = re.compile(r'SwitchProc: (\S+)\[(\d+)\] cpu (\d+) ms(?: \(\+(\d+) ms in ([\d.]+) s\)| \(first look\)), (\d+) threads')
THREAD = re.compile(r'SwitchProc: (\S+)\[(\d+)\] thread (0x[0-9a-f]+) ')
STATE = re.compile(r' (blocked|runnable, not run, for|running|idle in its run loop|parked)(?: ([\d.]+) s,)? cpu (\d+) ms')
FRAME = re.compile(r'dsc 0x[0-9a-f]+|main\+0x[0-9a-f]+')
CONTINUATION = re.compile(r'SwitchProc: (\S+)\[(\d+)\] thread (0x[0-9a-f]+)(?: user pc| more user frames:)')
OMITTED = re.compile(r'SwitchProc: (\S+)\[(\d+)\] (\d+) frame lines not written')
CHAIN_END = re.compile(r'chain ends: ([^;]*);')


def records(text: str) -> list[tuple[int, str]]:
    """(round, record) once each, in order. Within one round a record seen twice is one record."""
    out: list[tuple[int, str]] = []
    seen: set[tuple[int, str]] = set()
    current = 0
    for start in (m.start() for m in re.finditer(re.escape(PREFIX), text)):
        end = BOUNDARY.search(text, start + len(PREFIX))
        record = text[start : end.start() if end else len(text)].rstrip()
        cut = record.find(CUT)
        if cut >= 0:
            record = record[: cut + len(CUT)]
        if found := ROUND.match(record):
            current = int(found[1])
        if (current, record) not in seen:
            seen.add((current, record))
            out.append((current, record))
    return out


SINCE = re.compile(r'\(since ([\d.]+) s of uptime')


def tagged(text: str, prefix: str, match: str | None = None, since: float | None = None) -> list[str]:
    """Every record that starts with `prefix` (SwitchCrash, SwitchStall: SpringBoard, ...) in full, once each, in order.

    `match` keeps the records that contain it; `since` keeps a SwitchStall record that began at or after that uptime
    (its `since N s of uptime`) and the lines that follow it without one (its frames).
    """
    out: list[str] = []
    seen: set[str] = set()
    keep = True
    for start in (m.start() for m in re.finditer(re.escape(prefix), text)):
        end = BOUNDARY.search(text, start + len(prefix))
        record = text[start : end.start() if end else len(text)].rstrip()
        if record in seen:
            continue
        seen.add(record)
        if since is not None:
            began = SINCE.search(record)
            keep = float(began[1]) >= since if began else keep
            if not keep:
                continue
        if match is None or match in record:
            out.append(record)
    return out


def lines(text: str) -> list[str]:
    return [record for _, record in records(text)]


def cpu_by_round(text: str) -> dict[tuple[str, int], list[tuple[int, float, int, int | None]]]:
    """(name, pid) -> [(round, uptime s, cpu ms, ms used since the last round or None)]."""
    table: dict[tuple[str, int], list[tuple[int, float, int, int | None]]] = defaultdict(list)
    uptime = 0.0
    for current, record in records(text):
        if found := ROUND.match(record):
            uptime = float(found[2])
        elif found := TASK.match(record):
            table[(found[1], int(found[2]))].append(
                (current, uptime, int(found[3]), int(found[4]) if found[4] is not None else None)
            )
    return table


def round_times(text: str) -> dict[int, tuple[float, str]]:
    return {int(m[1]): (float(m[2]), m[3]) for _, r in records(text) if (m := ROUND.match(r))}


def lifetimes(text: str) -> list[str]:
    """Each (name, pid) with the first and last round that reported it, in the order they first appeared."""
    times = round_times(text)
    out = []
    for (name, pid), rows in cpu_by_round(text).items():
        first, last = rows[0], rows[-1]
        out.append(
            f'{name}[{pid}] rounds {first[0]} to {last[0]} ({times.get(first[0], (0.0,))[0]:.1f} to '
            f'{times.get(last[0], (0.0,))[0]:.1f} s), last cpu {last[2]} ms'
        )
    return out


def round_table(text: str) -> list[str]:
    """Per round: the time, and each process's CPU used since the round before; who appeared and who is gone."""
    times = round_times(text)
    by_round: dict[int, dict[tuple[str, int], int | None]] = defaultdict(dict)
    for key, rows in cpu_by_round(text).items():
        for number, _, _, delta in rows:
            by_round[number][key] = delta
    out = []
    previous: set[tuple[str, int]] = set()
    for number in sorted(by_round):
        here = set(by_round[number])
        parts = [
            f'{name}[{pid}] {"first" if d is None else "+" + str(d) + " ms"}'
            for (name, pid), d in sorted(by_round[number].items(), key=lambda kv: kv[0][1])
        ]
        notes = [f'new {n}[{p}]' for n, p in sorted(here - previous, key=lambda k: k[1])] if previous else []
        notes += [f'gone {n}[{p}]' for n, p in sorted(previous - here, key=lambda k: k[1])]
        out.append(
            f'round {number:2d} at {times.get(number, (0.0, ""))[0]:7.1f} s: ' + ', '.join(parts)
            + (f'   <{"; ".join(notes)}>' if notes else '')
        )
        previous = here
    return out


def cut_lines(text: str) -> list[dict[str, object]]:
    """Each cut line with what it still holds: chain hops, whether the chain ended, whether user frames were reached,
    and whether they are on a line of their own (the same round, the same thread)."""
    own: set[tuple[int, str]] = set()
    for number, record in records(text):
        if found := CONTINUATION.match(record):
            own.add((number, found[3]))
    out = []
    for number, record in records(text):
        if not record.endswith(CUT):
            continue
        found = THREAD.match(record)
        out.append(
            {
                'who': f'{found[1]}[{found[2]}] thread {found[3]}' if found else record[:40],
                'length': len(record),
                'hops': record.count(' then waits for '),
                'chain_ended': ' chain ends:' in record,
                'user_frames': ', frames' in record or 'dsc 0x' in record or 'main+0x' in record,
                'frames_line': bool(found) and (number, found[3]) in own,
            }
        )
    return out


def frame_lines_not_written(text: str) -> dict[str, int]:
    """The processes whose share of a round ran out, with how many frame lines were left out in all."""
    out: dict[str, int] = defaultdict(int)
    for _, record in records(text):
        if found := OMITTED.match(record):
            out[f'{found[1]}[{found[2]}]'] += int(found[3])
    return dict(out)


def thread_timeline(text: str, tid: str) -> list[dict[str, object]]:
    """One thread's lines in round order: uptime, state, seconds blocked, cpu, where its chain ends, its frames."""
    out = []
    uptime = 0.0
    for _, record in records(text):
        if found := ROUND.match(record):
            uptime = float(found[2])
            continue
        who = THREAD.match(record)
        if not who or who[3] != tid:
            continue
        if CONTINUATION.match(record) and out:
            out[-1]['frames'] = [*out[-1]['frames'], *FRAME.findall(record)]  # type: ignore[misc]
            out[-1]['frames_line'] = True
            continue
        state = STATE.search(record)
        end = CHAIN_END.search(record)
        out.append(
            {
                'who': f'{who[1]}[{who[2]}]',
                'uptime': uptime,
                'state': state[1] if state else '?',
                'seconds': float(state[2]) if state and state[2] else None,
                'cpu_ms': int(state[3]) if state else None,
                'chain_end': end[1] if end else None,
                'frames': FRAME.findall(record),
                'cut': record.endswith(CUT),
                'frames_line': False,
            }
        )
    return out


def timeline_report(text: str, tid: str) -> str:
    rows = thread_timeline(text, tid)
    out = [f'thread {tid}: {len(rows)} lines']
    for r in rows:
        waited = f"{r['seconds']} s" if r['seconds'] is not None else '-'
        out.append(
            f"  {r['who']} at {r['uptime']:7.1f} s  {r['state']} {waited}  cpu {r['cpu_ms']} ms"
            f"  chain ends: {r['chain_end'] or 'not written'}{'  [cut]' if r['cut'] else ''}"
        )
        out.append('    ' + ' '.join(r['frames']))  # type: ignore[arg-type]
    return '\n'.join(out)


def rounds_report(text: str, first: int, last: int) -> str:
    """Every record of rounds first to last, as written."""
    return '\n'.join(record for number, record in records(text) if first <= number <= last)


def report(text: str) -> str:
    out = ['processes:'] + ['  ' + line for line in lifetimes(text)] + ['rounds:'] + ['  ' + r for r in round_table(text)]
    cut = cut_lines(text)
    out.append(f'{len(cut)} cut lines')
    for entry in cut:
        out.append(
            f"  {entry['who']}: {entry['length']} characters, {entry['hops']} hops, "
            f"chain ended {'yes' if entry['chain_ended'] else 'no'}, user frames {'yes' if entry['user_frames'] else 'no'}"
            + (', frames on their own line' if entry['frames_line'] else '')
        )
    for who, count in frame_lines_not_written(text).items():
        out.append(f'{who}: {count} frame lines not written')
    return '\n'.join(out)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('log', type=Path)
    parser.add_argument('thread', nargs='?', help='a thread id such as 0x338: its lines by round')
    parser.add_argument('--rounds', help='FIRST:LAST: every record of those rounds')
    parser.add_argument('--records', help='every record that starts with this text, in full: SwitchCrash, "SwitchStall: SpringBoard"')
    parser.add_argument('--match', help='with --records: only records that contain this text, such as [127]')
    parser.add_argument('--since', type=float, help='with --records: SwitchStall records that began at or after this uptime')
    args = parser.parse_args()
    log = args.log.read_text(errors='replace')
    if args.records:
        found = tagged(log, args.records, args.match, args.since)
        print(f'{len(found)} records')
        print('\n'.join(found))
    elif args.rounds:
        low, _, high = args.rounds.partition(':')
        print(rounds_report(log, int(low), int(high or low)))
    elif args.thread:
        print(timeline_report(log, args.thread))
    else:
        print(report(log))
