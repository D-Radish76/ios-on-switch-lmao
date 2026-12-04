"""Builds each diagnostic loader image on the host and prints the SHA-256 of the flat binary.

    diag_images.py [--clang CLANG] [--ld-lld LLD] [--objcopy OBJCOPY] [--objdump OBJDUMP] [--only NAME ...]

The sources, include directories, defines and flags are those of //boot:diag_loader and its siblings. It shows that a
change to a shared source leaves the other diagnostics' images byte for byte as they were: run it before and after and
compare the lines. A hash is only comparable with another from the same clang, which the first line records.
"""

import argparse
import hashlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from diag_loader_inspect import inspect_disassembly, inspect_image, inspect_map
import t2l_params
from t4a2_patch import PATCHES as T4A2_PATCHES
from t4a2_patch import patched as t4a2_patched

BOOT = Path('boot')
INCLUDES = ('diag/loader', 'diag/sd_loader', 'handoff', 'loader', 'storage')
BOARD_INCLUDE = Path('kits/SwitchBoard')
COPTS = (
    '--target=aarch64-none-elf',
    '-march=armv8-a',
    '-mstrict-align',
    '-mgeneral-regs-only',
    '-ffreestanding',
    '-fno-builtin',
    '-fno-stack-protector',
    '-fno-pic',
    '-O2',
    '-Wall',
    '-Wextra',
    '-Werror',
    '-DPROBE_QUIET=1',
)
COMMON = ('diag/loader/entry.S', 'diag/loader/diag.c', 'diag/loader/checks.c', 'diag/loader/report.c')
TAIL = ('diag/loader/exit.c', 'loader/memory.c')
T1 = (
    'diag/loader/t1.c',
    'diag/loader/t1_regs.c',
    'diag/loader/t1_gate.c',
    'diag/loader/t1_report.c',
    'diag/loader/t1_access.c',
)
T1R = (
    'diag/loader/t1r.c',
    'diag/loader/t1r_regs.c',
    'diag/loader/t1r_gate.c',
    'diag/loader/t1r_report.c',
    'diag/loader/t1r_access.c',
)
T1V3 = (
    'diag/loader/t1v3.c',
    'diag/loader/t1v3_regs.c',
    'diag/loader/t1v3_gate.c',
    'diag/loader/t1v3_report.c',
    'diag/loader/t1v3_access.c',
)
T1T = (
    'diag/loader/t1t.c',
    'diag/loader/t1t_regs.c',
    'diag/loader/t1t_gate.c',
    'diag/loader/t1t_report.c',
    'diag/loader/t1t_access.c',
)
T2 = (
    'diag/t2/t2.c',
    'diag/loader/t2_image.c',
    'diag/loader/t2_prelude.c',
    'diag/loader/t2_bus.c',
    'diag/loader/t2_regs.c',
    'diag/loader/t2_gate.c',
    'diag/loader/t2_report.c',
    'diag/loader/t2_access.c',
)
S2 = (
    'diag/loader/s2.c',
    'diag/loader/s2_regs.c',
    'diag/loader/s2_gate.c',
    'diag/loader/s2_report.c',
    'diag/loader/s2_settle.c',
    'diag/loader/s2_access.c',
)
T4R = (
    'diag/loader/t4r.c',
    'diag/loader/t4r_regs.c',
    'diag/loader/t4r_gate.c',
    'diag/loader/t4r_report.c',
    'diag/loader/t4r_settle.c',
    'diag/loader/t4r_access.c',
)
T3R = (
    'diag/loader/t3r.c',
    'diag/loader/t3r_regs.c',
    'diag/loader/t3r_gate.c',
    'diag/loader/t3r_report.c',
    'diag/loader/t3r_settle.c',
    'diag/loader/t3r_access.c',
)
T3 = (
    'diag/loader/t3.c',
    'diag/loader/t3_tach.c',
    'diag/loader/t3_regs.c',
    'diag/loader/t3_gate.c',
    'diag/loader/t3_report.c',
    'diag/loader/t3_settle.c',
    'diag/loader/t3_access.c',
)
T4A1 = (
    'diag/loader/t4a1.c',
    'diag/loader/t4a1_regs.c',
    'diag/loader/t4a1_gate.c',
    'diag/loader/t4a1_time.c',
    'diag/loader/t4a1_report.c',
    'diag/loader/t4a1_settle.c',
    'diag/loader/t4a1_access.c',
)
T4A1R = (
    'diag/loader/t4a1r.c',
    'diag/loader/t4a1r_regs.c',
    'diag/loader/t4a1r_gate.c',
    'diag/loader/t4a1r_time.c',
    'diag/loader/t4a1r_report.c',
    'diag/loader/t4a1r_settle.c',
    'diag/loader/t4a1r_access.c',
)
RESERVATIONS = ('diag/loader/reservations.c',)
SD = ('diag/sd_loader/sd_report.c', 'storage/sd_reference.c')

