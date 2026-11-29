"""Each refusal in the T4-A0 model is removed in turn; the host tests must fail without it."""

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

HERE = Path('tools/t4a0')
SOURCES = ('gate.c', 'sim.c', 'sequence.c', 'profile.c', 'guard.c', 'ext.c')
EXT_TESTS = ('ext_test.c', 'profile_test.c', 'rcm_test.c', 'counter_test.c')

# (file, text that must occur once, replacement, what the removal lets through)
MUTATIONS = (
    ('gate.c', 'address == gate->params.other_ptv_address ||', '', 'gate may not read the second candidate timer'),
    ('gate.c', '!(seen & 1) ? T4A_STOPPED', '1 ? T4A_STOPPED', 'a stop is not confirmed against COUNTER_ACTIVE'),
    ('gate.c', 'if (gate->rcm_set && rcm_clear(gate, io) == T4A_HANG)', 'if (0 && rcm_clear(gate, io) == T4A_HANG)', 'finish does not clear the RCM request first'),
    ('gate.c', 'if (before & T4A_RCM_REQUEST)', 'if (0)', 'an RCM bit already set is accepted'),
    ('gate.c', 'if (seen != before)', 'if (0)', 'PMC_SCRATCH0 is read only once'),
    ('gate.c', '!gate->rcm_enabled || gate->rcm_set', 'gate->rcm_set', 'RCM request without the switch'),
    ('gate.c', 'if (gate->state == T4A_INIT)\n        gate->rcm_enabled = 1;', 'gate->rcm_enabled = 1;', 'RCM switch turned on mid-run'),
    ('gate.c', 'if (gate->rcm_set) {\n        status = rcm_clear', 'if (0) {\n        status = rcm_clear', 'an abort leaves the RCM request set'),
    ('profile.c', 'timeout_s > T4A_TIMEOUT_MAX || ', '', 'timeouts above 255 s'),
    ('profile.c', 'if (id == 5)', 'if (id == 5 || id == 6)', 'TMR6 offered as a source'),
    ('profile.c', 'return memcmp(&expected, params, sizeof expected) == 0;', 'return 1;', 'a corrupted parameter set is accepted'),
    ('profile.c', '(profile != T4A_PROFILE_NVIDIA && profile != T4A_PROFILE_MAINLINE) || ', '', 'an unknown profile value is accepted'),
    ('profile.c', 'params->timeout_s = timeout_s;', '', 'the timeout is not recorded in the params'),
    ('profile.c', '/ T4A_EXPIRY_COUNT', '/ 5', 'NVIDIA PTV rounds to the wrong period'),
    ('profile.c', 'period = timeout_s;', 'period = timeout_s + 1;', 'mainline period off by one'),
    ('guard.c', '|| address == guard->params.other_ptv_address', '', 'guard hides the second candidate timer'),
    ('guard.c', 'width != 32 || !write_allowed', '!write_allowed', 'guard accepts other widths on writes'),
    ('guard.c', 'return guard->rcm_enabled && guard->pmc_before_known && address', 'return address', 'guard opens PMC_SCRATCH0 without the switch'),
    ('guard.c', 'return value == p->config_word &&', 'return 1 &&', 'guard accepts any CFG value'),
    ('guard.c', 'return value == T4A_UNLOCK_KEY;', 'return 1;', 'guard accepts any UNLOCK value'),
    ('guard.c', 'return value == T4A_START || value == T4A_DISABLE;', 'return 1;', 'guard accepts any command'),
    ('ext.c', 'if (other)', 'if (0)', 'a busy second timer is ignored'),
    ('ext.c', 'delta >= 0x80000000u ? T4A_CAUSE_NOT_COUNTING', '0 ? T4A_CAUSE_NOT_COUNTING', 'a TMRUS that runs backwards is accepted'),
    ('ext.c', 'if (gate->params.reset_output && !ext->allow_reset_output)', 'if (0)', 'reset params are armed without the switch'),
    ('ext.c', 'ext->wait_reads < T4A_WAIT_READS_MAX;', '1;', 'the wait has no read cap'),
    ('ext.c', '>= target)', '>= 0)', 'the wait ends at once'),
    ('profile.c', 'params->reset_output = reset_output != 0;', 'params->reset_output = 1;', 'counter only params are labelled reset'),
    ('profile.c', 'if (!reset_output)\n        params->config_word &= ~T4A_CFG_EXPIRY_ACTION_BITS;', 'if (0)\n        params->config_word &= ~T4A_CFG_EXPIRY_ACTION_BITS;', 'counter only keeps the expiry action bits'),
    ('ext.c', 'if (STS_EXPIRY(s0) || STS_EXPIRY(s1))', 'if (0)', 'an early expiry is accepted'),
    ('ext.c', '!(s0 & STS_ACTIVE) || ', '', 'an inactive STS is accepted'),
    ('ext.c', 'if (!t4a_params_consistent(&gate->params))', 'if (0)', 'inconsistent params are armed'),
    ('ext.c', 'if (period == 1 && STS_COUNT(s1) == STS_COUNT(s0))', 'if (STS_COUNT(s1) == STS_COUNT(s0))', 'a static count passes for any period'),
)


class Mutations(unittest.TestCase):
    @unittest.skipUnless(shutil.which('clang') or shutil.which('cc'), 'no C compiler on PATH')
    def test_every_removed_refusal_fails_the_host_tests(self) -> None:
        compiler = shutil.which('clang') or shutil.which('cc')
        for name, old, new, what in MUTATIONS:
            with self.subTest(what=what), tempfile.TemporaryDirectory() as tmp:
                work = Path(tmp)
                for path in HERE.iterdir():
                    if path.suffix in ('.c', '.h'):
                        shutil.copy(path, work / path.name)
                text = (work / name).read_text()
                self.assertEqual(1, text.count(old), f'{name}: {old!r} must occur once')
                (work / name).write_text(text.replace(old, new))
                built = subprocess.run(
                    [compiler, '-std=c11', '-O1', f'-I{work}', *(str(work / s) for s in (*SOURCES, *EXT_TESTS)), '-o', str(work / 't')],
                    capture_output=True, text=True, check=False,
                )  # fmt: skip
                if built.returncode != 0:
                    continue
                try:
                    ran = subprocess.run([str(work / 't')], capture_output=True, text=True, check=False, timeout=30)
                except subprocess.TimeoutExpired:
                    continue
                self.assertNotEqual(0, ran.returncode, f'survived: {what}')


if __name__ == '__main__':
    unittest.main()
