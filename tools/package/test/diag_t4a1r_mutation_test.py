"""Each refusal in the T4-A1-R image logic is removed in turn; the host tests (t4a1r_test.cpp) must fail without it.

The tests are built here against a small gtest stand-in, so the check runs where gtest is not installed. A mutation counts as
caught when the build fails, the tests fail or the run does not end within the timeout.
"""

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

LOADER = Path('boot/diag/loader')
C_SOURCES = ('t4a1r.c', 't4a1r_regs.c', 't4a1r_time.c', 't4a1r_report.c', 'report.c')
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
    ('t4a1r.c', 'if (result->cntfrq != SWITCH_T4A1R_CNTFRQ)', 'if (0)', 'a counter at the wrong frequency is accepted'),
    ('t4a1r.c', 'if (reads >= SWITCH_T4A1R_WINDOW_READS) {', 'if (0) {', 'a clock window with no read cap'),
    ('t4a1r.c', 'if (value == SWITCH_T4A1R_ALL_ONES)', 'if (0)', 'an all ones read is not counted'),
    ('t4a1r.c', 'if (result->words[round][i])\n            result->nonzero_mask', 'if (0)\n            result->nonzero_mask', 'a nonzero state word is not noticed'),
    ('t4a1r.c', 'if (result->words[round][i] != result->words[0][i])', 'if (0)', 'a word that changes between rounds is not noticed'),
    ('t4a1r.c', 'wait_ms(io, result, SWITCH_T4A1R_ROUND_MS);', '', 'the rounds run back to back'),
    ('t4a1r.c', 'stop(result, SWITCH_T4A1R_TIME_LIMIT);\n}', '}', 'a wait that never ends is not stopped'),
    ('t4a1r.c', 'if (!drawn)\n        stop(result, SWITCH_T4A1R_NOT_SHOWN);', '', 'a step that was not drawn does not stop the run'),
    ('t4a1r.c', 'if (limit && io->ticks(io->context) - result->start_ticks >= limit)', 'if (0)', 'the run has no time limit'),
    ('t4a1r.c', 'return !result->stop && shown(io, result, SWITCH_T4A1R_STEP_BEGIN(phase)) && !result->stop;', 'return shown(io, result, SWITCH_T4A1R_STEP_BEGIN(phase));', 'steps run on after a stop'),
    ('t4a1r.c', 'if (ticks > result->latency_max_reg[reg])', 'if (0)', 'the slowest read of a register is not tracked'),
    ('t4a1r.c', 'result->latency_sum += ticks;', '', 'the mean read time is not tracked'),
    ('t4a1r.c', 'window->deviation_permille = switch_t4a1r_deviation_permille(window->tmrus_us, window->cnt_us);', 'window->deviation_permille = 0;', 'a window never shows its deviation'),
    ('t4a1r.c', 'while (!result->stop && result->rounds_done < SWITCH_T4A1R_ROUNDS) {', 'while (0) {', 'the repeated rounds do not run'),
    ('t4a1r_time.c', 'return cntfrq == SWITCH_T4A1R_CNTFRQ ? cntfrq / 1000u * milliseconds : 0;', 'return cntfrq / 1000u * milliseconds;', 'any counter frequency gives time'),
    ('t4a1r_time.c', 'return ticks > UINT64_MAX / 5u ? UINT64_MAX : ticks * 5u / 96u;', 'return ticks * 5u / 96u;', 'the microsecond conversion can overflow'),
    ('t4a1r_time.c', 'if (!cnt_us)\n        return 1000000u;', 'if (!cnt_us)\n        return 0;', 'a zero CNTPCT window has no deviation'),
    ('t4a1r_time.c', 'if (switch_t4a1r_worst_deviation(result) > SWITCH_T4A1R_AGREE_PERMILLE)', 'if (0)', 'a clock off by more than a quarter is ready'),
    ('t4a1r_time.c', 'if (!result->window[w].tmrus_us)', 'if (0)', 'a TMRUS that did not move is ready'),
    ('t4a1r_time.c', 'if (result->nonzero_mask)', 'if (0)', 'a busy word is ready'),
    ('t4a1r_time.c', 'if (result->all_ones_reads)', 'if (0)', 'an all ones read is ready'),
    ('t4a1r_time.c', 'if (result->changed_mask)', 'if (0)', 'a changing word is ready'),
    ('t4a1r_time.c', '> SWITCH_T4A1R_SLOW_READ_US)', '> 1000000u)', 'a slow read is ready'),
    ('t4a1r_time.c', 'result->rounds_done < SWITCH_T4A1R_ROUNDS || result->windows_done < SWITCH_T4A1R_WINDOWS', '0', 'a run that ended early is ready'),
    ('t4a1r_regs.c', 'return reg < T4A1R_REG_COUNT && width == T4A1R_WIDTH;', 'return width == T4A1R_WIDTH;', 'a register outside the table may be read'),
    ('t4a1r_regs.c', 'return reg < T4A1R_REG_COUNT ? table[reg] : 0;', 'return table[reg];', 'an address outside the table is formed'),
    ('t4a1r_report.c', '    pad(out);\n}', '}', 'report lines are not padded to the full width'),
    ('t4a1r_report.c', 'add(out, bits ? "T4A1 NOT READY. BITS " : "T4A1 CHECKS HELD HERE. NOT A SAFETY GUARANTEE. BITS ");', 'add(out, "T4A1 CHECKS HELD HERE. NOT A SAFETY GUARANTEE. BITS ");', 'a run that is not ready says it held'),
    ('t4a1r_report.c', 'out->bad = bits != 0;', 'out->bad = 0;', 'a run that is not ready is drawn as ready'),
    ('t4a1r_report.c', 'out->bad = r->rounds_done < SWITCH_T4A1R_ROUNDS || r->changed_mask || r->nonzero_mask || r->all_ones_reads;', 'out->bad = 0;', 'a failed repeat is drawn as fine'),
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
        [compiler_cpp, '-std=c++17', '-O1', '-I', str(work / 'stand_in'), '-I', str(work), str(work / 't4a1r_test.cpp'), str(work / 'main.cpp'), *objects, '-o', str(exe)],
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
    shutil.copy(LOADER / 'test/t4a1r_test.cpp', work / 't4a1r_test.cpp')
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


if __name__ == '__main__':
    unittest.main()
