"""gui.py: the GUI points from log lines and a frame, each alone."""

import struct
import tempfile
import unittest
import zlib
from pathlib import Path

from tools.emu import gui

SCHED = (
    '[    61.000000] SwitchSched 1/2 (10000 ms; runnable-to-running us, p50/p99 as power-of-two bounds, max): '
    '{boot}; SpringBoard.main[{sb}] 47/47 timeshare UI bucket: {runs} runs 1/2/3 us; '
    'backboardd.main[{bb}] 47/47 timeshare UI bucket: 9 runs 1/2/3 us; render-server[{bb}] 47/47 a b c: 5 runs 1/2/3 us; '
    'kernel: idle 0 1 ms'
)
RENDER = '[    62.000000] SwitchSched 2/2 (the render server\'s GPU threads); raw.submit[{bb}] 47/47 a b c: 5 runs 1/2/3 us'
DISPLAY = '[    63.000000] SwitchDisplay: 10000 ms: 600 DC A interrupts, {swaps} swaps {rate}.{tenth}/s, interval 1/2'
PENDING = 'no System Boot Complete yet'


def png(path: Path, pixels: list[tuple[int, int, int]], width: int, colour=2) -> None:
    rows = []
    for y in range(len(pixels) // width):
        row = b''.join(bytes(p) + (b'\xff' if colour == 6 else b'') for p in pixels[y * width : (y + 1) * width])
        rows.append(b'\0' + row)

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))

    header = struct.pack('>IIBBBBB', width, len(pixels) // width, 8, colour, 0, 0, 0)
    path.write_bytes(
        b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) + chunk(b'IDAT', zlib.compress(b''.join(rows))) + chunk(b'IEND', b'')
    )


def log(boot=PENDING, sb=26, runs=4, bb=58, swaps=600, rate=59, tenth=9):
    return [
        SCHED.format(boot=boot, sb=sb, runs=runs, bb=bb),
        RENDER.format(bb=bb),
        DISPLAY.format(swaps=swaps, rate=rate, tenth=tenth),
    ]


