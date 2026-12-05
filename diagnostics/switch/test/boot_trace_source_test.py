"""The post VM boot marks (SwitchBootMark.h, SwitchBootTrace.c): their order against the source, that they are debug only
and attached only by a run that goes on past VM done, and that cooling start and the first TMP451 read are two points."""

import re
import unittest
from pathlib import Path

ROOT = Path('.')


def read(path):
    return (ROOT / path).read_text()


MARK_H = read('diagnostics/switch/SwitchBootMark.h')
TRACE = read('diagnostics/switch/SwitchBootTrace.c')
VM_DONE = read('diagnostics/switch/SwitchVmDone.c')
HUD = read('diagnostics/switch/SwitchDiagHud.c')
ROOT_BOOT = read('diagnostics/switch/SwitchRootBoot.c')
DIAG_BUILD = read('diagnostics/switch/BUILD.bazel')
POWER_BUILD = read('drivers/SwitchPower/BUILD.bazel')
FAN = read('drivers/SwitchPower/SwitchEristaFan.cpp')
ARM_INIT = read('kernel/xnu-10063.141.1/osfmk/arm/arm_init.c')
STARTUP = read('kernel/xnu-10063.141.1/osfmk/kern/startup.c')
BSD_INIT_X = read('kernel/xnu-10063.141.1/bsd/kern/bsd_init.c')
KERN_EXEC = read('kernel/xnu-10063.141.1/bsd/kern/kern_exec.c')
BOOT = read('kernel/switch/boot/bsd_init.c')
DIAG = read('diagnostics/switch/SwitchDiag.c')
DISPLAY = read('drivers/NativeMobileDisplay/NativeLegacyDisplay.cpp')
STATUS_H = read('kernel/switch/diag/status.h')

POINTS = re.findall(r'X\((\w+), "([^"]*)"\)', MARK_H)
NAMES = [name for name, _ in POINTS]
FONT = set('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-.=/()_? ')


def call(name):
    return re.compile(r'switch_boot_(?:mark|fail)\(SWITCH_BOOT_%s\)' % name)


def first(text, name):
    found = call(name).search(text)
    assert found, name
    return found.start()


def ordered(test, text, *names):
    positions = [first(text, name) for name in names]
    test.assertEqual(positions, sorted(positions), names)


def body(text, signature):
    start = text.index(signature)
    return text[start : text.index('\n}\n', start)]


class PointsTest(unittest.TestCase):
    def test_the_points_fit_one_row_of_cells_under_the_early_trace(self):
        self.assertEqual(len(NAMES), len(set(NAMES)))
        self.assertLessEqual(16 + 40 * (len(NAMES) - 1) + 16, 1264)
        cell_y = int(re.search(r'#define CELL_Y\s+(\d+)u', TRACE).group(1))
        self.assertGreater(cell_y, 280 + 16, 'the early stages draw at y 280 (SwitchDiag.c early_trace_mark)')
        rows = [int(v) for v in re.findall(r'#define (?:LABEL|MARK|STEP)_Y\s+(\d+)u', TRACE)]
        self.assertTrue(all(row >= 150 for row in rows), 'the VM-done text and the HUD stage line stay clear')
        self.assertEqual(len(rows), 3)

    def test_every_point_has_one_plain_text_and_is_reached_by_a_call(self):
        texts = [text for _, text in POINTS]
        self.assertEqual(len(texts), len(set(texts)))
        for text in texts:
            self.assertLessEqual(len(text), 60)
            self.assertFalse(set(text) - FONT, text)
        sources = [ARM_INIT, STARTUP, BSD_INIT_X, KERN_EXEC, BOOT, ROOT_BOOT, FAN]
        for name in NAMES[1:]:
            self.assertTrue(any(call(name).search(source) for source in sources), name)
        self.assertEqual(NAMES[0], 'VM_DONE')
        self.assertEqual(len(re.findall('SWITCH_BOOT_VM_DONE', TRACE)), 1)
        self.assertNotIn('SWITCH_BOOT_VM_DONE', ARM_INIT + STARTUP + BOOT + ROOT_BOOT + FAN)

    def test_cooling_start_and_the_first_temperature_read_are_different_points(self):
        self.assertEqual(len(re.findall('switch_boot_mark\\(SWITCH_BOOT_FAN_COOLING\\)', FAN)), 1)
        self.assertEqual(len(re.findall('switch_boot_mark\\(SWITCH_BOOT_TMP451_OK\\)', FAN)), 1)
        texts = dict(POINTS)
        self.assertIn('COOLING', texts['FAN_COOLING'])
        self.assertIn('TMP451', texts['TMP451_OK'])
        self.assertIn('START', texts['FAN_START'])

    def test_the_enum_follows_the_order_the_source_runs_them_in(self):
        index = {name: i for i, name in enumerate(NAMES)}
        order = ['VM_DONE', 'SERIAL_INIT', 'KPRINTF', 'CONSOLE', 'PLATFORM_ENTER', 'PLATFORM_DONE', 'MACHINE_STARTUP', 'BOOTSTRAP',
                 'BOOTSTRAP_THREAD', 'IOKIT_ENTER', 'IOKIT_DONE', 'BSD_INIT', 'APFS_LOADED', 'BSD_READY', 'ROOT_PREPARE',
                 'SD_START', 'SD_DONE', 'BOARD_THREAD', 'FAN_START', 'FAN_COOLING', 'TMP451_OK', 'MOUNT_BEGIN', 'ROOT_MOUNTED',
                 'LAUNCHD_EXEC']
        self.assertEqual(NAMES, order)
        self.assertEqual([index[n] for n in order], list(range(len(order))))


