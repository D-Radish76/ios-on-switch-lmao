"""Each refusal in the T4-A1 image logic is removed in turn; the host tests (t4a1_test.cpp) must fail without it.

The tests are built here against a small gtest stand-in, so the check runs where gtest is not installed. A mutation counts as
caught when the build fails, the tests fail or the run does not end within the timeout.
"""

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

LOADER = Path('boot/diag/loader')
C_SOURCES = ('t4a1.c', 't4a1_regs.c', 't4a1_time.c', 't4a1_report.c', 'report.c')
TIMEOUT_S = 60

GTEST_STAND_IN = r"""
#pragma once
#include <algorithm>
#include <iostream>
#include <sstream>
#include <vector>
struct GtTest { const char *name; void (*run)(); };
inline std::vector<GtTest> &gt_tests() { static std::vector<GtTest> v; return v; }
inline int &gt_failures() { static int f = 0; return f; }
struct GtAdd { GtAdd(const char *n, void (*f)()) { gt_tests().push_back({n, f}); } };
struct GtFail {
    std::ostringstream out;
    GtFail(const char *file, int line, const char *text) { ++gt_failures(); out << file << ":" << line << " " << text << " "; }
    ~GtFail() { std::cerr << out.str() << "\n"; }
    template <class T> GtFail &operator<<(const T &t) { out << t; return *this; }
};
template <class A, class B> bool gt_eq(const A &a, const B &b) { return a == b; }
inline bool gt_eq(unsigned a, int b) { return (long long)a == b; }
inline bool gt_eq(int a, unsigned b) { return (long long)a == b; }
#define GT_CHECK(c, text) if (c) ; else GtFail(__FILE__, __LINE__, text)
#define EXPECT_TRUE(c) GT_CHECK((c), #c)
#define EXPECT_FALSE(c) GT_CHECK(!(c), "!" #c)
#define EXPECT_EQ(a, b) GT_CHECK(gt_eq((a), (b)), #a " == " #b)
#define EXPECT_NE(a, b) GT_CHECK(!gt_eq((a), (b)), #a " != " #b)
#define EXPECT_LT(a, b) GT_CHECK((a) < (b), #a " < " #b)
#define EXPECT_LE(a, b) GT_CHECK((a) <= (b), #a " <= " #b)
#define EXPECT_GT(a, b) GT_CHECK((a) > (b), #a " > " #b)
#define EXPECT_GE(a, b) GT_CHECK((a) >= (b), #a " >= " #b)
#define TEST(S, N) static void S##_##N(); static GtAdd add_##S##_##N(#S "." #N, S##_##N); static void S##_##N()
"""
GTEST_MAIN = r"""
#include <gtest/gtest.h>
int main() {
    for (auto &t : gt_tests()) t.run();
    return gt_failures() ? 1 : 0;
}
"""

