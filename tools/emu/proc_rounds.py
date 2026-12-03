"""SwitchProc's rounds read back from a kernel log: CPU by round, which processes came and went, cut lines, one thread.

os_log writes into the msgbuf with no newline, so the records of one log run together: SwitchProc's lines, other
messages and, when the msgbuf has been read twice, the same records again. A record here starts at `SwitchProc: ` and
ends at a newline, a timestamp, the next record, another Switch* message, or the ` [cut]` mark that ends a cut line.
Any other message run straight onto a record that was not cut stays at its end; it changes no field read here unless it
begins with a hex digit right after a frame.
"""

import argparse
import os
import re
import sys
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
USER_LINE = re.compile(r'SwitchProc: (\S+)\[(\d+)\] thread (0x[0-9a-f]+) user pc')
MORE_LINE = re.compile(r'SwitchProc: (\S+)\[(\d+)\] thread (0x[0-9a-f]+) more user frames:')
CONTINUATION = re.compile(r'SwitchProc: (\S+)\[(\d+)\] thread (0x[0-9a-f]+)(?: user pc| more user frames:)')
OMITTED = re.compile(r'SwitchProc: (\S+)\[(\d+)\] (\d+) frame lines not written')
CHAIN_END = re.compile(r'chain ends: ([^;]*);')


def frames_of(record: str) -> list[str]:
    """The addresses in a record that are whole. A cut record's last address may have lost its end to the mark that
    replaced the end of the buffer, so it is not counted."""
    found = list(FRAME.finditer(record))
    if found and record.endswith(CUT) and found[-1].end() == len(record) - len(CUT):
        found.pop()
    return [m[0] for m in found]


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
        if found := USER_LINE.match(record):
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
                'user_frames': ', frames' in record or bool(frames_of(record)),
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
            out[-1]['frames'] = [*out[-1]['frames'], *frames_of(record)]  # type: ignore[misc]
            out[-1]['more_line' if MORE_LINE.match(record) else 'frames_line'] = True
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
                'frames': frames_of(record),
                'cut': record.endswith(CUT),
                'frames_line': False,
                'more_line': False,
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


def interesting_threads(text: str, name: str, few: int = 3) -> list[str]:
    """Thread ids of the processes called `name` (by prefix): the `few` that waited longest and the `few` that used the
    most CPU, which differ from run to run, so they are not worth writing down in advance."""
    longest: dict[str, float] = {}
    busiest: dict[str, int] = {}
    for _, record in records(text):
        who = THREAD.match(record)
        state = STATE.search(record)
        if not who or not state or not who[1].startswith(name):
            continue
        longest[who[3]] = max(longest.get(who[3], 0.0), float(state[2] or 0))
        busiest[who[3]] = max(busiest.get(who[3], 0), int(state[3]))
    top = lambda table: [k for k, _ in sorted(table.items(), key=lambda kv: -kv[1])[:few]]  # noqa: E731
    return list(dict.fromkeys(top(longest) + top(busiest)))


def tids_of(text: str, name: str) -> list[str]:
    """Every thread id of the processes whose name contains `name`, in the order first reported."""
    out: dict[str, None] = {}
    for _, record in records(text):
        if (who := THREAD.match(record)) and name in who[1]:
            out[who[3]] = None
    return list(out)


WAITS_FOR = re.compile(r'waits for (\S*?)\[(\d+)\] thread (0x[0-9a-f]+)')


def waits_for(text: str, name: str) -> list[str]:
    """Which thread of `name` waits for which thread of which pid, the uptimes of the first and the last round seen."""
    seen: dict[tuple[str, str, str], list[float]] = {}
    uptime = 0.0
    for _, record in records(text):
        if found := ROUND.match(record):
            uptime = float(found[2])
        elif (who := THREAD.match(record)) and name in who[1] and not CONTINUATION.match(record):
            for hop in WAITS_FOR.finditer(record):
                seen.setdefault((who[3], f'{hop[1]}[{hop[2]}]', hop[3]), []).append(uptime)
    return [
        f'{tid} waits for {pid} thread {other}: {len(at)} rounds, {at[0]:.1f} s to {at[-1]:.1f} s'
        for (tid, pid, other), at in seen.items()
    ]


def rounds_with(text: str, name: str) -> list[str]:
    """The rounds that have a record of a process whose name contains `name`, with their uptime, as the watched
    process shows them: one early round and then the rounds from 350 s."""
    times = round_times(text)
    found = sorted({number for number, record in records(text) if re.search(rf'{re.escape(name)}\S*\[\d+\]', record)})
    return [f'round {n} at {times[n][0]:.1f} s' if n in times else f'round {n}' for n in found]


def addresses(found: list[str]) -> list[str]:
    """The whole addresses of these records, each once, in the order they first appear."""
    out: dict[str, None] = {}
    for record in found:
        out.update(dict.fromkeys(frames_of(record)))
    return list(out)


