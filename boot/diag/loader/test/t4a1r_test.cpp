// T4-A1-R's logic on the host: the five register read allowlist, the clock windows, the latency figures, the rounds of repeated
// reads, the not ready bits, the bounds on time, and the screen lines. The model is a TMRUS derived from a CNTPCT that
// advances with every read and every counter access. The io has no write function, so no test can send one.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>

extern "C" {
#include "../t4a1r.h"
#include "../t4a1r_report.h"
}

namespace {
constexpr uint64_t kHz = 19200000;
constexpr uint64_t kMs = kHz / 1000;
constexpr uint64_t kTickStep = 10;

enum class Tmrus { Normal, Frozen, Backwards };

struct Fake {
    uint64_t now = 0;
    uint64_t frequency = kHz;
    uint64_t read_ticks = 20;
    uint64_t slow_reg_ticks = 0;
    int slow_reg = -1;
    uint64_t tick_step = kTickStep;
    uint64_t show_ticks = 100 * kMs;
    unsigned tmrus_percent = 100;
    Tmrus tmrus_mode = Tmrus::Normal;
    uint32_t value[T4A1R_REG_COUNT] = {};
    int all_ones_reg = -1;
    int refuse_step = -1;
    int freeze_at_step = -1;
    unsigned changing_reg = 99, changes_after_round = 0, round_reads = 0;
    std::set<unsigned> regs_read;
    std::vector<unsigned> step_at_read, steps;
    std::vector<uint64_t> round_starts;
    unsigned last_step = 0;

    uint32_t tmrus() const
    {
        if (tmrus_mode == Tmrus::Frozen)
            return 12345;
        const uint64_t us = now * 5 / 96 * tmrus_percent / 100;
        return tmrus_mode == Tmrus::Backwards ? (uint32_t)(0u - us) : (uint32_t)us;
    }

    uint32_t read(unsigned reg)
    {
        regs_read.insert(reg);
        step_at_read.push_back(last_step);
        now += (int)reg == slow_reg ? slow_reg_ticks : read_ticks;
        if (reg == T4A1R_TMR7_PTV)
            round_starts.push_back(now);
        if ((int)reg == all_ones_reg)
            return 0xffffffffu;
        if (reg == T4A1R_TMRUS)
            return tmrus();
        if (reg == changing_reg && round_starts.size() > changes_after_round)
            return value[reg] ^ 0x1u;
        return value[reg];
    }

    int show(unsigned step, const switch_t4a1r_result *)
    {
        steps.push_back(step);
        last_step = step;
        if ((int)step == freeze_at_step) {
            tick_step = 0;
            read_ticks = 0;
            show_ticks = 0;
        }
        now += show_ticks;
        return (int)step != refuse_step;
    }
};

uint32_t io_read(void *c, unsigned reg) { return static_cast<Fake *>(c)->read(reg); }
int io_show(void *c, unsigned step, const switch_t4a1r_result *r) { return static_cast<Fake *>(c)->show(step, r); }
uint64_t io_ticks(void *c)
{
    Fake *f = static_cast<Fake *>(c);
    const uint64_t now = f->now;
    f->now += f->tick_step;
    return now;
}
uint64_t io_frequency(void *c) { return static_cast<Fake *>(c)->frequency; }

switch_t4a1r_result run(Fake &f, bool with_show = true)
{
    switch_t4a1r_io io = {&f, io_read, with_show ? io_show : nullptr, io_ticks, io_frequency};
    switch_t4a1r_result result;
    memset(&result, 0x5a, sizeof result);
    switch_t4a1r_run(&io, &result);
    return result;
}

uint64_t gap(uint64_t a, uint64_t b) { return a > b ? a - b : b - a; }
} // namespace

