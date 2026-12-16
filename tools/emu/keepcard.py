"""--keep-card: the run's card as a qcow2 overlay in the run directory, kept after QEMU exits.

Without it QEMU opens the card with snapshot=on and a run's writes are discarded. With it they go to
card-overlay.qcow2, backed by the run's card.vmdk (opened read only by QEMU as a backing file). The backing files are
the shared base in the cache and the run's own FAT clone; keep.json records what they were so that the run's end can
show they were not modified. An existing overlay is never replaced: it is what a finished run left for analysis.

--continue-card RUN boots again on what RUN left: the new overlay is backed by RUN's overlay (qcow2 over qcow2 over the
VMDK), which is never written, so a recorded .boot-prefetch is there for the replay and RUN stays as its boot ended.
"""

import hashlib
import json
import os
import re
import shutil
import subprocess
from pathlib import Path

from tools.emu import sdcard

OVERLAY = 'card-overlay.qcow2'
RECORD = 'keep.json'
CARD_BYTES = sdcard.CARD_SECTORS * sdcard.SECTOR
EXTENT = re.compile(r'^RW \d+ FLAT "([^"]+)" \d+$', re.MULTILINE)


def refuse_existing(run: Path) -> None:
    """Stop before anything in the run directory is rebuilt if it holds a kept overlay, with or without the flag."""
    for name in (OVERLAY, RECORD):
        if (run / name).exists():
            raise SystemExit(
                f'{run / name} exists: a kept card is evidence of an earlier run and is never replaced or made again '
                f'over its backing files. Use another --out directory.'
            )


def qemu_img(given: Path | None = None) -> Path:
    """Return qemu-img: the build's own has none (--disable-tools), so this is the Mac's (brew install qemu)."""
    found = given or shutil.which('qemu-img')
    if not found or not Path(found).is_file():
        raise SystemExit('--keep-card needs qemu-img (brew install qemu), or --qemu-img PATH')
    return Path(found)


def extents(card: Path) -> list[Path]:
    return [Path(path) for path in EXTENT.findall(card.read_text())]


def _identity(card: Path) -> dict:
    files = {}
    for path in dict.fromkeys(extents(card)):
        stat = path.stat()
        files[str(path)] = {'bytes': stat.st_size, 'mtime_ns': stat.st_mtime_ns}
    return {'card': str(card), 'descriptor': hashlib.sha256(card.read_bytes()).hexdigest(), 'extents': files}


def _info(tool: Path, image: Path) -> list[dict]:
    done = subprocess.run(
        [str(tool), 'info', '--output=json', '--backing-chain', str(image)], capture_output=True, text=True, check=False
    )
    if done.returncode:
        raise SystemExit(f'qemu-img info {image} failed: {done.stderr.strip()}')
    return json.loads(done.stdout)


def check_chain(chain: list[dict], backing: Path, kept: bool = False) -> None:
    """Refuse an overlay that is not a qcow2 over exactly `backing`, of the card's size.

    `backing` is the card's VMDK, or with `kept` an earlier run's overlay, whose own backing is the card's VMDK.
    """
    formats = ['qcow2', 'qcow2', 'vmdk'] if kept else ['qcow2', 'vmdk']
    if [image.get('format') for image in chain] != formats:
        raise SystemExit(f'the overlay chain is {[image.get("format") for image in chain]}, not {formats}')
    wrong = []
    top = chain[0]
    if top.get('backing-filename-format') != formats[1]:
        wrong.append(f'its backing format is {top.get("backing-filename-format")}, not {formats[1]}')
    expected = Path(os.path.realpath(backing))
    if Path(os.path.realpath(top.get('full-backing-filename', ''))) != expected:
        wrong.append(f'its backing file is {top.get("full-backing-filename")}, not {expected}')
    if any(image.get('virtual-size') != CARD_BYTES for image in chain):
        wrong.append(f"the sizes are not the card's {CARD_BYTES} bytes")
    if wrong:
        raise SystemExit('the card overlay is not what --keep-card promises: ' + '; '.join(wrong))


def _stat(path: Path) -> dict:
    stat = path.stat()
    return {'bytes': stat.st_size, 'mtime_ns': stat.st_mtime_ns}


