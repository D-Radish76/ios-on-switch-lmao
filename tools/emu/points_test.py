"""points.py: each of the ten points judged alone, and what the comparison with an OLED run says about a miss."""

import unittest

from tools.emu import points


def judged(board='erista', *, early=0, ready=False, stages=(), log=(), panic=None, readable=True):
    evidence = points.Evidence(readable=readable, early_stage=early, vm_ready=ready, stages_seen=set(stages))
    evidence.log, evidence.panic = list(log), panic
    return points.judge(board, evidence)


class PointsTest(unittest.TestCase):
    def test_ten_points_in_the_requested_order(self):
        self.assertEqual(
            [p.name for p in points.POINTS],
            ['adt', 'entry', 'stage21', 'vm-return', 'platform', 'startup', 'iokit', 'bsd', 'sd', 'root', 'root-found', 'launchd'],
        )

    def test_stage_21_is_not_the_return_from_arm_vm_init(self):
        status = judged(early=21)
        self.assertEqual(status['stage21'], points.DIRECT)
        self.assertEqual(status['vm-return'], points.MISSING)
        self.assertEqual(status['platform'], points.MISSING)

    def test_vm_return_is_not_iokit(self):
        status = judged(early=21, ready=True)
        self.assertEqual(status['vm-return'], points.DIRECT)
        self.assertEqual(status['iokit'], points.MISSING)
        self.assertEqual(status['bsd'], points.MISSING)

    def test_a_later_stage_implies_the_earlier_points_not_the_other_way(self):
        status = judged(stages=['mac_policy_initmach'])
        self.assertEqual(status['iokit'], points.DIRECT)
        for earlier in ('entry', 'stage21', 'vm-return', 'platform', 'startup'):
            self.assertEqual(status[earlier], points.DIRECT if earlier in ('entry', 'platform', 'startup') else points.IMPLIED)
        self.assertEqual(status['bsd'], points.MISSING)

    def test_iokit_needs_the_string_after_pe_init_iokit(self):
        self.assertEqual(judged(stages=['PE_init_iokit'])['iokit'], points.MISSING)
        self.assertEqual(judged(stages=['mac_policy_initmach'])['iokit'], points.DIRECT)

    def test_unreadable_records_are_not_a_miss(self):
        status = judged(readable=False)
        self.assertEqual(status['stage21'], points.UNOBSERVABLE)
        self.assertEqual(status['vm-return'], points.UNOBSERVABLE)

    def test_log_line_implies_the_early_points(self):
        status = judged(readable=False, log=['SwitchSD: ADMA2 on'])
        self.assertEqual(status['sd'], points.DIRECT)
        self.assertEqual(status['stage21'], points.IMPLIED)
        self.assertEqual(status['vm-return'], points.IMPLIED)

    def test_the_expected_root_wait_panic_reaches_the_last_point(self):
        status = judged(panic='panic(cpu 0): Failed to mount root device')
        self.assertEqual(status['root'], points.DIRECT)
        self.assertEqual(judged(panic='panic: something else')['root'], points.MISSING)

    def test_the_root_wait_panic_is_not_a_found_root(self):
        status = judged(panic='panic(cpu 0): Failed to mount root device')
        self.assertEqual(status['root-found'], points.MISSING)
        self.assertEqual(status['launchd'], points.MISSING)

    def test_found_root_and_mounted_root_are_separate_points(self):
        found = judged(log=['BSD root: disk0s1, major 1, minor 2'])
        self.assertEqual(found['root-found'], points.DIRECT)
        self.assertEqual(found['root'], points.DIRECT)
        self.assertEqual(found['launchd'], points.MISSING)
        mounted = judged(log=['[1(launchd)] something'])
        self.assertEqual(mounted['launchd'], points.DIRECT)
        self.assertEqual(mounted['root-found'], points.IMPLIED)

    def test_kernel_lines_for_init_do_not_count_as_launchd(self):
        self.assertEqual(judged(log=['[1(init)] x', '[0(kernel_task)] y'])['launchd'], points.MISSING)

    def test_adt_point_is_only_for_the_erista_board(self):
        self.assertEqual(judged('erista')['adt'], points.DIRECT)
        self.assertEqual(judged('oled')['adt'], points.MISSING)

    def test_evidence_keeps_the_latest_stage_across_polls(self):
        evidence = points.Evidence()
        evidence.add([], None, points.Records(early=[2, 21, 0, 0, 0, 0, 0, 0], ready=True, stage='bsd_init entered'))
        evidence.add([], None, points.Records(early=None, ready=None, stage=None))
        self.assertEqual(evidence.early_stage, 21)
        self.assertTrue(evidence.vm_ready)
        self.assertEqual(evidence.stage_rank(), points.BSD_AT)

    def test_stage_order_has_the_kernels_strings(self):
        self.assertEqual(points.STAGE_ORDER[0], 'platform interrupts initialized')
        self.assertEqual(points.STAGE_ORDER[-1], 'bsd_init entered')
        self.assertLess(points.STAGE_ORDER.index('PE_init_iokit'), points.IOKIT_AT)


class CompareTest(unittest.TestCase):
    def run_of(self, board, **kw):
        return {'board': board, 'points': judged(board, **kw), 'panic': None}

    def test_a_point_only_the_oled_run_reaches_belongs_to_the_adt(self):
        oled = self.run_of('oled', ready=True, early=21)
        erista = self.run_of('erista', early=21)
        text = '\n'.join(points.compare(oled, erista))
        self.assertIn('vm-return  ADT', text)
        self.assertIn('stage21    both reach it', text)

    def test_a_run_saved_before_a_point_existed_counts_as_missing(self):
        old = {'board': 'oled', 'points': {k: v for k, v in judged('oled', early=21, ready=True).items() if k != 'launchd'}}
        new = self.run_of('erista', log=['[1(launchd)] x'])
        text = '\n'.join(points.compare(old, new))
        self.assertIn('launchd    Erista run only', text)

    def test_a_point_neither_run_reaches_is_common(self):
        text = '\n'.join(points.compare(self.run_of('oled'), self.run_of('erista')))
        self.assertIn('common', text)
        self.assertNotIn('adt ', text)


class TableTest(unittest.TestCase):
    def test_table_says_the_machine_is_not_an_erista(self):
        text = points.table('erista', judged())
        self.assertIn('not an Erista, not a Cortex-A57', text)
        self.assertEqual(len(text.splitlines()), 13)


if __name__ == '__main__':
    unittest.main()