class GuiPointsTest(unittest.TestCase):
    def status(self, lines, name, frame=None):
        return gui.judge(lines, frame)[name][0]

    def test_every_point_reads_the_lines_that_name_it(self):
        found = gui.judge(log(), None)
        self.assertEqual(found['backboardd'], ('direct', 'pids [58], first at 61 s'))
        self.assertEqual(found['render-server'][0], 'direct')
        self.assertEqual(found['display-active'], ('direct', '600 swaps, best 59.9/s, first at 63 s'))
        self.assertEqual(found['springboard'], ('direct', 'pids [26], first at 61 s'))
        self.assertEqual(found['springboard-ran'][0], 'direct')
        self.assertEqual(found['no-restart'][0], 'direct')

    def test_boot_complete_is_its_own_point(self):
        self.assertEqual(self.status(log(), 'boot-complete'), 'missing')
        done = log(boot='System Boot Complete at 41.5 s')
        self.assertEqual(gui.judge(done, None)['boot-complete'], ('direct', 'at 41.5 s of uptime, first at 61 s'))

    def test_a_main_thread_with_no_runs_is_missing_not_unobservable(self):
        self.assertEqual(self.status(log(runs=0), 'springboard-ran'), 'missing')
        self.assertEqual(self.status(log(), 'springboard-ran'), 'direct')

    def test_no_statistics_lines_leave_the_points_unobservable(self):
        for name in ('backboardd', 'render-server', 'springboard-ran', 'boot-complete'):
            self.assertEqual(self.status(['[ 1.000000] launchd'], name), 'unobservable', name)
        self.assertEqual(self.status([], 'display-active'), 'unobservable')

    def test_swap_free_display_lines_are_missing(self):
        self.assertEqual(self.status(log(swaps=0, rate=0, tenth=0), 'display-active'), 'missing')

    def test_a_name_under_three_pids_is_a_restart_loop(self):
        lines = [SCHED.format(boot=PENDING, sb=26, runs=1, bb=pid).replace('61.0', f'{pid}.0') for pid in (323, 343, 363)]
        result = gui.judge(lines, None)
        self.assertIn('pids [323, 343, 363]', result['backboardd'][1])
        self.assertEqual(result['no-restart'][0], 'missing')

    def test_the_process_label_rules(self):
        self.assertEqual(gui.process_of('display.primary'), 'backboardd')
        self.assertEqual(gui.process_of('SpringBoard.main'), 'SpringBoard')
        self.assertEqual(gui.process_of('MobileSafari.main'), 'MobileSafari')

    def test_frames(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'screen.png'
            for colour in (2, 6):
                png(path, [(0, 0, 0)] * 4000, 40, colour)
                self.assertEqual(gui.judge([], path)['pixels'][0], 'missing')
                png(path, [(0, 0, 0)] * 3990 + [(255, 255, 255)] * 10, 40, colour)
                self.assertEqual(gui.judge([], path)['pixels'], ('direct', '2 colours, 0.25% off the commonest'))
            png(path, [(i % 256, (i * 7) % 256, (i * 13) % 256) for i in range(4000)], 40)
            self.assertEqual(gui.read_png(path)[2][:3], bytes((0, 0, 0)))
        self.assertEqual(gui.judge([], None)['pixels'][0], 'unobservable')

    def test_no_frame_is_not_a_blank_frame(self):
        status, detail = gui.judge([], None, 'png: GenericError: Enable PNG support with libpng for screendump')['pixels']
        self.assertEqual(status, 'unobservable')
        self.assertIn('Enable PNG support', detail)
        self.assertIn('nothing was judged', detail)

    def test_a_ppm_frame_is_judged_like_a_png(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'screen.ppm'
            blank = b'P6\n40 100\n255\n' + bytes(40 * 100 * 3)
            path.write_bytes(blank)
            self.assertEqual(gui.judge([], path)['pixels'][0], 'missing')
            path.write_bytes(blank[:-30] + b'\xff' * 30)
            self.assertEqual(gui.judge([], path)['pixels'], ('direct', '2 colours, 0.25% off the commonest'))
            self.assertEqual(gui.find_frame(Path(tmp)), (path, ''))

    def test_find_frame_names_the_capture_failure(self):
        with tempfile.TemporaryDirectory() as tmp:
            run = Path(tmp)
            self.assertEqual(gui.find_frame(run), (None, 'the run saved no frame'))
            (run / 'screen.txt').write_text('no screen: png: x; ppm: y\n')
            self.assertEqual(gui.find_frame(run), (None, 'no screen: png: x; ppm: y'))

    def test_png_filters(self):
        width, height = 5, 6
        rgb = bytes((x * 37 + y * 11 + c * 5) % 256 for y in range(height) for x in range(width) for c in range(3))
        stride = width * 3
        for kind in range(5):
            rows = []
            for y in range(height):
                row = rgb[y * stride : (y + 1) * stride]
                prior = rgb[(y - 1) * stride : y * stride] if y else bytes(stride)
                coded = bytearray()
                for i, value in enumerate(row):
                    left = row[i - 3] if i >= 3 else 0
                    up, corner = prior[i], (prior[i - 3] if i >= 3 else 0)
                    near = [abs(left + up - corner - v) for v in (left, up, corner)]
                    paeth = (left, up, corner)[near.index(min(near))]
                    predicted = (0, left, up, (left + up) // 2, paeth)[kind]
                    coded.append((value - predicted) & 255)
                rows.append(bytes([kind]) + bytes(coded))
            with tempfile.TemporaryDirectory() as tmp:
                path = Path(tmp) / 'f.png'
                header = struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)

                def chunk(k, d):
                    return struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d))

                path.write_bytes(
                    b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) + chunk(b'IDAT', zlib.compress(b''.join(rows))) + chunk(b'IEND', b'')
                )
                self.assertEqual(gui.read_png(path), (width, height, rgb), f'filter {kind}')


if __name__ == '__main__':
    unittest.main()
