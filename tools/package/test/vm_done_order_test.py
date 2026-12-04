"""The first XNU run stops after arm_vm_init: the stop call sits before anything that needs a serial port, the platform expert, the
timebase or the STARTUP chain, so those unmeasured parts are not on the path to VM done. iOS 27's tree has no stop, so it is untouched."""

import re
import unittest
from pathlib import Path

ROOT = Path('.')
ARM_INIT = ROOT / 'kernel/xnu-10063.141.1/osfmk/arm/arm_init.c'
ARM_INIT_27 = ROOT / 'kernel/xnu-12377.121.6/osfmk/arm/arm_init.c'
LATER = ('serial_init()', 'kernel_startup_initialize_upto(', 'PE_init_platform(TRUE', 'machine_startup(')


class Order(unittest.TestCase):
    def test_the_stop_follows_arm_vm_init_and_precedes_everything_that_needs_the_unmeasured_parts(self):
        text = ARM_INIT.read_text()
        stop = text.index('switch_diag_vm_done();')
        self.assertLess(text.index('arm_vm_init(xmaxmem, args);'), stop)
        self.assertEqual(text.count('switch_diag_vm_done();'), 1)
        for call in LATER:
            positions = [m.start() for m in re.finditer(re.escape(call), text[text.index('arm_vm_init(xmaxmem, args);') :])]
            self.assertTrue(positions, call)
            self.assertGreater(positions[0] + text.index('arm_vm_init(xmaxmem, args);'), stop, call)

    def test_the_other_version_does_not_carry_the_stop(self):
        if ARM_INIT_27.exists():
            self.assertNotIn('switch_diag_vm_done', ARM_INIT_27.read_text())


if __name__ == '__main__':
    unittest.main()
