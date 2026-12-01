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
from collections.abc import Sequence
from dataclasses import dataclass, field
from pathlib import Path

from tools.emu import points, screen

DIRECT, IMPLIED, UNOBSERVABLE, MISSING = points.DIRECT, points.IMPLIED, points.UNOBSERVABLE, points.MISSING

# "label[pid] base/sched mode qos bucket: N runs ..." (kernel/switch/sched/stats.h)
SCHED_ENTRY = re.compile(r'([\w.\-]+)\[(\d+)\] \d+/\d+ [^:;]*: (\d+) runs')
SCHED_LINE = re.compile(r'SwitchSched [12]/2')
SCHED_PART = re.compile(r'SwitchSched ([12])/2')
BOOT_COMPLETE = re.compile(r'System Boot Complete at (\d+)\.(\d)')
BOOT_PENDING = re.compile(r'no System Boot Complete yet')
# "N ms: N DC A interrupts, N swaps R.R/s," (drivers/NativeMobileDisplay/NativeLegacyDisplay.cpp)
DISPLAY_STATS = re.compile(r'(\d+) DC A interrupts, (\d+) swaps (\d+)\.(\d)/s')
# drivers/SwitchAccelStub/SwitchAccelStubPublish.cpp, DEVELOPMENT and DEBUG builds
STUB_ARG = re.compile(r'SwitchAccelStub: switch-no-gpu (found|absent) value (\d+), (publishing|not publishing) the stub')
STUB_STATE = re.compile(
    r'SwitchAccelStub: ([\w ]+?) at (\d+) ms: state (0x[0-9a-f]+) \(registered (\d) matched (\d) inactive (\d)\), '
    r'busy (\d+), visible to matching (-?\d+)'
)
# kernel/switch/diag/stall.c: "SwitchStall: SpringBoard[26] main thread 0x10e blocked 2.3 s ...", "... idle in its run loop"
STALL_LINE = re.compile(r'SwitchStall: (SpringBoard)\[(\d+)\] main thread 0x[0-9a-f]+ (.{1,70})')
RENDER_THREADS = {
    'render-server', 'display.primary', 'raw.submit', 'raw.completion', 'raw.pool',
    'm2v.scheduler', 'm2v.queue-wait-0', 'm2v.completion', 'm2v.handlers',
}  # fmt: skip
# The points whose first sighting saves a frame, and how long after System Boot Complete a run stops (guest seconds).
SHOT_POINTS = ('display-active', 'springboard', 'boot-complete')
AFTER_BOOT_COMPLETE = 5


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
    first: dict[str, float] = field(default_factory=dict)
    stub_arg: str = ''
    stub_states: list[tuple[str, int, int, int, int]] = field(default_factory=list)  # when, ms, registered, matched, visible
    gpu_threads: dict[str, int] = field(default_factory=dict)  # label, most runs in a window
    stalls: list[tuple[float | None, str]] = field(default_factory=list)


def sched_entries(line: str) -> list[tuple[str, str, str, str]]:
    """(label, pid, runs, part) for each thread of a statistics line. A capture may join part 1/2 and 2/2 into one line,
    so each entry belongs to the last `SwitchSched N/2` marker before it; only part 2 lists the render server's GPU threads."""
    marks = list(SCHED_PART.finditer(line))
    found = []
    for i, mark in enumerate(marks):
        end = marks[i + 1].start() if i + 1 < len(marks) else len(line)
        found += [(*entry, mark.group(1)) for entry in SCHED_ENTRY.findall(line[mark.end() : end])]
    return found


def read(log: Sequence[str]) -> Seen:
    seen = Seen()
    for line in log:
        at = points.stamp(line)

        def first(name: str) -> None:
            if at is not None:
                seen.first.setdefault(name, at)

        if SCHED_LINE.search(line):
            seen.sched_lines += 1
            for label, pid, runs, part in sched_entries(line):
                seen.labels.add(label)
                if part == '2':
                    seen.gpu_threads[label] = max(seen.gpu_threads.get(label, 0), int(runs))
                first(process_of(label))
                first(label)
                seen.pids.setdefault(process_of(label), set()).add(int(pid))
                seen.runs[label] = max(seen.runs.get(label, 0), int(runs))
            done = BOOT_COMPLETE.search(line)
            if done:
                seen.boot_complete = float(f'{done.group(1)}.{done.group(2)}')
                first('boot-complete')
            seen.boot_pending |= bool(BOOT_PENDING.search(line))
        arg = STUB_ARG.search(line)
        if arg:
            seen.stub_arg = f'switch-no-gpu {arg.group(1)} (value {arg.group(2)}), {arg.group(3)} the stub'
        state = STUB_STATE.search(line)
        if state:
            seen.stub_states.append(
                (state.group(1), int(state.group(2)), int(state.group(4)), int(state.group(5)), int(state.group(8)))
            )
        stall = STALL_LINE.search(line)
        if stall:
            seen.stalls.append((at, stall.group(3)))
        for lines, swaps, whole, tenth in DISPLAY_STATS.findall(line):
            seen.display_lines += 1
            seen.swaps += int(swaps)
            if int(swaps):
                first('display-active')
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