class CallSitesTest(unittest.TestCase):
    def test_arm_init_marks_surround_the_calls_they_name(self):
        text = ARM_INIT[ARM_INIT.index('switch_diag_vm_done();') :]
        ordered(self, text, 'SERIAL_INIT', 'KPRINTF', 'CONSOLE', 'PLATFORM_ENTER', 'PLATFORM_DONE', 'MACHINE_STARTUP')
        self.assertLess(text.index('serial_init();'), first(text, 'SERIAL_INIT'))
        self.assertLess(first(text, 'SERIAL_INIT'), text.index('kernel_startup_initialize_upto(STARTUP_SUB_KPRINTF)'))
        self.assertLess(text.index('kernel_startup_initialize_upto(STARTUP_SUB_KPRINTF)'), first(text, 'KPRINTF'))
        self.assertLess(text.index('PE_init_printf(FALSE);'), first(text, 'CONSOLE'))
        self.assertLess(first(text, 'PLATFORM_ENTER'), text.index('PE_init_platform(TRUE'))
        self.assertLess(text.index('PE_init_platform(TRUE'), first(text, 'PLATFORM_DONE'))
        self.assertLess(first(text, 'MACHINE_STARTUP'), text.index('machine_startup(args);'))
        for name in ('SERIAL_INIT', 'KPRINTF', 'CONSOLE', 'PLATFORM_ENTER', 'PLATFORM_DONE', 'MACHINE_STARTUP'):
            self.assertEqual(len(call(name).findall(ARM_INIT)), 1, name)

    def test_startup_marks_the_two_bootstrap_functions_and_the_iokit_call(self):
        boot = STARTUP[STARTUP.index('\nkernel_bootstrap(void)') :]
        self.assertLess(first(boot, 'BOOTSTRAP'), boot.index('scale_setup();'))
        thread = STARTUP[STARTUP.index('\nkernel_bootstrap_thread(void)') :]
        self.assertLess(first(thread, 'BOOTSTRAP_THREAD'), thread.index('PE_init_iokit();'))
        ordered(self, thread, 'IOKIT_ENTER', 'IOKIT_DONE')
        self.assertLess(first(thread, 'IOKIT_ENTER'), thread.index('PE_init_iokit();'))
        self.assertLess(thread.index('PE_init_iokit();'), first(thread, 'IOKIT_DONE'))
        self.assertLess(first(thread, 'IOKIT_DONE'), thread.index('bsd_init();'))
        for name in ('BOOTSTRAP', 'BOOTSTRAP_THREAD', 'IOKIT_ENTER', 'IOKIT_DONE'):
            self.assertEqual(len(call(name).findall(STARTUP)), 1, name)

    def test_the_bsd_steps(self):
        self.assertLess(BSD_INIT_X.index('switch_diag_stage("bsd_init entered");'), first(BSD_INIT_X, 'BSD_INIT'))
        loaded = body(BOOT, 'void switch_boot_vfs_ready(void)')
        self.assertLess(loaded.index('switch_boot_load_apfs();'), first(loaded, 'APFS_LOADED'))
        self.assertLess(first(loaded, 'APFS_LOADED'), loaded.index('switch_boot_load_mobile_graphics();'))
        ready = body(BOOT, 'kern_return_t switch_boot_iokit_bsd_ready')
        self.assertIn('switch_boot_fail(SWITCH_BOOT_BSD_READY)', ready)
        self.assertLess(first(ready, 'BSD_READY'), ready.index('native_legacy_display_late_probe();'))
        begin = body(BOOT, 'void switch_boot_mountroot_begin')
        self.assertLess(first(begin, 'MOUNT_BEGIN'), begin.index('switch_root_event(6, 0, 0);'))
        done = body(BOOT, 'void switch_boot_mountroot_done')
        self.assertIn('switch_boot_mark(SWITCH_BOOT_ROOT_MOUNTED)', done)
        self.assertLess(done.index('switch_boot_fail(SWITCH_BOOT_ROOT_MOUNTED)'), done.index('panic('))
        self.assertLess(done.index('switch_boot_mark(SWITCH_BOOT_ROOT_MOUNTED)'), done.index('switch_boot_fail'))

    def test_launchd_is_marked_when_the_exec_is_attempted_and_failed_on_an_error(self):
        entry = KERN_EXEC.index('switch_diag_stage("launchd exec attempt - EL0 not established");')
        self.assertLess(entry, KERN_EXEC.index('switch_boot_mark(SWITCH_BOOT_LAUNCHD_EXEC);'))
        result = KERN_EXEC.index('switch_root_event(13,error,0);')
        self.assertLess(result, KERN_EXEC.index('if (error) switch_boot_fail(SWITCH_BOOT_LAUNCHD_EXEC);'))

    def test_the_root_boot_marks_the_sd_driver_and_the_board_thread(self):
        prepare = body(ROOT_BOOT, 'void switch_root_boot_prepare(void)')
        ordered(self, prepare, 'ROOT_PREPARE', 'SD_START', 'SD_DONE')
        self.assertLess(prepare.index('switch_erista_fan_arm_start_cap();'), first(prepare, 'SD_START'))
        self.assertLess(first(prepare, 'SD_START'), prepare.index('switch_block_publish();'))
        self.assertLess(prepare.index('switch_block_publish();'), first(prepare, 'SD_DONE'))
        self.assertLess(prepare.index('switch_boot_fail(SWITCH_BOOT_SD_DONE);'), prepare.index('panic('))
        self.assertIn('switch_boot_mark(SWITCH_BOOT_BOARD_THREAD);', body(ROOT_BOOT, 'static void switch_board_thread'))
        driver = body(ROOT_BOOT, 'static void switch_board_driver')
        self.assertLess(driver.index('switch_boot_note(name);'), driver.index('start()'))
        self.assertLess(driver.index('return;'), driver.index('switch_boot_note(name);'), 'only drivers that run are named')

    def test_every_stage_line_is_also_a_step_note(self):
        stage = body(HUD, 'void switch_diag_stage(const char *message)')
        self.assertTrue(stage.split('{', 1)[1].lstrip().startswith('switch_boot_note(message);'))


