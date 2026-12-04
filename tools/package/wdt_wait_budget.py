"""Whether a planned long wait (C2, C2b) fits inside the heat a T2-L run measured.

    python3 tools/package/wdt_wait_budget.py --record t2l-record.txt --wait-s 95 --limit-c 60 --margin 3 --min-observation-ratio 0.1

The record is the output of t2l_screen.py for a clean T2-L run. The projection is the run's highest reading plus a rise rate times the
wait times a margin; the rate is the run's rise over its elapsed time, with one sensor step (62.5 mC) added because a rise under one step
cannot be told from none. It is arithmetic on one measurement, not a prediction: the console is fan-off and idle in both, the loader
differs in what the CPU does, and nothing here reads a sensor. The limit, the margin and the minimum share of the wait the run must
have covered are the owner's and have no defaults. Exit 0 only if the run was clean, long enough and the projection stays under the limit.
"""

import argparse
import sys
from pathlib import Path

SENSOR_STEP_C = 0.0625


def read_record(text: str) -> dict[str, str]:
    return dict(line.split('=', 1) for line in text.splitlines() if '=' in line and not line.startswith(('#', 'finding', 'note')))


def projection(record: dict[str, str], wait_s: float, margin: float) -> tuple[float, float]:
    elapsed_s = int(record['elapsed_us']) / 1e6
    rise = max(0.0, float(record['highest_c']) - float(record['first_c'])) + SENSOR_STEP_C
    rate = rise / elapsed_s
    return rate, float(record['highest_c']) + rate * wait_s * margin


def problems(record: dict[str, str], wait_s: float, limit_c: float, margin: float, ratio: float) -> list[str]:
    if record.get('verdict') != 'CLEAN_PASS':
        return ['the T2-L record is not a CLEAN_PASS']
    found = []
    if margin < 1:
        found.append('the margin is under 1')
    if int(record['elapsed_us']) / 1e6 < wait_s * ratio:
        found.append('the T2-L run covered less of the wait than the owner requires, so its rate is not enough to project from')
    rate, projected = projection(record, wait_s, margin)
    if projected >= limit_c:
        found.append(f'projected {projected:.3f} C reaches the limit {limit_c:.3f} C (rate {rate * 1000:.2f} mC/s)')
    return found


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--record', required=True, type=Path)
    parser.add_argument('--wait-s', required=True, type=float)
    parser.add_argument('--limit-c', required=True, type=float)
    parser.add_argument('--margin', required=True, type=float)
    parser.add_argument('--min-observation-ratio', required=True, type=float)
    args = parser.parse_args(argv)
    record = read_record(args.record.read_text())
    found = problems(record, args.wait_s, args.limit_c, args.margin, args.min_observation_ratio)
    if record.get('verdict') == 'CLEAN_PASS':
        rate, projected = projection(record, args.wait_s, args.margin)
        print(f'rate_mc_per_s={rate * 1000:.2f}\nprojected_c={projected:.3f}')
    for problem in found:
        print(f'finding: {problem}', file=sys.stderr)
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
