"""SwitchProc's rounds read back from a kernel log: the CPU of each process by round, and which lines were cut."""

import re
import sys
from collections import defaultdict
from pathlib import Path

ROUND = re.compile(r'SwitchProc: round (\d+) at ([\d.]+) s \(([^)]*)\): (\d+) of (\d+) processes')
TASK = re.compile(r'SwitchProc: (\S+)\[(\d+)\] cpu (\d+) ms(?: \(\+(\d+) ms in ([\d.]+) s\)| \(first look\)), (\d+) threads')
THREAD = re.compile(r'SwitchProc: (\S+)\[(\d+)\] thread (0x[0-9a-f]+) ')
CUT = ' [cut]'


def lines(text: str) -> list[str]:
    """The SwitchProc lines once each, in order: the log can hold a line twice (a replayed msgbuf)."""
    seen: set[str] = set()
    out = []
    for raw in text.splitlines():
        at = raw.find('SwitchProc: ')
        if at < 0 or raw[at:] in seen:
            continue
        seen.add(raw[at:])
        out.append(raw[at:])
    return out


def cpu_by_round(text: str) -> dict[tuple[str, int], list[tuple[int, float, int, int | None]]]:
    """(name, pid) -> [(round, uptime s, cpu ms, ms used since the last round or None)]."""
    table: dict[tuple[str, int], list[tuple[int, float, int, int | None]]] = defaultdict(list)
    current, uptime = 0, 0.0
    for line in lines(text):
        if found := ROUND.match(line):
            current, uptime = int(found[1]), float(found[2])
        elif found := TASK.match(line):
            table[(found[1], int(found[2]))].append(
                (current, uptime, int(found[3]), int(found[4]) if found[4] is not None else None)
            )
    return table


def cut_lines(text: str) -> list[dict[str, object]]:
    """Each cut line with what it still holds: chain hops, whether user frames were reached."""
    out = []
    for line in lines(text):
        if not line.endswith(CUT):
            continue
        found = THREAD.match(line)
        out.append(
            {
                'who': f'{found[1]}[{found[2]}] thread {found[3]}' if found else line[:40],
                'length': len(line),
                'hops': line.count(' then waits for '),
                'chain_ended': ' chain ends:' in line,
                'user_frames': ', frames' in line or 'dsc 0x' in line or 'main+0x' in line,
            }
        )
    return out


def report(text: str) -> str:
    out = []
    for (name, pid), rows in sorted(cpu_by_round(text).items(), key=lambda kv: kv[0][1]):
        out.append(f'{name}[{pid}]')
        out.extend(
            f'  round {r:3d} at {t:7.1f} s  cpu {cpu:7d} ms  ' + (f'+{d} ms' if d is not None else 'first look')
            for r, t, cpu, d in rows
        )
    cut = cut_lines(text)
    out.append(f'{len(cut)} cut lines')
    for entry in cut:
        out.append(
            f"  {entry['who']}: {entry['length']} characters, {entry['hops']} hops, "
            f"chain ended {'yes' if entry['chain_ended'] else 'no'}, user frames {'yes' if entry['user_frames'] else 'no'}"
        )
    return '\n'.join(out)


if __name__ == '__main__':
    print(report(Path(sys.argv[1]).read_text(errors='replace')))
