"""tegra.wdt and tegra.timer as built from tegra_qemu: the WDT's expiries against what the kernel's heartbeat and Linux's
tegra_wdt.c program. The real model files are compiled against stubs (stubs/, harness.c) and a virtual clock."""

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tools.emu import cache

HERE = Path(__file__).parent
PATCH = HERE.parent / 'patches' / '0033-tegra-wdt-counts-timer-periods.patch'
MODEL = Path('hw/arm/tegra2/ppsb/timer')
FILES = ('wdt.c', 'wdt.h', 'timer.c', 'timer.h')


def source_tree() -> Path | None:
    tree = Path(os.environ.get('TEGRA_QEMU_SRC') or cache.ROOT / 'tegra-qemu/src')
    return tree if (tree / MODEL / 'wdt.c').exists() else None


def copy_model(tree: Path, out: Path) -> Path:
    (out / MODEL).mkdir(parents=True)
    for name in FILES:
        shutil.copy2(tree / MODEL / name, out / MODEL / name)
    return out


def run_harness(model: Path, work: Path) -> dict[str, dict[str, float]]:
    binary = work / 'harness'
    subprocess.run(
        ['cc', '-std=gnu11', '-O1', '-Wno-pointer-sign', f'-I{HERE / "stubs/inc"}', f'-I{model}', HERE / 'harness.c',
         '-o', binary],
        check=True,
    )
    lines = subprocess.run([binary], check=True, capture_output=True, text=True).stdout.splitlines()
    out: dict[str, dict[str, float]] = {}
    for line in lines:
        name, *fields = line.split()
        out.setdefault(name, {}).update({k: float(v) for k, v in (f.split('=') for f in fields)})
    return out


def misses(result: dict[str, dict[str, float]]) -> list[str]:
    """What differs from the contract the driver was written to: interrupt after PERIOD timer periods, reset after four."""
    found = []

    def expect(name: str, key: str, low: float, high: float) -> None:
        value = result[name][key]
        if not low <= value <= high:
            found.append(f'{name} {key} {value} outside {low}..{high}')

    expect('heartbeat_no_beat', 'irq', 11.75, 12.0)
    expect('heartbeat_no_beat', 'reset', 47.75, 48.0)
    expect('heartbeat_beats_4s', 'reset', -1, -1)
    expect('heartbeat_beats_4s', 'irq', -1, -1)
    expect('heartbeat_phase', 'irq_after_start', 11.75, 12.0)
    expect('heartbeat_phase', 'reset_after_start', 47.75, 48.0)
    expect('heartbeat_start_clears_irq', 'level_before', 1, 1)
    expect('heartbeat_start_clears_irq', 'level_after', 0, 0)
    expect('heartbeat_start_clears_irq', 'reset', -1, -1)
    expect('linux_like_no_beat', 'reset', 19.75, 20.0)
    expect('linux_like_beats_10s', 'reset', -1, -1)
    # T4-A1's own arm and stop (the model's behaviour with no action bit; the console's is unmeasured).
    for name in ('t4a1_stopped', 't4a1_left_armed'):
        for key in ('irq', 'fiq', 'reset'):
            expect(name, key, -1, -1)
    expect('t4a1_stopped', 'enabled', 0, 0)
    expect('t4a1_disable_without_unlock', 'enabled', 1, 1)
    expect('t4a1_disable_with_unlock', 'enabled', 0, 0)
    # Releasing the reset enabled heartbeat word: a stop before the fourth expiry ends the run for good.
    for name in ('heartbeat_released_early', 'heartbeat_released_after_irq', 'heartbeat_released_start_first',
                 'heartbeat_released_after_three_expiries'):
        expect(name, 'reset', -1, -1)
    expect('heartbeat_released_early', 'irq', -1, -1)
    expect('heartbeat_released_after_irq', 'irq_level', 1, 1)  # a bare disable leaves the interrupt asserted
    expect('heartbeat_released_start_first', 'irq_level', 0, 0)
    expect('plain_timer', 'raises', 10, 10)
    expect('plain_timer', 'level', 0, 0)
    return found


@unittest.skipUnless(source_tree(), 'no tegra_qemu source (bazel run //tools/emu:build, or set TEGRA_QEMU_SRC)')
class WdtModelTest(unittest.TestCase):
    def setUp(self):
        self.work = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.work, True)

    def test_expiries_follow_the_timer_periods(self):
        model = copy_model(source_tree(), self.work / 'as-built')
        self.assertEqual(misses(run_harness(model / MODEL, self.work)), [])

    def test_the_contract_is_missed_without_the_patch(self):
        model = copy_model(source_tree(), self.work / 'reverted')
        undone = subprocess.run(
            ['git', 'apply', '-R', '--whitespace=nowarn', PATCH], cwd=model, capture_output=True, check=False
        )
        if undone.returncode:
            self.skipTest('the tree does not carry 0033')
        found = misses(run_harness(model / MODEL, self.work))
        self.assertTrue(any('heartbeat_beats_4s' in m for m in found), found)
        self.assertTrue(any('linux_like_beats_10s' in m for m in found), found)


if __name__ == '__main__':
    unittest.main()
