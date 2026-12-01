"""qemu.py: a build without libpng cannot be reused, and one is refused."""

import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.emu import qemu


class PngBuildTest(unittest.TestCase):
    def test_the_build_asks_for_libpng(self):
        self.assertIn('--enable-png', qemu.CONFIGURE)
        self.assertIn('libpng', qemu.BREW_FORMULAE)

    def test_a_binary_built_without_png_has_another_cache_key(self):
        without = [flag for flag in qemu.CONFIGURE if flag != '--enable-png']
        with mock.patch.object(qemu, 'CONFIGURE', without):
            old = qemu.key()
        self.assertNotEqual(old, qemu.key())

    def test_a_tree_configured_with_other_flags_is_configured_again(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp)
            flags = '\n'.join(qemu.CONFIGURE)
            self.assertFalse(qemu._configured(build, flags))
            (build / 'build.ninja').write_text('')
            self.assertFalse(qemu._configured(build, flags))
            (build / 'switch-configure-flags').write_text('\n'.join(f for f in qemu.CONFIGURE if f != '--enable-png'))
            self.assertFalse(qemu._configured(build, flags))
            (build / 'switch-configure-flags').write_text(flags)
            self.assertTrue(qemu._configured(build, flags))

    def test_a_configure_without_png_stops_the_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp)
            with self.assertRaisesRegex(SystemExit, 'without libpng'):
                qemu._require_png(build)
            (build / 'config-host.h').write_text('#define CONFIG_PIXMAN 1\n')
            with self.assertRaisesRegex(SystemExit, 'without libpng'):
                qemu._require_png(build)
            (build / 'config-host.h').write_text('#define CONFIG_PNG_EXTRA 1\n')
            with self.assertRaisesRegex(SystemExit, 'without libpng'):
                qemu._require_png(build)
            (build / 'config-host.h').write_text('#define CONFIG_PNG 1\n')
            qemu._require_png(build)


if __name__ == '__main__':
    unittest.main()