def continuable(parent: Path, tool: Path) -> dict:
    """Return the kept run's record if its overlay can back a new one: ended, unchanged base, a sound qcow2."""
    if not (parent / RECORD).is_file() or not (parent / OVERLAY).is_file():
        raise SystemExit(f'{parent} holds no kept card (--keep-card)')
    record = json.loads((parent / RECORD).read_text())
    if record.get('state') not in ('exited', 'stopped-abnormally') or running(parent):
        raise SystemExit(f'{parent}: its QEMU has not ended ({record.get("state")}); wait for it')
    if 'parent' in record['base']:
        raise SystemExit(f'{parent} was itself a continued run; continue the run it continued, or start over')
    if base_changes(parent):
        raise SystemExit(f'{parent}: its backing files changed since it was made: {base_changes(parent)}')
    done = subprocess.run([str(tool), 'check', str(parent / OVERLAY)], capture_output=True, text=True, check=False)
    if done.returncode not in (0, 3):
        raise SystemExit(f'qemu-img check {parent / OVERLAY} ({done.returncode}): {done.stdout.strip()}')
    return record


def create(run: Path, card: Path, tool: Path, parent: Path | None = None) -> Path:
    """Make the run's overlay over `card` (or over the kept run `parent`'s overlay), check it and write keep.json.

    Never over an existing file. `card` is the VMDK; with `parent` it is the parent's own card, whose backing files
    keep being checked at the end together with the parent's overlay.
    """
    overlay = run / OVERLAY
    refuse_existing(run)
    identity = _identity(card)
    kept = parent / OVERLAY if parent else None
    if kept:
        identity['parent'] = {'run': str(parent), 'overlay': _stat(kept)}
    backing = kept or card
    made = subprocess.run(
        [str(tool), 'create', '-f', 'qcow2', '-b', str(backing), '-F', 'qcow2' if kept else 'vmdk', str(overlay)],
        capture_output=True, text=True, check=False,
    )  # fmt: skip
    try:
        if made.returncode:
            raise SystemExit(f'qemu-img create {overlay} failed: {made.stderr.strip()}')
        check_chain(_info(tool, overlay), backing, kept=bool(kept))
    except SystemExit:
        overlay.unlink(missing_ok=True)  # only the file this call just made
        raise
    record = {'overlay': OVERLAY, 'qemu_img': str(tool), 'base': identity, 'state': 'created', 'qemu_pid': None}
    (run / RECORD).write_text(json.dumps(record, indent=2) + '\n')
    return overlay


def continue_from(parent: Path, tool: Path, board: str, bootargs: str | None) -> Path:
    """Return the kept run's card for a new overlay over its overlay; refuse what that card cannot honour."""
    if bootargs is not None:
        raise SystemExit('--continue-card boots the kept card with its own bootargs.txt; do not pass --bootargs')
    kept_board = (parent / 'board.txt').read_text().strip() if (parent / 'board.txt').is_file() else None
    if kept_board != board:
        raise SystemExit(f'{parent} was made for board {kept_board}, not {board}')
    return Path(continuable(parent, tool)['base']['card'])


def _update(run: Path, **fields: object) -> None:
    record = json.loads((run / RECORD).read_text())
    record.update(fields)
    (run / RECORD).write_text(json.dumps(record, indent=2) + '\n')


def started(run: Path, pid: int) -> None:
    _update(run, state='running', qemu_pid=pid)


def base_changes(run: Path) -> list[str]:
    """Return what differs in the backing files from when the overlay was made; empty if nothing was modified."""
    saved = json.loads((run / RECORD).read_text())['base']
    now = _identity(Path(saved['card']))
    changes = []
    if 'parent' in saved:
        kept = Path(saved['parent']['run']) / OVERLAY
        if not kept.is_file() or _stat(kept) != saved['parent']['overlay']:
            changes.append(f'the parent overlay {kept}')
    if now['descriptor'] != saved['descriptor']:
        changes.append('the card descriptor')
    for path, was in saved['extents'].items():
        if now['extents'].get(path) != was:
            changes.append(path)
    return changes


def finished(run: Path, exited_cleanly: bool) -> str:
    """Record how the run ended and return one line for its report; the overlay stays either way."""
    changes = base_changes(run)
    state = 'exited' if exited_cleanly else 'stopped-abnormally'
    _update(run, state=state, base_modified=changes)
    line = f'card overlay kept: {run / OVERLAY} ({state})'
    if changes:
        line += f'\nWARNING: backing files changed during the run: {", ".join(changes)}'
    return line


def running(run: Path) -> bool:
    """Whether the QEMU that was given this overlay may still be running; unknown pids count as running."""
    record = json.loads((run / RECORD).read_text())
    pid = record.get('qemu_pid')
    if record.get('state') != 'running' or not pid:
        return False
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    return True
