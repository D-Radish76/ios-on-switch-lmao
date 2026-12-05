"""SwitchEristaFan.cpp reaches hardware only through its list: every access goes through the checked wrappers.

The register list itself is tested on the host in switch_erista_fan_test.cpp; here the driver source is read as text.
"""

import re
import unittest
from pathlib import Path

ROOT = Path('.')
DRIVER = (ROOT / 'drivers/SwitchPower/SwitchEristaFan.cpp').read_text()
HEADER = (ROOT / 'kits/SwitchFan/SwitchEristaFan.h').read_text()
BOARD = (ROOT / 'kits/SwitchBoard/SwitchBoard.h').read_text()
KERNEL_BOARD = (ROOT / 'kits/SwitchBoard/SwitchBoardKernel.h').read_text()
ROOT_BOOT = (ROOT / 'diagnostics/switch/SwitchRootBoot.c').read_text()


def body(name: str) -> str:
    match = re.search(rf'^[\w:<>& *]+ SwitchEristaFan::{name}\(.*?^}}', DRIVER, re.MULTILINE | re.DOTALL)
    assert match, name
    return match.group(0)


class DriverAccess(unittest.TestCase):
    def test_no_register_address_literal_is_in_the_driver(self) -> None:
        stripped = re.sub(r'//[^\n]*', '', DRIVER)
        stripped = re.sub(r'\{0x[0-9a-fA-F]+, nullptr, 0x[0-9a-fA-F]+\}', '', stripped)
        self.assertEqual([], re.findall(r'0x[0-9a-fA-F]{5,}', stripped))

    def test_one_register_write_and_it_is_the_checked_one(self) -> None:
        self.assertEqual(1, DRIVER.count('switch_mmio_write32('))
        self.assertIn('switch_efan_may_write(address, value)', body('write'))
        self.assertIn('switch_mmio_write32(', body('write'))

    def test_reads_are_checked_and_the_only_unchecked_one_is_the_write_readback(self) -> None:
        self.assertEqual(2, DRIVER.count('switch_mmio_read32('))
        self.assertIn('switch_efan_may_read(address)', body('read'))

    def test_the_pmc_clear_and_the_sensor_accesses_are_checked(self) -> None:
        self.assertEqual(1, DRIVER.count('switch_pmc_rmw('))
        self.assertIn('switch_efan_may_pmc_clear', body('bringUpRail'))
        self.assertEqual(1, DRIVER.count('tegra_i2c_write('))
        self.assertIn('switch_efan_may_i2c_write', body('startSensor'))
        self.assertEqual(1, DRIVER.count('tegra_i2c_read('))
        self.assertIn('switch_efan_may_i2c_read', body('readByte'))

    def test_nothing_of_the_oled_thermal_path_is_used(self) -> None:
        for word in ('DFLL', 'dfll', 'tegra_dfll', 'MAX77812', 'max77812', 'switch_pmic', 'Pllx', 'PLLX', 'CCLK'):
            self.assertNotIn(word, re.sub(r'//[^\n]*', '', DRIVER), word)

    def test_the_fan_is_never_written_below_the_floor_and_a_stop_ends_in_a_panic_at_the_top_step(self) -> None:
        self.assertIn('setDuty(switch_efan_duty(&decision))', body('tick'))
        self.assertRegex(body('giveUp'), r'setDuty\(SWITCH_ERISTA_FAN_SAFE_DUTY\);\s+panic\(')

    def test_the_duty_trace_is_a_debug_build_line_only(self) -> None:
        tick = body('tick')
        self.assertEqual(1, tick.count('IOLog('))
        self.assertRegex(tick, r'#if DEVELOPMENT \|\| DEBUG\n\s+if \(duty != before\) \{\n\s+IOLog\(')

    def test_the_start_cap_is_armed_first_and_cleared_only_once_the_duty_is_at_the_top_step(self) -> None:
        prepare = ROOT_BOOT[ROOT_BOOT.index('void switch_root_boot_prepare(void)') :]
        self.assertLess(prepare.index('switch_erista_fan_arm_start_cap();'), prepare.index('switch_block_publish()'))
        self.assertRegex(prepare, r'if \(switch_board_has\(SWITCH_FEATURE_ERISTA_FAN\)\)\n\s+switch_erista_fan_arm_start_cap\(\);')
        start = body('start')
        self.assertLess(start.index('setDuty(SWITCH_ERISTA_FAN_SAFE_DUTY)'), start.index('gFanRunning, true'))
        self.assertIn('panic(', DRIVER[DRIVER.index('startCapExpired') :])

    def test_the_first_i2c_read_comes_after_the_duty_is_at_the_top_step(self) -> None:
        start = body('start')
        self.assertLess(start.index('bringUpRail()'), start.index('setDuty(SWITCH_ERISTA_FAN_SAFE_DUTY)'))
        self.assertLess(start.index('setDuty(SWITCH_ERISTA_FAN_SAFE_DUTY)'), start.index('timer->setTimeoutMS'))
        self.assertNotIn('tegra_i2c', start)


class Wiring(unittest.TestCase):
    def test_the_feature_is_a_kernel_bit_of_the_erista_row_and_not_in_the_header_mask(self) -> None:
        self.assertIn('SWITCH_FEATURE_ERISTA_FAN = 1u << 19', BOARD)
        self.assertIn('#define SWITCH_FEATURES_ALL 0x1ffffu', BOARD)
        self.assertIn('#define SWITCH_KERNEL_FEATURES_ERISTA SWITCH_FEATURE_ERISTA_FAN', KERNEL_BOARD)
        self.assertRegex(BOARD, r'X\(ERISTA, "erista", 0, 0, 0, 0,')

    def test_the_board_thread_starts_it_only_on_that_feature(self) -> None:
        self.assertIn('{SWITCH_FEATURE_ERISTA_FAN, switch_erista_fan_start, "SwitchEristaFan"}', ROOT_BOOT)
        self.assertEqual(1, ROOT_BOOT.count('switch_erista_fan_start,'))

    def test_the_header_names_no_other_board(self) -> None:
        self.assertNotIn('OLED', HEADER.upper().replace('THE OLED', ''))


if __name__ == '__main__':
    unittest.main()