class FanDriverTest(unittest.TestCase):
    def test_the_fan_marks_are_where_the_events_happen(self):
        start = body(FAN, 'bool SwitchEristaFan::start(IOService *provider)')
        self.assertLess(start.index('switch_mmio_map'), first(start, 'FAN_START'))
        self.assertLess(first(start, 'FAN_START'), start.index('bringUpRail()'))
        self.assertIn('switch_boot_fail(SWITCH_BOOT_FAN_COOLING)', start)
        set_duty = start.index('setDuty(SWITCH_ERISTA_FAN_SAFE_DUTY);')
        self.assertLess(set_duty, start.index('switch_boot_mark(SWITCH_BOOT_FAN_COOLING)'))
        self.assertIn('if (duty == SWITCH_ERISTA_FAN_SAFE_DUTY)', start[set_duty:])
        self.assertLess(start.index('switch_boot_mark(SWITCH_BOOT_FAN_COOLING)'), start.index('gFanRunning'))
        tick = body(FAN, 'void SwitchEristaFan::tick()')
        feed = tick.index('switch_fan_control_feed(')
        self.assertLess(feed, tick.index('switch_boot_mark(SWITCH_BOOT_TMP451_OK)'))
        self.assertIn('!sawReading', tick[feed : tick.index('switch_boot_mark')])
        self.assertIn('sawReading = true;', tick)

    def test_the_driver_reaches_the_header_in_every_config_and_adds_no_symbol(self):
        self.assertIn('#include "../../diagnostics/switch/SwitchBootMark.h"', FAN)
        start = POWER_BUILD.index('name = "SwitchEristaFan"')
        self.assertIn('"diagnostics/switch",', POWER_BUILD[start : POWER_BUILD.index('\n)\n', start)])
        self.assertNotIn('switch_boot_trace', FAN)


