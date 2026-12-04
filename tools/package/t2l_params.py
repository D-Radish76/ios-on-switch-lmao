"""Reads and checks boot/diag/t2l_params.bzl, the T2-L run parameters.

    python3 tools/package/t2l_params.py [--require-owner-set] [--defines]

Exit 0 only if the values are consistent with each other (and, with --require-owner-set, if the owner has set the status). The
checks are relations between the values, not a choice of them: the owner picks the numbers (ERISTA_T2L_PREP.md). --defines prints
the -D arguments the build uses.
"""

import argparse
import ast
import sys
from pathlib import Path

PARAMS_FILE = Path('boot/diag/t2l_params.bzl')
KEYS = ('STOP_MILLICELSIUS', 'STALE_MS', 'MAX_DROP_MILLICELSIUS', 'MAX_BAD_READS', 'PASSES', 'PERIOD_US', 'MAX_RUNTIME_US')
TMP451_STANDARD_RANGE_MAX_MC = 127000
ONE_SHOT_BOUND_US = 100000


def load(path: Path = PARAMS_FILE) -> tuple[str, dict[str, int]]:
    values = {}
    for node in ast.parse(path.read_text()).body:
        if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
            try:
                values[node.targets[0].id] = ast.literal_eval(node.value)
            except ValueError:
                pass  # T2L_DEFINES is computed in the file; t2l_params_test checks it equals defines()
    return values['T2L_PARAMS_STATUS'], values['T2L_PARAMS']


def problems(params: dict[str, int]) -> list[str]:
    found = [f'{k} is missing' for k in KEYS if k not in params]
    found += [f'{k} is not a positive integer' for k in KEYS if k in params and (not isinstance(params[k], int) or params[k] <= 0)]
    found += [f'{k} is not a T2-L parameter' for k in params if k not in KEYS]
    if found:
        return found
    p = params
    if p['STOP_MILLICELSIUS'] > TMP451_STANDARD_RANGE_MAX_MC:
        found.append('the stop limit is above the TMP451 standard range, so it could never be reached')
    if p['MAX_DROP_MILLICELSIUS'] >= p['STOP_MILLICELSIUS']:
        found.append('the glitch drop is not under the stop limit')
    if p['PERIOD_US'] < ONE_SHOT_BOUND_US:
        found.append('the period is under the one-shot conversion bound of 100 ms')
    if p['STALE_MS'] * 1000 <= p['PERIOD_US'] + ONE_SHOT_BOUND_US:
        found.append('the stale age does not cover one period and one conversion, so a healthy loop would read as stale')
    if p['MAX_RUNTIME_US'] < p['PASSES'] * p['PERIOD_US']:
        found.append('the time cap is under passes times period, so a clean run would always hit it')
    if any(v >= 2**32 for v in p.values()):
        found.append('a value does not fit 32 bits')
    return found


def defines(params: dict[str, int]) -> list[str]:
    return ['-DSWITCH_DIAG_T2=1', '-DSWITCH_DIAG_T2L=1'] + [f'-DSWITCH_T2L_{k}={params[k]}' for k in KEYS]


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--require-owner-set', action='store_true')
    parser.add_argument('--defines', action='store_true')
    parser.add_argument('--params', type=Path, default=PARAMS_FILE)
    args = parser.parse_args(argv)
    status, params = load(args.params)
    found = problems(params)
    if args.require_owner_set and status != 'OWNER_SET':
        found.append(f'the status is {status}, not OWNER_SET: these are placeholders')
    for problem in found:
        print(problem, file=sys.stderr)
    if args.defines and not found:
        print('\n'.join(defines(params)))
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
