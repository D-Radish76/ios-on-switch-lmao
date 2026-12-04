"""Move the diagnostic inis off hekate's menu for one run, and put them back, each move checked by hash.

    python3 tools/package/card_stash.py stash   --card CARD --manifest ~/t4a1-stash.txt [--also NAME.ini ...] [--apply]
    python3 tools/package/card_stash.py restore --card CARD --manifest ~/t4a1-stash.txt [--apply]

Without --apply nothing is moved: the plan is printed. This is a write to the card: it is run only after the owner's
written approval of the card step. The stash is CARD/_ini_stash, outside bootloader, so hekate does not list it. The
manifest (hash and name per file) lives outside the card. Files are renamed on the same volume, never copied or
deleted; the one removal is the empty _ini_stash folder after a full restore. The T4-A1 entry's own ini is never moved.
"""

import argparse
import hashlib
import shutil
import sys
from pathlib import Path

ENTRY_INI = 'ios-diag-t4a1.ini'
STASH = '_ini_stash'


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def candidates(card: Path, also: list[str]) -> list[Path]:
    ini = card / 'bootloader' / 'ini'
    found = [p for p in sorted(ini.glob('*.ini')) if p.name != ENTRY_INI and ('diag' in p.name.lower() or p.name in also)]
    missing = [name for name in also if not (ini / name).is_file()]
    if missing:
        raise SystemExit(f'not on the card: {" ".join(missing)}')
    if ENTRY_INI in also:
        raise SystemExit('the T4-A1 entry is never stashed')
    return found


def read_manifest(path: Path) -> list[tuple[str, str]]:
    return [tuple(line.split(None, 1)) for line in path.read_text().splitlines() if line.strip() and not line.startswith('#')]  # type: ignore[misc]


def stash(card: Path, manifest: Path, also: list[str], apply: bool) -> int:
    if card in manifest.resolve().parents:
        print('the manifest must be outside the card', file=sys.stderr)
        return 2
    files = candidates(card, also)
    if (card / STASH).exists() and any((card / STASH).iterdir()):
        print(f'{STASH} is not empty: restore or look at it first', file=sys.stderr)
        return 2
    for p in files:
        print(f'{"move" if apply else "would move"}: bootloader/ini/{p.name} {sha256(p)[:12]}')
    if not apply or not files:
        return 0
    entries = [(sha256(p), p.name) for p in files]
    manifest.write_text('# stashed from bootloader/ini to _ini_stash\n' + ''.join(f'{h}  {n}\n' for h, n in entries))
    (card / STASH).mkdir(exist_ok=True)
    for digest, name in entries:
        target = card / STASH / name
        if target.exists():
            print(f'{target} exists: stopping', file=sys.stderr)
            return 1
        (card / 'bootloader' / 'ini' / name).rename(target)
        if sha256(target) != digest:
            print(f'{name}: hash changed in the move', file=sys.stderr)
            return 1
    print(f'{len(entries)} stashed and verified')
    return 0


def restore(card: Path, manifest: Path, apply: bool) -> int:
    entries = read_manifest(manifest)
    ini = card / 'bootloader' / 'ini'
    for digest, name in entries:
        source, target = card / STASH / name, ini / name
        if not source.is_file() or sha256(source) != digest:
            print(f'{name}: not in the stash, or its hash differs from the manifest', file=sys.stderr)
            return 1
        if target.exists():
            print(f'{name}: already in bootloader/ini: stopping', file=sys.stderr)
            return 1
        print(f'{"move back" if apply else "would move back"}: {name} {digest[:12]}')
    if not apply:
        return 0
    for digest, name in entries:
        (card / STASH / name).rename(ini / name)
        if sha256(ini / name) != digest:
            print(f'{name}: hash changed in the move', file=sys.stderr)
            return 1
    if (card / STASH).is_dir() and not any((card / STASH).iterdir()):
        shutil.rmtree(card / STASH)
    print(f'{len(entries)} restored and verified')
    return 0


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('action', choices=('stash', 'restore'))
    p.add_argument('--card', required=True, type=Path)
    p.add_argument('--manifest', required=True, type=Path)
    p.add_argument('--also', nargs='*', default=[])
    p.add_argument('--apply', action='store_true')
    args = p.parse_args(argv)
    card = args.card.resolve()
    if not (card / 'bootloader' / 'ini').is_dir():
        print('the card has no bootloader/ini', file=sys.stderr)
        return 2
    if args.action == 'stash':
        return stash(card, args.manifest, args.also, args.apply)
    return restore(card, args.manifest, args.apply)


if __name__ == '__main__':
    sys.exit(main())
