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


W, H = 400, 300


def blank() -> list[tuple[int, int, int]]:
    return [(0, 0, 0)] * (W * H)


def boot_logo(width=W, height=H) -> list[tuple[int, int, int]]:
    """Anti-aliased greys in the middle and a partly filled bar under them: what the kernel's video console draws."""
    pixels = [(0, 0, 0)] * (width * height)
    cx, cy = width // 2, height // 2
    for y in range(cy - 40, cy + 40):
        for x in range(cx - 30, cx + 30):
            grey = (abs(x - cx) * 7 + abs(y - cy) * 3) % 256
            pixels[y * width + x] = (grey, grey, grey)
    for x in range(cx - 40, cx + 10):
        pixels[(cy + 60) * width + x] = (255, 255, 255)
    return pixels


def console_text(tint=(255, 176, 0), second=None) -> list[tuple[int, int, int]]:
    """Flat glyph strokes in rows over the whole frame: the XNU diagnostic screen."""
    pixels = [(0, 0, 0)] * (W * H)
    for line in range(20):
        for x in range(10, 380, 9):
            for dy in range(7):
                for dx in range(3):
                    colour = second if second and line % 2 else tint
                    pixels[(10 + line * 14 + dy) * W + x + dx] = colour
    return pixels


def rotate(pixels, width, height, turns):
    """The frame turned a quarter turn clockwise `turns` times; returns (pixels, width)."""
    for _ in range(turns % 4):
        pixels = [pixels[(height - 1 - x) * width + y] for y in range(width) for x in range(height)]
        width, height = height, width
    return pixels, width


def vm_done_screen(swap=False, message=None):
    """diagnostics/switch/SwitchVmDone.c: black framebuffer, a full-width band of the diagnostics background, a green line
    and a white line of flat glyph strokes. `swap` is the other channel order of the same constants."""
    band, green, white = (0x20, 0x14, 0x0C), (0x70, 0xFF, 0x70), (255, 255, 255)
    if swap:
        band, green = band[::-1], green[::-1]
    pixels = [(0, 0, 0)] * (W * H)
    for y in range(20, 150):
        for x in range(W):
            pixels[y * W + x] = band
    for row, colour in ((24, green), (64, white)):
        for x in range(16, 380, 9):
            for dy in range(7):
                for dx in range(5):
                    pixels[(row + dy) * W + x + dx] = colour
    if message:  # SwitchVmDone.c's message(): the band again at rows 100 to 150, then red text
        red = (0xFF, 0x70, 0x70)[::-1] if swap else (0xFF, 0x70, 0x70)
        for y in range(100, 150):
            for x in range(W):
                pixels[y * W + x] = band
        for x in range(16, 380, 9):
            for dy in range(7):
                for dx in range(5):
                    pixels[(104 + dy) * W + x + dx] = red
    return pixels


def gui_frame() -> list[tuple[int, int, int]]:
    return [((x * 3) % 256, (y * 5) % 256, (x + y) % 256) for y in range(H) for x in range(W)]


