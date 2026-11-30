"""The points of an Erista-ADT run, each judged on its own from what the emulated kernel left in memory and its log.

`check --until points` keeps the machine running past every point and prints this table. Ten points end at the root stage (the expected root wait panic without a root partition); with an install image two more say whether the root was found and mounted (M4). Stage 21, the return from
arm_vm_init and IOKit initialisation are separate points: reaching one says nothing about the next. A point is
`direct` when the kernel recorded it itself, `implied` when only a later point proves it, `unobservable` when the record
could not be read (a kernel without symbols, or no core in the kernel yet), `missing` otherwise.

The machine is OLED-shaped (tegra_qemu tegrax1plus): a result here shows what the kernel does with the Erista's ADT, not
what a Cortex-A57 or the Erista's SoC does.
"""

import json
import re
import struct
from collections.abc import Sequence
from dataclasses import dataclass, field
from pathlib import Path

from tools.emu import msgbuf
from tools.emu.monitor import Monitor

DIRECT, IMPLIED, UNOBSERVABLE, MISSING = 'direct', 'implied', 'unobservable', 'missing'

# switch_diag_stage strings in the order the kernel prints them (arm_init.c, startup.c, bsd_init.c). The record keeps
# only the last one, so a poll that sees a later string proves every earlier one. The string for PE_init_iokit is logged
# before the call, so the one after it (mac_policy_initmach) is what shows IOKit initialisation returned.
STAGE_ORDER = (
    'platform interrupts initialized',
    'vm_mem_bootstrap',
    'atm_init',
    'UBSan minimal runtime init',
    'kasan_late_init',
    'telemetry_init',
    'console_init',
    'stackshot_init',
    'sched_init',
    'mac_policy_init',
    'PMAP_ACTIVATE_KERNEL',
    'mapping_free_prime',
    'machine_init',
    'thread_machine_init_template',
    'clock_init',
    'thread_group_init',
    'coalitions_init',
    'code_signing_init',
    'task_init',
    'thread_init',
    'restartable_init',
    'workq_init',
    'turnstiles_init',
    'mach_init_activity_id',
    'exception_init',
    'sfi_init',
    'kernel_thread_create',
    'load_context - done',
    'idle_thread_create',
    'sched_startup',
    'thread_daemon_init',
    'thread_bind',
    'mapping_adjust',
    'clock_service_create',
    'kdp_init',
    'hv_support_init',
    'bootprofile_init',
    'PE_init_iokit',
    'mac_policy_initmach',
    'vnguard_policy_init',
    'dtrace_early_init',
    'code-signing-monitor lockdown mode',
    'provisioning_profile_init',
    'trust_cache_init',
    'OSKextRemoveKextBootstrap',
    'machine_lockdown',
    'kernel_do_post - done',
    'PE_lockdown_iokit',
    'bsd_init entered',
)
STARTUP_AT = STAGE_ORDER.index('vm_mem_bootstrap')
IOKIT_AT = STAGE_ORDER.index('mac_policy_initmach')
BSD_AT = STAGE_ORDER.index('bsd_init entered')

ROOT_WAIT_PANIC = 'Failed to mount root device'
SD_LINE = re.compile(r'SwitchSD: ')
ROOT_LINE = re.compile(r'BSD root: ')
EXEC_LINE = re.compile(r'load_init_program: attempting to load /sbin/launchd')
SHARED_REGION_LINE = re.compile(r'shared_region: .*\[1\(launchd\)\]')
EARLY_BOOT_LINE = re.compile(r'\[Subsystem: launchd\] \[Event: boot\] Early boot complete')
PID1_EXIT_LINE = re.compile(r'pid 1 exited')
EXIT_LINE = re.compile(r'pid (\d+) exited -- exit reason')
PROCESS_LINE = re.compile(r'\[(\d+)\(([^)]+)\)\]|requested by: (\S+) \(pid (\d+)\)')
STAMP = re.compile(r'^\[\s*(\d+\.\d+)\]')
# One name under this many different pids is reported as a possible restart loop. A heuristic: short jobs repeat too.
RESTART_PIDS = 3
# The first line that names a process other than init or kernel_task: launchd only runs after the root mounted.
LAUNCHD_LINE = re.compile(r'\[\d+\((?!init\)|kernel_task\))[^)]+\)\]|requested by: (?!init |kernel_task )\S+ \(pid \d+\)')

# struct switch_diag_state (diagnostics/switch/SwitchDiagHud.h): 12 words, then the stage string.
DIAG_WORDS, STAGE_BYTES = 12, 104
EARLY_WORDS = 8