# (file, text that must occur once, replacement, what the removal lets through)
MUTATIONS = (
    ('t4a1.c', 'if (*value == SWITCH_T4A1_ALL_ONES)', 'if (0)', 'an all ones word is taken as register state'),
    ('t4a1.c', 'result->armed_at = io->ticks(io->context);', 'result->armed_at = 0;', 'the armed limit counts from time zero'),
    ('t4a1.c', 'if (result->readback[write] != value)', 'if (0)', 'a write that does not read back is accepted'),
    ('t4a1.c', 'if (delta >= 0x80000000u || !result->read_cap)', 'if (!result->read_cap)', 'a TMRUS that runs backwards in calibration'),
    ('t4a1.c', 'else if (!switch_t4a1_clocks_agree(delta, result->calibrate_cnt_us))', 'else if (0)', 'a TMRUS at the wrong rate in calibration'),
    ('t4a1.c', 'if (reads >= SWITCH_T4A1_CALIBRATE_READS) {', 'if (0) {', 'a calibration with no end'),
    ('t4a1.c', 'if (result->before[i])\n            stop(result, SWITCH_T4A1_BUSY);', 'if (0)\n            stop(result, SWITCH_T4A1_BUSY);', 'a busy timer, config or status is ignored'),
    ('t4a1.c', 'if (ptv != SWITCH_T4A1_PTV_WORD || config != SWITCH_T4A1_CONFIG_WORD)', 'if (0)', 'an action bit that appears after START'),
    ('t4a1.c', 'if (delta >= 0x80000000u) {\n            stop(result, SWITCH_T4A1_CLOCK);\n            return 0;\n        }\n        if (delta >= SWITCH_T4A1_TARGET_US)', 'if (delta >= SWITCH_T4A1_TARGET_US)', 'a TMRUS that runs backwards in the wait'),
    ('t4a1.c', 'if (!deadline || spent >= deadline) {', 'if (0) {', 'the wait has no CNTPCT deadline'),
    ('t4a1.c', 'result->wait_reads < result->read_cap;', '1;', 'the wait has no read cap'),
    ('t4a1.c', 'if (delta >= SWITCH_T4A1_TARGET_US)\n            break;', 'if (1)\n            break;', 'the wait ends at once'),
    ('t4a1.c', 'if (!switch_t4a1_clocks_agree(result->interval_tmrus_us, result->interval_cnt_us))', 'if (0)', 'a TMRUS at the wrong rate after START'),
    ('t4a1.c', '!(result->status0 & result->status1 & SWITCH_T4A1_STS_ACTIVE)', '0', 'an inactive STS is accepted'),
    ('t4a1.c', 'if (SWITCH_T4A1_STS_EXPIRY(result->status0) || SWITCH_T4A1_STS_EXPIRY(result->status1))', 'if (0)', 'an early expiry is accepted'),
    ('t4a1.c', 'SWITCH_T4A1_STS_COUNT(result->status0) > SWITCH_T4A1_PERIOD ||', '', 'a count above the period is accepted'),
    ('t4a1.c', 'SWITCH_T4A1_STS_COUNT(result->status1) >= SWITCH_T4A1_STS_COUNT(result->status0))', 'SWITCH_T4A1_STS_COUNT(result->status1) > SWITCH_T4A1_STS_COUNT(result->status0))', 'a count that does not fall is accepted'),
    ('t4a1.c', '        send_stop(io, result, T4A1_O_UNLOCK);\n', '', 'the stop sequence skips the unlock'),
    ('t4a1.c', '        send_stop(io, result, T4A1_O_DISABLE);\n', '', 'the stop sequence skips the disable'),
    ('t4a1.c', '        send_stop(io, result, T4A1_O_PTV_ZERO);\n', '', 'the stop sequence leaves PTV set'),
    ('t4a1.c', '!result->stop_ptv &&', '', 'a PTV that is not zero passes as stopped'),
    ('t4a1.c', '!(result->stop_status & SWITCH_T4A1_STS_ACTIVE)', '1', 'an active STS passes as stopped'),
    ('t4a1.c', 'if (result->timer == T4A1_TIMER_MAYBE_COUNTING)\n            result->timer = T4A1_TIMER_STOPPED;', 'result->timer = T4A1_TIMER_STOPPED;', 'a timer never started is reported stopped'),
    ('t4a1.c', 'result->stop = SWITCH_T4A1_STOP_FAILED;', 'stop(result, SWITCH_T4A1_STOP_FAILED);', 'an earlier stop code hides STOP_FAILED'),
    ('t4a1.c', 'if (result->issued) {', 'if (0) {', 'the stop sequence does not run after a write'),
    ('t4a1.c', 'return !limit || io->ticks(io->context) - result->armed_at >= limit;', 'return 0;', 'the armed limit never applies'),
    ('t4a1.c', 'if (!drawn)\n        stop(result, SWITCH_T4A1_NOT_SHOWN);', '', 'a line that was not drawn does not stop the run'),
    ('t4a1.c', 'return !result->stop && shown(io, result, SWITCH_T4A1_STEP_BEGIN(phase)) && !result->stop;', 'return shown(io, result, SWITCH_T4A1_STEP_BEGIN(phase));', 'steps run on after a stop'),
    ('t4a1_time.c', 'return cntfrq == SWITCH_T4A1_CNTFRQ ? cntfrq / 1000u * milliseconds : 0;', 'return cntfrq / 1000u * milliseconds;', 'any counter frequency gives time'),
    ('t4a1_time.c', 'per_deadline > SWITCH_T4A1_CAP_MAX ? SWITCH_T4A1_CAP_MAX :', 'per_deadline > SWITCH_T4A1_CAP_MAX ? per_deadline :', 'the read cap has no upper bound'),
    ('t4a1_time.c', 'const uint64_t per_deadline = (uint64_t)reads * deadline / ticks;', 'const uint64_t per_deadline = (uint64_t)reads * deadline / ticks * 2u;', 'the wait read cap is twice the reads of the deadline'),
    ('t4a1.h', '#define SWITCH_T4A1_AGREE_PERMILLE     50u', '#define SWITCH_T4A1_AGREE_PERMILLE     250u', 'the clock tolerance is back at 250 permille'),
    ('t4a1.h', '#define SWITCH_T4A1_CALIBRATE_READS    200000u', '#define SWITCH_T4A1_CALIBRATE_READS    5000000u', 'the calibration read cap is back at 5,000,000'),
    ('t4a1.h', '#define SWITCH_T4A1_DEADLINE_MS        2000u', '#define SWITCH_T4A1_DEADLINE_MS        4000u', 'the wait deadline is doubled'),
    ('t4a1.h', '#define SWITCH_T4A1_ARMED_LIMIT_MS     5000u', '#define SWITCH_T4A1_ARMED_LIMIT_MS     9000u', 'the armed limit is raised'),
    ('t4a1_time.c', 'return difference * 1000u <= cnt_us * SWITCH_T4A1_AGREE_PERMILLE;', 'return 1;', 'any two clocks agree'),
    ('t4a1_regs.c', 'return reg < T4A1_READABLE_COUNT && width == T4A1_WIDTH;', 'return width == T4A1_WIDTH;', 'write only registers may be read'),
    ('t4a1_regs.c', 'writes[w].value == value', '1', 'any value may be written to a listed register'),
    ('t4a1_regs.c', 'writes[w].reg == reg &&', '', 'a listed value may be written to any register'),
    ('t4a1_regs.c', 'if (writes[w].reg', 'if (1 || writes[w].reg', 'every write is allowed'),
    ('t4a1_report.c', 'HOLD POWER', 'WAIT', 'a failed stop does not tell the person to hold power'),
    ('t4a1_report.c', '    pad(out);\n}', '}', 'report lines are not padded to the full width'),
    ('t4a1_report.c', 'out->bad = !switch_t4a1_passed(r);', 'out->bad = 0;', 'a failed run is drawn as a pass'),
    ('t4a1_report.c', 'switch_t4a1_passed(r) ? "PASS', '1 ? "PASS', 'a failed run says PASS in its text'),
    ('t4a1.c', 'if (!deadline || spent >= deadline) {', 'if (!deadline || (spent >= deadline && delta < SWITCH_T4A1_TARGET_US)) {', 'a read past the deadline that reached the target is taken as in time'),
    ('t4a1.c', 'if (armed_spent(io, result)) {\n            stop(result, SWITCH_T4A1_ARMED_TIME);\n            return 0;\n        }', '', 'the armed limit is not judged inside the wait'),
    ('t4a1.c', '(result->status0 | result->status1) & ~SWITCH_T4A1_STS_KNOWN', '0', 'a STS bit outside ACTIVE, count and expiry is accepted'),
    ('t4a1.c', '(result->issued & (1u << write)) || result->stopping', 'result->stopping', 'a second arming write is sent'),
    ('t4a1.c', '(result->issued & (1u << write)) || result->stopping', '(result->issued & (1u << write))', 'an arming write is sent while the stop runs'),
    ('t4a1.c', 'attempt < SWITCH_T4A1_STOP_ATTEMPTS;', 'attempt < 1;', 'the stop is not resent'),
    ('t4a1.c', 'attempt < SWITCH_T4A1_STOP_ATTEMPTS;', 'attempt < 4;', 'the stop is resent more than twice'),
    ('t4a1.c', 'result->stop_confirmed = 1;\n            return 1;', 'result->stop_confirmed = 1;', 'the stop is resent after it was confirmed'),
    ('t4a1.c', ' && !result->stop && result->stop_confirmed &&', ' && result->stop_confirmed &&', 'a run with a stop code passes'),
    ('t4a1.c', 'result->stop_confirmed &&\n', '1 &&\n', 'a pass needs no confirmed stop'),
    ('t4a1.c', 'result->timer == T4A1_TIMER_STOPPED;', '1;', 'a pass needs no stopped timer'),
    ('t4a1.c', 'if (hook.hook_stopping || hook.halt)\n        return T4A1_EXC_HALT_NO_DRAW;', '', 'the exception handler can recurse into the stop'),
    ('t4a1.c', 'hook.hook_stopping = 1;', '', 'the exception stop does not mark itself as running'),
    ('t4a1.c', '    hook.halt = 1;\n', '', 'a second exception after a halt decision stops again'),
    ('t4a1.c', 'if (stopped && !hook.run_stopping)', 'if (stopped)', 'an exception inside the stop returns to the reset path'),
    ('t4a1.c', 'if (!hook.active || !hook.issued)\n        return T4A1_EXC_NOTHING;', '', 'an exception before any write still writes'),
    ('t4a1.c', 'if (hook.confirmed)\n        return T4A1_EXC_STOPPED;', '', 'an exception after a confirmed stop stops again'),
    ('t4a1.c', 'hook.issued = 1;\n    result->issued |= 1u << write;\n    ++result->writes;\n    io->write(io->context, reg, value);\n    if (!switch', 'result->issued |= 1u << write;\n    ++result->writes;\n    io->write(io->context, reg, value);\n    if (!switch', 'the exception hook does not see an arming write'),
    ('t4a1.c', 'if (refused) {\n        stop(result, refused);\n        return 0;\n    }', '', 'an arming write is sent after a stop'),
)


