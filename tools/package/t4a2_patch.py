"""The C1 image's source change against T4-A1's: one CONFIG word, three texts, nothing else.

    python3 tools/package/t4a2_patch.py --out DIR     writes the patched copies of the three files into DIR
    python3 tools/package/t4a2_patch.py --out DIR --copy FILE...
                                                      writes every FILE into DIR by name, the three patched and the rest byte for byte
                                                      (the //boot:diag_t4a2_sources step; it fails unless all three patched files are given)

C1 arms timer 5 and WDT0 exactly as T4-A1 does, with the PMC reset action (CONFIG bit 15, as Linux sets it) on, and stops after the
same 0.5 s. T4-A1's own sources are not edited, so its verified package is untouched. A replacement that does not match exactly once
fails: a drifted T4-A1 source must be looked at, not patched around. Not approved to run.
"""

import argparse
import sys
from pathlib import Path

LOADER = Path('boot/diag/loader')
CONFIG_C1 = 0x00008785

PATCHES = {
    't4a1.h': [
        ('#define SWITCH_T4A1_CONFIG_WORD  0x00000785u', '#define SWITCH_T4A1_CONFIG_WORD  0x00008785u'),
    ],
    't4a1_regs.c': [
        (
            '_Static_assert(!(SWITCH_T4A1_CONFIG_WORD & SWITCH_T4A1_ACTION_BITS), "no expiry action bit in the CONFIG word");',
            '_Static_assert((SWITCH_T4A1_CONFIG_WORD & SWITCH_T4A1_ACTION_BITS) == 0x00008000u, "only the PMC reset action bit is set");',
        ),
    ],
    't4a1_report.c': [
        (
            '"T4A1 START. TIMER 5 AND WDT0. COUNTER ONLY. NO EXPIRY ACTION BIT"',
            '"T4A2 START. TIMER 5 AND WDT0. RESET BIT SET. STOPPED AFTER HALF A SECOND"',
        ),
        (
            '"NEXT: WDT0 CONFIG TO 00000785. TIMER 5. PERIOD 120. BITS 12 TO 15 CLEAR"',
            '"NEXT: WDT0 CONFIG TO 00008785. TIMER 5. PERIOD 120. BIT 15 SET. BITS 12 TO 14 CLEAR"',
        ),
    ],
}


def patched(name: str, text: str) -> str:
    for old, new in PATCHES[name]:
        if text.count(old) != 1:
            raise SystemExit(f'{name}: expected exactly one match of {old!r}, found {text.count(old)}')
        text = text.replace(old, new)
    return text


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--copy', nargs='+', type=Path, metavar='FILE')
    args = parser.parse_args(argv)
    args.out.mkdir(parents=True, exist_ok=True)
    if args.copy:
        names = [path.name for path in args.copy]
        if len(set(names)) != len(names):
            raise SystemExit('two files share a name')
        missing = sorted(set(PATCHES) - set(names))
        if missing:
            raise SystemExit(f'the files to patch were not given: {", ".join(missing)}')
        for path in args.copy:
            target = args.out / path.name
            if path.name in PATCHES:
                target.write_text(patched(path.name, path.read_text()))
            else:
                target.write_bytes(path.read_bytes())
        return 0
    for name in PATCHES:
        (args.out / name).write_text(patched(name, (LOADER / name).read_text()))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
