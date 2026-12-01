"""Boot to a milestone on the emulator and fail on the way there: a gate for the batch builds.

    bazel run //tools/emu:check -- --kind=ios17|ios27 [--until launchd] [--timeout 600] [boot.py's options]

Exits 0 once the kernel log shows the milestone, 1 on a panic (its line printed), 2 when the time runs out first (the
last kernel lines printed), 3 when the kernel runs but no log line comes out of it (what the reader found printed),
4 when the `gpu` milestone's checks fail (gpucheck.py). The run directory is kept as boot.py writes it.

`--until gui` runs past Early boot complete for --hold guest seconds (or until System Boot Complete is 5 s old), saves
`shot-<point>.png` when each GUI point first appears, prints gui.py's points and exits 0 when the last frame has
something drawn, 5 when no frame could be saved (PNG, then PPM; screen.txt says why) so the pixels were not judged.
"""

import argparse
import json
import re
import sys
import time
from collections.abc import Callable, Sequence
from dataclasses import dataclass, field
from pathlib import Path

from tools.emu import boot, gpucheck, gui, msgbuf, points, report
from tools.emu.monitor import Monitor

MILESTONES = {
    'cores': r'ArmCpu: 3 of 3 secondary cores running',
    'display': r'SwitchDisplay: vsync from the DC A vblank interrupt',
    'sd': r'SwitchSD: ADMA2 on',
    'root': r'BSD root: ',
    # A process named after its exec: until launchd runs, pid 1 is init and its mounts are the kernel's.
    'launchd': points.LAUNCHD_LINE.pattern,
    # launchd's own System Event once its early boot tasks are done: it mapped the shared cache and ran them, which
    # the `launchd` line above, printed from launchd's first dyld calls, does not show.
    'early-boot': points.EARLY_BOOT_LINE.pattern,
}
PANIC_TEXT = (report.RAMOOPS[0] + 0x180000, 0x80000)
# Polls (3 s apart) with a core in the kernel and still no log line before check stops: a booting kernel logs from
# its first second, so a run this quiet has a log reader that cannot reach it, or a kernel that stopped before printing.
QUIET_POLLS = 10


Finder = Callable[[Sequence[str]], str | None]


def first_match(pattern: re.Pattern) -> Finder:
    return lambda log: next((line for line in log if pattern.search(line)), None)


@dataclass
class Watch:
    run: Path
    kernel: Path | None
    reach: Finder
    fail: Finder = lambda _: None
    panic: str | None = None
    reached: str | None = None
    failed: str | None = None
    log: list[str] = field(default_factory=list)
    ring: msgbuf.Ring | None = None
    quiet: int = 0
    evidence: points.Evidence = field(default_factory=points.Evidence)
    observe: bool = False
    hold: float = 0
    held: bool = False
    early: Finder = lambda _: None
    shots: dict[str, Path] = field(default_factory=dict)
    failed_shots: dict[str, str] = field(default_factory=dict)
    shoot: bool = False

    def __call__(self, monitor: Monitor) -> bool:
        text = self.run / 'panic-text.raw'
        monitor.command('pmemsave', val=PANIC_TEXT[0], size=PANIC_TEXT[1], filename=str(text))
        self.panic = report.panic_text(text.read_bytes())
        text.unlink()
        registers = monitor.human('info registers -a')
        ring = msgbuf.read(monitor, self.kernel, registers)
        if ring:
            # Kept across polls: a small ring (a release kernel's 16 KiB) can wrap past a milestone between two.
            self.ring, self.log = ring, sorted(set(self.log).union(report.kernel_log(ring.data)))
        if not self.log and msgbuf.kernel_cpu(registers) is not None:
            self.quiet += 1
        if self.observe:
            self.evidence.add(self.log, self.panic, points.read_records(monitor, self.kernel, registers))
        self.reached = self.reach(self.log)
        self.failed = self.fail(self.log)
        if self.shoot:
            self.shot(monitor)
        if self.early(self.log) and not (self.panic or self.failed):
            self.held = True
            return True
        if self.reached and self.hold and not (self.panic or self.failed):
            self.held = points.settled(self.log, self.hold)
            return self.held
        return bool(self.panic or self.reached or self.failed or self.quiet >= QUIET_POLLS)

    def shot(self, monitor: Monitor) -> None:
        """The frame display controller A sends, the first time each of these points is seen (the machine runs on)."""
        for name, (status, _) in gui.judge(self.log, None).items():
            if name not in gui.SHOT_POINTS or status != gui.DIRECT or name in self.shots or name in self.failed_shots:
                continue
            saved, reason = report.screendump(monitor, self.run / f'shot-{name}')
            if saved:
                self.shots[name] = saved
            else:
                self.failed_shots[name] = reason
                (self.run / f'shot-{name}.txt').write_text(f'no frame: {reason}\n')

    def unread(self) -> str:
        if self.ring is None:
            return 'no msgbuf header: none at _msgbufp, none in the kernel window'
        return f'{self.ring.describe()}, no log line in them'


