"""Judge a transcribed T4-A1 screen: the START line and rows 1 to 8, as read from the photograph.

    python3 tools/package/t4a1_screen.py screen.txt           (add --c1 for the C1 image: CONFIG 00008785, T4A2 START)

Prints a run record in the style of boot/diag/erista-t4r-run1.txt and the findings. Exit 0 only for a clean pass: every
row present, every readback as written, the count fell with no expiry, the stop confirmed by a read after the first
attempt, six writes. It judges the words on the screen; it cannot tell a photograph from a typo, so the owner checks the
transcription against the photograph.
"""

import re
import sys
from pathlib import Path

PTV_WORD = 0xC003D090
CONFIG_WORD = 0x00000785
CONFIG_WORD_C1 = 0x00008785
CLOCK_PERMILLE = 50
INTERVAL_US = 500000
WRITES = 6


def field(text: str, pattern: str) -> re.Match[str] | None:
    return re.search(pattern, text)


def judge(lines: list[str], c1: bool = False) -> tuple[dict[str, str], list[str]]:
    config_word = CONFIG_WORD_C1 if c1 else CONFIG_WORD
    start = 'T4A2 START.' if c1 else 'T4A1 START.'
    record: dict[str, str] = {}
    problems: list[str] = []
    rows = {line.split('.')[0].split()[0]: line for line in lines if re.match(r'^[1-7] [A-Z]', line)}
    result = next((line for line in lines if line.startswith('RESULT ')), '')
    if not any(line.startswith(start) for line in lines):
        problems.append('no START line')
    for number, name in (('1', 'CLOCKS'), ('2', 'BEFORE'), ('3', 'PTV'), ('4', 'CONFIG'), ('5', 'START'), ('6', 'CONFIRM'), ('7', 'STOP')):
        if number not in rows or name not in rows[number]:
            problems.append(f'row {number} {name} missing')
    if not result:
        problems.append('no RESULT line')

    if m := field(rows.get('1', ''), r'TMRUS (\d+) US\. CNTPCT (\d+) US'):
        t, c = int(m[1]), int(m[2])
        record['calibrate_tmrus_us'], record['calibrate_cnt_us'] = m[1], m[2]
        if not t or not c or abs(t - c) * 1000 > c * CLOCK_PERMILLE:
            problems.append(f'clocks disagree: TMRUS {t} CNTPCT {c}')
    elif '1' in rows:
        problems.append('row 1 has no clock figures (the loader stopped before any write)')

    if m := field(rows.get('2', ''), r'TMR7 ([0-9A-F]{8}) TMR5 ([0-9A-F]{8}) CONFIG ([0-9A-F]{8}) STATUS ([0-9A-F]{8})'):
        record['before'] = ' '.join(m.groups())
        if any(int(g, 16) for g in m.groups()):
            problems.append('a word was not zero before the first write')
    elif '2' in rows:
        problems.append('row 2 unreadable')

    for number, word, label in (('3', PTV_WORD, 'PTV'), ('4', config_word, 'CONFIG')):
        row = rows.get(number, '')
        if m := field(row, r'SENT\. READBACK ([0-9A-F]{8}) (OK|DIFFERS)'):
            record[f'{label.lower()}_readback'] = m[1]
            if m[2] != 'OK' or int(m[1], 16) != word:
                problems.append(f'{label} read back {m[1]}, written {word:08X}')
        elif number in rows:
            problems.append(f'{label} was not sent')
    if '5' in rows and ('NOT SENT' in rows['5'] or 'DID NOT READ BACK' in rows['5']):
        problems.append('START was not sent or PTV and CONFIG did not read back')

    if m := field(rows.get('6', ''), r'STATUS ([0-9A-F]{8}) TO ([0-9A-F]{8})\. COUNT (\d+) TO (\d+)\. TMRUS (\d+) US\. CNTPCT (\d+) US'):
        s0, s1 = int(m[1], 16), int(m[2], 16)
        first, last, us = int(m[3]), int(m[4]), int(m[5])
        record.update(status_before=m[1], status_after=m[2], count_before=m[3], count_after=m[4], interval_tmrus_us=m[5])
        if not (s0 & 1 and s1 & 1):
            problems.append('STATUS was not active across the interval')
        if (s0 >> 12) & 3 or (s1 >> 12) & 3:
            problems.append('an expiry was counted inside the first 0.5 s')
        if last >= first:
            problems.append(f'the count did not fall ({first} to {last})')
        if us < INTERVAL_US:
            problems.append(f'the interval was {us} us, under {INTERVAL_US}')
    elif '6' in rows:
        problems.append('row 6 shows no confirmation')

    if m := field(rows.get('7', ''), r'PTV ([0-9A-F]{8}) STATUS ([0-9A-F]{8})'):
        record['stop_ptv'], record['stop_status'] = m[1], m[2]
        if int(m[1], 16) or int(m[2], 16) & 1:
            problems.append('the stop did not read idle')
        if (int(m[2], 16) >> 12) & 3:
            problems.append('an expiry was counted by the time of the stop')
        record['stop_count'] = str((int(m[2], 16) >> 4) & 0xFF)
        if 'count_after' in record and int(record['stop_count']) > int(record['count_after']):
            problems.append('the count at the stop is above the last count of the interval')
    elif '7' in rows:
        problems.append('row 7 shows no PTV and STATUS words')
    if '7' in rows and 'STOPPED AND CONFIRMED BY READ' not in rows['7']:
        problems.append('row 7 does not say the stop was confirmed by a read')
    if 'HOLD POWER' in ' '.join(lines):
        problems.append('the screen says HOLD POWER: follow the recovery steps')

    if m := field(result, r'^RESULT (PASS|NO PASS)\b.*?STOP ([0-9A-F]{4})\. WRITES (\d+)\. READS (\d+)'):
        record['screen_result'], record['screen_stop_code'], record['screen_writes'], record['screen_reads'] = m[1], m[2], m[3], m[4]
        if m[1] != 'PASS' or m[2] != '0000':
            problems.append(f'the loader says {m[1]} with stop code {m[2]}')
        if int(m[3]) != WRITES:
            problems.append(f'{m[3]} writes, a first-attempt run has {WRITES}')
    elif result:
        problems.append('RESULT line unreadable')

    record['verdict'] = 'CLEAN_PASS' if not problems else 'NOT_CLEAN'
    return record, problems


def main(argv: list[str]) -> int:
    args = argv[1:]
    c1 = '--c1' in args
    args = [a for a in args if a != '--c1']
    if len(args) != 1:
        print(__doc__)
        return 2
    lines = [line.strip() for line in Path(args[0]).read_text().splitlines() if line.strip()]
    record, problems = judge(lines, c1)
    for key, value in record.items():
        print(f'{key}={value}')
    for problem in problems:
        print(f'problem={problem}')
    return 0 if not problems else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