@dataclass
class Records:
    """What one poll read from kernel memory; None where it could not be read."""

    early: list[int] | None = None
    ready: bool | None = None
    stage: str | None = None


@dataclass
class Evidence:
    log: Sequence[str] = ()
    panic: str | None = None
    records: Records = field(default_factory=Records)
    stages_seen: set[str] = field(default_factory=set)
    early_stage: int = 0
    vm_ready: bool = False
    readable: bool = False
    held: bool = False

    def add(self, log: Sequence[str], panic: str | None, records: Records) -> None:
        self.log, self.panic = log, panic or self.panic
        if records.early is not None:
            self.readable = True
            self.early_stage = max(self.early_stage, records.early[1])
        if records.ready is not None:
            self.vm_ready = self.vm_ready or records.ready
        if records.stage:
            self.stages_seen.add(records.stage)

    def stage_rank(self) -> int:
        """The latest known kernel stage as an index into STAGE_ORDER (-1: none seen)."""
        return max((STAGE_ORDER.index(s) for s in self.stages_seen if s in STAGE_ORDER), default=-1)


@dataclass(frozen=True)
class Point:
    name: str
    title: str


POINTS = (
    Point('adt', 'Erista ADT given to the emulator'),
    Point('entry', 'kernel entry'),
    Point('stage21', 'early trace stage 21 (before arm_vm_init returns)'),
    Point('vm-return', 'return from arm_vm_init'),
    Point('platform', 'PE_init_platform(TRUE)'),
    Point('startup', 'machine_startup'),
    Point('iokit', 'IOKit initialisation (PE_init_iokit returned)'),
    Point('bsd', 'bsd_init'),
    Point('sd', 'SD driver started'),
    Point('root', 'root stage decided (root wait panic, or root found)'),
    Point('root-found', 'root device found by IOFindBSDRoot (APFS on the card matched)'),
    Point('exec', 'kernel attempts to exec /sbin/launchd (M5)'),
    Point('launchd', 'root mounted: first process after init'),
    Point('shared-cache', 'launchd mapped the dyld shared region'),
    Point('early-boot', 'launchd: Early boot complete'),
    Point('stable', 'no panic or pid 1 exit for the hold time after early boot'),
)


def judge(board: str, evidence: Evidence) -> dict[str, str]:
    """Return each point's status. A later point never makes an earlier one fail, only implied."""
    rank = evidence.stage_rank()
    log = list(evidence.log)
    sd = any(SD_LINE.search(line) for line in log)
    root = ROOT_WAIT_PANIC in (evidence.panic or '') or any(ROOT_LINE.search(line) for line in log)
    direct = {
        'adt': board == 'erista',
        'entry': evidence.early_stage > 0 or evidence.vm_ready or bool(log) or rank >= 0,
        'stage21': evidence.early_stage == 21,
        'vm-return': evidence.vm_ready,
        'platform': rank >= 0,
        'startup': rank >= STARTUP_AT,
        'iokit': rank >= IOKIT_AT,
        'bsd': rank >= BSD_AT,
        'sd': sd,
        'root': root,
        'root-found': any(ROOT_LINE.search(line) for line in log),
        'exec': any(EXEC_LINE.search(line) for line in log),
        'launchd': any(LAUNCHD_LINE.search(line) for line in log),
        'shared-cache': any(SHARED_REGION_LINE.search(line) for line in log),
        'early-boot': any(EARLY_BOOT_LINE.search(line) for line in log),
        'stable': evidence.held and not any(PID1_EXIT_LINE.search(line) for line in log) and not evidence.panic,
    }
    names = [p.name for p in POINTS]
    result = {}
    for i, name in enumerate(names):
        if direct[name]:
            result[name] = DIRECT
        elif name in ('root', 'root-found'):  # a panic is no later point, so only launchd proves them
            result[name] = IMPLIED if direct['launchd'] else MISSING
        elif name == 'stable':
            result[name] = MISSING
        elif any(direct[later] for later in names[i + 1 :]) and name != 'adt':
            result[name] = IMPLIED
        elif not evidence.readable and name in ('stage21', 'vm-return'):
            result[name] = UNOBSERVABLE
        else:
            result[name] = MISSING
    if not evidence.readable and result['vm-return'] == MISSING:
        result['vm-return'] = UNOBSERVABLE
    return result


