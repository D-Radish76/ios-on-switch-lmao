"""proc_rounds.py over the form the kernel log really has: os_log writes no newlines, so records run together."""

import os
import sys
import unittest

from tools.emu import proc_rounds

HEAD = 'SwitchProc: round {n} at {t} s (heartbeat): 4 of 4 processes'
LSD = 'SwitchProc: lsd[103] cpu {cpu} ms (+{d} ms in 30.0 s), 12 threads: 9 idle in a run loop, 2 parked, 0 unchanged, 1 not shown;'
LSD_FIRST = 'SwitchProc: lsd[103] cpu 45578 ms (first look), 12 threads: 9 idle in a run loop, 2 parked, 0 unchanged, 1 not shown;'
THREAD = 'SwitchProc: lsd[103] thread 0x338 - blocked {s} s, cpu 0 ms, pri 47: ulock; chain ends: the wait names no owner thread; dsc 0x18f558e40 dsc 0x187d7cb08 main+0x2277c'
WRAP = 'SwitchProc: com.apple.migrat[{pid}] cpu {cpu} ms (+{d} ms in 30.0 s), 4 threads: 2 idle in a run loop, 0 parked, 0 unchanged, 2 not shown;'
CUT_LINE = 'SwitchProc: com.apple.datami[104] thread 0x21c - blocked 80.2 s, cpu 3 ms, pri 31: a then waits for lsd[103] thread 0x2ae (x); then waits for a[1] thread 0x1 (y); dsc 0x1 dsc 0x2 [cut]'


def stamp(seconds: float) -> str:
    return f'[{seconds:10.6f}]: '


# One run together: timestamps in front of some records, none before others, a different message straight after a cut
# line and straight after a normal one, and a SpringBoard line in between.
RUN = ''.join(
    [
        stamp(41.3) + HEAD.format(n=1, t='41.3'),
        stamp(41.3) + LSD_FIRST,
        THREAD.format(s='16.4'),
        stamp(71.4) + HEAD.format(n=2, t='71.4'),
        LSD.format(cpu=63647, d=18069),
        CUT_LINE + stamp(71.5) + 'SwitchStall: SpringBoard[26] main thread 0x10e blocked 2.3 s',
        WRAP.format(pid=127, cpu=67, d=0),
        THREAD.format(s='76.5') + 'SwitchSched 1/2 something',
        stamp(101.4) + HEAD.format(n=3, t='101.4'),
        LSD.format(cpu=64613, d=966),
        WRAP.format(pid=296, cpu=566, d=566),
        THREAD.format(s='136.6') + 'IOKit message with no newline',
    ]
)
TWICE = RUN + '\n' + RUN


class RecordsTest(unittest.TestCase):
    def test_records_run_together_are_split(self):
        found = proc_rounds.lines(RUN)
        self.assertEqual(sum(1 for r in found if r.startswith('SwitchProc: round')), 3)
        self.assertEqual(len(found), 12)
        self.assertTrue(all(r.startswith('SwitchProc: ') for r in found))

    def test_a_cut_line_ends_at_its_mark_whatever_follows(self):
        (cut,) = proc_rounds.cut_lines(RUN)
        self.assertEqual(cut['who'], 'com.apple.datami[104] thread 0x21c')
        self.assertEqual(cut['hops'], 2)
        self.assertFalse(cut['chain_ended'])
        self.assertTrue(cut['user_frames'])
        self.assertTrue(all(not r.endswith('SwitchStall') for r in proc_rounds.lines(RUN)))
        self.assertTrue([r for r in proc_rounds.lines(RUN) if '[cut]' in r][0].endswith('[cut]'))

    def test_a_cut_line_followed_by_anything_ends_at_its_mark(self):
        found = proc_rounds.lines(CUT_LINE + 'IOKit: some other message' + 'x' * 5)
        self.assertEqual(found, [CUT_LINE])

    def test_other_switch_messages_and_newlines_end_a_record(self):
        for text in (THREAD.format(s='1.0') + 'SwitchSched 1/2 x', THREAD.format(s='1.0') + '\nplain line', THREAD.format(s='1.0') + 'SwitchStall: SpringBoard'):
            self.assertEqual(proc_rounds.lines(text), [THREAD.format(s='1.0')])
        self.assertFalse(any('SwitchSched' in r or 'SwitchStall' in r for r in proc_rounds.lines(RUN)))

    def test_a_log_read_twice_gives_the_same_records(self):
        self.assertEqual(proc_rounds.lines(TWICE), proc_rounds.lines(RUN))
        self.assertEqual(len(proc_rounds.cut_lines(TWICE)), 1)

    def test_timestamps_end_a_record(self):
        found = proc_rounds.lines('SwitchProc: lsd[1] thread 0x1 - blocked 1.0 s, cpu 0 ms, pri 1: x' + stamp(5.0) + 'other')
        self.assertEqual(found, ['SwitchProc: lsd[1] thread 0x1 - blocked 1.0 s, cpu 0 ms, pri 1: x'])