STALL_BEGIN = re.compile(r'main thread (0x[0-9a-f]+) blocked ([\d.]+) s \(since ([\d.]+) s of uptime')
STALL_END = re.compile(r'main thread (0x[0-9a-f]+) ran again ([\d.]+) s after it (blocked|was made runnable)')


def follow(text: str, needle: str, process: str = 'SpringBoard') -> list[str]:
    """One timeline of a frame (such as main+0x81e90) against SpringBoard's waits, by uptime.

    A thread is reported as holding the frame in the rounds where its record (with the line of its frames) has it, and as
    having left when a later record of the same thread does not. SwitchProc prints a thread again only when it changed,
    so a thread that is not in a round is not shown to have left: only a record without the frame says so.
    """
    times = round_times(text)
    joined: dict[tuple[int, str], list[str]] = {}
    order: list[tuple[int, str]] = []
    for number, record in records(text):
        if (found := THREAD.match(record)) is None:
            continue
        key = (number, found[3])
        if key not in joined:
            joined[key] = []
            order.append(key)
        joined[key].append(record)
    events: list[tuple[float, int, str]] = []
    holding: dict[str, str] = {}
    for number, tid in order:
        group = joined[(number, tid)]
        main = group[0]
        who = THREAD.match(main)
        state = STATE.search(main)
        label = f'{who[1]}[{who[2]}] thread {tid} ' + (f'{state[1]} {state[2] or "-"} s' if state else '?')  # type: ignore[index]
        at = times.get(number, (0.0, ''))[0]
        has = any(frame == needle for r in group for frame in frames_of(r))
        if has and tid not in holding:
            events.append((at, 1, f'round {number}: {label} has {needle}'))
        elif has:
            events.append((at, 1, f'round {number}: {label} still has {needle}'))
        elif tid in holding and state:
            events.append((at, 1, f'round {number}: {label} no longer has {needle}'))
        if has:
            holding[tid] = label
        elif tid in holding and state:
            del holding[tid]
    begun = None
    for record in tagged(text, f'SwitchStall: {process}'):
        if found := STALL_BEGIN.search(record):
            begun = float(found[3])
            events.append((begun, 0, f'{process} main thread {found[1]} began a wait (first seen at {found[2]} s)'))
        elif (found := STALL_END.search(record)) and begun is not None:
            events.append((begun + float(found[2]), 0, f'{process} main thread {found[1]} ran again (about {begun + float(found[2]):.1f} s)'))
    return [f'{at:7.1f} s  {text_}' for at, _, text_ in sorted(events)]


def round_range(text: str, spec: str) -> tuple[int, int]:
    """FIRST:LAST, FIRST (one round), FIRST: (to the end) or last:N (the last N rounds that exist)."""
    numbers = sorted(round_times(text))
    low, _, high = spec.partition(':')
    if low == 'last':
        count = int(high)
        return (numbers[-count] if len(numbers) >= count else (numbers[0] if numbers else 0)), (numbers[-1] if numbers else 0)
    return int(low), (int(high) if high else (numbers[-1] if numbers and ':' in spec else int(low)))


def rounds_report(text: str, first: int, last: int, match: str | None = None) -> str:
    """Every record of rounds first to last, as written; with `match`, only the records that contain it."""
    return '\n'.join(
        record for number, record in records(text) if first <= number <= last and (match is None or match in record)
    )


def pids_of(text: str, name: str) -> list[int]:
    """Process ids, in the order first reported, of the processes whose name contains `name`.

    A name is the kernel's: at most 16 characters, so `datami` finds both datamigrator and com.apple.datami.
    """
    return [pid for (who, pid) in cpu_by_round(text) if name in who]


CRASH_HEAD = re.compile(r'SwitchCrash: ?(\S+)\[(\d+)\] (?!more user frames)')
CRASH_MORE = re.compile(r'SwitchCrash: ?(\S+)\[(\d+)\] more user frames')


def crash_groups(text: str) -> list[list[str]]:
    """Each crash with every SwitchCrash record that belongs to it.

    The kernel prints the header (`name[pid] signal ...`), then the registers, the frames and the `far` address with no
    pid, then `more user frames` with it. A record without a pid belongs to the header before it, a `more user frames`
    record to the open crash of the same pid. The records of two processes that crash together can interleave, which
    this cannot tell apart.
    """
    groups: list[list[str]] = []
    for record in tagged(text, 'SwitchCrash'):
        more = CRASH_MORE.match(record)
        if CRASH_HEAD.match(record) or (more and not (groups and f'[{more[2]}]' in groups[-1][0])):
            groups.append([record])
        elif groups:
            groups[-1].append(record)
    return groups