def colour_bars() -> list[tuple[int, int, int]]:
    bars = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 0)]
    return [bars[x * 4 // W] for _ in range(H) for x in range(W)]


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

    def kind(self, pixels, width=W):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'screen.png'
            png(path, pixels, width)
            return gui.judge([], path)['pixels']

    def test_frames(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'screen.png'
            for colour in (2, 6):
                png(path, blank(), W, colour)
                self.assertEqual(gui.judge([], path)['pixels'][0], 'missing')
                png(path, gui_frame(), W, colour)
                self.assertEqual(gui.judge([], path)['pixels'][0], 'direct')
            png(path, [(i % 256, (i * 7) % 256, (i * 13) % 256) for i in range(4000)], 40)
            self.assertEqual(gui.read_png(path)[2][:3], bytes((0, 0, 0)))
        self.assertEqual(gui.judge([], None)['pixels'][0], 'unobservable')

    def test_the_boot_logo_and_its_bar_are_not_the_gui(self):
        status, detail = self.kind(boot_logo())
        self.assertEqual(status, 'missing')
        self.assertIn('screen.png boot-logo', detail)
        self.assertIn('nothing but the kernel drew', detail)

    def test_a_rotated_boot_logo_is_still_the_boot_logo(self):
        self.assertIn('boot-logo', self.kind(boot_logo(300, 400), 300)[1])

    def test_kernel_console_text_is_not_the_gui_in_any_tint(self):
        for tint in ((0, 200, 255), (200, 200, 60), (255, 176, 0)):
            status, detail = self.kind(console_text(tint))
            self.assertEqual(status, 'missing', tint)
            self.assertIn('console-text', detail)
        for tint in ((0x70, 0xFF, 0x70), (255, 255, 255)):  # the diagnostics palette is its own kind
            self.assertIn('kernel-diagnostics', self.kind(console_text(tint))[1])
        status, detail = self.kind(console_text((0, 200, 255), (255, 176, 0)))
        self.assertEqual((status, 'console-text' in detail), ('missing', True))

    def test_the_diagnostics_screen_is_the_kernels_in_every_orientation_and_channel_order(self):
        for swap in (False, True):
            for turns in range(4):
                pixels, width = rotate(vm_done_screen(swap), W, H, turns)
                status, detail = self.kind(pixels, width)
                self.assertEqual(status, 'missing', (swap, turns))
                self.assertIn('kernel-diagnostics', detail)
                reset, reset_width = rotate(vm_done_screen(swap, message=True), W, H, turns)
                self.assertIn('kernel-diagnostics', self.kind(reset, reset_width)[1])

    def test_a_picture_that_borrows_the_diagnostics_colours_is_still_a_picture(self):
        pixels = vm_done_screen()
        pixels[200 * W + 100] = (12, 200, 90)
        self.assertEqual(self.kind(pixels)[0], 'direct')
        bars = [(0x20, 0x14, 0x0C) if x < W // 2 else (200, 30, 30) for _ in range(H) for x in range(W)]
        self.assertEqual(self.kind(bars)[0], 'direct')

    def test_colour_alone_is_not_the_gui_but_a_picture_is(self):
        self.assertIn('console-text', self.kind(console_text((255, 0, 128)))[1])
        self.assertEqual(self.kind(gui_frame())[0], 'direct')
        self.assertIn('gui-candidate', self.kind(gui_frame())[1])
        self.assertEqual(self.kind(colour_bars())[0], 'direct')

    def test_a_small_picture_is_the_boot_logo_only_when_grey_and_in_the_middle(self):
        coloured = boot_logo()
        coloured = [(g, 0, 255 - g) if g else (0, 0, 0) for g, _, _ in coloured]
        self.assertEqual(self.kind(coloured)[0], 'direct')
        corner = [(0, 0, 0)] * (W * H)
        for y in range(10, 90):
            for x in range(10, 70):
                grey = (x * 7 + y * 3) % 256
                corner[y * W + x] = (grey, grey, grey)
        self.assertEqual(self.kind(corner)[0], 'direct')

    def test_sparse_but_anti_aliased_text_is_a_picture(self):
        text = [(g, g, g) if g else (0, 0, 0) for g in (((i * 37) % 255 + 1) if p != (0, 0, 0) else 0 for i, p in enumerate(console_text()))]
        self.assertEqual(self.kind(text)[0], 'direct')

    def test_one_colour_is_blank(self):
        self.assertIn('blank', self.kind(blank())[1])

    def test_a_run_is_judged_by_every_frame_it_saved(self):
        with tempfile.TemporaryDirectory() as tmp:
            run = Path(tmp)
            png(run / 'screen.png', boot_logo(), W)
            png(run / 'shot-springboard.png', console_text(), W)
            self.assertEqual(gui.find_shots(run), [run / 'shot-springboard.png'])
            frame, _ = gui.find_frame(run)
            both = gui.judge([], frame, '', gui.find_shots(run))['pixels']
            self.assertEqual(both[0], 'missing')
            self.assertIn('shot-springboard.png console-text', both[1])
            self.assertIn('screen.png boot-logo', both[1])
            png(run / 'shot-display-active.png', gui_frame(), W)
            self.assertEqual(gui.judge([], frame, '', gui.find_shots(run))['pixels'][0], 'direct')

    STUB_YES = '[     3.100000] SwitchAccelStub: switch-no-gpu found value 1, publishing the stub'
    STUB_RETURNED = (
        '[     3.200000] SwitchAccelStub: registerService returned at 798 ms: state 0x2 (registered 1 matched 0 inactive 0), '
        'busy 1, visible to matching 0'
    )
    STUB_SEEN = (
        '[     3.300000] SwitchAccelStub: matched at 900 ms: state 0x7 (registered 1 matched 1 inactive 0), '
        'busy 0, visible to matching -1'
    )
    STUB_NO = '[     3.100000] SwitchAccelStub: switch-no-gpu absent value 0, not publishing the stub'
    GPU_THREAD = '[    62.000000] SwitchSched 2/2 (the render server\'s GPU threads); raw.submit[58] 47/47 a b c: 5 runs 1/2/3 us'

    def stub(self, *lines):
        found = gui.judge([*lines, *log()], None)
        return found['accel-registered'], found['accel-matched']

    def test_registering_the_stub_and_being_matched_are_separate_points(self):
        self.assertEqual(self.stub()[0][0], 'unobservable')
        self.assertEqual(self.stub(self.STUB_NO)[1][0], 'missing')
        self.assertEqual((self.stub(self.STUB_YES)[0][0], self.stub(self.STUB_YES)[1][0]), ('missing', 'missing'))
        # What the Mac run showed: registered at once, 0 visible, the matching job not yet done.
        registered, matched = self.stub(self.STUB_YES, self.STUB_RETURNED)
        self.assertEqual((registered[0], matched[0]), ('direct', 'missing'))
        self.assertIn('last look: registerService returned at 798 ms, registered 1 matched 0, 0 visible', matched[1])
        unregistered = self.STUB_RETURNED.replace('registered 1', 'registered 0')
        self.assertEqual([x[0] for x in self.stub(self.STUB_YES, unregistered)], ['missing', 'missing'])
        registered, matched = self.stub(self.STUB_YES, self.STUB_RETURNED, self.STUB_SEEN)
        self.assertEqual((registered[0], matched[0]), ('direct', 'direct'))
        self.assertEqual(matched[1], 'matched by "matched" at 900 ms')

    def gpu(self, *lines):
        return gui.read(lines).gpu_threads

    def test_only_part_two_of_the_statistics_lists_gpu_threads(self):
        one = ('[    61.000000] SwitchSched 1/2 (10000 ms): no System Boot Complete yet; SpringBoard.main[26] 47/47 a b c: 9 runs 1/2/3 us; '
               'backboardd.main[58] 47/47 a b c: 8 runs 1/2/3 us; display.primary[58] 47/47 a b c: 7 runs 1/2/3 us; '
               'render-server[58] 47/47 a b c: 5 runs 1/2/3 us')
        two = '[    61.100000] SwitchSched 2/2 (the render server\'s GPU threads)'
        gpu = '; raw.submit[58] 47/47 a b c: 5 runs 1/2/3 us'
        self.assertEqual(self.gpu(one, two), {})
        self.assertEqual(self.gpu(one + ' ' + two), {})  # joined by the capture, empty part 2
        self.assertEqual(self.gpu(one + ' ' + two + gpu), {'raw.submit': 5})  # joined, a real GPU thread
        self.assertEqual(self.gpu(one, two + gpu), {'raw.submit': 5})
        self.assertEqual(self.gpu(two + '; raw.submit[58] 47/47 a b c: 0 runs 1/2/3 us'), {'raw.submit': 0})
        self.assertEqual(self.gpu(two + gpu, two + gpu.replace(': 5 runs', ': 3 runs')), {'raw.submit': 5})
        seen = gui.read([one + ' ' + two + gpu])
        self.assertEqual(seen.runs['SpringBoard.main'], 9)
        self.assertEqual(seen.pids['SpringBoard'], {26})

    def test_gpu_threads_that_only_exist_do_not_stop_cpu_rendering_from_being_implied(self):
        with tempfile.TemporaryDirectory() as tmp:
            frame = Path(tmp) / 'screen.png'
            png(frame, gui_frame(), W)
            idle = self.GPU_THREAD.replace(': 5 runs', ': 0 runs')
            lines = [self.STUB_YES, self.STUB_RETURNED, self.STUB_SEEN, idle]
            self.assertEqual(gui.judge(lines, frame)['cpu-render'][0], 'implied')
            lines[-1] = self.GPU_THREAD
            self.assertEqual(gui.judge(lines, frame)['cpu-render'][0], 'missing')

    def test_cpu_rendering_is_implied_only_by_the_stub_a_drawn_frame_and_silent_gpu_threads(self):
        with tempfile.TemporaryDirectory() as tmp:
            run = Path(tmp)
            lines = [self.STUB_YES, self.STUB_SEEN, *[x for x in log() if '2/2' not in x]]
            png(run / 'screen.png', gui_frame(), W)
            frame = run / 'screen.png'
            self.assertEqual(gui.judge(lines, frame)['cpu-render'][0], 'implied')
            self.assertEqual(gui.judge([*lines, self.GPU_THREAD], frame)['cpu-render'][0], 'missing')
            png(run / 'screen.png', boot_logo(), W)
            self.assertEqual(gui.judge(lines, frame)['cpu-render'][0], 'missing')
            png(run / 'screen.png', gui_frame(), W)
            self.assertEqual(gui.judge(log(), frame)['cpu-render'][0], 'unobservable')
            self.assertEqual(gui.judge(lines, None)['cpu-render'][0], 'unobservable')
            self.assertNotEqual(gui.judge(lines, frame)['cpu-render'][0], 'direct')
            self.assertEqual(gui.judge([self.STUB_NO, *lines[2:]], frame)['cpu-render'][0], 'missing')

    def test_what_springboard_waits_on_is_the_last_stall_line(self):
        idle = '[    41.000000] SwitchStall: SpringBoard[26] main thread 0x10e idle in its run loop for 10.2 s (not a stall)'
        blocked = '[    13.000000] SwitchStall: SpringBoard[26] main thread 0x10d blocked 2.1 s (since 11.0 s of uptime, pri 47): x'
        other = '[    14.000000] SwitchStall: backboardd[58] main thread 0x160 blocked 2.0 s: y'
        self.assertEqual(gui.judge(log(), None)['springboard-wait'][0], 'missing')
        self.assertEqual(gui.judge([], None)['springboard-wait'][0], 'unobservable')
        found = gui.judge([*log(), blocked, other, idle], None)['springboard-wait']
        self.assertEqual(found[0], 'direct')
        self.assertIn('2 lines, last at 41 s: idle in its run loop for 10.2 s', found[1])

    def test_switchproc_lines_are_not_stall_lines(self):
        blocked = '[    13.000000] SwitchStall: SpringBoard[26] main thread 0x10d blocked 2.1 s (since 11.0 s of uptime, pri 47): x'
        proc = [
            '[    13.000200] SwitchProc: backboardd[58] thread 0x1e8 - blocked 88.0 s, cpu 7 ms, pri 31: ulock; chain ends: x; [cut]',
            '[    13.000300] SwitchProc: backboardd[58] thread 0x1e8 user pc dsc 0x1 lr main+0x2, frames dsc 0x3',
            '[    13.000400] SwitchProc: backboardd[58] thread 0x1e8 more user frames: frames after the first 8: dsc 0x4',
            "[    13.000500] SwitchProc: backboardd[58] 2 frame lines not written (the process's share of the round is spent)",
            '[    13.000600] SwitchProc: lsd[103] thread 0x338 - blocked 3.0 s, cpu 0 ms, pri 47: then waits for SpringBoard[26] thread 0x10d (x);',
        ]
        found = gui.judge([*log(), blocked, *proc], None)['springboard-wait']
        self.assertIn('1 lines, last at 13 s: blocked 2.1 s', found[1])

    def test_the_frames_line_after_a_stall_line_is_not_a_stall_line(self):
        blocked = '[    13.000000] SwitchStall: SpringBoard[26] main thread 0x10d blocked 2.1 s (since 11.0 s of uptime, pri 47): x'
        more = '[    13.000100] SwitchStall: SpringBoard[26] thread 0x10d more user frames: frames after the first 8: dsc 0x1 dsc 0x2'
        old_wait = (
            '[    14.000000] SwitchStall: SpringBoard[26] main thread 0x10d blocked 3.1 s (since 11.0 s of uptime, pri 47): '
            'mach_msg receive (special reply port) on port 0x1, event 0x2; request not received, sync link 4 (0 none, 1 '
            'port, 2 to 3 workloop, 4 reply sent): its receive right is in transit or not held by a task;'
        )
        new_wait = (
            '[    15.000000] SwitchStall: SpringBoard[26] main thread 0x10d blocked 4.1 s (since 11.0 s of uptime, pri 47): '
            'mach_msg receive (special reply port) on port 0x1, event 0x2; no receiver pid recorded for the request, '
            'sync link 4 NO_LINKAGE; reply port: a message was sent to it no, its link was lost no;'
        )
        found = gui.judge([*log(), blocked, more], None)['springboard-wait']
        self.assertIn('1 lines, last at 13 s: blocked 2.1 s', found[1])
        for wait in (old_wait, new_wait):
            found = gui.judge([*log(), blocked, more, wait, more], None)['springboard-wait']
            self.assertEqual(found[0], 'direct')
            self.assertIn('2 lines', found[1])
            self.assertIn('blocked', found[1])

    def test_no_frame_is_not_a_blank_frame(self):
        status, detail = gui.judge([], None, 'png: GenericError: Enable PNG support with libpng for screendump')['pixels']
        self.assertEqual(status, 'unobservable')
        self.assertIn('Enable PNG support', detail)
        self.assertIn('nothing was judged', detail)

    def test_a_ppm_frame_is_judged_like_a_png(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'screen.ppm'
            path.write_bytes(b'P6\n%d %d\n255\n' % (W, H) + bytes(W * H * 3))
            self.assertEqual(gui.judge([], path)['pixels'][0], 'missing')
            path.write_bytes(b'P6\n%d %d\n255\n' % (W, H) + b''.join(bytes(p) for p in gui_frame()))
            self.assertEqual(gui.judge([], path)['pixels'][0], 'direct')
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