def read_ppm(path: Path) -> tuple[int, int, bytes]:
    """Width, height and RGB bytes of a binary 8-bit PPM (QEMU's screendump without libpng)."""
    data = path.read_bytes()
    fields, at = [], 0
    while len(fields) < 4:
        while data[at : at + 1].isspace():
            at += 1
        end = at
        while end < len(data) and not data[end : end + 1].isspace():
            end += 1
        fields.append(data[at:end])
        at = end
    at += 1
    if fields[0] != b'P6' or fields[3] != b'255':
        raise ValueError(f'{path}: only binary 8-bit PPM')
    width, height = int(fields[1]), int(fields[2])
    return width, height, data[at : at + width * height * 3]


def read_frame(path: Path) -> tuple[int, int, bytes]:
    return read_ppm(path) if path.suffix == '.ppm' else read_png(path)


def find_frame(run: Path) -> tuple[Path | None, str]:
    """The frame the run saved, or why there is none (screen.txt, written when the capture failed)."""
    for name in ('screen.png', 'screen.ppm'):
        if (run / name).exists():
            return run / name, ''
    reason = run / 'screen.txt'
    return None, reason.read_text().strip() if reason.exists() else 'the run saved no frame'


def find_shots(run: Path) -> list[Path]:
    """The frames saved at the points (shot-<point>.png or .ppm), in the order the points are listed."""
    names = [f'shot-{name}{suffix}' for name in SHOT_POINTS for suffix in ('.png', '.ppm')]
    return [run / name for name in names if (run / name).exists()]


def judge_pixels(paths: Sequence[Path], why: str) -> tuple[str, str]:
    """`direct` only when some frame is neither one colour, the kernel's boot logo nor kernel console text."""
    shown = [p for p in dict.fromkeys(paths) if p.exists()]
    if not shown:
        return UNOBSERVABLE, f'no frame, so nothing was judged: {why or "none saved"}'
    kinds = [(p.name, *screen.classify(*read_frame(p))) for p in shown]
    detail = '; '.join(f'{name} {kind} ({measures})' for name, kind, measures in kinds)
    if any(kind == screen.CANDIDATE for _, kind, _ in kinds):
        return DIRECT, detail
    return MISSING, f'nothing but the kernel drew: {detail}'


def judge_stub(seen: Seen) -> tuple[tuple[str, str], tuple[str, str]]:
    """(registered, matched). Registered is the stub being in the IORegistry; matched is what IOServiceGetMatchingServices
    lists (kIOServiceMatchedState), which comes after a job that registerService only queues. Both are about the stub, not
    about what QuartzCore then renders with (`cpu-render`)."""
    if not seen.stub_arg:
        none = (UNOBSERVABLE, 'no SwitchAccelStub line (a release kernel, or one built before the line existed)')
        return none, none
    if not seen.stub_states:
        text = f'{seen.stub_arg}; no state line'
        return (MISSING, text), (MISSING, text)
    last = seen.stub_states[-1]
    registered = next((x for x in seen.stub_states if x[2]), None)
    matched = next((x for x in seen.stub_states if x[3]), None)
    seen_at = f'; last look: {last[0]} at {last[1]} ms, registered {last[2]} matched {last[3]}, {last[4]} visible'
    return (
        (DIRECT, f'registered by "{registered[0]}" at {registered[1]} ms') if registered else (MISSING, seen.stub_arg + seen_at),
        (DIRECT, f'matched by "{matched[0]}" at {matched[1]} ms') if matched else (MISSING, seen.stub_arg + seen_at),
    )