def finish_points(args: argparse.Namespace, run: Path, watch: Watch, panic: str | None) -> int:
    """Print the points. Without an image exit 0 at the root wait panic (expected); with one only a found root passes."""
    watch.evidence.add(watch.log, panic, points.Records())
    watch.evidence.held = watch.held
    status = points.judge(args.board, watch.evidence)
    points.save(run, args.board, status, panic, conditions(args), watch.log)
    print(points.table(args.board, status))
    if panic:
        print(f'panic: {panic}')
    if args.compare:
        print(*points.compare(points.load(args.compare), points.load(run / 'points.json')), sep='\n')
    if args.until == 'userspace' and args.sd != 'none':
        found = userspace_summary(points.userspace(watch.log))
        print(*found, sep='\n')
        if points.reached(status['early-boot']) and status['stable'] == points.DIRECT:
            return 0
    elif points.reached(status['root-found' if args.sd != 'none' else 'root']):
        return 0
    if panic:
        return 1
    return 3 if watch.quiet >= QUIET_POLLS else 2


def finish_gui(run: Path, watch: Watch, panic: str | None) -> int:
    """Print the GUI points. Exit 0 when a frame that is more than the boot logo, kernel text or one colour left display controller A, 5 when no frame could
    be saved (nothing was judged), 2 when the frames are blank or the other points are missing, 1 after a panic."""
    frame, why = gui.find_frame(run)
    result = gui.judge(watch.log, frame, why, list(watch.shots.values()))
    (run / 'gui.json').write_text(json.dumps(result, indent=1) + '\n')
    print(gui.table(result))
    print(f'frames saved: {", ".join(f"{n} ({p.name})" for n, p in sorted(watch.shots.items())) or "none"}; last frame: {frame.name if frame else "none"}')
    for name, reason in sorted(watch.failed_shots.items()):
        print(f'frame NOT saved at {name}: {reason}')
    if panic:
        print(f'panic: {panic}')
        return 1
    if frame is None:
        return 5
    return 0 if result['pixels'][0] == gui.DIRECT else 2


def conditions(args: argparse.Namespace) -> dict:
    """What two runs must share for --compare to isolate the ADT: kind, card image, build flags and hold."""
    image = None if args.sd in (None, 'none') else Path(args.sd)
    size = image.stat().st_size if image and image.exists() else None
    return {
        'kind': args.kind,
        'image': image.name if image else None,
        'image_bytes': size,
        'bazel_flags': sorted(args.bazel_flag),
        'hold': args.hold,
    }


