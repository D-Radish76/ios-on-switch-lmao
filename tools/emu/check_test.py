"""check.py's milestones against kernel log lines from emulator runs."""

import contextlib
import io
import re
import shutil
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.emu import check, gui, gui_test

LAUNCHD = re.compile(check.MILESTONES['launchd'])
EARLY_BOOT = re.compile(check.MILESTONES['early-boot'])


class FilesystemImageTest(unittest.TestCase):
    def test_filesystem_milestones_reject_a_missing_image_before_building(self):
        for milestone in ('root', 'launchd', 'early-boot'):
            for sd in ([], ['--sd=none']):
                with self.subTest(milestone=milestone, sd=sd):
                    argv = ['check', '--kind=ios27', f'--until={milestone}', *sd]
                    error = io.StringIO()
                    with (
                        mock.patch.object(check.sys, 'argv', argv),
                        mock.patch.object(check.boot, 'default_image', return_value=None),
                        mock.patch.object(check.boot, 'prepare') as prepare,
                        contextlib.redirect_stderr(error),
                        self.assertRaises(SystemExit) as raised,
                    ):
                        check.main()
                    self.assertEqual(raised.exception.code, 2)
                    self.assertIn('requires an iOS filesystem image', error.getvalue())
                    prepare.assert_not_called()

    def test_default_image_is_passed_to_the_boot(self):
        image = Path('/fixture/IOS27.SII.001')
        with (
            mock.patch.object(check.sys, 'argv', ['check', '--kind=ios27']),
            mock.patch.object(check.boot, 'default_image', return_value=image),
            mock.patch.object(check.boot, 'prepare', side_effect=RuntimeError('prepared')) as prepare,
            self.assertRaisesRegex(RuntimeError, 'prepared'),
        ):
            check.main()
        self.assertEqual(prepare.call_args.args[0].sd, str(image))

    def test_early_hardware_milestones_allow_an_empty_card(self):
        for milestone in ('cores', 'display', 'gpu', 'sd'):
            with (
                self.subTest(milestone=milestone),
                mock.patch.object(check.sys, 'argv', ['check', '--kind=ios27', f'--until={milestone}', '--sd=none']),
                mock.patch.object(check.boot, 'prepare', side_effect=RuntimeError('prepared')) as prepare,
                self.assertRaisesRegex(RuntimeError, 'prepared'),
            ):
                check.main()
            self.assertEqual(prepare.call_args.args[0].sd, 'none')


class PointsRunTest(unittest.TestCase):
    def finish(self, watch_log, panic, quiet=0, early=0, ready=False, sd='none', until='points', held=False):
        run = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, run, ignore_errors=True)
        watch = check.Watch(run, None, lambda _: None, observe=True)
        watch.log, watch.quiet, watch.held = watch_log, quiet, held
        watch.evidence.readable, watch.evidence.early_stage, watch.evidence.vm_ready = True, early, ready
        args = mock.Mock(board='erista', compare=None, sd=sd, until=until, kind='ios17', bazel_flag=[], hold=30)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = check.finish_points(args, run, watch, panic)
        return code, out.getvalue(), run

    def test_points_run_needs_no_filesystem_image(self):
        with (
            mock.patch.object(check.sys, 'argv', ['check', '--kind=ios17', '--until=points', '--board=erista', '--sd=none']),
            mock.patch.object(check.boot, 'prepare', side_effect=RuntimeError('prepared')) as prepare,
            self.assertRaisesRegex(RuntimeError, 'prepared'),
        ):
            check.main()
        self.assertEqual(prepare.call_args.args[0].board, 'erista')

    def test_the_root_wait_panic_is_the_expected_end(self):
        code, out, run = self.finish([], 'panic(cpu 0): Failed to mount root device', early=21, ready=True)
        self.assertEqual(code, 0)
        self.assertIn('Failed to mount root device', out)
        self.assertTrue((run / 'points.json').exists())

    def test_with_an_image_the_root_wait_panic_is_a_failure_and_a_found_root_passes(self):
        wait = 'panic(cpu 0): Failed to mount root device'
        self.assertEqual(self.finish([], wait, sd='IOS17.SII.001')[0], 1)
        self.assertEqual(self.finish(['BSD root: disk0s1, major 1, minor 2'], None, sd='IOS17.SII.001')[0], 0)

    def test_any_other_panic_fails_and_names_the_missed_points(self):
        code, out, _ = self.finish([], 'panic(cpu 0): data abort', early=21)
        self.assertEqual(code, 1)
        self.assertRegex(out, r'vm-return|arm_vm_init')
        self.assertIn('missing', out)

    def test_quiet_and_timeout_are_told_apart(self):
        self.assertEqual(self.finish([], None, quiet=check.QUIET_POLLS)[0], 3)
        self.assertEqual(self.finish([], None)[0], 2)