# What SwitchProc writes once a thread's frames do not fit on its line: the line without them, then a line of its own.
MAIN_ONLY = 'SwitchProc: backboardd[58] thread 0x1e8 - blocked 88.0 s, cpu 7 ms, pri 31: ulock; chain ends: the wait names no owner thread;'
FRAMES_LINE = 'SwitchProc: backboardd[58] thread 0x1e8 user pc dsc 0x1d21d30bc lr main+0x81e90, frames main+0x22a9c main+0x2277c'
MORE_LINE = 'SwitchProc: backboardd[58] thread 0x1e8 more user frames: frames after the first 8: main+0x22a14 main+0x5; the walk ends at the top after 11 frames'
NOT_REACHED = 'SwitchProc: backboardd[58] thread 0x200 - blocked 9.0 s, cpu 1 ms, pri 31: ulock; chain ends: the wait names no owner thread; [cut]'
OMITTED_LINE = "SwitchProc: backboardd[58] 3 frame lines not written (the process's share of the round is spent)"
SPLIT = ''.join([HEAD.format(n=4, t='131.5'), MAIN_ONLY, FRAMES_LINE, MORE_LINE, NOT_REACHED, OMITTED_LINE])


class SeparateFramesTest(unittest.TestCase):
    def test_a_frames_line_is_a_record_of_its_own(self):
        found = proc_rounds.lines(SPLIT)
        self.assertEqual(found[1:], [MAIN_ONLY, FRAMES_LINE, MORE_LINE, NOT_REACHED, OMITTED_LINE])

    def test_the_thread_timeline_joins_its_frames(self):
        (row,) = proc_rounds.thread_timeline(SPLIT, '0x1e8')
        self.assertEqual(row['seconds'], 88.0)
        self.assertEqual(row['frames'], ['dsc 0x1d21d30bc', 'main+0x81e90', 'main+0x22a9c', 'main+0x2277c', 'main+0x22a14', 'main+0x5'])
        self.assertTrue(row['frames_line'])

    def test_a_thread_whose_frames_were_never_read_has_none(self):
        (row,) = proc_rounds.thread_timeline(SPLIT, '0x200')
        self.assertEqual(row['frames'], [])
        self.assertFalse(row['frames_line'])
        (cut,) = proc_rounds.cut_lines(SPLIT)
        self.assertEqual(cut['who'], 'backboardd[58] thread 0x200')
        self.assertFalse(cut['user_frames'])
        self.assertFalse(cut['frames_line'])

    def test_a_cut_line_whose_frames_have_their_own_line(self):
        text = SPLIT.replace(MAIN_ONLY, MAIN_ONLY + ' [cut]')
        cuts = {c['who']: c for c in proc_rounds.cut_lines(text)}
        self.assertTrue(cuts['backboardd[58] thread 0x1e8']['frames_line'])
        self.assertFalse(cuts['backboardd[58] thread 0x200']['frames_line'])

    def test_frame_lines_left_out_are_counted_by_process(self):
        self.assertEqual(proc_rounds.frame_lines_not_written(SPLIT + SPLIT), {'backboardd[58]': 3})
        self.assertIn('backboardd[58]: 3 frame lines not written', proc_rounds.report(SPLIT))

    def test_the_continuation_lines_are_not_process_lines(self):
        self.assertEqual(proc_rounds.cpu_by_round(SPLIT), {})