def build_and_run(work: Path, compiler_c: str, compiler_cpp: str) -> subprocess.CompletedProcess[str]:
    objects = []
    for name in C_SOURCES:
        obj = work / f'{name}.o'
        built = subprocess.run([compiler_c, '-O1', '-I', str(work), '-c', str(work / name), '-o', str(obj)], capture_output=True, text=True)
        if built.returncode:
            return built
        objects.append(str(obj))
    exe = work / 'test'
    built = subprocess.run(
        [compiler_cpp, '-std=c++17', '-O1', '-I', str(work / 'stand_in'), '-I', str(work), str(work / 't4a1_test.cpp'), str(work / 'main.cpp'), *objects, '-o', str(exe)],
        capture_output=True,
        text=True,
    )
    if built.returncode:
        return built
    try:
        return subprocess.run([str(exe)], capture_output=True, text=True, timeout=TIMEOUT_S)
    except subprocess.TimeoutExpired:
        return subprocess.CompletedProcess([str(exe)], 124, '', 'timeout')


def prepare(work: Path) -> None:
    for path in LOADER.iterdir():
        if path.suffix in ('.c', '.h'):
            shutil.copy(path, work / path.name)
    shutil.copy(LOADER / 'test/t4a1_test.cpp', work / 't4a1_test.cpp')
    (work / 'stand_in/gtest').mkdir(parents=True)
    (work / 'stand_in/gtest/gtest.h').write_text(GTEST_STAND_IN)
    (work / 'main.cpp').write_text(GTEST_MAIN)


