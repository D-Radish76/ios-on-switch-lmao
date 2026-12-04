"""Judge a transcribed T2-L screen: the ten result lines, as read from the photograph.

    python3 tools/package/t2l_screen.py screen.txt [--params boot/diag/t2l_params.bzl]

The lines are the ones boot/diag/loader/t2l_report.c draws (CAR, BEFORE, LIMITS, PLAN, PASSES, REMOTE, HIGHEST DUTY, ELAPSED, LAST PASS,
T2L). The expected limits and plan come from the parameters file the image was built from, so a screen from another build does not
pass. Exit 0 only for a clean pass: every line present, the limits and plan as built, every pass a reading, the code 0000, the
readings on the sensor's 1/16 C grid and under the stop limit, the duty the curve gives for the highest reading, and the times
consistent. It judges the words on the screen; it cannot tell a photograph from a typo, so the owner checks the transcription.
"""

import argparse
import re
import sys
from pathlib import Path

import t2l_params

SRC_I2C1 = 0x00000003
PLLP_BASE = 0x48115408
DIVISOR_BEFORE = 0x00050001
DIVISOR_AFTER = 0x00FF0001
GRID = {0, 62, 125, 187, 250, 312, 375, 437, 500, 562, 625, 687, 750, 812, 875, 937}


def curve(celsius: int) -> int:
    """SwitchFan.h's switch_fan_curve with an unset last duty: what the highest reading of a run asks for."""
    return 102 if celsius >= 52 else 76 if celsius >= 47 else 51 if celsius >= 42 else 0


def millicelsius(text: str) -> int | None:
    m = re.fullmatch(r'(-?)(\d+)\.(\d{3})', text)
    return None if not m else (-1 if m[1] else 1) * (int(m[2]) * 1000 + int(m[3]))


def find(lines: list[str], prefix: str) -> str:
    return next((line for line in lines if line.startswith(prefix)), '')


