"""Builds the derived images beside the images they come from, audits each, and compares the audits.

    derived_check.py [--out DIR] [--clang CLANG] [--ld-lld LLD] [--objcopy OBJCOPY] [--objdump OBJDUMP]

C1 (diag_t4a2) must audit as T4-A1 does, C2 (diag_t4a3) must have its register accesses and its cntkctl and wfe additions, and T2-L (diag_t2l) as T2 does, once code addresses are masked and, for T2-L, the pointer
counts and the functions it adds are set aside: the register accesses are the ones the parent already had. Hashes are printed and
comparable only with another run of the same clang; the first line records it. Nothing here touches a device or the SD card.
"""

import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import diag_images
from diag_mmio_audit import audit

PAIRS = (('diag_t4a1', 'diag_t4a2', 't4a1'), ('diag_t4a1', 'diag_t4a3', 't4a1'), ('diag_t2', 'diag_t2l', 't2'))


def audit_of(name: str, flag: str, directory: Path) -> tuple[str, list[str]]:
    flat = (directory / f'{name}.bin').read_bytes()
    report, problems = audit((directory / f'{name}.dis').read_text(), flat, **{flag: True}, t4a3=name == 'diag_t4a3')
    return '\n'.join(report), problems


def register_accesses(report: str) -> str:
    """Sections 1 and 2: the instructions that form device addresses and where those registers go, code addresses masked."""
    return re.sub(r'(\w+) [0-9a-f]{8}:', r'\1 X:', report.split('\n3. ')[0])


def whole_audit(report: str) -> str:
    return re.sub(r'\b[0-9a-f]{8}\b', 'X', report)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, help='keep the objects, images and disassemblies here')
    parser.add_argument('--clang', default='clang')
    parser.add_argument('--ld-lld', default='ld.lld')
    parser.add_argument('--objcopy', default='llvm-objcopy')
    parser.add_argument('--objdump', default='llvm-objdump')
    args = parser.parse_args(argv)
    print('clang:', subprocess.run([args.clang, '--version'], check=True, capture_output=True, text=True).stdout.splitlines()[0])
    failed = 0
    with tempfile.TemporaryDirectory() as temporary:
        directory = args.out or Path(temporary)
        directory.mkdir(parents=True, exist_ok=True)
        audits = {}
        for parent, child, flag in PAIRS:
            for name in (parent, child):
                if name in audits:
                    continue
                digest, problems = diag_images.build(name, args, directory)
                audits[name], audit_problems = audit_of(name, flag, directory)
                bad = problems + audit_problems
                print(f'{name} {digest} {"inspection and audit passed" if not bad else "FAILED"}')
                for problem in bad:
                    print(f'  {problem}', file=sys.stderr)
                failed += bool(bad)
            same = register_accesses(audits[parent]) == register_accesses(audits[child])
            print(f'{child}: register accesses {"equal" if same else "DIFFER from"} {parent}')
            failed += not same
        identical = whole_audit(audits['diag_t4a1']) == whole_audit(audits['diag_t4a2'])
        print(f'diag_t4a2: whole audit {"equal" if identical else "DIFFERS from"} diag_t4a1')
        failed += not identical
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
