"""The XNU port documents against the source lines they cite."""

import re
import unittest
from pathlib import Path

XNU = Path('kernel/xnu-10063.141.1')
DOCS = ('ERISTA_XNU_BOOT_STAGES.md', 'ERISTA_IOKIT_DEPENDENCIES.md', 'ERISTA_PORT_ROADMAP.md', 'ERISTA_XNU_EARLY_INIT.md')

STAGE_CALLS = {
    7: ('osfmk/arm/arm_init.c', 360), 8: ('osfmk/arm/arm_init.c', 364), 9: ('osfmk/arm/arm_init.c', 378),
    10: ('osfmk/arm/arm_init.c', 451), 11: ('osfmk/arm/arm_init.c', 481), 12: ('osfmk/arm/arm_init.c', 484),
    13: ('osfmk/arm/arm_init.c', 488), 14: ('osfmk/arm/arm_init.c', 496), 15: ('osfmk/arm/arm_init.c', 499),
    16: ('osfmk/arm/arm_init.c', 547), 17: ('osfmk/arm64/arm_vm_init.c', 1882), 18: ('osfmk/arm64/arm_vm_init.c', 1888),
    19: ('osfmk/arm64/arm_vm_init.c', 2159), 20: ('osfmk/arm64/arm_vm_init.c', 2162), 21: ('osfmk/arm64/arm_vm_init.c', 2168),
}  # fmt: skip

CITED_LINES = (
    ('bsd/kern/bsd_init.c', 700, 'IOKitInitializeTime'), ('bsd/kern/bsd_init.c', 809, 'bsd_autoconf'),
    ('bsd/kern/bsd_init.c', 810, 'switch_boot_autoconf_done'), ('bsd/kern/bsd_init.c', 899, 'vfs_mountroot'),
    ('bsd/kern/bsd_init.c', 1099, 'vm_init_before_launchd'), ('bsd/kern/bsd_init.c', 1111, 'load_init_program'),
    ('iokit/bsddev/IOKitBSDInit.cpp', 795, 'waitForMatchingService'), ('iokit/bsddev/IOKitBSDInit.cpp', 823, 'root-matching'),
    ('iokit/Kernel/IOStartIOKit.cpp', 93, 'switch_pmic_start'), ('osfmk/kern/startup.c', 824, 'PE_init_iokit'),
    ('osfmk/arm/arm_init.c', 548, 'arm_vm_init'), ('osfmk/arm/arm_init.c', 694, 'machine_startup'),
    ('osfmk/arm/rtclock.c', 85, 'rtclock_early_init'), ('osfmk/arm64/cpu.c', 734, 'cpu_init'),
    ('osfmk/arm64/machine_routines.c', 998, 'ml_parse_cpu_topology'), ('config/recipes_development.bzl', 14, 'BCM2837'),
    ('osfmk/arm/arm_init.c', 566, 'serial_init'), ('pexpert/arm/pe_serial.c', 792, 'serial_init'),
    ('pexpert/arm/pe_identify_machine.c', 191, 'pe_arm_map_interrupt_controller'),
    ('pexpert/arm/pe_identify_machine.c', 255, 'empty_funcs'), ('pexpert/arm/pe_init.c', 482, 'pe_arm_init_interrupts'),
    ('pexpert/arm/pe_kprintf.c', 62, 'switch_native_text_console_active'), ('osfmk/arm/cpuid.c', 113, 'cpufamily'),
    ('osfmk/arm/commpage/commpage.c', 174, '_COMM_PAGE_CPUFAMILY'), ('osfmk/arm/pmap/pmap.h', 118, '__ARM_16K_PG__'),
)  # fmt: skip


SD = Path('drivers/NativeSwitchBlock/NativeSwitchBlock.cpp')
DISPLAY = Path('drivers/NativeMobileDisplay/NativeLegacyDisplay.cpp')

PUBLISH = r'^extern "C" int switch_block_publish\(void\)'
SETUP = r'^bool NativeSwitchBlock::setup\(\)'
HIDREV_SKIP = r'APB_GP_HIDREV\) >> 4\) & 0xf\) < 2'
SC7_DISPLAY = r'^static NativeLegacyDisplay \*sc7Display\('
SD_LOST = r'panic\("SwitchSD: SDMMC1 interrupt lost: STATUS %#x awaited %#x; wait'
HIDREV_DOCS = (
    ('ERISTA_IOKIT_DEPENDENCIES.md', '(`NativeSwitchBlock.cpp:{}`)'),
    ('ERISTA_BOOT_AUDIT.md', '(`NativeSwitchBlock.cpp:{}`)'),
    ('ERISTA_ADT.md', '`NativeSwitchBlock.cpp:{}`'),
    ('ERISTA_NATIVE_PORT_PLAN.md', '| `NativeSwitchBlock.cpp:{}` |'),
    ('ERISTA_RESEARCH.md', '(`NativeSwitchBlock.cpp:{}`)'),
    ('ERISTA_XNU_BOOT_STAGES.md', 'the SD driver (`NativeSwitchBlock.cpp:{}`)'),
)

