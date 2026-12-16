"""--keep-card: the overlay is opt in, never replaced, checked, kept after any exit, and the base shows no change."""

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.emu import boot, keepcard, machine

STUB = """#!{python}
import json, sys
from pathlib import Path
config = json.loads((Path(__file__).parent / 'config.json').read_text())
with (Path(__file__).parent / 'calls.log').open('a') as log:
    log.write(json.dumps(sys.argv[1:]) + '\\n')
if sys.argv[1] == 'create':
    Path(sys.argv[-1]).write_bytes(b'QFI\\xfb overlay')
    sys.exit(config.get('create', 0))
if sys.argv[1] == 'info':
    print(json.dumps(config['info']))
"""


class Fixture:
    def __init__(self, tmp: str):
        self.root = Path(tmp)
        self.run = self.root / 'run'
        self.run.mkdir()
        self.base = self.root / 'base'
        self.base.mkdir()
        (self.base / 'head.img').write_bytes(b'head')
        (self.run / 'card-fat.img').write_bytes(b'fat')
        self.card = self.run / 'card.vmdk'
        self.card.write_text(f'RW 4 FLAT "{self.base / "head.img"}" 0\nRW 3 FLAT "{self.run / "card-fat.img"}" 0\n')
        self.tool = self.root / 'qemu-img'
        self.tool.write_text(STUB.format(python=sys.executable))
        self.tool.chmod(0o755)
        self.configure()

    def configure(self, **changes: object) -> None:
        top = {'format': 'qcow2', 'backing-filename-format': 'vmdk', 'virtual-size': keepcard.CARD_BYTES,
               'full-backing-filename': os.path.realpath(self.card)}  # fmt: skip
        backing = {'format': 'vmdk', 'virtual-size': keepcard.CARD_BYTES}
        top.update(changes.pop('top', {}))
        backing.update(changes.pop('backing', {}))
        info = changes.pop('chain', [top, backing])
        (self.root / 'config.json').write_text(json.dumps({'info': info, **changes}))

    def calls(self) -> list[list[str]]:
        log = self.root / 'calls.log'
        return [json.loads(line) for line in log.read_text().splitlines()] if log.exists() else []


class CommandTest(unittest.TestCase):
    def inputs(self, **changes: object) -> machine.Inputs:
        base = {'qemu': Path('q'), 'package': Path('p'), 'regwrite': Path('r'), 'sd': Path('/run/card.vmdk'),
                'qmp': Path('qmp')}  # fmt: skip
        return machine.Inputs(**{**base, **changes})

    def drives(self, inputs: machine.Inputs) -> list[str]:
        command = self.command(inputs)
        return [command[i + 1] for i, word in enumerate(command) if word == '-drive']

    def command(self, inputs: machine.Inputs) -> list[str]:
        with mock.patch.object(machine, 'stage', return_value=[]):
            return machine.command(Path('run'), inputs)

    def test_the_default_card_is_a_snapshot_of_the_vmdk(self):
        self.assertEqual(self.drives(self.inputs()), ['if=sd,index=0,format=vmdk,file=/run/card.vmdk,snapshot=on'])

    def test_an_overlay_replaces_the_snapshot_drive_and_adds_no_second_drive(self):
        drives = self.drives(self.inputs(overlay=Path('/run/card-overlay.qcow2')))
        self.assertEqual(drives, ['if=sd,index=0,format=qcow2,file=/run/card-overlay.qcow2'])

    def test_no_card_means_no_drive_even_with_an_overlay(self):
        self.assertEqual(self.drives(self.inputs(sd=None, overlay=Path('o'))), [])


class OverlayTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.fx = Fixture(self.tmp.name)

    def create(self):
        return keepcard.create(self.fx.run, self.fx.card, self.fx.tool)

    def test_the_overlay_is_made_in_the_run_over_the_card_and_recorded(self):
        overlay = self.create()
        self.assertEqual(overlay, self.fx.run / keepcard.OVERLAY)
        self.assertEqual(
            self.fx.calls()[0], ['create', '-f', 'qcow2', '-b', str(self.fx.card), '-F', 'vmdk', str(overlay)]
        )
        record = json.loads((self.fx.run / keepcard.RECORD).read_text())
        self.assertEqual(record['state'], 'created')
        self.assertEqual(sorted(record['base']['extents']), sorted(map(str, keepcard.extents(self.fx.card))))

    def test_an_existing_overlay_or_record_is_never_replaced_and_qemu_img_is_not_run(self):
        for name in (keepcard.OVERLAY, keepcard.RECORD):
            with self.subTest(name=name):
                kept = self.fx.run / name
                kept.write_bytes(b'evidence')
                with self.assertRaisesRegex(SystemExit, 'never replaced'):
                    self.create()
                with self.assertRaisesRegex(SystemExit, 'never replaced'):
                    keepcard.refuse_existing(self.fx.run)
                self.assertEqual(kept.read_bytes(), b'evidence')
                self.assertEqual(self.fx.calls(), [])
                kept.unlink()

    def test_an_overlay_over_anything_but_this_card_is_refused_and_removed(self):
        wrong = {
            'format': {'top': {'format': 'raw'}},
            'backing format': {'top': {'backing-filename-format': 'raw'}},
            'backing file': {'top': {'full-backing-filename': '/elsewhere/card.vmdk'}},
            'backing image': {'backing': {'format': 'qcow2'}},
            'top size': {'top': {'virtual-size': 1 << 40}},
            'backing size': {'backing': {'virtual-size': 1 << 40}},
            'chain length': {'chain': [{'format': 'qcow2'}]},
        }
        for name, change in wrong.items():
            with self.subTest(name):
                self.fx.configure(**change)
                with self.assertRaisesRegex(SystemExit, 'not what --keep-card promises|overlay chain is'):
                    self.create()
                self.assertFalse((self.fx.run / keepcard.OVERLAY).exists())
                self.assertFalse((self.fx.run / keepcard.RECORD).exists())

    def test_a_failed_create_leaves_nothing_behind(self):
        self.fx.configure(create=1)
        with self.assertRaisesRegex(SystemExit, 'create .* failed'):
            self.create()
        self.assertFalse((self.fx.run / keepcard.OVERLAY).exists())

    def test_the_backing_card_may_be_reached_through_a_symlink(self):
        link = self.fx.root / 'link'
        link.symlink_to(self.fx.run)
        self.fx.configure(top={'full-backing-filename': str(link / 'card.vmdk')})
        self.create()

    def test_qemu_img_is_required_by_name_or_path(self):
        with (
            mock.patch.object(keepcard.shutil, 'which', return_value=None),
            self.assertRaisesRegex(SystemExit, 'brew install qemu'),
        ):
            keepcard.qemu_img()
        with self.assertRaisesRegex(SystemExit, 'brew install qemu'):
            keepcard.qemu_img(self.fx.root / 'none')
        self.assertEqual(keepcard.qemu_img(self.fx.tool), self.fx.tool)

    def test_a_changed_base_is_reported_and_an_unchanged_one_is_not(self):
        self.create()
        self.assertEqual(keepcard.base_changes(self.fx.run), [])
        (self.fx.base / 'head.img').write_bytes(b'headX')
        self.assertEqual(keepcard.base_changes(self.fx.run), [str(self.fx.base / 'head.img')])
        (self.fx.base / 'head.img').write_bytes(b'head')
        os.utime(self.fx.base / 'head.img', ns=(1, 1))
        self.assertEqual(keepcard.base_changes(self.fx.run), [str(self.fx.base / 'head.img')])

    def test_a_changed_descriptor_is_reported(self):
        self.create()
        self.fx.card.write_text(self.fx.card.read_text() + '\n')
        self.assertIn('the card descriptor', keepcard.base_changes(self.fx.run))

    def test_the_overlay_stays_after_either_end_and_the_report_says_how_it_ended(self):
        for clean, state in ((True, 'exited'), (False, 'stopped-abnormally')):
            with self.subTest(state=state):
                overlay = self.create()
                keepcard.started(self.fx.run, os.getpid())
                line = keepcard.finished(self.fx.run, clean)
                self.assertTrue(overlay.exists())
                self.assertIn(state, line)
                self.assertNotIn('WARNING', line)
                self.assertEqual(json.loads((self.fx.run / keepcard.RECORD).read_text())['state'], state)
                overlay.unlink()
                (self.fx.run / keepcard.RECORD).unlink()

    def test_a_modified_base_is_a_warning_in_the_report(self):
        self.create()
        (self.fx.base / 'head.img').write_bytes(b'changed')
        self.assertIn('WARNING', keepcard.finished(self.fx.run, True))

    def test_running_is_true_only_for_a_live_qemu_of_a_running_state(self):
        self.create()
        self.assertFalse(keepcard.running(self.fx.run))
        keepcard.started(self.fx.run, os.getpid())
        self.assertTrue(keepcard.running(self.fx.run))
        dead = subprocess.Popen([sys.executable, '-c', 'pass'])
        dead.wait()
        keepcard.started(self.fx.run, dead.pid)
        self.assertFalse(keepcard.running(self.fx.run))
        keepcard.started(self.fx.run, os.getpid())
        keepcard.finished(self.fx.run, True)
        self.assertFalse(keepcard.running(self.fx.run))