class GateTest(unittest.TestCase):
    def test_the_trace_is_debug_only(self):
        self.assertEqual(TRACE.count('#if DEVELOPMENT || DEBUG'), 1)
        self.assertTrue(TRACE.rstrip().endswith('#endif'))
        self.assertLess(TRACE.index('#if DEVELOPMENT || DEBUG'), TRACE.index('static const char *const point_text'))
        release = DIAG_BUILD[DIAG_BUILD.index('name = "SwitchDiag",') : DIAG_BUILD.index('name = "SwitchDiagDebug"')]
        self.assertNotIn('SwitchBootTrace.c', release)
        self.assertIn('"SwitchBootTrace.c"', DIAG_BUILD[DIAG_BUILD.index('name = "SwitchDiagDebug"') :])
        branches = MARK_H[MARK_H.index('#if DEVELOPMENT || DEBUG') :]
        self.assertRegex(branches, r'#else\n#define switch_boot_mark\(point\)\s+\(\(void\)sizeof\(point\)\)')
        self.assertRegex(branches, r'#define switch_boot_fail\(point\)\s+\(\(void\)sizeof\(point\)\)')
        self.assertRegex(branches, r'#define switch_boot_note\(text\)\s+\(\(void\)sizeof\(text\)\)')

    def test_nothing_draws_before_a_run_that_continues_attached_the_framebuffer(self):
        attach = body(TRACE, 'void switch_boot_trace_attach')
        self.assertIn('pixels = framebuffer;', attach)
        draw = body(TRACE, 'static void draw(void (*body)(void))')
        self.assertTrue(draw.split('{', 1)[1].lstrip().startswith('if (!pixels || switch_diag_record.panicked)'))
        self.assertTrue(body(TRACE, 'void switch_boot_note').split('{', 1)[1].lstrip().startswith('if (!pixels)'))

    def test_only_a_run_without_the_vm_done_stop_attaches(self):
        self.assertEqual(VM_DONE.count('switch_boot_trace_attach('), 1)
        absent = VM_DONE.index('if (arg == SWITCH_VM_RESET_ABSENT) {')
        self.assertLess(absent, VM_DONE.index('switch_boot_trace_attach('))
        self.assertLess(VM_DONE.index('switch_boot_trace_attach('), VM_DONE.index('return;', absent))
        self.assertLess(VM_DONE.index('"ARM_VM_INIT RETURNED AFTER STAGE 21"'), absent)
        self.assertLess(VM_DONE.index('switch_boot_trace_attach('), VM_DONE.index('SWITCH_VM_RESET_INVALID'))

    def test_the_drawing_touches_nothing_but_the_mapped_framebuffer(self):
        for forbidden in ('printf', 'IOLog', 'kalloc', 'malloc', 'ml_io_map', 'panic(', 'thread_', 'lck_', 'smc'):
            self.assertNotIn(forbidden, TRACE, forbidden)
        self.assertIn('msr daifset, #3', TRACE)
        self.assertIn('dsb sy', TRACE)

    def test_the_iOS_27_tree_has_none_of_it(self):
        for path in ('osfmk/arm/arm_init.c', 'osfmk/kern/startup.c', 'bsd/kern/bsd_init.c', 'bsd/kern/kern_exec.c'):
            text = read('kernel/xnu-12377.121.6/' + path)
            self.assertNotIn('switch_boot_mark', text, path)
            self.assertNotIn('switch_boot_fail', text, path)
        self.assertNotIn('switch_diag_vm_done', read('kernel/xnu-12377.121.6/osfmk/arm/arm_init.c'))