def crash_report(text: str, match: str | None = None) -> list[str]:
    """The crashes whose header contains `match` (all when None), each with its records, a blank line between."""
    chosen = [g for g in crash_groups(text) if match is None or match in g[0]]
    return ['\n'.join(g) + '\n' for g in chosen]


def mentions(text: str, name: str) -> list[str]:
    """Which pids of `name` appear in any Switch record, as `name[pid]`, and in how many records of which kind."""
    kinds: dict[int, dict[str, int]] = {}
    for segment in re.split(r'\n|(?=Switch(?:Proc|Stall|Crash|CPU|Sched|Busy|Display)\b)', text):
        kind = segment.split(':', 1)[0] if segment.startswith('Switch') else 'other'
        for pid in {int(m[1]) for m in re.finditer(rf'{re.escape(name)}\S*?\[(\d+)\]', segment)}:
            by = kinds.setdefault(pid, {})
            by[kind] = by.get(kind, 0) + 1
    return [f'{name}[{pid}]: ' + ', '.join(f'{k} {n}' for k, n in sorted(by.items())) for pid, by in kinds.items()]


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


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('log', type=Path)
    parser.add_argument('thread', nargs='?', help='a thread id such as 0x338: its lines by round')
    parser.add_argument('--rounds', help='FIRST:LAST, FIRST: or last:N: every record of those rounds (with --match, only those that contain it)')
    parser.add_argument('--records', help='every record that starts with this text, in full: SwitchCrash, "SwitchStall: SpringBoard"')
    parser.add_argument('--match', help='with --records: only records that contain this text, such as [127]')
    parser.add_argument('--crashes', nargs='?', const='', metavar='NAME', help='every crash whose header has NAME (all when empty) with the records that follow it; with --addresses, the addresses of those')
    parser.add_argument('--mentions', help='NAME: which pids of NAME appear in any record, and in how many')
    parser.add_argument('--rounds-of', dest='rounds_of', help='NAME: the rounds that have a record of a process called NAME, with their uptime')
    parser.add_argument('--tids', help='NAME: every thread id of the processes called NAME, in the order first reported')
    parser.add_argument('--waits', help='NAME: which thread of NAME waits for which thread of which pid, with the uptimes it was seen')
    parser.add_argument('--pids', help='NAME: the process ids of the processes whose name starts with it, in the order first reported')
    parser.add_argument('--threads', help='NAME: the thread ids of that process worth looking at (longest waits, most CPU)')
    parser.add_argument('--addresses', action='store_true', help='print only the whole addresses of the records chosen, once each')
    parser.add_argument('--follow', help='a frame such as main+0x81e90: which threads hold it by round, with SpringBoard\'s waits')
    parser.add_argument('--since', type=float, help='with --records: SwitchStall records that began at or after this uptime')
    args = parser.parse_args(argv)
    log = args.log.read_text(errors='replace')
    if args.crashes is not None:
        shown = crash_report(log, args.crashes or None)
        print('\n'.join(addresses(shown)) if args.addresses else f'{len(shown)} crashes\n' + '\n'.join(shown))
    elif args.rounds_of:
        print('\n'.join(rounds_with(log, args.rounds_of)) or f'no round has a record of {args.rounds_of}')
    elif args.mentions:
        print('\n'.join(mentions(log, args.mentions)) or f'no record names {args.mentions}')
    elif args.tids:
        print(' '.join(tids_of(log, args.tids)))
    elif args.waits:
        print('\n'.join(waits_for(log, args.waits)) or f'no thread of {args.waits} waits for another thread')
    elif args.pids:
        print(' '.join(map(str, pids_of(log, args.pids))))
    elif args.threads:
        print(','.join(interesting_threads(log, args.threads)))
    elif args.follow:
        print('\n'.join(follow(log, args.follow)))
    elif args.records:
        found = tagged(log, args.records, args.match, args.since)
        print('\n'.join(addresses(found)) if args.addresses else f'{len(found)} records\n' + '\n'.join(found))
    elif args.rounds:
        chosen = rounds_report(log, *round_range(log, args.rounds), args.match)
        print('\n'.join(addresses(chosen.split('\n'))) if args.addresses else chosen)
    elif args.thread:
        if args.addresses:
            print('\n'.join(dict.fromkeys(a for row in thread_timeline(log, args.thread) for a in row['frames'])))  # type: ignore[union-attr]
        else:
            print(timeline_report(log, args.thread))
    else:
        print(report(log))
    return 0


if __name__ == '__main__':
    try:
        code = main()
        sys.stdout.flush()
    except BrokenPipeError:
        # the reader (head, sed -n 1p) closed first: that is its answer, not an error
        os.dup2(os.open(os.devnull, os.O_WRONLY), sys.stdout.fileno())
        code = 0
    raise SystemExit(code)