def read_records(monitor: Monitor, kernel: Path | None, registers: str) -> Records:
    """Read the kernel's own records; the early record needs a kernel that exports its symbols (trace build)."""
    cpu = msgbuf.kernel_cpu(registers)
    early_at = msgbuf.symbol(kernel, '_switch_early_record') if kernel else None
    diag_at = msgbuf.symbol(kernel, '_switch_diag_record') if kernel else None
    records = Records()
    if cpu is None:
        return records
    try:
        if early_at is not None:
            records.early = list(struct.unpack(f'<{EARLY_WORDS}Q', msgbuf.read_virtual(monitor, cpu, early_at, 8 * EARLY_WORDS)))
        if diag_at is not None:
            raw = msgbuf.read_virtual(monitor, cpu, diag_at, 8 * DIAG_WORDS + STAGE_BYTES)
            words = struct.unpack_from(f'<{DIAG_WORDS}Q', raw)
            records.ready = bool(words[1])
            text = raw[8 * DIAG_WORDS :].split(b'\0', 1)[0]
            records.stage = text.decode(errors='replace') or None
    except RuntimeError:
        return Records()
    return records


def table(board: str, status: dict[str, str]) -> str:
    rows = [f'{i + 1:>2}. {p.title:<52} {status[p.name]}' for i, p in enumerate(POINTS)]
    return '\n'.join([f'board {board}, OLED-shaped machine (not an Erista, not a Cortex-A57):', *rows])


def stamp(line: str) -> float | None:
    match = STAMP.match(line)
    return float(match.group(1)) if match else None


def settled(log: Sequence[str], hold: float) -> bool:
    """True when the log runs `hold` guest seconds past the early boot line (guest time: icount makes wall time useless)."""
    start = next((stamp(line) for line in log if EARLY_BOOT_LINE.search(line)), None)
    latest = max((t for t in map(stamp, log) if t is not None), default=None)
    return start is not None and latest is not None and latest - start >= hold


def userspace(log: Sequence[str]) -> dict:
    """What the log shows of user space: processes by name, other processes' exits, and names that repeat."""
    pids: dict[str, set[int]] = {}
    for line in log:
        for match in PROCESS_LINE.finditer(line):
            pid, name = (match.group(1), match.group(2)) if match.group(2) else (match.group(4), match.group(3))
            if name not in ('init', 'kernel_task'):
                pids.setdefault(name, set()).add(int(pid))
    exits = sorted({line.split('] ', 1)[-1] for line in log if EXIT_LINE.search(line)})
    return {
        'processes': {name: sorted(p) for name, p in sorted(pids.items())},
        'exits': exits,
        'pid1_exit': any(PID1_EXIT_LINE.search(line) for line in log),
        'restart_suspects': sorted(name for name, p in pids.items() if len(p) >= RESTART_PIDS),
    }


def save(run: Path, board: str, status: dict[str, str], panic: str | None, conditions: dict | None = None, log: Sequence[str] = ()) -> None:
    document = {'board': board, 'points': status, 'panic': panic, 'conditions': conditions or {}, 'userspace': userspace(log)}
    (run / 'points.json').write_text(json.dumps(document, indent=2) + '\n')


def reached(status: str) -> bool:
    return status in (DIRECT, IMPLIED)


def compare(oled: dict, erista: dict) -> list[str]:
    """Say, per point, whether a miss belongs to the Erista's ADT or is common to both boards (the emulator or kernel).

    Both runs must use the same kind, card and kernel; the OLED run's later points include features the Erista has off,
    so only these points, which do not depend on a feature, are compared.
    """
    lines = []
    differing = sorted(k for k in set(oled.get('conditions', {})) | set(erista.get('conditions', {}))
                       if oled.get('conditions', {}).get(k) != erista.get('conditions', {}).get(k))
    if differing:
        lines.append(f'CONDITIONS DIFFER ({", ".join(differing)}): the comparison below does not isolate the ADT')
    for p in POINTS:
        if p.name == 'adt':
            continue
        a, b = reached(oled['points'].get(p.name, MISSING)), reached(erista['points'].get(p.name, MISSING))
        verdict = (
            'both reach it' if a and b else
            'ADT: the OLED run reaches it, the Erista run does not' if a else
            'Erista run only: check the OLED run' if b else
            'common: neither run reaches it (emulator or kernel, not the ADT)'
        )
        lines.append(f'{p.name:<10} {verdict}')
    a, b = set(oled.get('userspace', {}).get('processes', {})), set(erista.get('userspace', {}).get('processes', {}))
    for label, names in (('only in the OLED run', a - b), ('only in the Erista run', b - a)):
        if names:
            lines.append(f'processes {label}: {", ".join(sorted(names))}')
    return lines


def load(path: Path) -> dict:
    return json.loads(path.read_text())
