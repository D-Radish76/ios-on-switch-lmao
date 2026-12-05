"""read_run_logs.sh on a folder laid out like the Data volume: what it copies, that it writes nothing into the volume."""

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path('tools/package/read_run_logs.sh').resolve()

VOLUME = {
    'Switch/panic-20261206T010203Z.log': b'panic',
    'mobile/Library/Logs/CrashReporter/bluetoothd-2026-12-06-010203.ips': b'{"bug_type":"309"}',
    'mobile/Library/Logs/CrashReporter/Retired/old.ips': b'old',
    'db/diagnostics/Persist/0000000000000001.tracev3': b'trace',
    'db/uuidtext/AB/CDEF': b'uuid',
    'log/com.apple.xpc.launchd/launchd.log': b'launchd',
    'containers/Shared/SystemGroup/X/Library/Logs/a.log': b'group',
    'containers/Shared/SystemGroup/X/Library/Other/b.bin': b'not a log',
    'mobile/Media/photo.jpg': b'photo',
    'mobile/Library/Preferences/x.plist': b'prefs',
}


def lay(root, files):
    for name, data in files.items():
        path = Path(root, name)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


def listing(root):
    return {str(p.relative_to(root)): (p.stat().st_mtime_ns, p.stat().st_size) for p in Path(root).rglob('*')}


def run(*args, root=None):
    env = dict(os.environ)
    if root is not None:
        env['SWITCH_LOG_ROOT'] = str(root)
    return subprocess.run([str(SCRIPT), *args], env=env, capture_output=True, text=True, check=False)


class ReadRunLogsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name, 'data')
        self.out = Path(self.tmp.name, 'out')
        lay(self.root, VOLUME)

    def test_the_logs_are_copied_and_nothing_else(self):
        result = run('read', 'disk9s1', str(self.out), root=self.root)
        self.assertEqual(result.returncode, 0, result.stderr)
        copied = {str(p.relative_to(self.out)) for p in self.out.rglob('*') if p.is_file()}
        self.assertEqual(
            copied,
            {
                'Switch/panic-20261206T010203Z.log',
                'mobile/Library/Logs/CrashReporter/bluetoothd-2026-12-06-010203.ips',
                'mobile/Library/Logs/CrashReporter/Retired/old.ips',
                'db/diagnostics/Persist/0000000000000001.tracev3',
                'db/uuidtext/AB/CDEF',
                'log/com.apple.xpc.launchd/launchd.log',
                'containers/Shared/SystemGroup/X/Library/Logs/a.log',
            },
        )
        self.assertIn('crash reports: 2', result.stdout)
        self.assertIn('unified log files: 1', result.stdout)

    def test_the_volume_is_not_written(self):
        before = listing(self.root)
        self.assertEqual(run('read', 'disk9s1', str(self.out), root=self.root).returncode, 0)
        self.assertEqual(listing(self.root), before)

    def test_an_output_folder_inside_the_volume_is_refused(self):
        before = listing(self.root)
        result = run('read', 'disk9s1', str(self.root / 'Switch' / 'copy'), root=self.root)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('inside the volume', result.stderr)
        self.assertEqual(listing(self.root), before)

    def test_a_volume_with_no_logs_copies_nothing_and_says_so(self):
        empty = Path(self.tmp.name, 'empty')
        lay(empty, {'mobile/Media/photo.jpg': b'x'})
        result = run('read', 'disk9s1', str(self.out), root=empty)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('0 files found', result.stdout)

    def test_a_device_that_is_not_a_volume_name_is_refused_before_anything_is_run(self):
        for bad in ('/dev/disk4', 'disk4', 'disk4s1;rm', ''):
            result = run('read', bad, str(self.out))
            self.assertNotEqual(result.returncode, 0, bad)
        self.assertFalse(self.out.exists())

    def test_the_script_only_reads_and_mounts_read_only(self):
        text = SCRIPT.read_text()
        self.assertIn('diskutil mount readOnly', text)
        self.assertNotIn('diskutil mount ', text.replace('diskutil mount readOnly', ''))
        for forbidden in ('rm -r', 'rm -f "$root', 'fsck_apfs', 'newfs', 'eraseVolume', 'repair', 'dd ', '> "$root', '>> "$root'):
            self.assertNotIn(forbidden, text)

    def test_the_external_removable_apfs_checks_are_there(self):
        text = SCRIPT.read_text()
        for check in ('File System Personality', 'Device Location', 'Removable Media', 'Read-Only Volume'):
            self.assertIn(check, text)


if __name__ == '__main__':
    unittest.main()
