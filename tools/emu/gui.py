"""How far the picture got, judged from the kernel's own statistics lines and the frame display controller A sends.

`check --until gui` prints these points. System Boot Complete and pixels are separate points: backboardd sets Boot
Complete about 3 s after SpringBoard dismissed the boot logo, and a frame can hold the logo, a spinner or a black layer
long before. The statistics lines (SwitchSched, SwitchDisplay) exist in DEVELOPMENT and DEBUG kernels only; without them
the points read `unobservable`, not `missing`. As in points.py, the machine is OLED-shaped and proves nothing about an
Erista's GPU.
"""

import re
import struct
import zlib
from collections import Counter
from collections.abc import Sequence
from dataclasses import dataclass, field
from pathlib import Path

from tools.emu import points

DIRECT, UNOBSERVABLE, MISSING = points.DIRECT, points.UNOBSERVABLE, points.MISSING

# "label[pid] base/sched mode qos bucket: N runs ..." (kernel/switch/sched/stats.h)
SCHED_ENTRY = re.compile(r'([\w.\-]+)\[(\d+)\] \d+/\d+ [^:;]*: (\d+) runs')
SCHED_LINE = re.compile(r'SwitchSched [12]/2')
BOOT_COMPLETE = re.compile(r'System Boot Complete at (\d+)\.(\d)')
BOOT_PENDING = re.compile(r'no System Boot Complete yet')
# "N ms: N DC A interrupts, N swaps R.R/s," (drivers/NativeMobileDisplay/NativeLegacyDisplay.cpp)
DISPLAY_STATS = re.compile(r'(\d+) DC A interrupts, (\d+) swaps (\d+)\.(\d)/s')
RENDER_THREADS = {
    'render-server', 'display.primary', 'raw.submit', 'raw.completion', 'raw.pool',
    'm2v.scheduler', 'm2v.queue-wait-0', 'm2v.completion', 'm2v.handlers',
}  # fmt: skip
# The points whose first sighting saves a frame, and how long after System Boot Complete a run stops (guest seconds).
SHOT_POINTS = ('display-active', 'springboard', 'boot-complete')
AFTER_BOOT_COMPLETE = 5
# A frame counts as drawn when this share of its pixels differs from its commonest colour.
DRAWN_SHARE = 0.001


def settled_after(log: Sequence[str], pattern: re.Pattern, seconds: float) -> bool:
    """True when the log runs `seconds` guest seconds past the first line matching `pattern`."""
    start = next((points.stamp(line) for line in log if pattern.search(line)), None)
    latest = max((t for t in map(points.stamp, log) if t is not None), default=None)
    return start is not None and latest is not None and latest - start >= seconds


def process_of(label: str) -> str:
    """The process a SwitchSched label stands for: backboardd's threads by role, `X.main` for X's main thread."""
    if label in RENDER_THREADS:
        return 'backboardd'
    return label[: -len('.main')] if label.endswith('.main') else label


@dataclass
class Seen:
    pids: dict[str, set[int]] = field(default_factory=dict)
    labels: set[str] = field(default_factory=set)
    runs: dict[str, int] = field(default_factory=dict)
    sched_lines: int = 0
    boot_complete: float | None = None
    boot_pending: bool = False
    display_lines: int = 0
    swaps: int = 0
    best_rate: float = 0.0


def read(log: Sequence[str]) -> Seen:
    seen = Seen()
    for line in log:
        if SCHED_LINE.search(line):
            seen.sched_lines += 1
            for label, pid, runs in SCHED_ENTRY.findall(line):
                seen.labels.add(label)
                seen.pids.setdefault(process_of(label), set()).add(int(pid))
                seen.runs[label] = max(seen.runs.get(label, 0), int(runs))
            done = BOOT_COMPLETE.search(line)
            if done:
                seen.boot_complete = float(f'{done.group(1)}.{done.group(2)}')
            seen.boot_pending |= bool(BOOT_PENDING.search(line))
        for lines, swaps, whole, tenth in DISPLAY_STATS.findall(line):
            seen.display_lines += 1
            seen.swaps += int(swaps)
            seen.best_rate = max(seen.best_rate, float(f'{whole}.{tenth}'))
    return seen