TEST(T4a1rRegs, OnlyTheFiveListedRegistersMayBeReadAs32BitWords)
{
    for (unsigned reg = 0; reg < T4A1R_REG_COUNT; ++reg) {
        EXPECT_TRUE(switch_t4a1r_may_read(reg, 32)) << reg;
        EXPECT_FALSE(switch_t4a1r_may_read(reg, 16)) << reg;
        EXPECT_FALSE(switch_t4a1r_may_read(reg, 8)) << reg;
        EXPECT_FALSE(switch_t4a1r_may_read(reg, 64)) << reg;
    }
    EXPECT_FALSE(switch_t4a1r_may_read(T4A1R_REG_COUNT, 32));
    EXPECT_FALSE(switch_t4a1r_may_read(0xffffffffu, 32));
    EXPECT_EQ(switch_t4a1r_address(T4A1R_TMRUS), 0x60005010u);
    EXPECT_EQ(switch_t4a1r_address(T4A1R_TMR5_PTV), 0x60005060u);
    EXPECT_EQ(switch_t4a1r_address(T4A1R_TMR7_PTV), 0x60005070u);
    EXPECT_EQ(switch_t4a1r_address(T4A1R_WDT0_CONFIG), 0x60005100u);
    EXPECT_EQ(switch_t4a1r_address(T4A1R_WDT0_STATUS), 0x60005104u);
    EXPECT_EQ(switch_t4a1r_address(T4A1R_REG_COUNT), 0u);
}

TEST(T4a1rRegs, NoCommandOrUnlockRegisterIsInTheTable)
{
    for (unsigned reg = 0; reg < 64; ++reg) {
        const uint32_t address = switch_t4a1r_address(reg);
        EXPECT_NE(address, 0x60005108u);
        EXPECT_NE(address, 0x6000510cu);
        EXPECT_NE(address, 0x60005014u);
    }
}

TEST(T4a1rRun, ACleanRunReadsOnlyTheFiveRegistersAndIsReady)
{
    Fake f;
    const auto r = run(f);
    EXPECT_EQ(r.stop, 0);
    EXPECT_EQ(f.regs_read.size(), (size_t)T4A1R_REG_COUNT);
    for (unsigned reg : f.regs_read)
        EXPECT_LT(reg, (unsigned)T4A1R_REG_COUNT);
    EXPECT_EQ(r.windows_done, SWITCH_T4A1R_WINDOWS);
    EXPECT_EQ(r.rounds_done, SWITCH_T4A1R_ROUNDS);
    EXPECT_EQ(r.changed_mask, 0u);
    EXPECT_EQ(r.nonzero_mask, 0u);
    EXPECT_EQ(r.all_ones_reads, 0u);
    EXPECT_EQ(switch_t4a1r_not_ready(&r), 0u);
    EXPECT_EQ(r.cntfrq, (uint32_t)kHz);
    EXPECT_EQ(r.reads, r.latency_count);
}

TEST(T4a1rRun, EveryStepIsShownInOrderAndEveryReadFollowsItsBeginStep)
{
    Fake f;
    run(f);
    std::vector<unsigned> want;
    for (unsigned step = 0; step <= SWITCH_T4A1R_STEP_COMPLETE; ++step)
        want.push_back(step);
    EXPECT_EQ(f.steps, want);
    for (unsigned step : f.step_at_read) {
        EXPECT_EQ(step % 2u, 1u) << step;
        EXPECT_GE(step, SWITCH_T4A1R_STEP_BEGIN(T4A1R_PHASE_CALIBRATE));
    }
}

TEST(T4a1rRun, TheWordRegistersAreReadOnlyInTheWordAndRepeatSteps)
{
    Fake f;
    run(f);
    const unsigned words = SWITCH_T4A1R_STEP_BEGIN(T4A1R_PHASE_WORDS);
    unsigned late_reads = 0;
    for (unsigned step : f.step_at_read)
        late_reads += step >= words;
    EXPECT_EQ(late_reads, (unsigned)SWITCH_T4A1R_ROUNDS * T4A1R_WORDS);
}

TEST(T4a1rRun, AWrongCntfrqStopsBeforeAnyDeviceRead)
{
    Fake f;
    f.frequency = 24000000;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1R_CLOCK);
    EXPECT_TRUE(f.step_at_read.empty());
    EXPECT_EQ(r.reads, 0u);
    EXPECT_TRUE(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_STOPPED);
}