STALL_A = (
    'SwitchStall: SpringBoard[26] main thread 0x10d blocked 177.8 s (since 16.6 s of uptime, pri 47): mach_msg receive '
    'on port 0x1; sync link 4 NO_LINKAGE; reply port: a message was sent to it no, its link was lost yes; user pc dsc 0x11 '
    'lr dsc 0x12, frames dsc 0x13 dsc 0x14 [cut]'
)
STALL_B = (
    'SwitchStall: SpringBoard[26] main thread 0x10d blocked 3.0 s (since 194.7 s of uptime, pri 47): mach_msg receive '
    'on port 0x2; sync link 4 NO_LINKAGE; user pc dsc 0x21 lr dsc 0x22, frames dsc 0x23 S dsc 0x24 Switch'
)
STALL_B_MORE = 'SwitchStall: SpringBoard[26] thread 0x10d more user frames: frames after the first 8: dsc 0x25 dsc 0x26'
CRASH = 'SwitchCrash: com.apple.migrat[127] exit reason namespace 1 code 0x2: Signal 6'
CRASH2 = 'SwitchCrash: bluetoothd[88] exit reason namespace 1 code 0x3: Something Broke'
LOGS = stamp(1.0) + STALL_A + stamp(194.7) + STALL_B + STALL_B_MORE + stamp(195.0) + CRASH + '\n' + CRASH2 + '\n'


class RecordsOfOtherMessagesTest(unittest.TestCase):
    def test_a_stall_record_is_whole_and_ends_at_its_cut_mark(self):
        found = proc_rounds.tagged(LOGS, 'SwitchStall: SpringBoard')
        self.assertEqual(found[0], STALL_A)
        self.assertEqual(len(found), 3)

    def test_since_keeps_the_later_waits_with_their_frames_line(self):
        found = proc_rounds.tagged(LOGS, 'SwitchStall: SpringBoard', since=190.0)
        self.assertEqual(len(found), 2)
        self.assertTrue(found[0].startswith('SwitchStall: SpringBoard[26] main thread 0x10d blocked 3.0 s'))
        self.assertIn('dsc 0x26', found[1])

    def test_a_crash_record_is_whole_even_with_a_capital_s_in_it(self):
        found = proc_rounds.tagged(LOGS, 'SwitchCrash')
        self.assertEqual(found, [CRASH, CRASH2])
        self.assertEqual(proc_rounds.tagged(LOGS, 'SwitchCrash', match='[127]'), [CRASH])
        self.assertEqual(proc_rounds.tagged(LOGS, 'SwitchCrash', match='[999]'), [])

    def test_a_record_read_twice_counts_once(self):
        self.assertEqual(len(proc_rounds.tagged(LOGS + LOGS, 'SwitchCrash')), 2)


class WholeFramesTest(unittest.TestCase):
    def test_the_last_address_before_the_cut_mark_is_not_counted(self):
        cut = 'SwitchProc: lsd[1] thread 0x1 - blocked 1.0 s, cpu 0 ms, pri 1: x; dsc 0x18f5 dsc 0x187d7c [cut]'
        self.assertEqual(proc_rounds.frames_of(cut), ['dsc 0x18f5'])
        whole = cut.replace(' [cut]', '')
        self.assertEqual(proc_rounds.frames_of(whole), ['dsc 0x18f5', 'dsc 0x187d7c'])
        self.assertEqual(proc_rounds.frames_of('SwitchProc: x frames dsc 0x1; text [cut]'), ['dsc 0x1'])

    def test_a_cut_line_with_only_a_possibly_partial_address_reached_no_frames(self):
        text = 'SwitchProc: lsd[1] thread 0x1 - blocked 1.0 s, cpu 0 ms, pri 1: x dsc 0x18 [cut]'
        (cut,) = proc_rounds.cut_lines(text)
        self.assertFalse(cut['user_frames'])

    def test_addresses_are_whole_and_once(self):
        found = [
            'SwitchStall: a dsc 0x1 dsc 0x2 dsc 0x3 [cut]',
            'SwitchStall: b dsc 0x2 main+0x4',
        ]
        self.assertEqual(proc_rounds.addresses(found), ['dsc 0x1', 'dsc 0x2', 'main+0x4'])

    def test_an_old_more_line_is_not_a_separate_user_line(self):
        old = HEAD.format(n=1, t='10.0') + MAIN_CUT + MORE_LINE
        (cut,) = proc_rounds.cut_lines(old)
        self.assertFalse(cut['frames_line'])
        (row,) = proc_rounds.thread_timeline(old, '0x1e8')
        self.assertTrue(row['more_line'])
        self.assertFalse(row['frames_line'])


