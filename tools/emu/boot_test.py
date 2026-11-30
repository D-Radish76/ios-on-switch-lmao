"""boot.py's nested Bazel calls, against a fake bazel that parses its command line the way Bazel does."""

import os
import re
import subprocess
import shutil
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.emu import boot

OUTPUT_BASE = '/fake/output_base'
EXECUTION_ROOT = '/fake/output_base/execroot/_main'
FILES = {
    '//:boot': 'bazel-out/cfg/bin/boot/ios',
    '//boot:erista_package': 'bazel-out/cfg/bin/boot/erista-ios',
    '//kernel:prelinked': 'bazel-out/cfg/bin/kernel/kernel.macho'}
LABEL = re.compile(r'^//[\w/.-]*:[\w/.-]+$')


class FakeBazel:
    """Records each call; a query command's words that are not flags form one expression, as Bazel joins them."""

    def __init__(self) -> None:
        self.calls = []

    def __call__(self, command: list, **_: object) -> subprocess.CompletedProcess:
        binary, startup, verb, *rest = command
        self.calls.append((verb, rest))
        if binary != 'bazel' or startup != f'--output_base={OUTPUT_BASE}':
            return subprocess.CompletedProcess(command, 2, '')
        words = [word for word in rest if not word.startswith('--')]
        if verb == 'cquery':
            expression = ' '.join(words)
            if not LABEL.match(expression):
                return subprocess.CompletedProcess(command, 2, f'syntax error in {expression!r}')
            return subprocess.CompletedProcess(command, 0, FILES[expression] + '\n')
        if verb == 'info':
            return subprocess.CompletedProcess(command, 0, EXECUTION_ROOT + '\n')
        return subprocess.CompletedProcess(command, 0, '')


class BuildPackageTest(unittest.TestCase):
    def setUp(self):
        runfiles = f'{EXECUTION_ROOT}/bazel-out/cfg/bin/tools/emu/boot.runfiles'
        environment = mock.patch.dict(os.environ, {'RUNFILES_DIR': runfiles, 'BUILD_WORKSPACE_DIRECTORY': '/fake/ws'})
        environment.start()
        self.addCleanup(environment.stop)
        self.bazel = FakeBazel()
        run = mock.patch.object(boot.subprocess, 'run', self.bazel)
        run.start()
        self.addCleanup(run.stop)

    def test_builds_the_kind_and_finds_both_outputs(self):
        package, kernel = boot.build_package('ios27', ['--config=agent'])
        self.assertEqual(package, Path(EXECUTION_ROOT) / FILES['//:boot'])
        self.assertEqual(kernel, Path(EXECUTION_ROOT) / FILES['//kernel:prelinked'])
        for verb, rest in self.bazel.calls:
            self.assertIn('--//ipsw:kind=24B119', rest, verb)
            self.assertIn('--config=agent', rest, verb)
        self.assertEqual([verb for verb, _ in self.bazel.calls], ['build', 'info', 'cquery', 'cquery'])
        self.assertEqual(self.bazel.calls[0][1][-2:], ['//:boot', '//kernel:prelinked'])

    def test_every_kind_has_a_build(self):
        for kind in boot.KINDS:
            boot.build_package(kind, [])
        self.assertEqual(len(self.bazel.calls), 4 * len(boot.KINDS))

    def test_the_default_board_is_the_oled(self):
        boot.build_package('ios17', [])
        self.assertEqual(self.bazel.calls[0][1][-2:], ['//:boot', '//kernel:prelinked'])

    def test_the_erista_board_builds_its_own_package_and_nothing_else_changes(self):
        package, kernel = boot.build_package('ios17', ['--//kernel:early_trace=true'], 'erista')
        self.assertEqual(package, Path(EXECUTION_ROOT) / FILES['//boot:erista_package'])
        self.assertEqual(kernel, Path(EXECUTION_ROOT) / FILES['//kernel:prelinked'])
        self.assertEqual(self.bazel.calls[0][1][-2:], ['//boot:erista_package', '//kernel:prelinked'])
        for verb, rest in self.bazel.calls:
            self.assertIn('--//ipsw:kind=21H461', rest, verb)
            self.assertIn('--//kernel:early_trace=true', rest, verb)

    def test_a_flag_that_boots_an_erista_console_is_refused_for_every_board(self):
        for board in boot.BOARDS:
            with self.subTest(board=board), self.assertRaises(SystemExit):
                boot.build_package('ios17', ['--//boot:erista_boot_run=true'], board)
        self.assertEqual(self.bazel.calls, [])

    def test_the_boards_use_the_real_board_table_targets(self):
        self.assertEqual(boot.BOARDS, {'oled': '//:boot', 'erista': '//boot:erista_package'})
        self.assertNotIn('first_xnu', ' '.join(boot.BOARDS.values()))


class CallerPathTest(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, ignore_errors=True)
        (self.root / 'caller').mkdir()
        (self.root / 'work').mkdir()
        env = {'BUILD_WORKING_DIRECTORY': str(self.root / 'caller'), 'BUILD_WORKSPACE_DIRECTORY': str(self.root / 'work')}
        patcher = mock.patch.dict(boot.os.environ, env)
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_a_relative_path_is_taken_from_where_bazel_run_was_started(self):
        (self.root / 'caller' / 'points.json').write_text('{}')
        self.assertEqual(boot.caller_path('points.json'), self.root / 'caller' / 'points.json')

    def test_a_path_only_under_the_workspace_root_is_found_there(self):
        (self.root / 'work' / 'out').mkdir()
        (self.root / 'work' / 'out' / 'points.json').write_text('{}')
        self.assertEqual(boot.caller_path('out/points.json'), self.root / 'work' / 'out' / 'points.json')

    def test_a_new_path_is_made_under_the_caller(self):
        self.assertEqual(boot.caller_path('out/new'), self.root / 'caller' / 'out' / 'new')

    def test_an_absolute_path_is_unchanged(self):
        self.assertEqual(boot.caller_path('/x/y'), Path('/x/y'))


if __name__ == '__main__':
    unittest.main()