class StatusStripTest(unittest.TestCase):
    def define(self, name):
        return int(re.search(r'#define %s\s+(\d+)u' % name, TRACE).group(1))

    def test_the_strip_is_whole_gobs_inside_the_surface_and_holds_every_line(self):
        first, columns, y = self.define('PANEL_FIRST'), self.define('PANEL_COLUMNS'), self.define('PANEL_Y')
        lines = int(re.search(r'#define SWITCH_STATUS_LINES\s+(\d+)u', STATUS_H).group(1))
        self.assertEqual((first % 16, columns % 16), (0, 0), 'a GOB is 16 pixels wide')
        self.assertLessEqual(first + columns, self.define('PANEL_WIDTH'))
        self.assertLessEqual(first, y)
        pitch = self.define('PANEL_PITCH')
        self.assertGreaterEqual(pitch, 15, 'a glyph is 14 rows tall')
        self.assertLessEqual(y + pitch * lines, first + columns)
        self.assertLessEqual(y + pitch * (lines - 1) + 14, 704, 'switch_diag_text stops at 704')
        self.assertGreater(y, 368 + 20, 'under the marks and the step line')
        self.assertEqual(lines, 7)

    def test_the_line_width_is_what_the_text_routine_draws(self):
        columns = int(re.search(r'#define SWITCH_STATUS_COLUMNS\s+(\d+)u', STATUS_H).group(1))
        self.assertLessEqual(columns, self.define('LINE_CHARACTERS'))
        self.assertLessEqual(16 + 12 * columns, 1264)

    def test_drawing_the_strip_never_masks_interrupts_and_yields_to_the_marks(self):
        text = body(TRACE, 'void switch_boot_panel_set(')
        self.assertNotIn('daif', text)
        self.assertIn('switch_diag_record.panicked', text)
        self.assertIn('__atomic_exchange_n(&drawing, 1u', text)
        self.assertLess(text.index('draw_line('), text.index('band[row'))
        self.assertLess(text.index('band[row'), text.index('panel_ready'))
        self.assertLess(text.index('panel_ready'), text.rindex('&drawing, 0u'))

    def test_the_band_is_offered_only_while_enabled_and_ready_and_counts_its_frames(self):
        text = body(TRACE, 'const uint32_t *switch_boot_panel_band(')
        self.assertIn('panel_enabled', text)
        self.assertIn('panel_ready', text)
        self.assertLess(text.index('return 0;'), text.index('band_frames'))

    def test_the_display_driver_copies_the_band_after_its_frame_in_debug_kernels_only(self):
        swizzle = body(DISPLAY, 'static Swizzled swizzle(')
        guard = swizzle.index('#if (defined(DEVELOPMENT) && DEVELOPMENT) || (defined(DEBUG) && DEBUG)')
        self.assertLess(swizzle.index('native_legacy_block_copy('), guard)
        self.assertLess(swizzle.index('memcpy(out, source, kNativeBlockBytes);'), guard)
        self.assertLess(guard, swizzle.index('switch_boot_panel_band('))
        self.assertLess(swizzle.index('switch_boot_panel_band('), swizzle.index('native_legacy_block_copy_columns('))
        self.assertLess(swizzle.index('native_legacy_block_copy_columns('), swizzle.index('#endif'))
        self.assertIn('how != kSwizzleFailed', swizzle[guard:])
        include = DISPLAY.index('#include "../../diagnostics/switch/SwitchBootMark.h"')
        self.assertIn('#if (defined(DEVELOPMENT) && DEVELOPMENT)', DISPLAY[include - 250 : include])
        self.assertIn('switch_boot_panel_refused();', swizzle)
        self.assertLess(swizzle.index('gSwizzled'), swizzle.index('switch_boot_panel_band('))

    def test_the_snapshot_is_the_only_public_addition_the_free_function_needs(self):
        # switch_display_status is a free function: the snapshot it calls must be public, and the members it reads stay as they were.
        at = DISPLAY.index('void statusSnapshot(switch_boot_display *out) const')
        start = DISPLAY.index('class NativeLegacyDisplay : public IOMobileFramebufferLegacy {')
        access = re.findall(r'^(public|private|protected):', DISPLAY[start:at], re.M)
        self.assertEqual(access[-1], 'public')
        export = body(DISPLAY, 'extern "C" bool switch_display_status(')
        self.assertIn('display->statusSnapshot(out);', export)
        self.assertIn('NativeLegacyDisplay::primaryDisplay', export)
        for member in ('totSwaps', 'stSwaps', 'frameEnds', 'hwRotate', 'directOn'):
            self.assertNotIn(member, export, 'the free function reads no private member itself')
        declaration = DISPLAY.index('static NativeLegacyDisplay *primaryDisplay;')
        self.assertEqual(re.findall(r'^(public|private|protected):', DISPLAY[at:declaration], re.M), [])

    def test_the_display_status_is_debug_only_and_the_snapshot_takes_no_register(self):
        guard = '#if (defined(DEVELOPMENT) && DEVELOPMENT) || (defined(DEBUG) && DEBUG)'
        at = DISPLAY.index('void statusSnapshot(switch_boot_display *out) const')
        self.assertIn(guard, DISPLAY[at - 400 : at])
        snapshot = DISPLAY[at : DISPLAY.index('\n    }\n', at)]
        for forbidden in ('readl', 'writel', 'mmio', 'write32', 'read32'):
            self.assertNotIn(forbidden, snapshot)
        export = DISPLAY.index('extern "C" bool switch_display_status(')
        self.assertIn(guard, DISPLAY[export - 250 : export])

    def test_the_scanout_owner_follows_prepare_and_cancel(self):
        self.assertIn('switch_boot_panel_owner(1);', body(DIAG, 'int boot_progress_prepare_scanout(void)'))
        self.assertIn('switch_boot_panel_owner(0);', body(DIAG, 'void boot_progress_cancel_scanout(void)'))

    def test_the_fan_service_reports_after_it_sets_the_duty_and_release_drops_the_call(self):
        tick = body(FAN, 'void SwitchEristaFan::tick()')
        self.assertLess(tick.index('setDuty(switch_efan_duty(&decision));'), tick.index('switch_boot_fan_report('))
        self.assertIn('accepted = switch_fan_control_feed(', tick)
        release = MARK_H[MARK_H.index('#else\n#define switch_boot_mark'):]
        self.assertIn('#define switch_boot_fan_report(', release)
        self.assertIn('#define switch_boot_panel_owner(', release)
        debug = MARK_H[: MARK_H.index('#else\n#define switch_boot_mark')]
        for name in ('switch_boot_panel_set', 'switch_boot_panel_band', 'switch_boot_panel_refused', 'switch_boot_display',
                     'switch_boot_fan_get', 'switch_boot_last_event'):
            self.assertIn(name, debug)
            self.assertNotIn(name, release)

if __name__ == '__main__':
    unittest.main()