# (source, a line of it, document, the citation that document makes of that line). The number comes from the source,
# so an edit above a line moves the expected citation instead of failing on an unrelated line.
DRIVER_CITATIONS = (
    (SD, PUBLISH, 'ERISTA_IOKIT_DEPENDENCIES.md', 'drivers/NativeSwitchBlock/NativeSwitchBlock.cpp:{}'),
    (SD, r'^\s+device->registerService\(\);', 'ERISTA_IOKIT_DEPENDENCIES.md', '`registerService` at `:{}`'),
    (SD, SETUP, 'ERISTA_IOKIT_DEPENDENCIES.md', '`setup()` (`NativeSwitchBlock.cpp:{}`)'),
    *((SD, HIDREV_SKIP, doc, template) for doc, template in HIDREV_DOCS),
    (SD, SD_LOST, 'ERISTA_IPADOS_ROADMAP.md', '`NativeSwitchBlock.cpp:{}`'),
    (DISPLAY, SC7_DISPLAY, 'ERISTA_IOKIT_DEPENDENCIES.md', '`NativeLegacyDisplay.cpp:{}`'),
    (DISPLAY, SC7_DISPLAY, 'ERISTA_RESEARCH.md', '`NativeLegacyDisplay.cpp:{}`'),
    (DISPLAY, SC7_DISPLAY, 'ERISTA_NATIVE_PORT_PLAN.md', '`:{}-'),
    (DISPLAY, r'^extern "C" .*tegra_display_panel_id', 'ERISTA_NATIVE_PORT_PLAN.md', '`NativeLegacyDisplay.cpp:{}`'),
)


def line(path: Path, number: int) -> str:
    return path.read_text(errors='replace').splitlines()[number - 1]


def find(path: Path, pattern: str, start: int = 1) -> int:
    for number, text in enumerate(path.read_text(errors='replace').splitlines(), 1):
        if number >= start and re.search(pattern, text):
            return number
    raise AssertionError(f'{path} has no line from {start} on matching {pattern}')


class Stages(unittest.TestCase):
    def test_every_stage_mark_is_where_the_document_puts_it(self) -> None:
        for stage, (name, number) in STAGE_CALLS.items():
            self.assertIn(f'switch_diag_early_stage({stage},', line(XNU / name, number), f'stage {stage}')
        start = (XNU / 'osfmk/arm64/start.s').read_text()
        for stage in range(1, 7):
            self.assertRegex(start, rf'SWITCH_EARLY_MARK {stage}\b', f'stage {stage}')

    def test_the_cited_call_sites_exist(self) -> None:
        for name, number, text in CITED_LINES:
            self.assertIn(text, line(XNU / name, number), f'{name}:{number}')

    def test_the_sd_driver_is_published_after_it_is_set_up(self) -> None:
        publish = find(SD, PUBLISH)
        end = find(SD, r'^}', publish)
        steps = (
            r'->setup\(\)',
            r'owner->prepareTrim\(\)',
            r'->start\(owner\)',
            r'gOwner = owner;',
            r'device->registerService\(\);',
        )
        calls = [find(SD, step, publish) for step in steps]
        self.assertEqual(sorted(calls), calls)
        self.assertLess(calls[-1], end)

    def test_the_driver_citations_point_where_the_source_has_the_line(self) -> None:
        for path, pattern, doc, template in DRIVER_CITATIONS:
            number = find(path, pattern)
            self.assertIn(template.format(number), Path(doc).read_text(), f'{doc} cites {path.name}:{number}')

    def test_the_stage_table_has_all_21_rows(self) -> None:
        text = Path('ERISTA_XNU_BOOT_STAGES.md').read_text()
        self.assertEqual(list(range(1, 22)), [int(n) for n in re.findall(r'^\| (\d+) \| ', text, re.MULTILINE)][:21])


class Documents(unittest.TestCase):
    def test_marks_limits_and_no_dashes(self) -> None:
        for name in DOCS:
            text = Path(name).read_text()
            self.assertRegex(text, r'\*\*unknown\*\*', name)
            self.assertRegex(text, r'\*\*confirmed\*\*', name)
            self.assertNotRegex(text, '[\\u2013\\u2014]', name)
            self.assertNotRegex(text, '(?i)ioswitch', name)
            self.assertLess(len(text.splitlines()), 500, name)
        for name in DOCS[:2] + DOCS[3:]:
            self.assertIn('on HOLD', Path(name).read_text(), name)
        self.assertIn('HOLD', Path(DOCS[2]).read_text())


if __name__ == '__main__':
    unittest.main()