MAIN_CUT = 'SwitchProc: backboardd[58] thread 0x1e8 - blocked 88.0 s, cpu 7 ms, pri 31: ulock; chain ends: x; dsc 0x7 [cut]'
FOLLOW = ''.join(
    [
        HEAD.format(n=1, t='101.4'),
        'SwitchProc: backboardd[58] thread 0x1e8 - blocked 88.0 s, cpu 7 ms, pri 31: ulock; chain ends: x;',
        'SwitchProc: backboardd[58] thread 0x1e8 user pc dsc 0x1, frames dsc 0x2 main+0x81e90 main+0x22a9c',
        HEAD.format(n=2, t='161.6'),
        'SwitchProc: backboardd[58] thread 0x1e8 - blocked 148.2 s, cpu 7 ms, pri 31: ulock; chain ends: x; dsc 0x1, frames main+0x81e90',
        HEAD.format(n=3, t='192.1'),
        'SwitchProc: backboardd[58] thread 0x1e8 - running cpu 9 ms, pri 31: dsc 0x1, frames main+0x22a9c',
        'SwitchStall: SpringBoard[26] main thread 0x10e blocked 3.0 s (since 16.6 s of uptime, pri 47): x',
        'SwitchStall: SpringBoard[26] main thread 0x10e ran again 177.8 s after it blocked (pri 47)',
        'SwitchStall: SpringBoard[26] main thread 0x10e blocked 3.0 s (since 194.7 s of uptime, pri 47): y',
    ]
)


class FollowTest(unittest.TestCase):
    def test_a_frame_by_round_against_springboards_waits(self):
        out = proc_rounds.follow(FOLLOW, 'main+0x81e90')
        self.assertEqual(len(out), 6)
        self.assertIn('round 1: backboardd[58] thread 0x1e8 blocked 88.0 s has main+0x81e90', out[1])
        self.assertTrue(any('round 2' in r and 'still has main+0x81e90' in r for r in out))
        self.assertTrue(any('round 3' in r and 'no longer has main+0x81e90' in r for r in out))

    def test_springboards_waits_come_in_time_order(self):
        out = proc_rounds.follow(FOLLOW, 'main+0x81e90')
        self.assertIn('16.6 s  SpringBoard main thread 0x10e began a wait', out[0])
        times = [float(r.split(' s ')[0]) for r in out]
        self.assertEqual(times, sorted(times))
        self.assertTrue(any('ran again (about 194.4 s)' in r for r in out))
        self.assertTrue(any('194.7 s  SpringBoard main thread 0x10e began a wait' in r for r in out))

    def test_a_longer_frame_is_not_the_one_asked_for(self):
        out = proc_rounds.follow(FOLLOW, 'main+0x81e9')
        self.assertFalse(any('has main' in r for r in out))


class InterestingThreadsTest(unittest.TestCase):
    def test_the_longest_waits_and_the_most_cpu_of_one_process(self):
        text = ''.join(
            [
                'SwitchProc: lsd[1] thread 0x1 - blocked 10.0 s, cpu 5 ms, pri 1: x',
                'SwitchProc: lsd[1] thread 0x1 - blocked 90.0 s, cpu 5 ms, pri 1: x',
                'SwitchProc: lsd[1] thread 0x2 - running cpu 60000 ms, pri 1: x',
                'SwitchProc: lsd[1] thread 0x3 - blocked 20.0 s, cpu 9000 ms, pri 1: x',
                'SwitchProc: lsd[1] thread 0x4 - blocked 1.0 s, cpu 1 ms, pri 1: x',
                'SwitchProc: lsd[1] thread 0x5 - blocked 2.0 s, cpu 2 ms, pri 1: x',
                'SwitchProc: lsd[1] thread 0x6 - blocked 3.0 s, cpu 3 ms, pri 1: x',
                'SwitchProc: backboardd[2] thread 0x7 - blocked 500.0 s, cpu 7 ms, pri 1: x',
            ]
        )
        self.assertEqual(proc_rounds.interesting_threads(text, 'lsd'), ['0x1', '0x3', '0x6', '0x2'])
        self.assertEqual(proc_rounds.interesting_threads(text, 'nothing'), [])


