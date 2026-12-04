"""Pin a saved emulator run as a known good configuration: what it ran, what it showed, and the hash of every file.

    bazel run //tools/emu:pin_run -- out/emu/<run> [--name NAME] [--commit SHA] [--also FILE ...] [--archive DIR]

Writes RUN/known-good.json and prints the same facts as a table for the notes. Nothing is read from the repository
unless --commit is left out: then HEAD is used and the manifest says it was assumed, because a run does not record the
commit it was built from. --also adds files that live outside the run (the kernel, the package, the card image).
--archive copies the small files (logs, json, frames) to DIR/NAME, away from the repository.
"""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
from pathlib import Path

SMALL = 8 << 20
PIXELS_AND_BOOT = ('boot-complete', 'pixels', 'display-active', 'springboard')


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def files_of(run: Path) -> dict[str, dict[str, object]]:
    return {
        str(p.relative_to(run)): {'bytes': p.stat().st_size, 'sha256': sha256(p)}
        for p in sorted(run.rglob('*'))
        if p.is_file() and p.name != 'known-good.json'
    }


def verdicts(run: Path) -> dict[str, str]:
    path = run / 'gui.json'
    if not path.exists():
        return {}
    result = json.loads(path.read_text())
    return {name: f'{result[name][0]}: {result[name][1]}' for name in PIXELS_AND_BOOT if name in result}


def head_commit(root: Path) -> tuple[str, bool]:
    sha = subprocess.run(['git', '-C', str(root), 'rev-parse', 'HEAD'], capture_output=True, text=True).stdout.strip()
    dirty = bool(subprocess.run(['git', '-C', str(root), 'status', '--porcelain'], capture_output=True, text=True).stdout.strip())
    return sha, dirty


def manifest(run: Path, name: str, commit: str | None, also: list[Path], root: Path) -> dict[str, object]:
    sha, dirty = (commit, False) if commit else head_commit(root)
    read = lambda n: (run / n).read_text().strip() if (run / n).exists() else None  # noqa: E731
    return {
        'name': name,
        'run': run.name,
        'commit': sha,
        'commit_assumed': commit is None,
        'tree_dirty': dirty,
        'board': read('board.txt'),
        'bootargs': read('bootargs.txt'),
        'verdicts': verdicts(run),
        'files': files_of(run),
        'outside_the_run': {str(p): {'bytes': p.stat().st_size, 'sha256': sha256(p)} for p in also if p.is_file()},
    }


def table(m: dict[str, object]) -> str:
    rows = [
        ('run', m['run']),
        ('commit', f'{m["commit"]}' + (' (assumed: HEAD when pinned)' if m['commit_assumed'] else '') + (' (tree dirty)' if m['tree_dirty'] else '')),
        ('board', m['board']),
        ('bootargs', m['bootargs']),
        *[(k, v) for k, v in m['verdicts'].items()],  # type: ignore[union-attr]
    ]
    out = ['| Fact | Value |', '| --- | --- |', *[f'| {k} | {v} |' for k, v in rows]]
    for title in ('files', 'outside_the_run'):
        entries = m[title]  # type: ignore[assignment]
        if entries:
            out += ['', f'{title}:', *[f'  {v["sha256"]}  {v["bytes"]:>10}  {k}' for k, v in entries.items()]]  # type: ignore[union-attr]
    return '\n'.join(out)


def archive(run: Path, name: str, destination: Path) -> Path:
    target = destination / name
    target.mkdir(parents=True, exist_ok=True)
    for p in run.rglob('*'):
        if p.is_file() and p.stat().st_size <= SMALL:
            (target / p.relative_to(run)).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(p, target / p.relative_to(run))
    return target


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('run', type=Path)
    parser.add_argument('--name', help='default: the run directory name')
    parser.add_argument('--commit', help='the commit the run was built from (default: HEAD, marked as assumed)')
    parser.add_argument('--also', nargs='*', type=Path, default=[], help='files outside the run to hash')
    parser.add_argument('--archive', type=Path, help='copy the small files of the run to DIR/NAME')
    parser.add_argument('--root', type=Path, default=Path.cwd(), help='the repository (for HEAD)')
    args = parser.parse_args(argv)
    if where := os.environ.get('BUILD_WORKING_DIRECTORY'):  # bazel run starts in its runfiles
        os.chdir(where)
    if not (args.run / 'kernel.log').exists():
        print(f'{args.run} has no kernel.log: not a saved run')
        return 2
    name = args.name or args.run.name
    m = manifest(args.run, name, args.commit, args.also, args.root)
    (args.run / 'known-good.json').write_text(json.dumps(m, indent=1) + '\n')
    print(table(m))
    if args.archive:
        print(f'archived to {archive(args.run, name, args.archive)}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