class FakeProcess:
    pid = 4242

    def __init__(self, returncode: int | None = None) -> None:
        self.returncode = returncode

    def poll(self):
        return self.returncode

    def wait(self, timeout: float | None = None) -> int | None:
        del timeout
        return self.returncode


class RunMachineTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.fx = Fixture(self.tmp.name)
        keepcard.create(self.fx.run, self.fx.card, self.fx.tool)
        qmp_dir = self.fx.root / 'qmp'
        qmp_dir.mkdir()
        (qmp_dir / 'sock').write_text('')
        self.inputs = machine.Inputs(
            qemu=Path('q'), package=Path('p'), regwrite=Path('r'), sd=self.fx.card, qmp=qmp_dir / 'sock',
            overlay=self.fx.run / keepcard.OVERLAY,
        )  # fmt: skip

    def run_it(self, process: FakeProcess) -> mock.MagicMock:
        monitor = mock.MagicMock()
        monitor.command.side_effect = lambda *_: setattr(process, 'returncode', 0)
        with (
            mock.patch.object(boot.machine, 'command', return_value=['qemu']),
            mock.patch.object(boot.subprocess, 'Popen', return_value=process),
            mock.patch.object(boot, 'Monitor', return_value=monitor),
            mock.patch.object(boot.report, 'capture'),
            mock.patch('builtins.print') as printed,
        ):
            boot.run_machine(self.fx.run, self.inputs, 0)
        return printed

    def record(self) -> dict:
        return json.loads((self.fx.run / keepcard.RECORD).read_text())

    def test_a_normal_end_keeps_the_overlay_and_says_so(self):
        printed = self.run_it(FakeProcess())
        self.assertTrue((self.fx.run / keepcard.OVERLAY).exists())
        self.assertEqual(self.record()['state'], 'exited')
        self.assertIn('card overlay kept', printed.call_args.args[0])

    def test_a_qemu_that_dies_at_once_keeps_the_overlay_as_an_abnormal_end(self):
        with self.assertRaises(SystemExit):
            self.run_it(FakeProcess(returncode=-9))
        self.assertTrue((self.fx.run / keepcard.OVERLAY).exists())
        self.assertEqual(self.record()['state'], 'stopped-abnormally')

    def test_the_pid_is_recorded_while_qemu_runs(self):
        seen = []
        with mock.patch.object(keepcard, 'started', side_effect=lambda _run, pid: seen.append(pid)):
            self.run_it(FakeProcess())
        self.assertEqual(seen, [4242])

    def test_without_an_overlay_nothing_is_recorded(self):
        (self.fx.run / keepcard.RECORD).unlink()
        self.inputs.overlay = None
        with mock.patch.object(keepcard, 'finished') as finished:
            self.run_it(FakeProcess())
        finished.assert_not_called()
        self.assertFalse((self.fx.run / keepcard.RECORD).exists())