# name: (sources, defines, inspection flag)
IMAGES = {
    'diag_loader': (COMMON + TAIL, (), None),
    'diag_loader_r': (COMMON + RESERVATIONS + TAIL, ('-DSWITCH_DIAG_RESERVATIONS=1',), None),
    'diag_loader_sd': (
        COMMON + RESERVATIONS + SD + TAIL,
        ('-DSWITCH_DIAG_RESERVATIONS=1', '-DSWITCH_DIAG_SD=1'),
        'sd',
    ),
    'diag_t1': (COMMON + T1 + TAIL, ('-DSWITCH_DIAG_T1=1',), 't1'),
    'diag_t1r': (COMMON + T1R + TAIL, ('-DSWITCH_DIAG_T1R=1',), 't1r'),
    'diag_t1v3': (COMMON + T1V3 + TAIL, ('-DSWITCH_DIAG_T1V3=1',), 't1v3'),
    'diag_t1t': (COMMON + T1T + TAIL, ('-DSWITCH_DIAG_T1T=1',), 't1t'),
    'diag_t2': (COMMON + T2 + TAIL, ('-DSWITCH_DIAG_T2=1',), 't2'),
    'diag_state_v2': (COMMON + S2 + TAIL, ('-DSWITCH_DIAG_S2=1',), 's2'),
    'diag_t4r': (COMMON + T4R + TAIL, ('-DSWITCH_DIAG_T4R=1',), 't4r'),
    'diag_t3r': (COMMON + T3R + TAIL, ('-DSWITCH_DIAG_T3R=1',), 't3r'),
    'diag_t3': (COMMON + T3 + TAIL, ('-DSWITCH_DIAG_T3=1',), 't3'),
    'diag_t4a1': (COMMON + T4A1 + TAIL, ('-DSWITCH_DIAG_T4A1=1',), 't4a1'),
    'diag_t4a1r': (COMMON + T4A1R + TAIL, ('-DSWITCH_DIAG_T4A1R=1',), 't4a1r'),
}
# Images built from a patched copy of boot/. They are not in IMAGES, so a plain run, the recorded hash list and the tests that count
# the images are as they were; name one with --only. C1 is T4-A1's sources with t4a2_patch.py applied (ERISTA_WDT_EXPIRY_DESIGN.md).
# T2-L is T2's image with the temperature loop in place of the single conversion. Its parameters come from boot/diag/t2l_params.bzl,
# which is placeholder until the owner sets it; the hash is the hash of those values. No default exists in the sources
# (t2_access.c refuses to build without them).


def t2l_arguments() -> tuple[str, ...]:
    return tuple(t2l_params.defines(t2l_params.load()[1]))


