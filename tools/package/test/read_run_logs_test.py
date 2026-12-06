"""read_run_logs.sh: the folder copy on a Data volume's layout, and the volume checks against a fake diskutil and plutil.

The fakes answer from a JSON state file with the keys the Mac's `diskutil info -plist` gave for the card's volume
(FilesystemType, Internal, RemovableMedia, APFSContainerReference, APFSPhysicalStores, WritableVolume, MountPoint). Two
volumes carry the same name and UUID on purpose: the card's disk15s2 and a working image's disk13s2.
"""

import json
import os
import plistlib
import stat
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
COPIED = {
    'Switch/panic-20261206T010203Z.log',
    'mobile/Library/Logs/CrashReporter/bluetoothd-2026-12-06-010203.ips',
    'mobile/Library/Logs/CrashReporter/Retired/old.ips',
    'db/diagnostics/Persist/0000000000000001.tracev3',
    'db/uuidtext/AB/CDEF',
    'log/com.apple.xpc.launchd/launchd.log',
    'containers/Shared/SystemGroup/X/Library/Logs/a.log',
}

FAKE_DISKUTIL = '''#!/usr/bin/env python3
import json, os, plistlib, sys
state_path = os.environ['FAKE_STATE']
state = json.load(open(state_path))
args = sys.argv[1:]
state['calls'].append(' '.join(args))

def save():
    json.dump(state, open(state_path, 'w'))

def device(arg):
    return arg[len('/dev/'):] if arg.startswith('/dev/') else arg

if args[:2] == ['info', '-plist']:
    ident = device(args[2])
    info = state['info'].get(ident)
    if info is None:
        save(); sys.exit(1)
    info = dict(info)
    mount = state['mounted'].get(ident)
    if mount:
        info['MountPoint'] = mount['path']
        info['WritableVolume'] = not mount['read_only']
    else:
        info['WritableVolume'] = info.get('WritableVolume', True)
    save()
    sys.stdout.buffer.write(plistlib.dumps(info))
elif args[:3] == ['apfs', 'list', '-plist']:
    save()
    sys.stdout.buffer.write(plistlib.dumps(state['apfs'][device(args[3])]))
elif args[0] == 'unmount':
    ident = device(args[1])
    if state.get('unmount_fails'):
        save(); sys.exit(1)
    state['mounted'].pop(ident, None)
    save()
elif args[:2] == ['mount', 'readOnly']:
    ident = device(args[2])
    if state.get('mount_fails'):
        save(); sys.exit(1)
    state['mounted'][ident] = {'path': state['mount_path'], 'read_only': not state.get('mount_writable')}
    save()
else:
    save(); sys.exit(2)
'''

FAKE_PLUTIL = '''#!/usr/bin/env python3
import plistlib, sys
args = sys.argv[1:]
if args[:1] != ['-extract'] or args[2:] != ['raw', '-o', '-', '-']:
    sys.exit(2)
node = plistlib.loads(sys.stdin.buffer.read())
for part in args[1].split('.'):
    if isinstance(node, list) and part.isdigit() and int(part) < len(node):
        node = node[int(part)]
    elif isinstance(node, dict) and part in node:
        node = node[part]
    else:
        print('Could not extract value', file=sys.stderr)
        sys.exit(1)
if isinstance(node, bool):
    print('true' if node else 'false')
elif isinstance(node, (str, int)):
    print(node)
else:
    print('Could not extract value as raw', file=sys.stderr)
    sys.exit(1)
'''


def lay(root, files):
    for name, data in files.items():
        path = Path(root, name)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


def listing(root):
    return {str(p.relative_to(root)): (p.stat().st_mtime_ns, p.stat().st_size) for p in Path(root).rglob('*')}


def volume_info(ident, store, filesystem_name='Case-sensitive APFS', **changes):
    info = {
        'DeviceIdentifier': ident,
        'VolumeName': 'SwitchDataTrial',
        'VolumeUUID': '11111111-2222-3333-4444-555555555555',
        'FilesystemType': 'apfs',
        'FilesystemName': filesystem_name,
        'Internal': False,
        'Removable': True,
        'RemovableMedia': True,
        'Writable': True,
        'WritableMedia': True,
        'WritableVolume': True,
        'APFSSnapshot': False,
        'APFSContainerReference': 'disk15' if ident.startswith('disk15') else 'disk12',
        'APFSPhysicalStores': [{'APFSPhysicalStore': store}],
        'Encryption': False,
        'Locked': False,
    }
    info.update(changes)
    return info