class RoundSelectionTest(unittest.TestCase):
    TEXT = ''.join(
        HEAD.format(n=n, t=f'{n * 10}.0') + f'SwitchProc: com.apple.migrat[{pid}] cpu {n} ms (+1 ms in 10.0 s), 1 threads: x;'
        for n, pid in [(1, 120), (2, 120), (3, 287), (4, 327), (5, 327)]
    )

    def test_a_range_is_first_last_open_or_the_last_n(self):
        self.assertEqual(proc_rounds.round_range(self.TEXT, '2:4'), (2, 4))
        self.assertEqual(proc_rounds.round_range(self.TEXT, '3'), (3, 3))
        self.assertEqual(proc_rounds.round_range(self.TEXT, '3:'), (3, 5))
        self.assertEqual(proc_rounds.round_range(self.TEXT, 'last:2'), (4, 5))
        self.assertEqual(proc_rounds.round_range(self.TEXT, 'last:50'), (1, 5))

    def test_the_records_of_one_pid_in_a_range(self):
        out = proc_rounds.rounds_report(self.TEXT, 3, 5, '[327]')
        self.assertEqual(out.count('[327]'), 2)
        self.assertNotIn('[287]', out)
        self.assertNotIn('round', out)

    def test_the_whole_addresses_of_a_range(self):
        text = HEAD.format(n=1, t='1.0') + 'SwitchProc: a[7] thread 0x1 - running cpu 1 ms, pri 1: dsc 0x1, frames main+0x2 dsc 0x3 [cut]'
        out = proc_rounds.rounds_report(text, 1, 1, '[7]')
        self.assertEqual(proc_rounds.addresses(out.split('\n')), ['dsc 0x1', 'main+0x2'])

    def test_pids_of_a_name_in_first_seen_order(self):
        self.assertEqual(proc_rounds.pids_of(self.TEXT, 'com.apple.migrat'), [120, 287, 327])
        self.assertEqual(proc_rounds.pids_of(self.TEXT, 'lsd'), [])


CRASH_LOG = '\n'.join(
    [
        'SwitchCrash: iconservicesagent[114] signal 11 exception 1 code 0x1 subcode 0x0',
        'SwitchCrash: pc 0x0 lr 0x1976faac4 sp 0x16d1 fp 0x16d2 far 0x0 esr 0x82000006 cpsr 0x80001000 slide 0x1000',
        'SwitchCrash: x0 0x1 x1 0x2 x2 0x3 x3 0x4 x4 0x5 x5 0x6 x6 0x7 x7 0x8',
        'SwitchCrash: user pc 0x0 lr dsc 0x1976faac4, frames dsc 0x1976fb000 dsc 0x1976fb100; far 0x0',
        'SwitchCrash: iconservicesagent[114] more user frames: frames after the first 8: dsc 0x197700000',
        'SwitchCrash: bluetoothd[88] signal 6 exception 0 code 0x0 subcode 0x0',
        'SwitchCrash: pc 0x1 lr 0x2 sp 0x3',
        'SwitchCrash: com.apple.migrat[327] exit reason namespace 1 code 0x2: Signal 6',
        '',
    ]
)


class CrashGroupsTest(unittest.TestCase):
    def test_the_lines_without_a_pid_belong_to_the_header_before_them(self):
        groups = proc_rounds.crash_groups(CRASH_LOG)
        self.assertEqual([len(g) for g in groups], [5, 2, 1])
        self.assertIn('x0 0x1', groups[0][2])
        self.assertIn('more user frames', groups[0][4])
        self.assertNotIn('pc 0x1', ' '.join(groups[0]))

    def test_a_crash_is_chosen_by_its_header_and_gives_its_whole_addresses(self):
        (one,) = proc_rounds.crash_report(CRASH_LOG, 'iconservices')
        self.assertEqual(
            proc_rounds.addresses(one.split('\n')),
            ['dsc 0x1976faac4', 'dsc 0x1976fb000', 'dsc 0x1976fb100', 'dsc 0x197700000'],
        )
        self.assertEqual(len(proc_rounds.crash_report(CRASH_LOG)), 3)
        self.assertEqual(proc_rounds.crash_report(CRASH_LOG, 'locationd'), [])

    def test_a_more_line_of_another_pid_starts_its_own_group(self):
        text = CRASH_LOG.replace('bluetoothd[88] signal', 'bluetoothd[88] signal') + 'SwitchCrash: lsd[9] more user frames: x dsc 0x5\n'
        self.assertEqual(len(proc_rounds.crash_groups(text)), 4)


