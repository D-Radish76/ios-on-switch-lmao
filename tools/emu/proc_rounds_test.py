"""proc_rounds.py over lines in the form SwitchProc writes them."""

import unittest

from tools.emu import proc_rounds

LOG = '\n'.join(
    [
        '[ 41.3]: SwitchProc: round 1 at 41.3 s (heartbeat): 2 of 2 processes',
        '[ 41.3]: SwitchProc: lsd[101] cpu 2540 ms (first look), 12 threads: 9 idle in a run loop, 2 parked, 0 unchanged, 1 not shown;',
        '[ 71.4]: SwitchProc: round 2 at 71.4 s (a SpringBoard stall began or ended): 2 of 2 processes',
        '[ 71.4]: SwitchProc: lsd[101] cpu 4895 ms (+2355 ms in 30.1 s), 12 threads: 9 idle in a run loop, 2 parked, 0 unchanged, 1 not shown',
        '[ 71.4]: SwitchProc: lsd[101] cpu 4895 ms (+2355 ms in 30.1 s), 12 threads: 9 idle in a run loop, 2 parked, 0 unchanged, 1 not shown',
        '[ 71.4]: SwitchProc: com.apple.datami[102] cpu 55 ms (first look), 4 threads: 2 idle in a run loop, 0 parked, 0 unchanged, 2 not shown',
        '[ 71.4]: SwitchProc: com.apple.datami[102] thread 0x21c - blocked 80.2 s, cpu 3 ms, pri 31: a then waits for lsd[101] thread 0x2ae (x); then waits for a[1] thread 0x1 (y); chain ends: no owner; dsc 0x1 [cut]',
        '[ 71.4]: SwitchProc: lsd[101] thread 0x2ae - blocked 3.0 s, cpu 3 ms, pri 31: ulock, frames dsc 0x1 main+0x2',
    ]
)


class ProcRoundsTest(unittest.TestCase):
    def test_a_line_found_twice_counts_once(self):
        self.assertEqual(len([x for x in proc_rounds.lines(LOG) if 'cpu 4895' in x]), 1)

    def test_cpu_by_round_per_process(self):
        table = proc_rounds.cpu_by_round(LOG)
        self.assertEqual(table[('lsd', 101)], [(1, 41.3, 2540, None), (2, 71.4, 4895, 2355)])
        self.assertEqual(table[('com.apple.datami', 102)], [(2, 71.4, 55, None)])

    def test_thread_lines_are_not_process_lines(self):
        self.assertEqual(len(proc_rounds.cpu_by_round(LOG)), 2)

    def test_cut_line_shows_what_it_still_holds(self):
        (cut,) = proc_rounds.cut_lines(LOG)
        self.assertEqual(cut['who'], 'com.apple.datami[102] thread 0x21c')
        self.assertEqual(cut['hops'], 2)
        self.assertTrue(cut['chain_ended'])
        self.assertTrue(cut['user_frames'])

    def test_report_names_every_process_and_the_cut_count(self):
        text = proc_rounds.report(LOG)
        self.assertIn('lsd[101]', text)
        self.assertIn('1 cut lines', text)

    def test_empty_log(self):
        self.assertEqual(proc_rounds.report('nothing'), '0 cut lines')


if __name__ == '__main__':
    unittest.main()