def judge(lines: list[str], params: dict[str, int]) -> tuple[dict[str, str], list[str]]:
    record: dict[str, str] = {}
    problems: list[str] = []
    rows = {
        key: find(lines, key)
        for key in ('CAR RST_L', 'BEFORE CNFG', 'LIMITS STOP AT', 'PLAN PASSES', 'PASSES ', 'REMOTE FIRST', 'HIGHEST DUTY', 'ELAPSED US', 'LAST PASS', 'T2L ')
    }  # fmt: skip
    for key, row in rows.items():
        if not row:
            problems.append(f'line "{key.strip()}" missing')

    if m := re.search(r'SRC_I2C1 ([0-9A-F]{8}) PLLP_BASE ([0-9A-F]{8})', rows['CAR RST_L']):
        record['src_i2c1'], record['pllp_base'] = m[1], m[2]
        if int(m[1], 16) != SRC_I2C1 or int(m[2], 16) != PLLP_BASE:
            problems.append(f'CAR words are not the ones T2 measured (SRC_I2C1 {SRC_I2C1:08X}, PLLP_BASE {PLLP_BASE:08X})')
    elif rows['CAR RST_L']:
        problems.append('CAR line unreadable')
    if m := re.search(r'DIV ([0-9A-F]{8}) AFTER DIV ([0-9A-F]{8})', rows['BEFORE CNFG']):
        record['divisor_before'], record['divisor_after'] = m[1], m[2]
        if int(m[1], 16) != DIVISOR_BEFORE or int(m[2], 16) != DIVISOR_AFTER:
            problems.append(f'divisor words are not {DIVISOR_BEFORE:08X} then {DIVISOR_AFTER:08X}')
    elif rows['BEFORE CNFG']:
        problems.append('BEFORE line unreadable')

    if m := re.fullmatch(r'LIMITS STOP AT (\S+) C\. STALE MS (\d+)\. MAX DROP (\S+) C\. MAX BAD READS (\d+)', rows['LIMITS STOP AT']):
        want = (params['STOP_MILLICELSIUS'], params['STALE_MS'], params['MAX_DROP_MILLICELSIUS'], params['MAX_BAD_READS'])
        got = (millicelsius(m[1]), int(m[2]), millicelsius(m[3]), int(m[4]))
        record['limits'] = ' '.join(m.groups())
        if got != want:
            problems.append(f'limits on the screen {got} are not the build parameters {want}')
    elif rows['LIMITS STOP AT']:
        problems.append('LIMITS line unreadable')
    if m := re.fullmatch(r'PLAN PASSES (\d+)\. PERIOD US (\d+)\. TIME CAP US (\d+)', rows['PLAN PASSES']):
        record['plan'] = ' '.join(m.groups())
        if tuple(map(int, m.groups())) != (params['PASSES'], params['PERIOD_US'], params['MAX_RUNTIME_US']):
            problems.append('the plan on the screen is not the build parameters')
    elif rows['PLAN PASSES']:
        problems.append('PLAN line unreadable')

    passes = taken = refused = -1
    if m := re.fullmatch(r'PASSES (\d+)\. READINGS TAKEN (\d+)\. REFUSED OR FAILED (\d+)', rows['PASSES ']):
        passes, taken, refused = map(int, m.groups())
        record['passes'], record['taken'], record['refused'] = m.groups()
        if passes != params['PASSES']:
            problems.append(f'{passes} passes ran, {params["PASSES"]} were planned')
        if taken != passes or refused:
            problems.append('a pass was not a reading')
    elif rows['PASSES ']:
        problems.append('PASSES line unreadable')

    first = last = high = None
    if m := re.fullmatch(r'REMOTE FIRST (\S+) C\. LAST (\S+) C\. HIGHEST (\S+) C', rows['REMOTE FIRST']):
        first, last, high = (millicelsius(g) for g in m.groups())
        record['first_c'], record['last_c'], record['highest_c'] = m.groups()
        if None in (first, last, high):
            problems.append('a temperature is not NN.NNN')
        else:
            if any(v <= 0 or v > 127000 for v in (first, last, high)):
                problems.append('a reading is outside 0 to 127 C')
            if any(v % 1000 not in GRID for v in (first, last, high)):
                problems.append('a reading is not on the sensor 1/16 C grid (a transcription error?)')
            if high < max(first, last):
                problems.append('the highest reading is under the first or the last')
            if high >= params['STOP_MILLICELSIUS']:
                problems.append('the highest reading reached the stop limit')
    elif rows['REMOTE FIRST']:
        problems.append('REMOTE line unreadable')
    if m := re.search(r'ASK (\d+) OF 102\. SHOWN, NOT WRITTEN', rows['HIGHEST DUTY']):
        record['highest_duty'] = m[1]
        if high is not None and int(m[1]) != curve(high // 1000):
            problems.append(f'duty {m[1]} is not what the curve gives for {high / 1000:.3f} C ({curve(high // 1000)})')
    elif rows['HIGHEST DUTY']:
        problems.append('DUTY line unreadable')

    if m := re.fullmatch(r'ELAPSED US (\d+)\. LONGEST PASS US (\d+)', rows['ELAPSED US']):
        elapsed, longest = int(m[1]), int(m[2])
        record['elapsed_us'], record['longest_pass_us'] = m[1], m[2]
        if not longest or longest > elapsed:
            problems.append('the longest pass is zero or longer than the run')
        if passes > 0 and elapsed < (passes - 1) * params['PERIOD_US']:
            problems.append('the run is shorter than its own waits')
        if elapsed >= params['MAX_RUNTIME_US'] + longest:
            problems.append('the run passed its time cap by more than one pass')
    elif rows['ELAPSED US']:
        problems.append('ELAPSED line unreadable')

    if m := re.match(r'LAST PASS SENSOR CODE ([0-9A-F]{4})\.', rows['LAST PASS']):
        record['last_pass_code'] = m[1]
        if m[1] != '0000':
            problems.append(f'the last pass ended with sensor code {m[1]}')
    if m := re.match(r'T2L (COMPLETE|STOPPED) CODE ([0-9A-F]{4})\.', rows['T2L ']):
        record['result'], record['code'] = m[1], m[2]
        if m[1] != 'COMPLETE' or m[2] != '0000':
            problems.append(f'the run stopped with code {m[2]}: {rows["T2L "].split(". ", 1)[-1]}')
    elif rows['T2L ']:
        problems.append('RESULT line unreadable')

    record['verdict'] = 'CLEAN_PASS' if not problems else 'NOT_CLEAN'
    return record, problems


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('screen', type=Path)
    parser.add_argument('--params', type=Path, default=t2l_params.PARAMS_FILE)
    args = parser.parse_args(argv)
    status, params = t2l_params.load(args.params)
    record, problems = judge(args.screen.read_text().splitlines(), params)
    print(f'# T2-L screen, parameters {args.params} ({status})')
    for key, value in record.items():
        print(f'{key}={value}')
    for problem in problems:
        print(f'finding: {problem}', file=sys.stderr)
    if status != 'OWNER_SET':
        print('note: the parameters are placeholders; this is a host check, not a run record', file=sys.stderr)
    return 0 if not problems else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