def apfs_list(container, volumes):
    return {
        'Containers': [
            {
                'ContainerReference': container,
                'Volumes': [{'DeviceIdentifier': ident, 'Roles': roles} for ident, roles in volumes],
            }
        ]
    }


class ReadRunLogsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        tmp = Path(self.tmp.name)
        self.root = tmp / 'data'
        self.out = tmp / 'out'
        lay(self.root, VOLUME)
        self.bin = tmp / 'bin'
        self.bin.mkdir()
        for name, text in (('diskutil', FAKE_DISKUTIL), ('plutil', FAKE_PLUTIL)):
            tool = self.bin / name
            tool.write_text(text)
            tool.chmod(tool.stat().st_mode | stat.S_IXUSR)
        self.state_path = tmp / 'state.json'
        self.state = {
            'calls': [],
            'mounted': {},
            'mount_path': str(self.root),
            'info': {
                'disk15s2': volume_info('disk15s2', 'disk14s2'),
                'disk13s2': volume_info('disk13s2', 'disk12s2'),
                'disk14s2': {'DeviceIdentifier': 'disk14s2', 'Internal': False, 'RemovableMedia': True},
                'disk14': {'DeviceIdentifier': 'disk14', 'Internal': False, 'RemovableMedia': True, 'BusProtocol': 'USB'},
                'disk12s2': {'DeviceIdentifier': 'disk12s2', 'Internal': False, 'RemovableMedia': True},
                'disk12': {'DeviceIdentifier': 'disk12', 'Internal': False, 'RemovableMedia': True, 'BusProtocol': 'Disk Image'},
            },
            'apfs': {
                'disk15': apfs_list('disk15', [('disk15s1', ['System']), ('disk15s2', ['Data']), ('disk15s3', ['Preboot'])]),
                'disk12': apfs_list('disk12', [('disk13s2', ['Data'])]),
            },
        }
        self.save()

    def save(self):
        self.state_path.write_text(json.dumps(self.state))

    def calls(self):
        return json.loads(self.state_path.read_text())['calls']

    def mounted(self):
        return json.loads(self.state_path.read_text())['mounted']

    def run_read(self, volume='disk15s2', card='disk14', out=None, root=None):
        env = dict(os.environ)
        env['PATH'] = f'{self.bin}{os.pathsep}{env["PATH"]}'
        env['FAKE_STATE'] = str(self.state_path)
        if root is not None:
            env['SWITCH_LOG_ROOT'] = str(root)
        return subprocess.run(
            [str(SCRIPT), 'read', volume, str(out or self.out), '--card', card],
            env=env,
            capture_output=True,
            text=True,
            check=False,
        )

    def refused(self, result, text):
        self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assertIn(text, result.stderr)
        self.assertFalse(any(c.startswith('mount') for c in self.calls()), self.calls())
        self.assertEqual(self.mounted(), {})

    def set_info(self, ident, **changes):
        self.state['info'][ident].update(changes)
        self.save()

    # The folder copy, on the layout of the Data volume.
    def test_the_logs_are_copied_and_nothing_else(self):
        result = self.run_read(root=self.root)
        self.assertEqual(result.returncode, 0, result.stderr)
        copied = {str(p.relative_to(self.out)) for p in self.out.rglob('*') if p.is_file()}
        self.assertEqual(copied, COPIED)
        self.assertIn('crash reports: 2', result.stdout)
        self.assertIn('unified log files: 1', result.stdout)

    def test_the_volume_is_not_written(self):
        before = listing(self.root)
        self.assertEqual(self.run_read(root=self.root).returncode, 0)
        self.assertEqual(listing(self.root), before)

    def test_an_output_folder_inside_the_volume_is_refused_before_anything_is_made(self):
        before = listing(self.root)
        result = self.run_read(out=self.root / 'Switch' / 'copy', root=self.root)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('inside the volume', result.stderr)
        self.assertEqual(listing(self.root), before)

    def test_a_volume_with_no_logs_copies_nothing_and_says_so(self):
        empty = Path(self.tmp.name, 'empty')
        lay(empty, {'mobile/Media/photo.jpg': b'x'})
        result = self.run_read(root=empty)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('0 files found', result.stdout)

    def test_names_that_are_not_a_volume_and_a_card_disk_are_refused_before_anything_is_run(self):
        for volume, card in (('/dev/disk15', 'disk14'), ('disk15', 'disk14'), ('disk15s2;rm', 'disk14'), ('', 'disk14'),
                             ('disk15s2', 'disk14s2'), ('disk15s2', ''), ('disk15s2', 'disk14;x')):
            result = self.run_read(volume=volume, card=card)
            self.assertNotEqual(result.returncode, 0, (volume, card))
        self.assertEqual(self.calls(), [])
        self.assertFalse(self.out.exists())

    def test_the_card_disk_is_required(self):
        env = dict(os.environ, PATH=f'{self.bin}{os.pathsep}{os.environ["PATH"]}', FAKE_STATE=str(self.state_path))
        result = subprocess.run([str(SCRIPT), 'read', 'disk15s2', str(self.out)], env=env, capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('--card', result.stderr)

    # The volume checks: structured data, not text.
    def test_a_case_sensitive_apfs_card_volume_is_mounted_read_only_copied_and_unmounted(self):
        result = self.run_read()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual({str(p.relative_to(self.out)) for p in self.out.rglob('*') if p.is_file()}, COPIED)
        calls = self.calls()
        self.assertIn('mount readOnly /dev/disk15s2', calls)
        self.assertNotIn('mount /dev/disk15s2', calls)
        self.assertEqual(self.mounted(), {})
        self.assertGreater(calls.index('unmount /dev/disk15s2'), calls.index('mount readOnly /dev/disk15s2'))

    def test_a_case_insensitive_apfs_card_volume_is_accepted_the_same_way(self):
        self.set_info('disk15s2', FilesystemName='APFS')
        result = self.run_read()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.mounted(), {})

    def test_the_filesystem_is_read_from_the_type_not_from_text(self):
        self.set_info('disk15s2', FilesystemType='hfs', FilesystemName='APFS')
        self.refused(self.run_read(), 'FilesystemType')

    def test_an_internal_volume_is_refused(self):
        self.set_info('disk15s2', Internal=True)
        self.refused(self.run_read(), 'Internal')

    def test_a_volume_on_fixed_media_is_refused(self):
        self.set_info('disk15s2', RemovableMedia=False)
        self.refused(self.run_read(), 'RemovableMedia')

    def test_a_missing_key_refuses_rather_than_passes(self):
        del self.state['info']['disk15s2']['Internal']
        self.save()
        self.refused(self.run_read(), 'Internal')

    def test_a_snapshot_is_refused(self):
        self.set_info('disk15s2', APFSSnapshot=True)
        self.refused(self.run_read(), 'snapshot')

    def test_a_volume_whose_store_is_on_another_disk_is_refused(self):
        self.refused(self.run_read(card='disk99'), 'not on the card disk99')

    def test_the_working_image_with_the_same_name_and_uuid_is_not_the_card(self):
        self.assertEqual(self.state['info']['disk13s2']['VolumeUUID'], self.state['info']['disk15s2']['VolumeUUID'])
        self.assertEqual(self.state['info']['disk13s2']['VolumeName'], self.state['info']['disk15s2']['VolumeName'])
        self.refused(self.run_read(volume='disk13s2', card='disk14'), 'not on the card disk14')
        self.refused(self.run_read(volume='disk13s2', card='disk12'), 'disk image')

    def test_a_card_that_is_a_disk_image_is_refused(self):
        self.set_info('disk14', BusProtocol='Disk Image')
        self.refused(self.run_read(), 'disk image')

    def test_a_physical_store_on_fixed_media_is_refused(self):
        self.set_info('disk14s2', RemovableMedia=False)
        self.refused(self.run_read(), 'store disk14s2')

    def test_a_container_with_two_physical_stores_is_refused(self):
        self.state['info']['disk15s2']['APFSPhysicalStores'].append({'APFSPhysicalStore': 'disk11s2'})
        self.save()
        self.refused(self.run_read(), 'more than one physical store')

    def test_only_the_data_role_is_read(self):
        for ident, roles in (('disk15s1', 'System'), ('disk15s3', 'Preboot')):
            self.state['info'][ident] = volume_info(ident, 'disk14s2')
            self.save()
            self.refused(self.run_read(volume=ident), 'not a Data volume')
            self.assertIn(roles, ('System', 'Preboot'))

    def test_a_volume_with_no_role_listed_is_refused(self):
        self.state['apfs']['disk15'] = apfs_list('disk15', [('disk15s2', [])])
        self.save()
        self.refused(self.run_read(), 'not a Data volume')

    def test_a_volume_that_the_container_does_not_list_is_refused(self):
        self.state['apfs']['disk15'] = apfs_list('disk15', [('disk15s1', ['System'])])
        self.save()
        self.refused(self.run_read(), 'not a volume of disk15')

    # The mount and the unmount.
    def test_a_volume_mounted_writable_is_unmounted_first_and_remounted_read_only(self):
        self.state['mounted']['disk15s2'] = {'path': str(self.root), 'read_only': False}
        self.save()
        result = self.run_read()
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = self.calls()
        self.assertLess(calls.index('unmount /dev/disk15s2'), calls.index('mount readOnly /dev/disk15s2'))

    def test_a_mounted_volume_that_will_not_unmount_stops_the_run(self):
        self.state['mounted']['disk15s2'] = {'path': str(self.root), 'read_only': False}
        self.state['unmount_fails'] = True
        self.save()
        result = self.run_read()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('will not unmount', result.stderr)
        self.assertFalse(any(c.startswith('mount') for c in self.calls()))
        self.assertFalse(self.out.exists())

    def test_a_mount_that_comes_up_writable_is_refused_and_unmounted(self):
        self.state['mount_writable'] = True
        self.save()
        result = self.run_read()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('mounted writable', result.stderr)
        self.assertEqual(self.mounted(), {})
        self.assertFalse(self.out.exists())

    def test_a_failed_mount_stops_before_any_copy(self):
        self.state['mount_fails'] = True
        self.save()
        result = self.run_read()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('mount readOnly', result.stderr)
        self.assertFalse(self.out.exists())

    def test_a_failed_copy_still_unmounts_the_volume(self):
        self.out.write_text('a file where the folder should be')
        result = self.run_read()
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(self.mounted(), {})
        self.assertIn('unmount /dev/disk15s2', self.calls())

    def test_a_volume_that_will_not_unmount_at_the_end_fails_the_run_and_says_how_to_unmount_it(self):
        self.state['unmount_fails'] = True
        self.save()
        result = self.run_read()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('diskutil unmount /dev/disk15s2', result.stderr)
        self.assertEqual({str(p.relative_to(self.out)) for p in self.out.rglob('*') if p.is_file()}, COPIED)

    # The script as text.
    def test_the_script_only_reads_and_never_looks_a_volume_up_by_name_or_uuid(self):
        text = SCRIPT.read_text()
        self.assertIn('diskutil mount readOnly', text)
        self.assertNotIn('diskutil mount ', text.replace('diskutil mount readOnly', ''))
        for forbidden in ('rm -r', 'rm -f "$root', 'fsck_apfs', 'newfs', 'eraseVolume', 'repair', 'dd ', '> "$root',
                          '>> "$root', 'VolumeUUID', 'VolumeName', 'grep -q "File System', 'Read-Only Volume'):
            self.assertNotIn(forbidden, text)
        for key in ('FilesystemType', 'Internal', 'RemovableMedia', 'APFSPhysicalStores.0.APFSPhysicalStore',
                    'WritableVolume', 'APFSContainerReference', 'Roles'):
            self.assertIn(key, text)


if __name__ == '__main__':
    unittest.main()