TEST(T4a1rRun, ACounterThatDoesNotAdvanceEndsTheWindowByReadCount)
{
    Fake f;
    f.tick_step = 0;
    f.read_ticks = 0;
    f.show_ticks = 0;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1R_WINDOW);
    EXPECT_LE(r.reads, SWITCH_T4A1R_WINDOW_READS + 2u);
    EXPECT_TRUE(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_STOPPED);
}

TEST(T4a1rClock, TmrusWithinAQuarterOfCntpctIsReady)
{
    for (unsigned percent : {100u, 90u, 80u, 110u, 120u}) {
        Fake f;
        f.tmrus_percent = percent;
        const auto r = run(f);
        EXPECT_EQ(r.stop, 0) << percent;
        EXPECT_LE(switch_t4a1r_worst_deviation(&r), SWITCH_T4A1R_AGREE_PERMILLE) << percent;
        EXPECT_EQ(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_CLOCK, 0u) << percent;
    }
}

TEST(T4a1rClock, TmrusFurtherOffThanAQuarterIsNotReadyAndTheDeviationIsShown)
{
    for (unsigned percent : {50u, 70u, 130u, 200u}) {
        Fake f;
        f.tmrus_percent = percent;
        const auto r = run(f);
        EXPECT_GT(switch_t4a1r_worst_deviation(&r), SWITCH_T4A1R_AGREE_PERMILLE) << percent;
        EXPECT_TRUE(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_CLOCK) << percent;
    }
    Fake f;
    f.tmrus_percent = 70;
    const auto r = run(f);
    for (unsigned w = 0; w < SWITCH_T4A1R_WINDOWS; ++w) {
        EXPECT_GE(r.window[w].deviation_permille, 295u) << w;
        EXPECT_LE(r.window[w].deviation_permille, 305u) << w;
    }
}

TEST(T4a1rClock, AFrozenOrBackwardsTmrusIsNotReady)
{
    for (Tmrus mode : {Tmrus::Frozen, Tmrus::Backwards}) {
        Fake f;
        f.tmrus_mode = mode;
        const auto r = run(f);
        EXPECT_TRUE(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_CLOCK);
    }
}

TEST(T4a1rClock, TheWindowsCoverTenFiftyAndTwoHundredMilliseconds)
{
    Fake f;
    const auto r = run(f);
    EXPECT_LE(gap(r.window[0].cnt_us, 10000), 400u);
    EXPECT_LE(gap(r.window[1].cnt_us, 50000), 400u);
    EXPECT_LE(gap(r.window[2].cnt_us, 200000), 400u);
    for (unsigned w = 0; w < SWITCH_T4A1R_WINDOWS; ++w)
        EXPECT_LE(gap(r.window[w].tmrus_us, r.window[w].cnt_us), r.window[w].cnt_us / 50 + 10) << w;
}

TEST(T4a1rClock, TheDeviationAndTimeFunctionsAreExact)
{
    EXPECT_EQ(switch_t4a1r_deviation_permille(100, 100), 0u);
    EXPECT_EQ(switch_t4a1r_deviation_permille(80, 100), 200u);
    EXPECT_EQ(switch_t4a1r_deviation_permille(125, 100), 250u);
    EXPECT_EQ(switch_t4a1r_deviation_permille(126, 100), 260u);
    EXPECT_EQ(switch_t4a1r_deviation_permille(0, 100), 1000u);
    EXPECT_EQ(switch_t4a1r_deviation_permille(5, 0), 1000000u);
    EXPECT_EQ(switch_t4a1r_deviation_permille(UINT64_MAX, 1), 1000000u);
    EXPECT_EQ(switch_t4a1r_ticks_us(96, kHz), 5u);
    EXPECT_EQ(switch_t4a1r_ticks_us(96, 12000000), 0u);
    EXPECT_EQ(switch_t4a1r_ticks_ns(12, kHz), 625u);
    EXPECT_EQ(switch_t4a1r_ticks_ns(12, 0), 0u);
    EXPECT_EQ(switch_t4a1r_ms_ticks(kHz, 10), 192000u);
    EXPECT_EQ(switch_t4a1r_ms_ticks(24000000, 10), 0u);
    EXPECT_EQ(switch_t4a1r_ticks_us(UINT64_MAX, kHz), UINT64_MAX);
}

