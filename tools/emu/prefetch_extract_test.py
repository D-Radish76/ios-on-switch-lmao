"""prefetch_extract.py against fake qemu-img, hdiutil and diskutil: what runs, in what order, and what is refused."""

import json
import os
import plistlib
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.emu import keepcard, prefetch_extract as px

KEY = (4096, 77, 1_700_000_000, 5)


def make_list(entries: list[tuple[int, int, int]], **changes: object) -> bytes:
    body = b''.join(struct.pack('<QIHBB', file_id, page, pages, 1, 0) for file_id, page, pages in entries)
    fields = {'magic': b'SWCHPF02', 'version': 2, 'header_bytes': 96, 'runs': len(entries), 'files': 1,
              'checksum': px.fnv(body)}  # fmt: skip
    fields.update({k: v for k, v in changes.items() if k in fields})
    head = px.HEADER.pack(fields['magic'], fields['version'], fields['header_bytes'], *KEY, *KEY, fields['runs'],
                          fields['files'], fields['checksum'])  # fmt: skip
    return head + changes.get('body', body)


class ListTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.path = Path(self.tmp.name) / 'x.boot-prefetch'

    def test_the_header_is_the_loaders_96_bytes_and_the_hash_is_fnv_1a_64(self):
        self.assertEqual(px.HEADER.size, 96)
        self.assertEqual(px.fnv(b''), 0xCBF29CE484222325)
        self.assertEqual(px.fnv(b'a'), 0xAF63DC4C8601EC8C)
        self.assertEqual(px.fnv(b'foobar'), 0x85944171F73967E8)

    def test_a_good_list_is_described_with_its_pages(self):
        self.path.write_bytes(make_list([(9, 0, 256), (9, 1000, 512)]))
        text = px.describe(self.path)
        self.assertIn('2 runs, 1 files, 3 MiB', text)
        self.assertIn('ok', text)

    def test_what_the_loader_refuses_is_refused(self):
        good = make_list([(9, 0, 256)])
        refused = {
            'short': good[:50],
            'magic': make_list([(9, 0, 1)], magic=b'SWCHPF01'),
            'version': make_list([(9, 0, 1)], version=3),
            'header bytes': make_list([(9, 0, 1)], header_bytes=64),
            'no runs': make_list([], runs=0),
            'count past the file': make_list([(9, 0, 1)], runs=2),
            'too many': make_list([(9, 0, 1)], runs=px.MAX_RUNS + 1),
            'checksum': make_list([(9, 0, 1)], checksum=1),
            'trailing bytes': good + b'\0',
            'a changed run': good[:-1] + b'\x07',
        }
        for name, data in refused.items():
            with self.subTest(name):
                self.path.write_bytes(data)
                with self.assertRaises(SystemExit):
                    px.describe(self.path)

    def test_the_limit_is_the_loaders(self):
        source = Path('drivers/NativeSwitchBlock/SwitchCryptex.cpp').read_text()
        self.assertIn('kLogEntries * 4', source)
        self.assertIn('kLogEntries = 1u << 16', source)
        self.assertEqual(px.MAX_RUNS, (1 << 16) * 4)


class Fake:
    """subprocess.run for hdiutil, diskutil, qemu-img and lsof; `calls` is every command in order."""

    def __init__(self, mount: Path, **changes: object) -> None:
        self.calls: list[list[str]] = []
        self.mount = mount
        self.changes = changes

    def __call__(self, args: list, **_: object) -> subprocess.CompletedProcess:
        args = [str(a) for a in args]
        self.calls.append(args)
        out, code = '', 0
        head = Path(args[0]).name
        if head == 'qemu-img' and args[1] == 'check':
            code = self.changes.get('check', 0)
        elif head == 'qemu-img' and args[1] == 'convert':
            Path(args[-1]).write_bytes(b'raw')
            code = self.changes.get('convert', 0)
        elif head == 'lsof':
            out = self.changes.get('lsof', '')
        elif args[:2] == ['hdiutil', 'attach']:
            out = plistlib.dumps({'system-entities': [{'dev-entry': '/dev/disk9'}, {'dev-entry': '/dev/disk9s1'}]})
        elif args[:3] == ['diskutil', 'apfs', 'list']:
            out = plistlib.dumps({'Containers': [
                {'PhysicalStores': [{'DeviceIdentifier': 'disk1s2'}],
                 'Volumes': [{'DeviceIdentifier': 'disk3s1', 'Roles': ['Preboot']}]},
                {'PhysicalStores': [{'DeviceIdentifier': 'disk9'}],
                 'Volumes': [{'DeviceIdentifier': 'disk10s1', 'Roles': ['Data']},
                             {'DeviceIdentifier': 'disk10s2', 'Roles': ['Preboot']}]},
            ]})  # fmt: skip
        elif args[:3] == ['diskutil', 'info', '-plist']:
            if args[3].removeprefix('/dev/') == 'disk9':
                out = plistlib.dumps({'BusProtocol': self.changes.get('bus', 'Disk Image')})
            else:
                out = plistlib.dumps({'WritableVolume': self.changes.get('writable', False),
                                      'MountPoint': str(self.mount)})  # fmt: skip
        elif args[:2] == ['diskutil', 'unmount']:
            code = self.changes.get('unmount', 0)
        if isinstance(out, bytes):
            out = out.decode()
        return subprocess.CompletedProcess(args, code, out, '')

    def verbs(self) -> list[str]:
        return [' '.join(c[:3] if c[0] == 'diskutil' else c[:2]) for c in self.calls]


class ExtractTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        root = Path(self.tmp.name)
        self.mount = root / 'mount'
        (self.mount / px.STAGING).mkdir(parents=True)
        self.good = make_list([(9, 0, 256)])
        (self.mount / px.STAGING / 'a.dmg.boot-prefetch').write_bytes(self.good)
        (self.mount / px.STAGING / 'a.dmg').write_bytes(b'not copied')
        self.out = root / 'out'
        self.out.mkdir()
        self.raw = root / 'ios.raw'
        self.raw.write_bytes(b'raw')

    def fake(self, **changes: object) -> Fake:
        return Fake(self.mount, **changes)

    def read(self, fake: Fake):
        with mock.patch.object(subprocess, 'run', fake):
            return px.read_preboot(self.raw, self.out)

    def test_the_preboot_volume_of_the_copy_is_mounted_read_only_read_and_released(self):
        fake = self.fake()
        copies = self.read(fake)
        self.assertEqual([c.name for c in copies], ['a.dmg.boot-prefetch'])
        self.assertEqual(copies[0].read_bytes(), self.good)
        attach = fake.calls[0]
        for word in ('-nomount', '-readonly', 'diskimage-class=CRawDiskImage'):
            self.assertIn(word, attach)
        self.assertIn(['diskutil', 'mount', 'readOnly', 'disk10s2'], fake.calls)
        self.assertEqual(fake.calls[-2:], [['diskutil', 'unmount', 'disk10s2'], ['hdiutil', 'detach', '/dev/disk9']])
        self.assertTrue((self.mount / px.STAGING / 'a.dmg').exists())

    def test_the_data_volume_and_the_other_container_are_never_mounted(self):
        fake = self.fake()
        self.read(fake)
        mounts = [c for c in fake.calls if c[:2] == ['diskutil', 'mount']]
        self.assertEqual(mounts, [['diskutil', 'mount', 'readOnly', 'disk10s2']])

    def test_a_disk_that_is_not_a_disk_image_is_never_mounted_but_the_copy_is_detached(self):
        fake = self.fake(bus='USB')
        with self.assertRaisesRegex(SystemExit, 'not a disk image'):
            self.read(fake)
        self.assertFalse([c for c in fake.calls if c[:2] == ['diskutil', 'mount']])
        self.assertEqual(fake.calls[-1], ['hdiutil', 'detach', '/dev/disk9'])

    def test_a_volume_that_mounted_writable_is_refused_and_still_unmounted_and_detached(self):
        fake = self.fake(writable=True)
        with self.assertRaisesRegex(SystemExit, 'read only'):
            self.read(fake)
        self.assertEqual(fake.calls[-2:], [['diskutil', 'unmount', 'disk10s2'], ['hdiutil', 'detach', '/dev/disk9']])
        self.assertEqual(list(self.out.iterdir()), [])

    def test_a_failed_unmount_is_reported_loudly(self):
        with mock.patch('sys.stderr') as err:
            self.read(self.fake(unmount=1))
        self.assertIn('FAILED', ''.join(c.args[0] for c in err.write.call_args_list))

    def test_a_copy_that_exists_is_never_replaced(self):
        (self.out / 'a.dmg.boot-prefetch').write_bytes(b'earlier')
        with self.assertRaisesRegex(SystemExit, 'never replaced'):
            self.read(self.fake())
        self.assertEqual((self.out / 'a.dmg.boot-prefetch').read_bytes(), b'earlier')

    def test_two_preboot_volumes_or_none_are_refused(self):
        containers = [{'PhysicalStores': [{'DeviceIdentifier': 'disk9'}], 'Volumes': volumes}
                      for volumes in ([], [{'DeviceIdentifier': 'a', 'Roles': ['Preboot']},
                                           {'DeviceIdentifier': 'b', 'Roles': ['Preboot']}])]  # fmt: skip
        for container in containers:
            with (
                self.subTest(volumes=len(container['Volumes'])),
                mock.patch.object(px, 'plist', return_value={'Containers': [container]}),
                self.assertRaisesRegex(SystemExit, 'Preboot volumes, not one'),
            ):
                px.preboot_of(['/dev/disk9'])


class MainTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        root = Path(self.tmp.name)
        self.base = root / 'base'
        self.base.mkdir()
        (self.base / 'head.img').write_bytes(b'h')
        (self.base / 'layout.json').write_text(json.dumps({'plan': {'ios': [2048, 4095], 'fat': [9000, 9999]}}))
        self.run = root / 'run'
        self.run.mkdir()
        card = self.run / 'card.vmdk'
        card.write_text(f'RW 2048 FLAT "{self.base / "head.img"}" 0\n')
        (self.run / keepcard.OVERLAY).write_bytes(b'qcow2')
        self.record = {'base': {'card': str(card)}, 'state': 'exited', 'qemu_pid': None}
        self.write_record()
        self.mount = root / 'mount'
        (self.mount / px.STAGING).mkdir(parents=True)
        (self.mount / px.STAGING / 'a.dmg.boot-prefetch').write_bytes(make_list([(9, 0, 256)]))
        self.tool = root / 'qemu-img'
        self.tool.write_text('')
        self.tool.chmod(0o755)

    def write_record(self) -> None:
        (self.run / keepcard.RECORD).write_text(json.dumps(self.record))

    def main(self, fake: Fake, *extra: str) -> int:
        argv = ['prefetch_extract', str(self.run), '--qemu-img', str(self.tool), *extra]
        with (
            mock.patch.object(sys, 'argv', argv),
            mock.patch.object(subprocess, 'run', fake),
            mock.patch.object(px.shutil, 'which', return_value='/usr/sbin/lsof'),
            mock.patch('builtins.print'),
        ):
            return px.main()

    def test_the_overlay_is_checked_then_its_ios_partition_converted_read_only_and_the_copy_removed(self):
        fake = Fake(self.mount)
        self.assertEqual(self.main(fake), 0)
        verbs = fake.verbs()
        self.assertLess(verbs.index('/usr/sbin/lsof -t'), verbs.index(f'{self.tool} check'))
        self.assertLess(verbs.index(f'{self.tool} check'), verbs.index(f'{self.tool} convert'))
        convert = next(c for c in fake.calls if c[1:2] == ['convert'])
        self.assertIn('--image-opts', convert)
        source = convert[convert.index('raw') + 1]
        self.assertIn(f'offset={2048 * 512},size={2048 * 512}', source)
        self.assertIn(f'file.file.filename={self.run / keepcard.OVERLAY}', source)
        self.assertNotIn('-U', convert)
        self.assertNotIn('--force-share', convert)
        self.assertNotIn('-r', next(c for c in fake.calls if c[1:2] == ['check']))
        out = self.run / 'prefetch-extract'
        self.assertEqual(sorted(p.name for p in out.iterdir()), ['a.dmg.boot-prefetch'])
        self.assertEqual((self.run / keepcard.OVERLAY).read_bytes(), b'qcow2')

    def test_no_kept_card_a_running_qemu_or_an_open_overlay_stops_everything(self):
        (self.run / keepcard.RECORD).unlink()
        fake = Fake(self.mount)
        with self.assertRaisesRegex(SystemExit, 'no kept card'):
            self.main(fake)
        self.record.update(state='running', qemu_pid=os.getpid())
        self.write_record()
        with self.assertRaisesRegex(SystemExit, 'may still be running'):
            self.main(fake)
        self.record.update(state='exited')
        self.write_record()
        with self.assertRaisesRegex(SystemExit, 'is open in a process'):
            self.main(Fake(self.mount, lsof='123\n'))
        self.assertEqual(fake.calls, [])
        self.assertFalse((self.run / 'prefetch-extract').exists())

    def test_a_corrupt_overlay_is_not_read_but_leaks_are_fine(self):
        fake = Fake(self.mount, check=2)
        with self.assertRaisesRegex(SystemExit, 'qemu-img check'):
            self.main(fake)
        self.assertFalse([c for c in fake.calls if c[1:2] == ['convert']])
        self.assertEqual(self.main(Fake(self.mount, check=3)), 0)

    def test_an_output_directory_that_exists_is_never_reused(self):
        (self.run / 'prefetch-extract').mkdir()
        fake = Fake(self.mount)
        with self.assertRaises(FileExistsError):
            self.main(fake)
        self.assertFalse([c for c in fake.calls if c[1:2] == ['convert']])

    def test_a_card_without_a_list_says_so_and_exits_nonzero(self):
        for path in (self.mount / px.STAGING).iterdir():
            path.unlink()
        self.assertEqual(self.main(Fake(self.mount)), 1)


if __name__ == '__main__':
    unittest.main()
