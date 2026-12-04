"""Read only check of an SD card before a diagnostic package is copied to it, and of the package itself.

    python3 tools/package/card_precheck.py --card "/Volumes/NO NAME" --package DIR [--hashes FILE] [--before OUT.txt]

Nothing is written to the card or the package. The only file written is OUT.txt (the card's hash list, the way back),
and it must be outside the card. Checks: the package holds exactly the recorded files with the recorded hashes; the card
has a bootloader and switchroot folder; the entry's ini and folder do not exist and no ini mentions the entry; which
other diagnostic inis and which iOS entries are in the menu (to stash or to decide); room for the package; and what the
copy would add. Exit 0 when nothing blocks the copy. The owner's approval is a separate step this does not replace.
"""

import argparse
import hashlib
import re
import shutil
import sys
from pathlib import Path

ENTRY = 'ios-diag-t4a1'
MENTION = re.compile(r'diag[- ]t4a1(?![a-z0-9])', re.IGNORECASE)
DEFAULT_HASHES = Path(__file__).resolve().parents[2] / 'boot/diag/erista-t4a1-package-hashes.txt'
LOADER_NAME = 'loader.uboot.bin'
SPARE_BYTES = 8 << 20


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def recorded(path: Path) -> dict[str, str]:
    out = {}
    for line in path.read_text().splitlines():
        if line.strip() and not line.startswith('#'):
            digest, name = line.split(None, 1)
            out[name.strip()] = digest
    return out


def package_problems(package: Path, want: dict[str, str]) -> list[str]:
    want = {name: digest for name, digest in want.items() if name != LOADER_NAME}
    have = {str(p.relative_to(package)): p for p in sorted(package.rglob('*')) if p.is_file()}
    problems = [f'package lacks {name}' for name in sorted(set(want) - set(have))]
    problems += [f'package has an unrecorded file {name}' for name in sorted(set(have) - set(want))]
    problems += [f'package {name} has another hash' for name in sorted(set(have) & set(want)) if sha256(have[name]) != want[name]]
    return problems


def card_hashes(card: Path) -> dict[str, str]:
    out = {}
    for top in ('bootloader', 'switchroot'):
        for p in sorted((card / top).rglob('*')) if (card / top).is_dir() else []:
            if p.is_file():
                out[str(p.relative_to(card))] = sha256(p)
    return out


def ini_sections(text: str) -> list[str]:
    return [line.strip()[1:-1] for line in text.splitlines() if line.strip().startswith('[') and line.strip().endswith(']')]


def card_findings(card: Path, package: Path) -> tuple[list[str], list[str], list[str]]:
    """(blocking, to decide, information)"""
    block: list[str] = []
    decide: list[str] = []
    info: list[str] = []
    for top in ('bootloader', 'switchroot'):
        if not (card / top).is_dir():
            block.append(f'the card has no {top} folder: wrong volume?')
    ini = card / 'bootloader' / 'ini'
    if (ini / f'{ENTRY}.ini').exists():
        block.append(f'bootloader/ini/{ENTRY}.ini exists already')
    if (card / 'switchroot' / ENTRY).exists():
        block.append(f'switchroot/{ENTRY} exists already')
    inis = sorted(ini.glob('*.ini')) if ini.is_dir() else []
    for p in inis:
        text = p.read_text(errors='replace')
        if MENTION.search(text):
            block.append(f'{p.name} mentions the T4-A1 entry')
    for p in inis:
        text = p.read_text(errors='replace').lower()
        if 'diag' in p.name.lower() and ENTRY not in p.name:
            decide.append(f'{p.name}: another diagnostic entry is in the menu (stash it or accept it)')
        elif p.name.lower() == 'ios.ini' or '/switchroot/ios/' in text:
            decide.append(f'{p.name}: an iOS entry is in the menu; the run card must not boot iOS')
        else:
            info.append(f'{p.name}: sections {", ".join(ini_sections(p.read_text(errors="replace"))) or "none"}')
    need = sum(p.stat().st_size for p in package.rglob('*') if p.is_file())
    free = shutil.disk_usage(card).free
    if free < need + SPARE_BYTES:
        block.append(f'{free} bytes free on the card, the package needs {need} and a margin of {SPARE_BYTES}')
    info.append(f'{free} bytes free, the package is {need} bytes')
    return block, decide, info


def would_add(card: Path, package: Path) -> list[str]:
    return [str(p.relative_to(package)) for p in sorted(package.rglob('*')) if p.is_file() and not (card / p.relative_to(package)).exists()]


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('--card', required=True, type=Path)
    p.add_argument('--package', required=True, type=Path)
    p.add_argument('--hashes', type=Path, default=DEFAULT_HASHES)
    p.add_argument('--before', type=Path, help='write the card hash list here (outside the card)')
    args = p.parse_args(argv)
    card, package = args.card.resolve(), args.package.resolve()
    if not card.is_dir() or not package.is_dir():
        print('the card or the package is not a directory', file=sys.stderr)
        return 2
    if args.before and card in args.before.resolve().parents:
        print('refusing to write the hash list onto the card', file=sys.stderr)
        return 2
    block = package_problems(package, recorded(args.hashes))
    more_block, decide, info = card_findings(card, package)
    block += more_block
    have = card_hashes(card)
    if args.before:
        args.before.write_text(''.join(f'{digest}  {name}\n' for name, digest in have.items()))
    add = would_add(card, package)
    expected = sorted(n for n in recorded(args.hashes) if n != LOADER_NAME)
    if add != expected and not block:
        block.append(f'the copy would add {add}, expected {expected}')
    print(f'card files hashed: {len(have)}')
    for line in info:
        print(f'info: {line}')
    print(f'the copy would add: {" ".join(add) or "nothing"}')
    for line in decide:
        print(f'decide: {line}')
    for line in block:
        print(f'BLOCKED: {line}')
    print('READY FOR THE OWNER' if not block else 'BLOCKED')
    return 0 if not block else 1


if __name__ == '__main__':
    sys.exit(main())