class UserspaceRunTest(unittest.TestCase):
    EARLY = '[     4.1] [Subsystem: launchd] [Event: boot] Early boot complete. Continuing system boot.'
    def finish(self, log, held, panic=None):
        return PointsRunTest.finish(self, log, panic, sd='IOS17.SII.001', until='userspace', held=held)  # noqa

    def test_a_held_early_boot_passes_and_lists_the_processes(self):
        code, out, run = self.finish([self.EARLY, '[ 3.0] shared_region: 0x1 [1(launchd)] x'], True)
        self.assertEqual(code, 0)
        self.assertIn('processes seen: launchd', out)

    def test_early_boot_without_the_hold_does_not_pass(self):
        self.assertNotEqual(self.finish([self.EARLY], False)[0], 0)

    def test_a_panic_after_early_boot_fails(self):
        self.assertEqual(self.finish([self.EARLY], False, 'panic(cpu 0): x')[0], 1)


class WatchHoldTest(unittest.TestCase):
    EARLY = '[     4.0] [Subsystem: launchd] [Event: boot] Early boot complete. Continuing system boot.'

    def poll(self, watch, lines):
        monitor = mock.Mock()
        monitor.command.side_effect = lambda *a, **k: Path(k['filename']).write_bytes(b'')
        monitor.human.return_value = ''
        ring = mock.Mock(data=b'')
        with (
            mock.patch.object(check.msgbuf, 'read', return_value=ring),
            mock.patch.object(check.report, 'kernel_log', return_value=lines),
            mock.patch.object(check.report, 'panic_text', return_value=None),
        ):
            return watch(monitor)

    def watch(self):
        run = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, run, ignore_errors=True)
        pid1 = check.first_match(check.points.PID1_EXIT_LINE)
        return check.Watch(run, None, check.first_match(check.points.EARLY_BOOT_LINE), pid1, hold=30)

    def test_the_watch_keeps_running_until_the_hold_has_passed(self):
        watch = self.watch()
        self.assertFalse(self.poll(watch, [self.EARLY, '[    20.0] x']))
        self.assertFalse(watch.held)
        self.assertTrue(self.poll(watch, [self.EARLY, '[    40.0] x']))
        self.assertTrue(watch.held)

    def test_pid_1_exiting_stops_the_watch_without_a_hold(self):
        watch = self.watch()
        self.assertTrue(self.poll(watch, [self.EARLY, '[ 5.0] pid 1 exited -- exit reason namespace 6']))
        self.assertFalse(watch.held)