TEST(T4a1rLatency, EveryReadIsTimedAndTheFiguresFollowTheModel)
{
    Fake f;
    f.read_ticks = 20;
    const auto r = run(f);
    EXPECT_EQ(r.latency_min, 20u + kTickStep);
    EXPECT_EQ(r.latency_max, 20u + kTickStep);
    EXPECT_EQ(r.latency_sum, (uint64_t)r.latency_count * (20u + kTickStep));
    EXPECT_EQ(switch_t4a1r_latency_avg_ns(&r), (uint32_t)((20 + kTickStep) * 625 / 12));
    EXPECT_EQ(switch_t4a1r_latency_max_ns(&r), (uint32_t)((20 + kTickStep) * 625 / 12));
    for (unsigned reg = 0; reg < T4A1R_REG_COUNT; ++reg)
        EXPECT_EQ(r.latency_max_reg[reg], 20u + kTickStep) << reg;
}

TEST(T4a1rLatency, ASlowRegisterIsNamedAndFlagged)
{
    for (unsigned reg = 0; reg < T4A1R_REG_COUNT; ++reg) {
        Fake f;
        f.slow_reg = (int)reg;
        f.slow_reg_ticks = 30000;
        const auto r = run(f);
        EXPECT_EQ(r.latency_max_reg[reg], 30000u + kTickStep) << reg;
        EXPECT_EQ(r.latency_max, 30000u + kTickStep) << reg;
        EXPECT_TRUE(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_SLOW) << reg;
    }
    Fake f;
    f.slow_reg = T4A1R_WDT0_STATUS;
    f.slow_reg_ticks = 15000;
    const auto r = run(f);
    EXPECT_EQ(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_SLOW, 0u);
}

TEST(T4a1rWords, ANonzeroWordIsNotReadyAndNamedInTheMask)
{
    const unsigned regs[T4A1R_WORDS] = {T4A1R_TMR7_PTV, T4A1R_TMR5_PTV, T4A1R_WDT0_CONFIG, T4A1R_WDT0_STATUS};
    for (unsigned i = 0; i < T4A1R_WORDS; ++i) {
        Fake f;
        f.value[regs[i]] = 0x785;
        const auto r = run(f);
        EXPECT_EQ(r.nonzero_mask, 1u << i) << i;
        EXPECT_EQ(r.changed_mask, 0u) << i;
        EXPECT_TRUE(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_BUSY) << i;
        EXPECT_EQ(r.words[0][i], 0x785u) << i;
    }
}

TEST(T4a1rWords, AllOnesOnAnyRegisterIsCountedAndNotReady)
{
    for (unsigned reg = 0; reg < T4A1R_REG_COUNT; ++reg) {
        Fake f;
        f.all_ones_reg = (int)reg;
        const auto r = run(f);
        EXPECT_GT(r.all_ones_reads, 0u) << reg;
        EXPECT_TRUE(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_ALL_ONES) << reg;
    }
}

TEST(T4a1rWords, AWordThatChangesBetweenRoundsIsCaught)
{
    const unsigned regs[T4A1R_WORDS] = {T4A1R_TMR7_PTV, T4A1R_TMR5_PTV, T4A1R_WDT0_CONFIG, T4A1R_WDT0_STATUS};
    for (unsigned i = 0; i < T4A1R_WORDS; ++i) {
        for (unsigned after : {1u, 4u, 7u}) {
            Fake f;
            f.changing_reg = regs[i];
            f.changes_after_round = after;
            const auto r = run(f);
            EXPECT_EQ(r.changed_mask, 1u << i) << i << " " << after;
            EXPECT_TRUE(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_CHANGED) << i << " " << after;
        }
    }
}

