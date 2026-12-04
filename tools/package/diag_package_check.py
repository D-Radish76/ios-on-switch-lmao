"""Check that a diagnostic package is exactly what the pinned inputs and the linked loader make.

    python3 tools/package/diag_package_check.py --package DIR --loader loader.uboot.bin [--entry ios-diag-t4a1 ...]

It rebuilds the package in a scratch directory with diag_loader.py (the step //boot:diag_t4a1 runs) from the same inputs
and compares the four files byte for byte with DIR, then names where loader.uboot.bin sits inside bl33.bin. Defaults are
T4-A1's. Nothing in DIR is written. Exit 0 only if every file is identical and the loader slot holds the loader.
"""

import argparse
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

from loader_abi import BL33_BASE, LOADER_SLOT

HERE = Path(__file__).parent
ROOT = HERE.parent.parent


def files_of(package: Path) -> dict[str, bytes]:
    return {str(p.relative_to(package)): p.read_bytes() for p in sorted(package.rglob('*')) if p.is_file()}


def rebuild(args: argparse.Namespace, out: Path) -> None:
    command = [
        sys.executable, str(HERE / 'diag_loader.py'), 'build',
        '--template', str(args.template.resolve()), '--boards', str(args.boards.resolve()), '--board', args.board,
        '--loader', str(args.loader.resolve()), '--dtb', str(args.dtb.resolve()), '--bl31', str(args.bl31.resolve()),
        '--bl33', str(args.bl33.resolve()),
        '--dwell', str(args.dwell), '--entry', args.entry, '--title', args.title, '--ident', args.ident, '--out', str(out.resolve()),
    ]  # fmt: skip
    done = subprocess.run(command, capture_output=True, text=True, check=False, cwd=HERE)
    if done.returncode:
        raise SystemExit(f'the rebuild failed: {done.stderr.strip() or done.stdout.strip()}')


def compare(package: Path, rebuilt: Path) -> list[str]:
    have, want = files_of(package), files_of(rebuilt)
    problems = [f'missing: {name}' for name in sorted(set(want) - set(have))]
    problems += [f'unexpected: {name}' for name in sorted(set(have) - set(want))]
    problems += [
        f'differs: {name} (card {hashlib.sha256(have[name]).hexdigest()[:12]}, rebuilt {hashlib.sha256(want[name]).hexdigest()[:12]})'
        for name in sorted(set(have) & set(want))
        if have[name] != want[name]
    ]
    return problems


def loader_slot(package: Path, entry: str, loader: bytes) -> str | None:
    bl33 = (package / 'switchroot' / entry / 'bl33.bin').read_bytes()
    at = LOADER_SLOT[0] - BL33_BASE
    if bl33[at : at + len(loader)] != loader:
        return f'bl33.bin at offset {at:#x} does not hold loader.uboot.bin ({len(loader)} bytes)'
    return None


def main(argv: list[str] | None = None) -> int:
    pinned = ROOT / 'bazel/pinned/firmware'
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('--package', required=True, type=Path)
    p.add_argument('--loader', required=True, type=Path)
    p.add_argument('--template', type=Path, default=ROOT / 'boot/diag/loader/u-boot-script.txt')
    p.add_argument('--boards', type=Path, default=ROOT / 'kits/SwitchBoard/SwitchBoard.h')
    p.add_argument('--board', default='erista')
    p.add_argument('--dtb', type=Path, default=pinned / 'erista-sku0.dtb')
    p.add_argument('--bl31', type=Path, default=pinned / 'bl31.bin')
    p.add_argument('--bl33', type=Path, default=pinned / 'bl33.bin')
    p.add_argument('--dwell', type=int, default=15)
    p.add_argument('--entry', default='ios-diag-t4a1')
    p.add_argument('--title', default='iOS Diag T4A1')
    p.add_argument('--ident', default='iDiagA1')
    args = p.parse_args(argv)
    with tempfile.TemporaryDirectory() as scratch:
        rebuilt = Path(scratch) / 'package'
        rebuild(args, rebuilt)
        problems = compare(args.package, rebuilt)
    if not problems and (slot := loader_slot(args.package, args.entry, args.loader.read_bytes())):
        problems.append(slot)
    for name, data in files_of(args.package).items():
        print(f'{hashlib.sha256(data).hexdigest()}  {name}')
    print(f'loader.uboot.bin {hashlib.sha256(args.loader.read_bytes()).hexdigest()} sits at bl33.bin offset {LOADER_SLOT[0] - BL33_BASE:#x}')
    for problem in problems:
        print(f'problem: {problem}')
    print('IDENTICAL' if not problems else 'DIFFERENT')
    return 0 if not problems else 1


if __name__ == '__main__':
    sys.exit(main())