class GuiRunTest(unittest.TestCase):
    EARLY = '[    60.0] [Subsystem: launchd] [Event: boot] Early boot complete. Continuing system boot.'
    poll = WatchHoldTest.poll
    DISPLAY = '[    63.0] SwitchDisplay: 10000 ms: 600 DC A interrupts, 600 swaps 59.9/s, interval 1/2'
    DONE = '[    70.0] SwitchSched 1/2 (10000 ms; x): System Boot Complete at 41.5 s'

    def watch(self):
        run = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, run, ignore_errors=True)
        early = lambda log: gui.settled_after(log, gui.BOOT_COMPLETE, gui.AFTER_BOOT_COMPLETE)  # noqa: E731
        return check.Watch(run, None, check.first_match(check.points.EARLY_BOOT_LINE), shoot=True, hold=60, early=early)

    def test_each_gui_point_saves_one_frame_the_first_time_it_is_seen(self):
        watch = self.watch()
        frames = []
        monitor = mock.Mock()

        def command(name, **k):
            Path(k['filename']).write_bytes(b'x' if name == 'screendump' else b'')
            if name == 'screendump':
                frames.append(Path(k['filename']).name)

        monitor.command.side_effect = command
        monitor.human.return_value = ''
        with (
            mock.patch.object(check.msgbuf, 'read', return_value=mock.Mock(data=b'')),
            mock.patch.object(check.report, 'kernel_log', return_value=[self.EARLY, self.DISPLAY]),
            mock.patch.object(check.report, 'panic_text', return_value=None),
        ):
            watch(monitor)
            watch(monitor)
        self.assertEqual(frames, ['shot-display-active.png'])
        self.assertEqual(sorted(watch.shots), ['display-active'])

    def poll_with_screendump(self, watch, answer):
        monitor = mock.Mock()

        def command(name, **k):
            if name == 'screendump':
                return answer(k['format'], Path(k['filename']))
            Path(k['filename']).write_bytes(b'')

        monitor.command.side_effect = command
        monitor.human.return_value = ''
        with (
            mock.patch.object(check.msgbuf, 'read', return_value=mock.Mock(data=b'')),
            mock.patch.object(check.report, 'kernel_log', return_value=[self.EARLY, self.DISPLAY]),
            mock.patch.object(check.report, 'panic_text', return_value=None),
        ):
            watch(monitor)
            watch(monitor)
        return monitor

    def test_a_png_less_qemu_saves_a_ppm_shot(self):
        def answer(kind, path):
            if kind == 'png':
                raise RuntimeError('GenericError: Enable PNG support with libpng for screendump')
            path.write_bytes(b'P6\n1 1\n255\n\0\0\0')

        watch = self.watch()
        self.poll_with_screendump(watch, answer)
        self.assertEqual({n: p.name for n, p in watch.shots.items()}, {'display-active': 'shot-display-active.ppm'})
        self.assertEqual(watch.failed_shots, {})

    def test_a_shot_that_could_not_be_saved_is_a_failure_and_is_not_tried_again(self):
        def refuse(kind, path):
            raise RuntimeError(f'GenericError: no {kind}')

        watch = self.watch()
        monitor = self.poll_with_screendump(watch, refuse)
        self.assertEqual(watch.shots, {})
        self.assertIn('png: GenericError: no png; ppm: GenericError: no ppm', watch.failed_shots['display-active'])
        self.assertIn('no frame', (watch.run / 'shot-display-active.txt').read_text())
        self.assertEqual([c for c in monitor.command.call_args_list if c.args[0] == 'screendump'].__len__(), 2)

    def test_an_empty_file_is_not_a_frame(self):
        watch = self.watch()
        self.poll_with_screendump(watch, lambda kind, path: path.write_bytes(b''))
        self.assertEqual(watch.shots, {})
        self.assertIn('QEMU wrote no file', watch.failed_shots['display-active'])

    def test_no_frame_exits_5_and_names_the_failure_but_a_blank_frame_exits_2(self):
        run = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, run, ignore_errors=True)
        watch = check.Watch(run, None, lambda _: None)
        watch.log = gui_test.log()
        watch.failed_shots = {'springboard': 'png: x; ppm: y'}
        (run / 'screen.txt').write_text('no screen: png: x; ppm: y\n')
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(check.finish_gui(run, watch, None), 5)
            gui_test.png(run / 'screen.png', gui_test.blank(), gui_test.W)
            self.assertEqual(check.finish_gui(run, watch, None), 2)
        text = out.getvalue()
        self.assertIn('frame NOT saved at springboard: png: x; ppm: y', text)
        self.assertIn('frames saved: none; last frame: none', text)
        self.assertIn('no frame, so nothing was judged', text)

    def test_the_watch_stops_five_seconds_after_system_boot_complete_before_the_hold(self):
        watch = self.watch()
        self.assertFalse(self.poll(watch, [self.EARLY, self.DONE, '[    74.0] x']))
        self.assertTrue(self.poll(watch, [self.EARLY, self.DONE, '[    75.5] x']))

    def test_the_exit_code_is_the_last_frame(self):
        run = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, run, ignore_errors=True)
        watch = check.Watch(run, None, lambda _: None)
        watch.log = gui_test.log()
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(check.finish_gui(run, watch, None), 5)
            gui_test.png(run / 'screen.png', gui_test.blank(), gui_test.W)
            self.assertEqual(check.finish_gui(run, watch, None), 2)
            gui_test.png(run / 'screen.png', gui_test.gui_frame(), gui_test.W)
            gui_test.png(run / 'screen.png', gui_test.boot_logo(), gui_test.W)
            self.assertEqual(check.finish_gui(run, watch, None), 2)
            gui_test.png(run / 'screen.png', gui_test.gui_frame(), gui_test.W)
            self.assertEqual(check.finish_gui(run, watch, None), 0)
            self.assertEqual(check.finish_gui(run, watch, 'panic(cpu 0): x'), 1)
        self.assertTrue((run / 'gui.json').exists())
        self.assertIn('boot-complete', out.getvalue())