def judge_cpu_render(seen: Seen, result: dict[str, tuple[str, str]]) -> tuple[str, str]:
    """Never `direct`: no line names the renderer. `implied` needs the stub, a frame user space drew and silent GPU threads."""
    stub, pixels = result['accel-matched'][0], result['pixels'][0]
    if UNOBSERVABLE in (stub, pixels):
        return UNOBSERVABLE, f'accel-matched {stub}, pixels {pixels}'
    if stub != DIRECT or pixels != DIRECT:
        return MISSING, f'accel-matched {stub}, pixels {pixels}'
    ran = sorted(label for label, runs in seen.gpu_threads.items() if runs)
    if ran:
        return MISSING, f'render GPU threads ran: {", ".join(ran)}'
    return IMPLIED, 'stub published, a frame user space drew, no render GPU thread ran; no line names the renderer'


def judge_wait(seen: Seen) -> tuple[str, str]:
    """What SwitchStall last said about SpringBoard's main thread; information, not a pass mark."""
    if not seen.sched_lines:
        return UNOBSERVABLE, 'no statistics lines'
    if not seen.stalls:
        return MISSING, 'no SwitchStall line for SpringBoard'
    at, text = seen.stalls[-1]
    return DIRECT, f'{len(seen.stalls)} lines, last at {at:g} s: {text}'


def judge(
    log: Sequence[str], frame: Path | None, why: str = '', frames: Sequence[Path] = ()
) -> dict[str, tuple[str, str]]:
    seen = read(log)
    for name, pids in points.userspace(log)['processes'].items():
        seen.pids.setdefault(name, set()).update(pids)
    unseen = UNOBSERVABLE if not seen.sched_lines else MISSING
    result: dict[str, tuple[str, str]] = {}

    def process(name: str) -> tuple[str, str]:
        pids = sorted(seen.pids.get(name, ()))
        return (DIRECT, f'pids {pids}{when(name)}') if pids else (unseen, 'not named by any statistics line')

    def when(name: str) -> str:
        return f', first at {seen.first[name]:g} s' if name in seen.first else ''

    result['backboardd'] = process('backboardd')
    result['render-server'] = (
        (DIRECT, f'thread seen{when("render-server")}') if 'render-server' in seen.labels else (unseen, 'thread not seen')
    )
    if not seen.display_lines:
        result['display-active'] = (UNOBSERVABLE, 'no display statistics line')
    else:
        result['display-active'] = (DIRECT if seen.swaps else MISSING, f'{seen.swaps} swaps, best {seen.best_rate}/s{when("display-active")}')
    result['springboard'] = process('SpringBoard')
    ran = seen.runs.get('SpringBoard.main')
    if ran is None:
        result['springboard-ran'] = (unseen, 'SpringBoard.main is watched only once RunningBoard makes it foreground')
    else:
        result['springboard-ran'] = (DIRECT if ran else MISSING, f'{ran} runs in its busiest window')
    if seen.boot_complete is not None:
        result['boot-complete'] = (DIRECT, f'at {seen.boot_complete} s of uptime{when("boot-complete")}')
    else:
        result['boot-complete'] = (MISSING if seen.boot_pending else unseen, 'no System Boot Complete yet')
    result['pixels'] = judge_pixels([*frames, *([frame] if frame else [])], why)
    result['accel-registered'], result['accel-matched'] = judge_stub(seen)
    result['cpu-render'] = judge_cpu_render(seen, result)
    result['springboard-wait'] = judge_wait(seen)
    loops = sorted(name for name, p in seen.pids.items() if len(p) >= points.RESTART_PIDS)
    result['no-restart'] = (MISSING, f'{", ".join(loops)} under {points.RESTART_PIDS}+ pids') if loops else (DIRECT, 'none')
    return result


def table(result: dict[str, tuple[str, str]]) -> str:
    rows = [f'{i + 1:>2}. {name:<16} {status:<13} {detail}' for i, (name, (status, detail)) in enumerate(result.items())]
    return '\n'.join(['GUI points (OLED-shaped machine, DEVELOPMENT statistics lines):', *rows])


def main() -> int:
    """bazel run //tools/emu:gui -- RUN_DIR...: the points of saved runs, from their kernel.log and frame."""
    import argparse

    parser = argparse.ArgumentParser(description=main.__doc__)
    parser.add_argument('runs', nargs='+', type=Path)
    for run in parser.parse_args().runs:
        log = (run / 'kernel.log').read_text(errors='replace').splitlines()
        frame, why = find_frame(run)
        print(f'{run}:')
        print(table(judge(log, frame, why, find_shots(run))))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