TEST(T4a1rWords, TheRoundsAreAtLeastTwoHundredFiftyMillisecondsApart)
{
    Fake f;
    run(f);
    EXPECT_EQ(f.round_starts.size(), (size_t)SWITCH_T4A1R_ROUNDS);
    if (f.round_starts.size() != (size_t)SWITCH_T4A1R_ROUNDS)
        return;
    for (size_t i = 1; i < f.round_starts.size(); ++i)
        EXPECT_GE(f.round_starts[i] - f.round_starts[i - 1], SWITCH_T4A1R_ROUND_MS * kMs) << i;
}

TEST(T4a1rBounds, EveryRefusedStepStopsTheRunBeforeTheNextRead)
{
    for (unsigned step = 0; step <= SWITCH_T4A1R_STEP_COMPLETE; ++step) {
        Fake f;
        f.refuse_step = (int)step;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1R_NOT_SHOWN) << step;
        for (unsigned at : f.step_at_read)
            EXPECT_LT(at, step) << step;
        EXPECT_TRUE(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_STOPPED) << step;
    }
}

TEST(T4a1rBounds, ARunLongerThanTheLimitStopsAndReadsNoMore)
{
    Fake f;
    f.show_ticks = 3000 * kMs;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1R_TIME_LIMIT);
    EXPECT_LT(r.rounds_done, SWITCH_T4A1R_ROUNDS);
}

TEST(T4a1rBounds, ACleanRunStaysWellInsideTheLimit)
{
    Fake f;
    const auto r = run(f);
    EXPECT_LT(r.spent_us, SWITCH_T4A1R_TIME_LIMIT_MS * 1000u);
}

TEST(T4a1rBounds, TheResultIsClearedAtTheStartAndARunWithoutAScreenWorks)
{
    Fake f;
    const auto r = run(f, false);
    EXPECT_EQ(r.stop, 0);
    EXPECT_TRUE(f.steps.empty());
    EXPECT_EQ(switch_t4a1r_not_ready(&r), 0u);
}

TEST(T4a1rReady, TheBitsStandAlone)
{
    switch_t4a1r_result r;
    memset(&r, 0, sizeof r);
    r.cntfrq = (uint32_t)kHz;
    r.windows_done = SWITCH_T4A1R_WINDOWS;
    r.rounds_done = SWITCH_T4A1R_ROUNDS;
    for (unsigned w = 0; w < SWITCH_T4A1R_WINDOWS; ++w)
        r.window[w].tmrus_us = 100;
    EXPECT_EQ(switch_t4a1r_not_ready(&r), 0u);
    r.window[1].deviation_permille = SWITCH_T4A1R_AGREE_PERMILLE;
    EXPECT_EQ(switch_t4a1r_not_ready(&r), 0u);
    r.window[1].deviation_permille = SWITCH_T4A1R_AGREE_PERMILLE + 1;
    EXPECT_EQ(switch_t4a1r_not_ready(&r), (unsigned)T4A1R_NOT_READY_CLOCK);
    r.window[1].deviation_permille = 0;
    r.window[2].tmrus_us = 0;
    EXPECT_EQ(switch_t4a1r_not_ready(&r), (unsigned)T4A1R_NOT_READY_CLOCK);
    r.window[2].tmrus_us = 100;
    r.rounds_done = SWITCH_T4A1R_ROUNDS - 1;
    EXPECT_EQ(switch_t4a1r_not_ready(&r), (unsigned)T4A1R_NOT_READY_STOPPED);
    r.rounds_done = SWITCH_T4A1R_ROUNDS;
    r.windows_done = SWITCH_T4A1R_WINDOWS - 1;
    EXPECT_TRUE(switch_t4a1r_not_ready(&r) & T4A1R_NOT_READY_STOPPED);
    r.windows_done = SWITCH_T4A1R_WINDOWS;
    r.stop = SWITCH_T4A1R_DENIED;
    EXPECT_EQ(switch_t4a1r_not_ready(&r), (unsigned)T4A1R_NOT_READY_STOPPED);
}

