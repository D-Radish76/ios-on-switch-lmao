"""Compare two runs of diag_images.py: same compiler, same hashes, except the images named as changed.

    python3 tools/package/diag_hash_compare.py BASE.txt HEAD.txt [--changed diag_t4a1 ...]

A hash only means something against another from the same compiler, so a different first line (the clang) is refused
instead of compared. Exit 0 when every other image has the same hash and inspection result in both.
"""

import argparse
import sys
from pathlib import Path


def parse(text: str) -> tuple[str, dict[str, tuple[str, str]]]:
    lines = [line for line in text.splitlines() if line.strip()]
    if not lines or not lines[0].startswith('clang'):
        raise SystemExit('the first line is not the compiler line diag_images.py prints')
    images = {}
    for line in lines[1:]:
        name, digest, *rest = line.split()
        images[name] = (digest, ' '.join(rest))
    return lines[0], images


def compare(base: str, head: str, changed: set[str]) -> list[str]:
    (base_clang, base_images), (head_clang, head_images) = parse(base), parse(head)
    if base_clang != head_clang:
        return [f'not comparable: {base_clang!r} against {head_clang!r}']
    problems = []
    for name in sorted(set(base_images) | set(head_images)):
        a, b = base_images.get(name), head_images.get(name)
        if name in changed:
            continue
        if a is None or b is None:
            problems.append(f'{name}: only in {"head" if a is None else "base"}')
        elif a != b:
            problems.append(f'{name}: {a[0][:12]} {a[1]} -> {b[0][:12]} {b[1]}')
    problems += [f'{name}: named as changed but in neither run' for name in sorted(changed - set(base_images) - set(head_images))]
    return problems


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('base', type=Path)
    p.add_argument('head', type=Path)
    p.add_argument('--changed', nargs='*', default=[])
    args = p.parse_args(argv)
    problems = compare(args.base.read_text(), args.head.read_text(), set(args.changed))
    for problem in problems:
        print(f'problem: {problem}')
    base_images = parse(args.base.read_text())[1] if not problems or 'not comparable' not in problems[0] else {}
    print(f'{len(base_images) - len(set(args.changed) & set(base_images))} images compared')
    print('SAME' if not problems else 'DIFFERENT')
    return 0 if not problems else 1


if __name__ == '__main__':
    sys.exit(main())