@unittest.skipUnless(shutil.which('clang') and shutil.which('clang++'), 'no clang on PATH')
class Mutations(unittest.TestCase):
    def test_the_unmutated_sources_pass(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            prepare(work)
            result = build_and_run(work, 'clang', 'clang++')
            self.assertEqual(0, result.returncode, result.stderr[-2000:])

    def test_every_removed_refusal_fails_the_host_tests(self) -> None:
        for name, old, new, what in MUTATIONS:
            with self.subTest(what=what), tempfile.TemporaryDirectory() as tmp:
                work = Path(tmp)
                prepare(work)
                text = (work / name).read_text()
                self.assertEqual(1, text.count(old), f'{name}: {old!r} must occur once')
                (work / name).write_text(text.replace(old, new))
                result = build_and_run(work, 'clang', 'clang++')
                self.assertNotEqual(0, result.returncode, f'the host tests still pass without: {what}')
                self.assertNotIn('error:', result.stderr, f'the mutant did not build, which proves nothing: {what}')

    def test_an_expiry_action_bit_in_the_config_word_does_not_build(self) -> None:
        for word in ('0x00001785u', '0x00002785u', '0x00004785u', '0x00008785u'):
            with self.subTest(word=word), tempfile.TemporaryDirectory() as tmp:
                work = Path(tmp)
                prepare(work)
                header = (work / 't4a1.h').read_text()
                old = '#define SWITCH_T4A1_CONFIG_WORD  0x00000785u'
                self.assertEqual(1, header.count(old))
                (work / 't4a1.h').write_text(header.replace(old, f'#define SWITCH_T4A1_CONFIG_WORD  {word}'))
                result = build_and_run(work, 'clang', 'clang++')
                self.assertNotEqual(0, result.returncode)
                self.assertIn('static assertion', result.stderr + result.stdout)


if __name__ == '__main__':
    unittest.main()
