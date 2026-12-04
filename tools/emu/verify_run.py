"""Compare a saved copy of a run with the known good manifest. Read only: nothing in either place is written.

    bazel run //tools/emu:verify_run -- DIR [--manifest known-good.json]

DIR is the run itself, a `pin_run --archive` copy, or any backup of either. The default manifest is the checked in
tools/emu/known_good.json, which lists the key hashes only; pass the RUN/known-good.json that pin_run wrote to check
all 28 files. Exit 0 only if every listed file is present and identical. Files over 8 MiB are not in an archive copy,
so they show as absent, never as a match.
"""

import argparse
import hashlib
import json
import os
import sys
from pathlib import Path

DEFAULT = Path(__file__).with_name('known_good.json')


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def compare(directory: Path, manifest: dict) -> dict[str, list[str]]:
    result: dict[str, list[str]] = {'match': [], 'mismatch': [], 'absent': [], 'extra': []}
    wanted = manifest['files']
    for name, entry in sorted(wanted.items()):
        path = directory / name
        if not path.is_file():
            result['absent'].append(name)
        elif 'bytes' in entry and path.stat().st_size != entry['bytes']:
            result['mismatch'].append(name)
        elif sha256(path) != entry['sha256']:
            result['mismatch'].append(name)
        else:
            result['match'].append(name)
    for path in sorted(directory.rglob('*')):
        name = str(path.relative_to(directory))
        if path.is_file() and name not in wanted and name != 'known-good.json':
            result['extra'].append(name)
    return result


def report(result: dict[str, list[str]], full: bool) -> str:
    lines = [f'{key:8} {len(result[key]):3}  {" ".join(result[key]) if key != "extra" else ""}'.rstrip() for key in ('match', 'mismatch', 'absent', 'extra')]
    verdict = 'IDENTICAL' if not result['mismatch'] and not result['absent'] else 'DIFFERENT'
    return '\n'.join(lines + [verdict + ('' if full else ' (listed files only)')])


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('directory', type=Path)
    parser.add_argument('--manifest', type=Path, default=DEFAULT)
    args = parser.parse_args(argv)
    directory = args.directory
    if where := os.environ.get('BUILD_WORKING_DIRECTORY'):
        directory = Path(where) / directory
    manifest = json.loads(args.manifest.read_text())
    if not directory.is_dir():
        print(f'{directory}: not a directory', file=sys.stderr)
        return 2
    result = compare(directory, manifest)
    full = len(manifest['files']) >= manifest.get('total_files', 1 << 30)
    print(report(result, full))
    return 0 if not result['mismatch'] and not result['absent'] else 1


if __name__ == '__main__':
    sys.exit(main())