namespace {
std::string text_of(const switch_t4a1r_line &line) { return std::string(line.text.text, line.text.length); }
}

TEST(T4a1rScreen, EveryLineIsFullWidthAndUsesOnlyGlyphsTheFontHas)
{
    Fake f;
    const auto r = run(f);
    for (unsigned step = 0; step <= SWITCH_T4A1R_STEP_COMPLETE; ++step) {
        switch_t4a1r_line line;
        switch_t4a1r_screen_line(step, &r, &line);
        const std::string text = text_of(line);
        EXPECT_EQ(text.size(), (size_t)SWITCH_DIAG_LINE_MAX) << step;
        EXPECT_LT(line.row, SWITCH_T4A1R_LINE_ROWS) << step;
        for (char c : text) {
            EXPECT_TRUE((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || std::strchr(" .:-=/()_?", c)) << step << " " << (int)c;
        }
    }
}

TEST(T4a1rScreen, TheCompleteLineSaysReadyOnlyWithNoBitAndNeverPromisesSafety)
{
    Fake f;
    auto r = run(f);
    switch_t4a1r_line line;
    switch_t4a1r_screen_line(SWITCH_T4A1R_STEP_COMPLETE, &r, &line);
    EXPECT_NE(text_of(line).find("CHECKS HELD HERE. NOT A SAFETY GUARANTEE"), std::string::npos);
    EXPECT_FALSE(line.bad);
    Fake g;
    g.value[T4A1R_WDT0_CONFIG] = 0x785;
    r = run(g);
    switch_t4a1r_screen_line(SWITCH_T4A1R_STEP_COMPLETE, &r, &line);
    EXPECT_NE(text_of(line).find("T4A1 NOT READY"), std::string::npos);
    EXPECT_TRUE(line.bad);
}

TEST(T4a1rScreen, EveryFailureColoursItsLineRed)
{
    Fake f;
    f.tmrus_percent = 50;
    f.value[T4A1R_TMR5_PTV] = 1;
    f.slow_reg = T4A1R_WDT0_STATUS;
    f.slow_reg_ticks = 30000;
    const auto r = run(f);
    for (unsigned phase : {(unsigned)T4A1R_PHASE_CALIBRATE, (unsigned)T4A1R_PHASE_LATENCY, (unsigned)T4A1R_PHASE_WORDS}) {
        switch_t4a1r_line line;
        switch_t4a1r_screen_line(SWITCH_T4A1R_STEP_DONE(phase), &r, &line);
        EXPECT_TRUE(line.bad) << phase;
    }
}

TEST(T4a1rScreen, ARepeatThatFoundAChangeIsRed)
{
    Fake f;
    f.changing_reg = T4A1R_WDT0_STATUS;
    f.changes_after_round = 2;
    const auto r = run(f);
    switch_t4a1r_line line;
    switch_t4a1r_screen_line(SWITCH_T4A1R_STEP_DONE(T4A1R_PHASE_REPEAT), &r, &line);
    EXPECT_TRUE(line.bad);
}

TEST(T4a1rBounds, ACounterThatFreezesInTheRoundWaitEndsTheRunAtTheLimit)
{
    Fake f;
    f.freeze_at_step = (int)SWITCH_T4A1R_STEP_BEGIN(T4A1R_PHASE_REPEAT);
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1R_TIME_LIMIT);
    EXPECT_LT(r.rounds_done, SWITCH_T4A1R_ROUNDS);
}

TEST(T4a1rBounds, NoStepBeginsAfterAStopThatCameFromTheClock)
{
    Fake f;
    f.frequency = 24000000;
    run(f);
    std::vector<unsigned> want = {SWITCH_T4A1R_STEP_START, SWITCH_T4A1R_STEP_BEGIN(T4A1R_PHASE_CLOCKS),
                                  SWITCH_T4A1R_STEP_DONE(T4A1R_PHASE_CLOCKS), SWITCH_T4A1R_STEP_COMPLETE};
    EXPECT_EQ(f.steps, want);
}