class RoundsWithTest(unittest.TestCase):
    def test_the_rounds_a_watched_process_was_read_in(self):
        text = ''.join(
            [
                HEAD.format(n=1, t='15.3'),
                'SwitchProc: locationd[63] cpu 5 ms (first look), 3 threads: x;',
                HEAD.format(n=2, t='45.3'),
                'SwitchProc: backboardd[58] cpu 5 ms (first look), 3 threads: x;',
                HEAD.format(n=13, t='372.6'),
                'SwitchProc: locationd[63] thread 0x1 - blocked 1.0 s, cpu 1 ms, pri 1: x',
            ]
        )
        self.assertEqual(proc_rounds.rounds_with(text, 'locationd'), ['round 1 at 15.3 s', 'round 13 at 372.6 s'])
        self.assertEqual(proc_rounds.rounds_with(text, 'lsd'), [])


LOCATIONd = ''.join(
    [
        HEAD.format(n=1, t='371.8'),
        'SwitchProc: locationd[63] thread 0x42d - blocked 12.0 s, cpu 1132 ms, pri 31: ipc; chain ends: x then waits for bluetoothd[351] thread 0x1044 (blocked);',
        'SwitchProc: locationd[63] thread 0x42c - blocked 12.0 s, cpu 5 ms, pri 31: ipc then waits for locationd[63] thread 0x42d (blocked);',
        HEAD.format(n=2, t='401.9'),
        'SwitchProc: locationd[63] thread 0x42d - blocked 42.0 s, cpu 1132 ms, pri 31: ipc; chain ends: x then waits for bluetoothd[351] thread 0x1044 (blocked);',
        'SwitchProc: locationd[63] thread 0x42d user pc dsc 0x1b7a72bbc, frames dsc 0x1b7a731c0 main+0x19743c0',
        'SwitchProc: bluetoothd[351] thread 0x1044 - blocked 1.0 s, cpu 1 ms, pri 31: x',
    ]
)


class WatchedProcessTest(unittest.TestCase):
    def test_every_thread_id_of_a_process_in_first_seen_order(self):
        self.assertEqual(proc_rounds.tids_of(LOCATIONd, 'locationd'), ['0x42d', '0x42c'])
        self.assertEqual(proc_rounds.tids_of(LOCATIONd, 'bluetoothd'), ['0x1044'])
        self.assertEqual(proc_rounds.tids_of(LOCATIONd, 'lsd'), [])

    def test_which_thread_waits_for_which_thread_of_which_pid(self):
        self.assertEqual(
            proc_rounds.waits_for(LOCATIONd, 'locationd'),
            [
                '0x42d waits for bluetoothd[351] thread 0x1044: 2 rounds, 371.8 s to 401.9 s',
                '0x42c waits for locationd[63] thread 0x42d: 1 rounds, 371.8 s to 371.8 s',
            ],
        )

    def test_a_reader_that_closes_first_is_not_an_error(self):
        import subprocess
        import tempfile

        with tempfile.NamedTemporaryFile('w', suffix='.log') as f:
            f.write(''.join(f'SwitchProc: locationd[63] thread 0x{n:x} - blocked 1.0 s, cpu {n} ms, pri 31: x' for n in range(5000)))
            f.flush()
            r = subprocess.run(
                f"{sys.executable} -m tools.emu.proc_rounds {f.name} --records 'SwitchProc: ' | head -1",
                shell=True,
                capture_output=True,
                text=True,
                env={**os.environ, 'PYTHONPATH': '.'},
            )
        self.assertEqual(r.stderr, '')
        self.assertIn('records', r.stdout)


