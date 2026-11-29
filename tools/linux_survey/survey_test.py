"""The Linux survey script only reads: nothing that writes to a device, a driver or the kernel is in its commands."""

import re
import subprocess
import unittest
from pathlib import Path

SCRIPT = Path('tools/linux_survey/t4a1_survey.sh')
FORBIDDEN = (
    '/dev/mem', '/dev/watchdog', '/dev/i2c', '/dev/kmem', 'devmem', 'i2cset', 'i2cget', 'i2cdetect', 'sudo', 'dd ',
    'tee', 'echo 1', 'bind', 'insmod', 'modprobe', 'rmmod', 'sysctl', 'mount', 'curl', 'wget', 'git ',
)  # fmt: skip


def commands() -> str:
    lines = [ln for ln in SCRIPT.read_text().splitlines() if not ln.lstrip().startswith('#')]
    return '\n'.join(lines)


class Survey(unittest.TestCase):
    def test_it_parses(self) -> None:
        self.assertEqual(0, subprocess.run(['bash', '-n', str(SCRIPT)], check=False).returncode)

    def test_no_forbidden_command_or_device(self) -> None:
        text = commands()
        for word in FORBIDDEN:
            self.assertNotIn(word, text, word)

    def test_the_only_redirects_write_into_the_output_directory(self) -> None:
        for target in re.findall(r'>>?\s*("?[^\s;&|)]+)', commands()):
            self.assertTrue(target.startswith(('"$out', '/dev/null', '&1', '"&1')), target)

    def test_nothing_writes_to_proc_or_sys(self) -> None:
        self.assertNotRegex(commands(), r'>\s*"?/(proc|sys)')


if __name__ == '__main__':
    unittest.main()
