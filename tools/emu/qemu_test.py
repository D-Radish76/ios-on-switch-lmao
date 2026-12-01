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
        refused = (
            '',
            '#define CONFIG_PIXMAN 1\n',
            '#define CONFIG_PNG_EXTRA 1\n',
            '#define CONFIG_PNG 0\n',
            '#define CONFIG_PNG 10\n',
            '#define CONFIG_PNG yes\n',
            '// #define CONFIG_PNG\n',
            '/* #define CONFIG_PNG 1 */\n',
            ' #define CONFIG_PNG\n',
            '#undef CONFIG_PNG\n',
            '/* #undef CONFIG_PNG */\n',
        )
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp)
            with self.assertRaisesRegex(SystemExit, 'without libpng'):
                qemu._require_png(build)
            for text in refused:
                with self.subTest(text=text):
                    (build / 'config-host.h').write_text(text)
                    with self.assertRaisesRegex(SystemExit, 'without libpng'):
                        qemu._require_png(build)

    def test_both_forms_of_an_enabled_option_pass(self):
        accepted = (
            '#define CONFIG_PNG\n',  # the form QEMU 9.2's meson writes, seen on the Mac
            '#define CONFIG_PNG 1\n',
            '#define CONFIG_PIXMAN 1\n#define CONFIG_PNG\n#define CONFIG_POSIX 1\n',
            '#define CONFIG_PNG\r\n',
        )
        with tempfile.TemporaryDirectory() as tmp:
            for text in accepted:
                with self.subTest(text=text):
                    (Path(tmp) / 'config-host.h').write_text(text)
                    qemu._require_png(Path(tmp))

    def test_a_configured_tree_is_built_again_without_configuring_or_deleting_it(self):
        with tempfile.TemporaryDirectory() as tmp:
            base, out = Path(tmp) / 'base', Path(tmp) / 'out'
            build, src = base / 'build', base / 'src'
            for path in (build, src, out):
                path.mkdir(parents=True)
            flags = '\n'.join(qemu.CONFIGURE)
            (build / 'build.ninja').write_text('')
            (build / 'switch-configure-flags').write_text(flags)
            (build / 'config-host.h').write_text('#define CONFIG_PNG\n')
            (build / 'keep-me').write_text('')
            (build / qemu.BINARY).write_text('binary')
            for notice in ('COPYING', 'COPYING.LIB', 'LICENSE'):
                (src / notice).write_text('')
            with (
                mock.patch.object(qemu, '_check_host'),
                mock.patch.object(qemu, '_source', return_value=src),
                mock.patch.object(qemu, '_run') as run,
            ):
                qemu._make(out, base)
            ran = [call.args[0] for call in run.call_args_list]
            self.assertFalse(any(str(command[0]).endswith('configure') for command in ran), ran)
            self.assertEqual(ran[0][0], 'ninja')
            self.assertTrue((build / 'keep-me').exists())


if __name__ == '__main__':
    unittest.main()