class MentionsTest(unittest.TestCase):
    def test_which_pids_of_a_name_appear_in_what(self):
        text = (
            'SwitchStall: SpringBoard[26] main thread 0x1 blocked 3.0 s: chain locationd[71] 0x5\n'
            'SwitchProc: locationd[71] thread 0x5 - blocked 1.0 s, cpu 1 ms\n'
            'SwitchCrash: locationd[88] signal 11\n'
        )
        self.assertEqual(
            proc_rounds.mentions(text, 'locationd'),
            ['locationd[71]: SwitchProc 1, SwitchStall 1', 'locationd[88]: SwitchCrash 1'],
        )
        self.assertEqual(proc_rounds.mentions(text, 'lsd'), [])

    def test_records_of_one_kind_are_counted(self):
        text = 'SwitchProc: locationd[7] thread 0x1 - x\nSwitchProc: locationd[7] thread 0x2 - y\n'
        self.assertEqual(proc_rounds.mentions(text, 'locationd'), ['locationd[7]: SwitchProc 2'])

    def test_a_short_name_finds_the_long_and_the_short_form(self):
        text = HEAD.format(n=1, t='1.0') + 'SwitchProc: datamigrator[104] cpu 1 ms (first look), 2 threads: x;SwitchProc: com.apple.datami[102] cpu 1 ms (first look), 2 threads: x;'
        self.assertEqual(proc_rounds.pids_of(text, 'datami'), [104, 102])


class TablesTest(unittest.TestCase):
    def test_cpu_by_round_per_process(self):
        table = proc_rounds.cpu_by_round(TWICE)
        self.assertEqual(table[('lsd', 103)], [(1, 41.3, 45578, None), (2, 71.4, 63647, 18069), (3, 101.4, 64613, 966)])
        self.assertEqual(table[('com.apple.migrat', 127)], [(2, 71.4, 67, 0)])

    def test_thread_lines_are_not_process_lines(self):
        self.assertEqual(len(proc_rounds.cpu_by_round(RUN)), 3)

    def test_a_process_that_goes_and_one_that_comes(self):
        text = '\n'.join(proc_rounds.round_table(RUN))
        self.assertIn('round  3 at   101.4 s', text)
        self.assertIn('new com.apple.migrat[296]', text)
        self.assertIn('<new com.apple.migrat[296]; gone com.apple.migrat[127]>', text)
        self.assertIn('+966 ms', text)

    def test_lifetimes_name_first_and_last_round(self):
        found = proc_rounds.lifetimes(RUN)
        self.assertIn('com.apple.migrat[127] rounds 2 to 2 (71.4 to 71.4 s), last cpu 67 ms', found)
        self.assertIn('com.apple.migrat[296] rounds 3 to 3 (101.4 to 101.4 s), last cpu 566 ms', found)

    def test_report_has_every_part(self):
        text = proc_rounds.report(TWICE)
        for part in ('processes:', 'rounds:', '1 cut lines', 'lsd[103]'):
            self.assertIn(part, text)

    def test_empty_log(self):
        self.assertEqual(proc_rounds.report('nothing'), 'processes:\nrounds:\n0 cut lines')


class ThreadTest(unittest.TestCase):
    def test_one_threads_lines_across_rounds(self):
        rows = proc_rounds.thread_timeline(TWICE, '0x338')
        self.assertEqual([r['uptime'] for r in rows], [41.3, 71.4, 101.4])
        self.assertEqual([r['seconds'] for r in rows], [16.4, 76.5, 136.6])
        self.assertEqual(rows[1]['chain_end'], 'the wait names no owner thread')
        self.assertEqual(rows[0]['frames'], ['dsc 0x18f558e40', 'dsc 0x187d7cb08', 'main+0x2277c'])
        self.assertIn('thread 0x338: 3 lines', proc_rounds.timeline_report(RUN, '0x338'))

    def test_a_thread_that_is_not_there(self):
        self.assertEqual(proc_rounds.thread_timeline(RUN, '0x999'), [])

    def test_records_of_chosen_rounds(self):
        text = proc_rounds.rounds_report(TWICE, 3, 3)
        self.assertTrue(text.startswith('SwitchProc: round 3'))
        self.assertNotIn('round 2', text)


if __name__ == '__main__':
    unittest.main()