def read_png(path: Path) -> tuple[int, int, bytes]:
    """Width, height and 8-bit RGB bytes of a non-interlaced 8-bit RGB or RGBA PNG (what QEMU's screendump writes)."""
    data = path.read_bytes()
    chunks, at = {}, 8
    while at < len(data):
        size, kind = struct.unpack('>I4s', data[at : at + 8])
        chunks.setdefault(kind, b'')
        chunks[kind] += data[at + 8 : at + 8 + size]
        at += 12 + size
    width, height, depth, colour, _, _, interlace = struct.unpack('>IIBBBBB', chunks[b'IHDR'])
    if depth != 8 or colour not in (2, 6) or interlace:
        raise ValueError(f'{path}: only 8-bit RGB or RGBA without interlacing')
    step = 3 if colour == 2 else 4
    raw, stride = zlib.decompress(chunks[b'IDAT']), width * step
    out, prior = bytearray(), bytearray(stride)
    for y in range(height):
        kind, row = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1 : (y + 1) * (stride + 1)])
        for i in range(stride):
            left = row[i - step] if i >= step else 0
            up, corner = prior[i], (prior[i - step] if i >= step else 0)
            if kind == 1:
                row[i] = (row[i] + left) & 255
            elif kind == 2:
                row[i] = (row[i] + up) & 255
            elif kind == 3:
                row[i] = (row[i] + (left + up) // 2) & 255
            elif kind == 4:
                guess = left + up - corner
                near_left, near_up, near_corner = abs(guess - left), abs(guess - up), abs(guess - corner)
                if near_left <= near_up and near_left <= near_corner:
                    predicted = left
                else:
                    predicted = up if near_up <= near_corner else corner
                row[i] = (row[i] + predicted) & 255
        out += b''.join(row[x : x + 3] for x in range(0, stride, step))
        prior = row
    return width, height, bytes(out)


def frame_stats(path: Path) -> tuple[int, float]:
    """(distinct colours, share of pixels that are not the commonest colour)."""
    width, height, rgb = read_png(path)
    colours = Counter(rgb[i : i + 3] for i in range(0, len(rgb), 3))
    return len(colours), 1 - colours.most_common(1)[0][1] / (width * height)


def judge(log: Sequence[str], frame: Path | None) -> dict[str, tuple[str, str]]:
    seen = read(log)
    for name, pids in points.userspace(log)['processes'].items():
        seen.pids.setdefault(name, set()).update(pids)
    unseen = UNOBSERVABLE if not seen.sched_lines else MISSING
    result: dict[str, tuple[str, str]] = {}

    def process(name: str) -> tuple[str, str]:
        pids = sorted(seen.pids.get(name, ()))
        return (DIRECT, f'pids {pids}') if pids else (unseen, 'not named by any statistics line')

    result['backboardd'] = process('backboardd')
    result['render-server'] = (DIRECT, 'thread seen') if 'render-server' in seen.labels else (unseen, 'thread not seen')
    if not seen.display_lines:
        result['display-active'] = (UNOBSERVABLE, 'no display statistics line')
    else:
        result['display-active'] = (DIRECT if seen.swaps else MISSING, f'{seen.swaps} swaps, best {seen.best_rate}/s')
    result['springboard'] = process('SpringBoard')
    ran = seen.runs.get('SpringBoard.main')
    if ran is None:
        result['springboard-ran'] = (unseen, 'SpringBoard.main is watched only once RunningBoard makes it foreground')
    else:
        result['springboard-ran'] = (DIRECT if ran else MISSING, f'{ran} runs in its busiest window')
    if seen.boot_complete is not None:
        result['boot-complete'] = (DIRECT, f'at {seen.boot_complete} s of uptime')
    else:
        result['boot-complete'] = (MISSING if seen.boot_pending else unseen, 'no System Boot Complete yet')
    if frame is None or not frame.exists():
        result['pixels'] = (UNOBSERVABLE, 'no screen.png')
    else:
        colours, share = frame_stats(frame)
        drawn = colours > 1 and share >= DRAWN_SHARE
        result['pixels'] = (DIRECT if drawn else MISSING, f'{colours} colours, {share:.2%} off the commonest')
    loops = sorted(name for name, p in seen.pids.items() if len(p) >= points.RESTART_PIDS)
    result['no-restart'] = (MISSING, f'{", ".join(loops)} under {points.RESTART_PIDS}+ pids') if loops else (DIRECT, 'none')
    return result


def table(result: dict[str, tuple[str, str]]) -> str:
    rows = [f'{i + 1:>2}. {name:<16} {status:<13} {detail}' for i, (name, (status, detail)) in enumerate(result.items())]
    return '\n'.join(['GUI points (OLED-shaped machine, DEVELOPMENT statistics lines):', *rows])