class PointsImageTest(unittest.TestCase):
    def sd_after(self, default):
        with (
            mock.patch.object(check.sys, 'argv', ['check', '--kind=ios17', '--until=points']),
            mock.patch.object(check.boot, 'default_image', return_value=default),
            mock.patch.object(check.boot, 'prepare', side_effect=RuntimeError('prepared')) as prepare,
            self.assertRaisesRegex(RuntimeError, 'prepared'),
        ):
            check.main()
        return prepare.call_args.args[0].sd

    def test_points_uses_the_default_image_so_the_exit_code_judges_the_root(self):
        self.assertEqual(self.sd_after(Path('/fixture/IOS17.SII.001')), '/fixture/IOS17.SII.001')

    def test_points_without_any_image_runs_on_an_empty_card(self):
        self.assertEqual(self.sd_after(None), 'none')


class CompareArgumentTest(unittest.TestCase):
    def main_with(self, compare, working, workspace):
        env = {'BUILD_WORKING_DIRECTORY': str(working), 'BUILD_WORKSPACE_DIRECTORY': str(workspace)}
        argv = ['check', '--kind=ios17', '--until=points', '--sd=none', f'--compare={compare}']
        with (
            mock.patch.dict(check.boot.os.environ, env),
            mock.patch.object(check.sys, 'argv', argv),
            mock.patch.object(check.boot, 'prepare', side_effect=RuntimeError('prepared')) as prepare,
        ):
            try:
                check.main()
            except RuntimeError:
                pass
            return prepare

    def test_a_relative_compare_path_is_resolved_before_the_run(self):
        root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, ignore_errors=True)
        (root / 'ws' / 'out').mkdir(parents=True)
        (root / 'ws' / 'out' / 'points.json').write_text('{}')
        (root / 'runfiles').mkdir()
        prepare = self.main_with('out/points.json', root / 'runfiles', root / 'ws')
        self.assertEqual(prepare.call_args.args[0].compare, root / 'ws' / 'out' / 'points.json')

    def test_a_missing_compare_file_stops_before_the_long_run(self):
        root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, ignore_errors=True)
        with contextlib.redirect_stderr(io.StringIO()) as error, self.assertRaises(SystemExit) as raised:
            self.main_with('nothing.json', root, root)
        self.assertEqual(raised.exception.code, 2)
        self.assertIn('does not exist', error.getvalue())


class LaunchdMilestoneTest(unittest.TestCase):
    def test_the_kernels_mounts_before_launchd_do_not_count(self):
        for line in (
            (
                '[    17.834832] apfs_log_op_with_proc:3290: disk1s3 mounting volume SwitchPrebootTrial, '
                'requested by: init (pid 1); parent: kernel_task (pid 0)'
            ),
            (
                '[    17.277098] apfs_log_op_with_proc:3290: disk1s1 mounting volume RaveB24B119.J181J182OS, '
                'requested by: kernel_task (pid 0); parent: kernel_task (pid 0)'
            ),
            '[    28.386237] load_init_program: attempting to load /sbin/launchd',
        ):
            self.assertIsNone(LAUNCHD.search(line), line)

    def test_launchd_running_counts(self):
        line = (
            '[    24.113775] shared_region: 0x29a3324b708ef361 [1(launchd)] check_np(0x16ef6af18) '
            'vm_shared_region_start_address() returned 0x1'
        )
        self.assertIsNotNone(LAUNCHD.search(line))

    def test_a_job_launchd_spawned_counts(self):
        line = (
            '[    31.002114] apfs_log_op_with_proc:3290: disk1s2 mounting volume Data, requested by: mount_apfs '
            '(pid 34); parent: launchd (pid 1)'
        )
        self.assertIsNotNone(LAUNCHD.search(line))


class EarlyBootMilestoneTest(unittest.TestCase):
    def test_launchd_dying_after_its_first_dyld_calls_does_not_count(self):
        for line in (
            (
                '[     2.544877] shared_region: 0xe003d428dd7aa83b [1(launchd)] check_np(0x16f131e88) '
                'vm_shared_region_start_address() returned 0x1'
            ),
            (
                '[     2.547348] pid 1 exited -- exit reason namespace 6 subcode 0x1, description Library not '
                'loaded: /usr/lib/libSystem.B.dylib'
            ),
            (
                '[     4.132320] [System Event] [79340552] [INFO] [Subsystem: launchd] '
                '[Event: workload-properties-init] Doing boot task'
            ),
        ):
            self.assertIsNone(EARLY_BOOT.search(line), line)

    def test_early_boot_complete_counts_after_other_output_on_the_line(self):
        line = (
            '[     4.129727] virtual bool CoreAnalyticsMessenger::attach(IOService *)::81:attaching[System Event] '
            '[85089740] [INFO] [Subsystem: launchd] [Event: boot] Early boot complete. Continuing system boot.'
        )
        self.assertIsNotNone(EARLY_BOOT.search(line))


if __name__ == '__main__':
    unittest.main()