class ContinueTest(unittest.TestCase):
    """--continue-card: a new overlay over a kept one, which is only read."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.fx = Fixture(self.tmp.name)
        self.parent = self.fx.run
        (self.parent / 'board.txt').write_text('erista\n')
        self.first = keepcard.create(self.parent, self.fx.card, self.fx.tool)
        keepcard.started(self.parent, os.getpid())
        keepcard.finished(self.parent, True)
        self.child = self.fx.root / 'child'
        self.child.mkdir()
        self.chain([
            {'format': 'qcow2', 'backing-filename-format': 'qcow2', 'virtual-size': keepcard.CARD_BYTES,
             'full-backing-filename': os.path.realpath(self.first)},
            {'format': 'qcow2', 'virtual-size': keepcard.CARD_BYTES},
            {'format': 'vmdk', 'virtual-size': keepcard.CARD_BYTES},
        ])  # fmt: skip

    def chain(self, chain: list[dict]) -> None:
        self.fx.configure(chain=chain)

    def make(self):
        return keepcard.create(self.child, self.fx.card, self.fx.tool, self.parent)

    def test_the_new_overlay_is_backed_by_the_kept_one_and_records_it(self):
        self.fx.calls().clear()
        overlay = self.make()
        create = [c for c in self.fx.calls() if c[0] == 'create'][-1]
        self.assertEqual(create, ['create', '-f', 'qcow2', '-b', str(self.first), '-F', 'qcow2', str(overlay)])
        parent = json.loads((self.child / keepcard.RECORD).read_text())['base']['parent']
        self.assertEqual(parent['run'], str(self.parent))
        self.assertEqual(parent['overlay']['bytes'], self.first.stat().st_size)

    def test_a_chain_that_skips_the_kept_overlay_is_refused_and_removed(self):
        self.chain([{'format': 'qcow2', 'backing-filename-format': 'vmdk', 'virtual-size': keepcard.CARD_BYTES,
                     'full-backing-filename': os.path.realpath(self.fx.card)},
                    {'format': 'vmdk', 'virtual-size': keepcard.CARD_BYTES}])  # fmt: skip
        with self.assertRaisesRegex(SystemExit, 'overlay chain is'):
            self.make()
        self.assertFalse((self.child / keepcard.OVERLAY).exists())
        self.assertEqual(self.first.read_bytes(), b'QFI\xfb overlay')

    def test_a_changed_parent_overlay_is_reported_at_the_end_of_the_child_run(self):
        self.make()
        self.assertEqual(keepcard.base_changes(self.child), [])
        self.first.write_bytes(b'written by someone')
        self.assertEqual(keepcard.base_changes(self.child), [f'the parent overlay {self.first}'])
        self.assertIn('WARNING', keepcard.finished(self.child, True))

    def test_only_an_ended_sound_unchanged_run_can_be_continued(self):
        keepcard.continuable(self.parent, self.fx.tool)
        record = json.loads((self.parent / keepcard.RECORD).read_text())
        for name, change, text in (('running', {'state': 'running', 'qemu_pid': os.getpid()}, 'has not ended'),
                                   ('created', {'state': 'created'}, 'has not ended')):  # fmt: skip
            with self.subTest(name):
                keepcard._update(self.parent, **change)
                with self.assertRaisesRegex(SystemExit, text):
                    keepcard.continuable(self.parent, self.fx.tool)
                keepcard._update(self.parent, state=record['state'], qemu_pid=record['qemu_pid'])
        (self.fx.base / 'head.img').write_bytes(b'changed')
        with self.assertRaisesRegex(SystemExit, 'changed since'):
            keepcard.continuable(self.parent, self.fx.tool)
        (self.fx.base / 'head.img').write_bytes(b'head')
        os.utime(
            self.fx.base / 'head.img', ns=(record['base']['extents'][str(self.fx.base / 'head.img')]['mtime_ns'],) * 2
        )

    def test_a_corrupt_overlay_or_a_missing_record_cannot_be_continued(self):
        stub = self.fx.tool.read_text()
        self.fx.tool.write_text(
            stub.replace(
                "if sys.argv[1] == 'info':", "if sys.argv[1] == 'check':\n    sys.exit(2)\nif sys.argv[1] == 'info':"
            )
        )
        with self.assertRaisesRegex(SystemExit, 'qemu-img check'):
            keepcard.continuable(self.parent, self.fx.tool)
        with self.assertRaisesRegex(SystemExit, 'no kept card'):
            keepcard.continuable(self.child, self.fx.tool)

    def test_a_continued_run_cannot_itself_be_continued(self):
        self.make()
        keepcard.started(self.child, os.getpid())
        keepcard.finished(self.child, True)
        with self.assertRaisesRegex(SystemExit, 'itself a continued run'):
            keepcard.continuable(self.child, self.fx.tool)

    def test_the_kept_card_keeps_its_bootargs_and_its_board(self):
        card = keepcard.continue_from(self.parent, self.fx.tool, 'erista', None)
        self.assertEqual(card, self.fx.card)
        with self.assertRaisesRegex(SystemExit, 'own bootargs'):
            keepcard.continue_from(self.parent, self.fx.tool, 'erista', 'switch-prefetch-window=900')
        with self.assertRaisesRegex(SystemExit, 'board erista, not oled'):
            keepcard.continue_from(self.parent, self.fx.tool, 'oled', None)


class PrepareTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.fx = Fixture(self.tmp.name)

    def args(self, **changes: object) -> mock.Mock:
        base = {'package': 'pkg', 'kernel': None, 'qemu': 'qemu', 'out': str(self.fx.run), 'board': 'erista',
                'kind': 'ios17', 'sd': 'none', 'bootargs': None, 'mttcg': False, 'keep_card': False,
                'qemu_img': None, 'bazel_flag': [], 'continue_card': None}  # fmt: skip
        return mock.Mock(**{**base, **changes}, spec=None)

    def prepare(self, **changes: object) -> tuple:
        with (
            mock.patch.object(boot, 'caller_path', side_effect=Path),
            mock.patch.object(boot, 'card_files', return_value={}),
            mock.patch.object(boot, 'socket_path', return_value=self.fx.root / 'sock'),
            mock.patch.object(boot.sdcard, 'card_for_run', return_value=self.fx.card) as card,
        ):
            return boot.prepare(self.args(**changes)), card

    def test_by_default_there_is_no_overlay_and_qemu_img_is_not_looked_for(self):
        with mock.patch.object(keepcard.shutil, 'which', side_effect=AssertionError('looked')):
            (_, inputs), _ = self.prepare()
        self.assertIsNone(inputs.overlay)
        self.assertFalse((self.fx.run / keepcard.OVERLAY).exists())

    def test_the_flag_gives_the_run_an_overlay(self):
        (_, inputs), _ = self.prepare(keep_card=True, qemu_img=str(self.fx.tool))
        self.assertEqual(inputs.overlay, self.fx.run / keepcard.OVERLAY)
        self.assertEqual(inputs.sd, self.fx.card)

    def test_a_run_directory_with_a_kept_overlay_is_refused_before_its_card_is_rebuilt(self):
        (self.fx.run / keepcard.OVERLAY).write_bytes(b'evidence')
        for flag in (False, True):
            with self.subTest(keep_card=flag):
                with (
                    mock.patch.object(boot.sdcard, 'card_for_run') as card,
                    mock.patch.object(boot, 'caller_path', side_effect=Path),
                    mock.patch.object(boot, 'card_files', return_value={}),
                    self.assertRaises(SystemExit),
                ):
                    boot.prepare(self.args(keep_card=flag, qemu_img=str(self.fx.tool)))
                card.assert_not_called()
                self.assertEqual((self.fx.run / keepcard.OVERLAY).read_bytes(), b'evidence')

    def test_continuing_makes_no_card_and_boots_the_kept_one(self):
        parent = self.fx.run
        (parent / 'board.txt').write_text('erista\n')
        keepcard.create(parent, self.fx.card, self.fx.tool)
        keepcard.started(parent, os.getpid())
        keepcard.finished(parent, True)
        self.fx.configure(chain=[
            {'format': 'qcow2', 'backing-filename-format': 'qcow2', 'virtual-size': keepcard.CARD_BYTES,
             'full-backing-filename': os.path.realpath(parent / keepcard.OVERLAY)},
            {'format': 'qcow2', 'virtual-size': keepcard.CARD_BYTES},
            {'format': 'vmdk', 'virtual-size': keepcard.CARD_BYTES},
        ])  # fmt: skip
        (_, inputs), card = self.prepare(
            continue_card=str(parent), qemu_img=str(self.fx.tool), out=str(self.fx.root / 'next')
        )
        card.assert_not_called()
        self.assertEqual(inputs.sd, self.fx.card)
        self.assertEqual(inputs.overlay, self.fx.root / 'next' / keepcard.OVERLAY)
        with self.assertRaisesRegex(SystemExit, 'own bootargs'):
            self.prepare(
                continue_card=str(parent), qemu_img=str(self.fx.tool), bootargs='-v', out=str(self.fx.root / 'n2')
            )

    def test_the_flag_without_qemu_img_stops_before_the_card_is_made(self):
        with (
            mock.patch.object(keepcard.shutil, 'which', return_value=None),
            mock.patch.object(boot.sdcard, 'card_for_run') as card,
            mock.patch.object(boot, 'caller_path', side_effect=Path),
            self.assertRaisesRegex(SystemExit, 'qemu-img'),
        ):
            boot.prepare(self.args(keep_card=True))
        card.assert_not_called()


if __name__ == '__main__':
    unittest.main()