DERIVED = {
    'diag_t4a2': (COMMON + T4A1 + TAIL, ('-DSWITCH_DIAG_T4A1=1',), 't4a1'),
    'diag_t4a3': (COMMON + T4A1 + TAIL, ('-DSWITCH_DIAG_T4A1=1', '-DSWITCH_DIAG_T4A3=1'), 't4a1'),
    'diag_t3w': (
        COMMON + T3 + ('diag/loader/t3w.c', 'diag/loader/t3w_wdt.c') + TAIL,
        ('-DSWITCH_DIAG_T3=1', '-DSWITCH_DIAG_T3W=1'),
        't3',
    ),
    'diag_t2l': (
        COMMON + T2 + ('diag/t2/t2_loop.c', 'diag/loader/t2l.c', 'diag/loader/t2l_report.c') + TAIL,
        t2l_arguments,
        't2',
    ),
}
PATCHED = {'diag_t4a2'}



def patched_boot(scratch: Path, name: str) -> Path:
    root = scratch / f'{name}-boot'
    shutil.copytree(BOOT, root)
    for file, _ in T4A2_PATCHES.items():
        target = root / 'diag/loader' / file
        target.write_text(t4a2_patched(file, target.read_text()))
    return root


def build(name: str, tools: argparse.Namespace, scratch: Path) -> tuple[str, list[str]]:
    sources, defines, flag = (IMAGES | DERIVED)[name]
    if callable(defines):
        defines = defines()
    boot = patched_boot(scratch, name) if name in PATCHED else BOOT
    includes = [f'-I{boot / d}' for d in INCLUDES] + [f'-I{BOARD_INCLUDE}']
    objects = []
    for index, source in enumerate(sources):
        if not (boot / source).exists():
            raise SystemExit(f'{name}: {boot / source} does not exist')
        obj = scratch / f'{name}-{index}.o'
        subprocess.run([tools.clang, *COPTS, *defines, *includes, '-c', str(boot / source), '-o', str(obj)], check=True)
        objects.append(obj)
    elf, linkmap, flat = scratch / f'{name}.elf', scratch / f'{name}.map', scratch / f'{name}.bin'
    subprocess.run(
        [tools.ld_lld, '-T', str(boot / 'diag/loader/link.ld'), f'-Map={linkmap}', '-o', str(elf), *map(str, objects)],
        check=True,
        capture_output=True,
    )
    subprocess.run([tools.objcopy, '-O', 'binary', str(elf), str(flat)], check=True)
    dis = subprocess.run(
        [tools.objdump, '-d', '--no-show-raw-insn', str(elf)], check=True, capture_output=True, text=True
    )
    (scratch / f'{name}.dis').write_text(dis.stdout)
    flags = {flag: True} if flag else {}
    extra = {'t3w': True} if name == 'diag_t3w' else {}
    problems = inspect_map(linkmap.read_text(), **flags, **extra) + inspect_disassembly(dis.stdout, **flags, **extra, t4a3=name == 'diag_t4a3')
    problems += inspect_image(flat.read_bytes(), **{k: True for k in ('t1v3', 't1t', 't2', 's2', 't4r', 't3r', 't3', 't4a1', 't4a1r') if flag == k}, **extra)
    return hashlib.sha256(flat.read_bytes()).hexdigest(), problems


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--clang', default='clang')
    parser.add_argument('--ld-lld', default='ld.lld')
    parser.add_argument('--objcopy', default='llvm-objcopy')
    parser.add_argument('--objdump', default='llvm-objdump')
    parser.add_argument('--only', nargs='*', choices=sorted(IMAGES | DERIVED))
    args = parser.parse_args(argv)
    version = subprocess.run([args.clang, '--version'], check=True, capture_output=True, text=True).stdout.splitlines()[
        0
    ]
    print(f'clang: {version}')
    failed = 0
    with tempfile.TemporaryDirectory() as scratch:
        for name in args.only or IMAGES:
            digest, problems = build(name, args, Path(scratch))
            print(f'{name} {digest} {"inspection passed" if not problems else "INSPECTION FAILED"}')
            for problem in problems:
                print(f'  {problem}', file=sys.stderr)
            failed += bool(problems)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
