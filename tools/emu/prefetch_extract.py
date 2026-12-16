"""Take .boot-prefetch out of a kept card: bazel run //tools/emu:prefetch_extract -- out/emu/<run> [--out DIR].

Takes .boot-prefetch out of a --keep-card run's overlay once QEMU has ended. The overlay is only read: its iOS
partition is converted to a raw copy, the copy is attached read only without mounting, and the Preboot volume of the
copy is mounted read only. qemu-img opens the overlay with its image lock, so a QEMU that still has it makes the
conversion fail instead of reading a card that is changing.
"""

import argparse
import json
import plistlib
import shutil
import struct
import subprocess
import sys
from pathlib import Path

from tools.emu import keepcard, sdcard

STAGING = 'Switch-Staging'
LIST_SUFFIX = '.boot-prefetch'
HEADER = struct.Struct('<8sII' + '2Qqq' * 2 + 'IIQ')
RUN_BYTES = 16
MAX_RUNS = 1 << 18  # kLogEntries * 4, the loader's own limit (SwitchCryptex.cpp)
FNV_START, FNV_PRIME = 0xCBF29CE484222325, 0x100000001B3


def fnv(data: bytes) -> int:
    h = FNV_START
    for byte in data:
        h = ((h ^ byte) * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
    return h


def describe(path: Path) -> str:
    """Return a list's summary, or raise SystemExit if the loader would refuse its format or checksum."""
    data = path.read_bytes()
    if len(data) < HEADER.size:
        raise SystemExit(f'{path}: shorter than an SWCHPF02 header')
    magic, version, header_bytes, *rest = HEADER.unpack_from(data)
    runs, files, checksum = rest[-3:]
    if magic != b'SWCHPF02' or version != 2 or header_bytes != HEADER.size:
        raise SystemExit(f'{path}: not an SWCHPF02 list the loader accepts')
    if not runs or runs > MAX_RUNS or len(data) != HEADER.size + runs * RUN_BYTES:
        raise SystemExit(f'{path}: {runs} runs do not fit the {len(data)} bytes, or are none, or too many')
    body = data[HEADER.size :]
    if fnv(body) != checksum:
        raise SystemExit(f'{path}: the checksum of the runs does not match')
    pages = sum(struct.unpack_from('<H', body, i * RUN_BYTES + 12)[0] for i in range(runs))
    return f'{path.name}: {runs} runs, {files} files, {pages * 4096 >> 20} MiB, checksum {checksum:#018x} ok'


def tool(*args: str) -> str:
    done = subprocess.run(args, capture_output=True, text=True, check=False)
    if done.returncode:
        raise SystemExit(f'{" ".join(args)} failed ({done.returncode}): {done.stderr.strip()}')
    return done.stdout


def plist(*args: str) -> dict:
    return plistlib.loads(tool(*args).encode())


def refuse_if_open(run: Path) -> None:
    if keepcard.running(run):
        raise SystemExit(f'{run}: the QEMU of this run may still be running; wait for it to end')
    lsof = shutil.which('lsof')
    if lsof and subprocess.run([lsof, '-t', str(run / keepcard.OVERLAY)], capture_output=True, check=False).stdout:
        raise SystemExit(f'{run / keepcard.OVERLAY} is open in a process; wait for it to end')


def ios_raw(run: Path, out: Path, qemu_img: Path) -> Path:
    """Convert the overlay's iOS partition to out/ios.raw (sparse); the overlay itself is opened read only."""
    record = json.loads((run / keepcard.RECORD).read_text())
    card = Path(record['base']['card'])
    first, last = ios_sectors(card)
    overlay = run / keepcard.OVERLAY
    raw = out / 'ios.raw'
    if raw.exists():
        raise SystemExit(f'{raw} exists; it is never replaced')
    source = (
        f'driver=raw,offset={first * sdcard.SECTOR},size={(last - first + 1) * sdcard.SECTOR},'
        f'file.driver=qcow2,file.file.filename={overlay}'
    )
    tool(str(qemu_img), 'convert', '--image-opts', '-O', 'raw', source, str(raw))
    return raw


def ios_sectors(card: Path) -> tuple[int, int]:
    """Return the iOS partition's first and last sector from the card base's layout.json (beside head.img)."""
    head = next(path for path in keepcard.extents(card) if path.name == 'head.img')
    return tuple(json.loads((head.parent / 'layout.json').read_text())['plan']['ios'])


def checked(qemu_img: Path, overlay: Path) -> None:
    """Run qemu-img check without repair; leaked clusters are harmless, corruption stops the extraction."""
    done = subprocess.run([str(qemu_img), 'check', str(overlay)], capture_output=True, text=True, check=False)
    if done.returncode not in (0, 3):
        raise SystemExit(f'qemu-img check {overlay} ({done.returncode}): {done.stdout.strip()} {done.stderr.strip()}')


def preboot_of(entries: list[str]) -> str:
    """Return the Preboot volume of the APFS container whose physical store is one of the attached copy's nodes."""
    stores = {entry.removeprefix('/dev/') for entry in entries}
    found = []
    for container in plist('diskutil', 'apfs', 'list', '-plist')['Containers']:
        if {store['DeviceIdentifier'] for store in container['PhysicalStores']} & stores:
            found += [v['DeviceIdentifier'] for v in container['Volumes'] if 'Preboot' in v.get('Roles', [])]
    if len(found) != 1:
        raise SystemExit(f'the attached copy has {len(found)} Preboot volumes, not one')
    return found[0]


def read_preboot(raw: Path, out: Path) -> list[Path]:
    attach = plist('hdiutil', 'attach', '-imagekey', 'diskimage-class=CRawDiskImage', '-nomount', '-readonly',
                   '-noverify', '-plist', str(raw))  # fmt: skip
    entries = [e['dev-entry'] for e in attach['system-entities']]
    whole = entries[0]
    mounted = None
    try:
        if plist('diskutil', 'info', '-plist', whole).get('BusProtocol') != 'Disk Image':
            raise SystemExit(f'{whole} is not a disk image')
        volume = preboot_of(entries)
        tool('diskutil', 'mount', 'readOnly', volume)
        mounted = volume
        info = plist('diskutil', 'info', '-plist', volume)
        if info.get('WritableVolume') is not False or not info.get('MountPoint'):
            raise SystemExit(f'{volume} did not mount read only')
        lists = sorted((Path(info['MountPoint']) / STAGING).glob('*' + LIST_SUFFIX))
        copies = []
        for source in lists:
            target = out / source.name
            if target.exists():
                raise SystemExit(f'{target} exists; it is never replaced')
            shutil.copyfile(source, target)
            copies.append(target)
        return copies
    finally:
        if mounted and subprocess.run(['diskutil', 'unmount', mounted], capture_output=True, check=False).returncode:
            print(f'FAILED: {mounted} did not unmount', file=sys.stderr)
        if subprocess.run(['hdiutil', 'detach', whole], capture_output=True, check=False).returncode:
            print(f'FAILED: {whole} did not detach', file=sys.stderr)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('run', type=Path, help='a --keep-card run directory')
    parser.add_argument('--out', type=Path, help='where the copies go (default <run>/prefetch-extract, never reused)')
    parser.add_argument('--qemu-img', type=Path)
    args = parser.parse_args()
    run = args.run.resolve()
    if not (run / keepcard.RECORD).is_file() or not (run / keepcard.OVERLAY).is_file():
        raise SystemExit(f'{run} holds no kept card (run with --keep-card)')
    refuse_if_open(run)
    img = keepcard.qemu_img(args.qemu_img)
    checked(img, run / keepcard.OVERLAY)
    out = (args.out or run / 'prefetch-extract').resolve()
    out.mkdir(parents=True, exist_ok=False)
    raw = ios_raw(run, out, img)
    try:
        copies = read_preboot(raw, out)
    finally:
        raw.unlink(missing_ok=True)
    if not copies:
        print(f'no {LIST_SUFFIX} in {STAGING} of the Preboot volume')
        return 1
    for copy in copies:
        print(describe(copy))
    return 0


if __name__ == '__main__':
    sys.exit(main())