def userspace_summary(found: dict) -> list[str]:
    lines = [f'processes seen: {", ".join(found["processes"]) or "none"}']
    if found['exits']:
        lines += ['process exits (read each one):', *found['exits'][:8]]
    if found['pid1_exit']:
        lines.append('PID 1 EXITED')
    if found['restart_suspects']:
        lines.append(f'names under {points.RESTART_PIDS}+ pids (possible restart loop, a heuristic): {", ".join(found["restart_suspects"])}')
    return lines


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    boot.add_arguments(parser)
    parser.add_argument('--until', choices=sorted([*MILESTONES, 'gpu', 'gui', 'points', 'userspace']), default='launchd')
    parser.add_argument('--compare', type=Path, help='points: the points.json of an --board oled run of the same kind')
    parser.add_argument('--hold', type=float, default=30, help='userspace: guest seconds to keep running after Early boot complete')
    parser.add_argument('--timeout', type=float, default=600, help='wall seconds before giving up')
    args = parser.parse_args()
    if args.until in ('root', 'launchd', 'early-boot', 'userspace', 'gui'):
        image = None if args.sd == 'none' else boot.caller_path(args.sd) if args.sd else boot.default_image(args.kind)
        if image is None:
            parser.error(
                f'{args.kind} {args.until} requires an iOS filesystem image; supply --sd IMAGE '
                f'or build //:image for {boot.KINDS[args.kind]}'
            )
        args.sd = str(image)
    if args.until in ('points', 'userspace') and args.sd is None:
        default = boot.default_image(args.kind)
        args.sd = str(default) if default else 'none'
    if args.compare:
        args.compare = boot.caller_path(args.compare)
        if not args.compare.is_file():
            parser.error(f'--compare: {args.compare} does not exist (checked before the run, which takes long)')
    run, inputs = boot.prepare(args)
    if args.until == 'gpu':
        watch = Watch(run, inputs.kernel, gpucheck.reached, gpucheck.failure)
    elif args.until == 'points':
        watch = Watch(run, inputs.kernel, first_match(points.LAUNCHD_LINE), observe=True)
    elif args.until == 'gui':
        watch = Watch(
            run,
            inputs.kernel,
            first_match(points.EARLY_BOOT_LINE),
            first_match(points.PID1_EXIT_LINE),
            observe=True,
            hold=args.hold,
            shoot=True,
            early=lambda log: gui.settled_after(log, gui.BOOT_COMPLETE, gui.AFTER_BOOT_COMPLETE),
        )
    elif args.until == 'userspace':
        watch = Watch(run, inputs.kernel, first_match(points.EARLY_BOOT_LINE), first_match(points.PID1_EXIT_LINE), observe=True, hold=args.hold)
    else:
        watch = Watch(run, inputs.kernel, first_match(re.compile(MILESTONES[args.until])))
    started = time.monotonic()
    boot.run_machine(run, inputs, args.timeout, watch)
    wall = time.monotonic() - started
    report.summarize(run, watch.log)
    if args.until == 'gpu' and not watch.failed:
        watch.failed = gpucheck.failure((run / 'kernel.log').read_text().splitlines())
    panic = watch.panic or report.panic_text((run / 'ramoops.raw').read_bytes())
    if args.until == 'gui':
        return finish_gui(run, watch, panic)
    if args.until in ('points', 'userspace'):
        return finish_points(args, run, watch, panic)
    if panic:
        print(f'PANIC after {wall:.0f} s wall ({run}):\n{panic}')
        return 1
    if watch.failed:
        print(f'GPU FAIL after {wall:.0f} s wall ({run}): {watch.failed}')
        return 4
    problems = gpucheck.after_run(run) if watch.reached and args.until == 'gpu' else []
    if problems:
        print(f'GPU FAIL after {wall:.0f} s wall ({run}):', *problems[:8], sep='\n')
        return 4
    if watch.reached:
        print(f'reached {args.until} after {wall:.0f} s wall: {watch.reached} ({run})')
        return 0
    if watch.quiet >= QUIET_POLLS:
        print(f'NO KERNEL LOG: the kernel ran {QUIET_POLLS} polls without a log line ({watch.unread()}) ({run})')
        return 3
    print(f'TIMEOUT: no {args.until} in {wall:.0f} s wall ({run}); last kernel lines:', *watch.log[-8:], sep='\n')
    return 2


if __name__ == '__main__':
    sys.exit(main())
