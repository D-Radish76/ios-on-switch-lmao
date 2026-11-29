// T4-A1's logic on the host: the allowlist, the order and readback of the writes, the clock checks before any write, the wait
// bounds, the stop sequence after every kind of end, STOP_FAILED and the screen lines. The model is a TMRUS and a CNTPCT that
// advance with every access, timer 5, and WDT0 with no expiry action.
#include <gtest/gtest.h>

#include <algorithm>
#include <csetjmp>
#include <functional>

#include <set>
#include <string>
#include <utility>
#include <vector>

extern "C" {
#include "../t4a1.h"
#include "../t4a1_report.h"
}

namespace {
constexpr uint64_t kHz = 19200000;
constexpr uint64_t kMs = kHz / 1000;

enum class Tmrus { Normal, FrozenAfterStart, BackwardsAfterStart, FrozenAlways, BackwardsAlways };

struct Fake {
    uint64_t now = 0;
    uint64_t frequency = kHz;
    uint64_t read_ticks = 100;
    uint64_t read_ticks_after_start = 100;
    uint64_t write_ticks = 100;
    uint64_t show_ticks = 100 * kMs;
    unsigned tmrus_percent = 100;
    Tmrus tmrus_mode = Tmrus::Normal;
    uint32_t ptv5 = 0, ptv7 = 0, config = 0, status_extra = 0;
    bool armed = false, unlocked = false;
    uint64_t armed_at = 0;
    uint32_t frozen_tmrus = 0;
    bool status_frozen = false, status_inactive = false, ignore_disable = false, ignore_ptv_zero = false;
    uint32_t armed_extra = 0;
    uint32_t count_start = SWITCH_T4A1_PERIOD;
    unsigned percent_after_start = 0;
    unsigned ignore_disable_count = 0;
    unsigned ops = 0, armed_tmrus_reads = 0, slow_armed_tmrus_read = 0;
    uint64_t slow_ticks = 0;
    std::function<void(unsigned, bool)> before_op, after_op;
    std::function<void(unsigned, switch_t4a1_result *)> on_show;
    uint32_t config_or_on_start = 0;
    bool all_ones_when_armed = false;
    bool ptv_readback_wrong = false, config_readback_wrong = false, all_ones_on_status = false;
    int refuse_step = -1;
    int jump_after_step = -1;
    uint64_t jump_ticks = 0;
    std::vector<std::pair<unsigned, uint32_t>> writes;
    std::vector<unsigned> steps;
    std::vector<switch_t4a1_result> seen;

    uint32_t tmrus() const
    {
        const uint32_t live = (uint32_t)(now * 5 / 96 * tmrus_percent / 100);
        switch (tmrus_mode) {
        case Tmrus::Normal:
            if (armed && percent_after_start)
                return frozen_tmrus + (uint32_t)((now - armed_at) * 5 / 96 * percent_after_start / 100);
            return live;
        case Tmrus::FrozenAlways: return 12345;
        case Tmrus::BackwardsAlways: return 0u - live;
        case Tmrus::FrozenAfterStart: return armed ? frozen_tmrus : live;
        case Tmrus::BackwardsAfterStart: return armed ? frozen_tmrus - (uint32_t)((now - armed_at) * 5 / 96) : live;
        }
        return live;
    }

    uint32_t status() const
    {
        if (all_ones_on_status || (all_ones_when_armed && armed))
            return 0xffffffffu;
        if (!armed)
            return status_extra;
        const uint64_t elapsed_us = (now - armed_at) * 5 / 96;
        const uint32_t done = status_frozen ? 0 : (uint32_t)(elapsed_us / SWITCH_T4A1_TICK_US);
        const uint32_t count = done >= count_start ? 0 : count_start - done;
        return (status_inactive ? 0u : 1u) | count << 4 | status_extra | armed_extra;
    }

    uint32_t read(unsigned reg)
    {
        if (before_op)
            before_op(++ops, false);
        else
            ++ops;
        now += armed ? read_ticks_after_start : read_ticks;
        if (armed && reg == T4A1_TMRUS && ++armed_tmrus_reads == slow_armed_tmrus_read)
            now += slow_ticks;
        const uint32_t value = read_value(reg);
        if (after_op)
            after_op(ops, false);
        return value;
    }

    uint32_t read_value(unsigned reg)
    {
        switch (reg) {
        case T4A1_TMRUS: return tmrus();
        case T4A1_TMR5_PTV: return ptv5 ^ (ptv_readback_wrong && ptv5 ? 1u : 0u);
        case T4A1_TMR7_PTV: return ptv7;
        case T4A1_WDT0_CONFIG: return config ^ (config_readback_wrong && config ? 1u : 0u);
        case T4A1_WDT0_STATUS: return status();
        default: return 0xdeadbeefu;
        }
    }

    void write(unsigned reg, uint32_t value)
    {
        if (before_op)
            before_op(++ops, true);
        else
            ++ops;
        write_effect(reg, value);
        if (after_op)
            after_op(ops, true);
    }

    void write_effect(unsigned reg, uint32_t value)
    {
        now += write_ticks;
        writes.emplace_back(reg, value);
        if (reg == T4A1_TMR5_PTV) {
            if (!(value == 0 && ignore_ptv_zero))
                ptv5 = value;
        } else if (reg == T4A1_WDT0_CONFIG) {
            config = value;
        } else if (reg == T4A1_WDT0_UNLOCK) {
            unlocked = value == SWITCH_T4A1_UNLOCK_WORD;
        } else if (reg == T4A1_WDT0_COMMAND) {
            if (value == SWITCH_T4A1_START_WORD && ptv5 && config) {
                armed = true;
                config |= config_or_on_start;
                armed_at = now;
                frozen_tmrus = tmrus();
            } else if (value == SWITCH_T4A1_DISABLE_WORD && unlocked && !ignore_disable) {
                if (ignore_disable_count)
                    --ignore_disable_count;
                else
                    armed = false;
            }
        }
    }

    int show(unsigned step, const switch_t4a1_result *result)
    {
        steps.push_back(step);
        if (on_show)
            on_show(step, const_cast<switch_t4a1_result *>(result));
        seen.push_back(*result);
        now += show_ticks;
        if ((int)step == jump_after_step)
            now += jump_ticks;
        return (int)step != refuse_step;
    }
};

uint32_t io_read(void *c, unsigned reg) { return static_cast<Fake *>(c)->read(reg); }
void io_write(void *c, unsigned reg, uint32_t v) { static_cast<Fake *>(c)->write(reg, v); }
int io_show(void *c, unsigned step, const switch_t4a1_result *r) { return static_cast<Fake *>(c)->show(step, r); }
uint64_t io_ticks(void *c) { return static_cast<Fake *>(c)->now; }
uint64_t io_frequency(void *c) { return static_cast<Fake *>(c)->frequency; }

switch_t4a1_result run(Fake &f, bool with_show = true)
{
    switch_t4a1_io io = {&f, io_read, io_write, with_show ? io_show : nullptr, io_ticks, io_frequency};
    switch_t4a1_result result;
    switch_t4a1_run(&io, &result);
    return result;
}

using Write = std::pair<unsigned, uint32_t>;
const std::vector<Write> kReviewed = {
    {T4A1_TMR5_PTV, SWITCH_T4A1_PTV_WORD},        {T4A1_WDT0_CONFIG, SWITCH_T4A1_CONFIG_WORD},
    {T4A1_WDT0_COMMAND, SWITCH_T4A1_START_WORD},  {T4A1_WDT0_UNLOCK, SWITCH_T4A1_UNLOCK_WORD},
    {T4A1_WDT0_COMMAND, SWITCH_T4A1_DISABLE_WORD}, {T4A1_TMR5_PTV, SWITCH_T4A1_ZERO_WORD},
};

void expect_only_reviewed(const Fake &f)
{
    for (const auto &w : f.writes) {
        EXPECT_NE(std::find(kReviewed.begin(), kReviewed.end(), w), kReviewed.end()) << w.first << " " << w.second;
        if (w.first == T4A1_WDT0_CONFIG) {
            EXPECT_EQ(w.second & SWITCH_T4A1_ACTION_BITS, 0u);
        }
    }
}

void expect_stopped(const Fake &f, const switch_t4a1_result &r)
{
    EXPECT_FALSE(f.armed);
    EXPECT_EQ(f.ptv5, 0u);
    EXPECT_EQ(r.timer, (r.issued & (1u << T4A1_W_START)) ? (unsigned)T4A1_TIMER_STOPPED : (unsigned)T4A1_TIMER_UNTOUCHED);
    EXPECT_TRUE(r.stop_ran);
}
} // namespace

TEST(T4a1Allowlist, OnlyTheSixReviewedPairsMayBeWritten)
{
    std::set<Write> allowed;
    for (unsigned reg = 0; reg < T4A1_REG_COUNT + 3; ++reg) {
        for (uint32_t value : {0u, 1u, 2u, 3u, 0x785u, 0x1785u, 0x2785u, 0x4785u, 0x8785u, 0xf785u, 0xf000u, 0xc003d090u, 0xc45au,
                               0xffffffffu, 0x80000000u, 0x4003d090u, 0xc003d091u})
            if (switch_t4a1_may_write(reg, value))
                allowed.emplace(reg, value);
    }
    const std::set<Write> reviewed(kReviewed.begin(), kReviewed.end());
    EXPECT_TRUE(allowed == reviewed);
}

TEST(T4a1Allowlist, NoConfigValueWithAnExpiryActionBitIsWritable)
{
    for (uint32_t bits = 0; bits < 16; ++bits)
        for (uint32_t base : {0x785u, 0u, 0xffu})
            if ((bits << 12) & SWITCH_T4A1_ACTION_BITS) {
                EXPECT_FALSE(switch_t4a1_may_write(T4A1_WDT0_CONFIG, base | bits << 12));
            }
    EXPECT_EQ(SWITCH_T4A1_CONFIG_WORD & SWITCH_T4A1_ACTION_BITS, 0u);
}

TEST(T4a1Allowlist, ReadsAreFiveRegistersAtWidth32)
{
    for (unsigned reg = 0; reg < T4A1_REG_COUNT + 3; ++reg) {
        EXPECT_EQ(switch_t4a1_may_read(reg, 32), reg < T4A1_READABLE_COUNT) << reg;
        EXPECT_FALSE(switch_t4a1_may_read(reg, 16));
        EXPECT_FALSE(switch_t4a1_may_read(reg, 8));
        EXPECT_FALSE(switch_t4a1_may_read(reg, 64));
    }
}

TEST(T4a1Time, FrequencyOtherThan19200000GivesNoTime)
{
    EXPECT_EQ(switch_t4a1_ms_ticks(kHz, 10), 192000u);
    EXPECT_EQ(switch_t4a1_ms_ticks(kHz + 1, 10), 0u);
    EXPECT_EQ(switch_t4a1_ms_ticks(0, 10), 0u);
    EXPECT_EQ(switch_t4a1_ticks_us(kHz, kHz), 1000000u);
    EXPECT_EQ(switch_t4a1_ticks_us(kHz, 24000000), 0u);
}

TEST(T4a1Time, ReadCapComesFromTheCalibrationAndIsClamped)
{
    EXPECT_EQ(switch_t4a1_read_cap(1920, 192000, kHz), 1920u * 200);
    EXPECT_EQ(switch_t4a1_read_cap(2, 200000, kHz), 384u);
    EXPECT_EQ(switch_t4a1_read_cap(1, 192000, kHz), 200u);
    EXPECT_EQ(switch_t4a1_read_cap(1430, 192000, kHz), 286000u);
    EXPECT_EQ(switch_t4a1_read_cap(1, 192000 * 100, kHz), SWITCH_T4A1_CAP_MIN);
    EXPECT_EQ(switch_t4a1_read_cap(1, 192000 * 1000, kHz), 0u);
    EXPECT_EQ(switch_t4a1_read_cap(SWITCH_T4A1_CALIBRATE_READS, 19200, kHz), SWITCH_T4A1_CAP_MAX);
    EXPECT_EQ(switch_t4a1_read_cap(SWITCH_T4A1_CALIBRATE_READS, 192000, kHz), 200000u * 200);
    EXPECT_EQ(switch_t4a1_read_cap(0, 192000, kHz), 0u);
    EXPECT_EQ(switch_t4a1_read_cap(10, 0, kHz), 0u);
    EXPECT_EQ(switch_t4a1_read_cap(10, 192000, 1), 0u);
    EXPECT_EQ(switch_t4a1_read_cap(SWITCH_T4A1_CALIBRATE_READS + 1, 192000, kHz), 0u);
}

TEST(T4a1Time, ClocksAgreeWithinFiftyPermille)
{
    EXPECT_EQ(SWITCH_T4A1_AGREE_PERMILLE, 50u);
    EXPECT_TRUE(switch_t4a1_clocks_agree(500000, 500000));
    EXPECT_TRUE(switch_t4a1_clocks_agree(475000, 500000));
    EXPECT_TRUE(switch_t4a1_clocks_agree(525000, 500000));
    EXPECT_FALSE(switch_t4a1_clocks_agree(474999, 500000));
    EXPECT_FALSE(switch_t4a1_clocks_agree(525001, 500000));
    EXPECT_TRUE(switch_t4a1_clocks_agree(9500, 10000));
    EXPECT_FALSE(switch_t4a1_clocks_agree(9499, 10000));
    EXPECT_TRUE(switch_t4a1_clocks_agree(10500, 10000));
    EXPECT_FALSE(switch_t4a1_clocks_agree(10501, 10000));
    EXPECT_TRUE(switch_t4a1_clocks_agree(100000, 100001));
    EXPECT_FALSE(switch_t4a1_clocks_agree(375000, 500000));
    EXPECT_FALSE(switch_t4a1_clocks_agree(625000, 500000));
    EXPECT_FALSE(switch_t4a1_clocks_agree(UINT64_MAX, 500000));
    EXPECT_FALSE(switch_t4a1_clocks_agree(0, 500000));
    EXPECT_FALSE(switch_t4a1_clocks_agree(500000, 0));
}

TEST(T4a1Run, ACountThatFallsPassesAndTheTimerIsStopped)
{
    Fake f;
    const auto r = run(f);
    EXPECT_EQ(r.stop, 0);
    EXPECT_EQ(r.evidence, (unsigned)T4A1_EVIDENCE_COUNT_DECREASED);
    EXPECT_LT(SWITCH_T4A1_STS_COUNT(r.status1), SWITCH_T4A1_STS_COUNT(r.status0));
    EXPECT_TRUE(f.writes == kReviewed);
    EXPECT_EQ(r.mismatched, 0u);
    EXPECT_GE(r.interval_tmrus_us, SWITCH_T4A1_TARGET_US);
    expect_stopped(f, r);
    expect_only_reviewed(f);
}

TEST(T4a1Run, EveryStepIsShownBeforeItsWork)
{
    Fake f;
    run(f);
    std::vector<unsigned> expected;
    for (unsigned s = 0; s <= SWITCH_T4A1_STEP_COMPLETE; ++s)
        expected.push_back(s);
    EXPECT_TRUE(f.steps == expected);
    for (unsigned phase : {(unsigned)T4A1_PHASE_PTV, (unsigned)T4A1_PHASE_CONFIG, (unsigned)T4A1_PHASE_START}) {
        const auto &before = f.seen[SWITCH_T4A1_STEP_BEGIN(phase)];
        EXPECT_FALSE(before.issued & (1u << phase)) << "a write was sent before its line was shown";
    }
    EXPECT_EQ(f.seen[SWITCH_T4A1_STEP_BEGIN(T4A1_PHASE_PTV)].writes, 0u);
}

TEST(T4a1Run, WithoutAScreenEveryStepCountsAsShown)
{
    Fake f;
    EXPECT_EQ(run(f, false).stop, 0);
}

TEST(T4a1Run, TheReadCapIsDerivedAndNotSixtyFour)
{
    Fake f;
    const auto r = run(f);
    EXPECT_GT(r.read_cap, 64u);
    EXPECT_EQ(r.read_cap, switch_t4a1_read_cap(r.calibrate_reads, (uint64_t)r.calibrate_cnt_us * 96 / 5, kHz) );
    Fake slow;
    slow.read_ticks = slow.read_ticks_after_start = 100000;
    const auto s = run(slow);
    EXPECT_LT(s.calibrate_reads, r.calibrate_reads);
    EXPECT_LT(s.read_cap, r.read_cap);
    EXPECT_NE(s.read_cap, 64u);
}

TEST(T4a1Clocks, EveryRefusalHappensBeforeAnyWrite)
{
    {
        Fake f; f.frequency = 24000000;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_CLOCK);
        EXPECT_TRUE(f.writes.empty());
        EXPECT_EQ(r.issued, 0u);
        EXPECT_FALSE(r.stop_ran);
    }
    {
        Fake f; f.tmrus_mode = Tmrus::FrozenAlways;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_TIME_MISMATCH);
        EXPECT_TRUE(f.writes.empty());
    }
    {
        Fake f; f.tmrus_mode = Tmrus::BackwardsAlways;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_CLOCK);
        EXPECT_TRUE(f.writes.empty());
    }
    for (unsigned percent : {50u, 70u, 130u, 200u}) {
        Fake f; f.tmrus_percent = percent;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_TIME_MISMATCH) << percent;
        EXPECT_TRUE(f.writes.empty()) << percent;
    }
    for (unsigned percent : {94u, 106u}) {
        Fake f; f.tmrus_percent = percent;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_TIME_MISMATCH) << percent;
        EXPECT_TRUE(f.writes.empty()) << percent;
    }
    for (unsigned percent : {96u, 100u, 104u}) {
        Fake f; f.tmrus_percent = percent;
        EXPECT_EQ(run(f).stop, 0) << percent;
    }
}

TEST(T4a1Clocks, ACounterThatNeverReachesTheWindowEndsTheCalibration)
{
    Fake f;
    f.read_ticks = 0;
    f.show_ticks = 0;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_CLOCK);
    EXPECT_TRUE(f.writes.empty());
    EXPECT_LE(r.reads, SWITCH_T4A1_CALIBRATE_READS + 2);
    EXPECT_GE(r.reads, SWITCH_T4A1_CALIBRATE_READS);
}

TEST(T4a1Precheck, AnyNonZeroWordStopsBeforeTheFirstWrite)
{
    for (int which = 0; which < 4; ++which) {
        Fake f;
        (which == 0 ? f.ptv7 : which == 1 ? f.ptv5 : which == 2 ? f.config : f.status_extra) = 0x40;
        if (which == 3)
            f.status_extra = 0x40;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_BUSY) << which;
        EXPECT_TRUE(f.writes.empty()) << which;
        EXPECT_FALSE(r.stop_ran) << which;
        EXPECT_NE(r.before[which], 0u) << which;
    }
}

TEST(T4a1Writes, APtvThatDoesNotReadBackStopsBeforeConfigAndStillStops)
{
    Fake f;
    f.ptv_readback_wrong = true;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_READBACK);
    EXPECT_TRUE(r.mismatched & (1u << T4A1_W_PTV));
    for (const auto &w : f.writes) {
        EXPECT_FALSE(w.first == T4A1_WDT0_COMMAND && w.second == SWITCH_T4A1_START_WORD);
    }
    EXPECT_FALSE(r.issued & (1u << T4A1_W_CONFIG));
    EXPECT_FALSE(r.issued & (1u << T4A1_W_START));
    EXPECT_EQ(f.config, 0u);
    EXPECT_TRUE(r.stop_ran);
    expect_only_reviewed(f);
}

TEST(T4a1Writes, AConfigThatDoesNotReadBackNeverStarts)
{
    Fake f;
    f.config_readback_wrong = true;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_READBACK);
    EXPECT_FALSE(r.issued & (1u << T4A1_W_START));
    EXPECT_FALSE(f.armed);
    EXPECT_EQ(r.timer, (unsigned)T4A1_TIMER_UNTOUCHED);
    EXPECT_TRUE(r.stop_ran);
}

TEST(T4a1Wait, AFrozenTmrusEndsAtTheDeadlineAndTheStopRuns)
{
    Fake f;
    f.tmrus_mode = Tmrus::FrozenAfterStart;
    f.read_ticks_after_start = 120;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_WAIT);
    EXPECT_LT(r.wait_reads, r.read_cap);
    EXPECT_GE(r.interval_cnt_us, 2000000u);
    expect_stopped(f, r);
}

TEST(T4a1Wait, TheReadCapEndsAWaitThatTheClockCannotBound)
{
    Fake f;
    f.tmrus_mode = Tmrus::FrozenAfterStart;
    f.read_ticks_after_start = 0;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_WAIT);
    EXPECT_EQ(r.wait_reads, r.read_cap);
    expect_stopped(f, r);
}

TEST(T4a1Wait, AReadRateThatDriftsAwayFromTheCalibrationIsToleratedUpToAboutThreeTimesFaster)
{
    for (uint64_t ticks : {100u, 90u, 60u, 40u, 34u}) {
        Fake f;
        f.read_ticks_after_start = ticks;
        const auto r = run(f);
        EXPECT_EQ(r.stop, 0) << ticks;
        EXPECT_LT(r.wait_reads, r.read_cap) << ticks;
    }
    for (uint64_t ticks : {200u, 400u}) {
        Fake f;
        f.read_ticks_after_start = ticks;
        EXPECT_EQ(run(f).stop, 0) << ticks;
    }
}

TEST(T4a1Wait, AReadRateMoreThanFourTimesFasterEndsTheWaitEarlyAndStopsTheTimer)
{
    for (uint64_t ticks : {20u, 10u, 5u}) {
        Fake f;
        f.read_ticks_after_start = ticks;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_WAIT) << ticks;
        EXPECT_EQ(r.wait_reads, r.read_cap) << ticks;
        EXPECT_LT(r.interval_cnt_us, 2000000u) << ticks;
        expect_stopped(f, r);
    }
}

TEST(T4a1Wait, ATmrusThatRunsBackwardsEndsTheWaitAsAClockFault)
{
    Fake f;
    f.tmrus_mode = Tmrus::BackwardsAfterStart;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_CLOCK);
    expect_stopped(f, r);
}

TEST(T4a1Wait, ASlowTmrusAfterStartIsAMismatchOrAWaitFault)
{
    Fake f;
    f.tmrus_mode = Tmrus::FrozenAfterStart;
    f.read_ticks_after_start = 1000;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_WAIT);
    EXPECT_LT(r.interval_tmrus_us, SWITCH_T4A1_TARGET_US);
}

TEST(T4a1Wait, ATmrusAtAnotherRateAfterStartIsAMismatch)
{
    for (unsigned percent : {50u, 200u}) {
        Fake f;
        f.percent_after_start = percent;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_TIME_MISMATCH) << percent;
        EXPECT_EQ(r.evidence, (unsigned)T4A1_EVIDENCE_NONE);
        expect_stopped(f, r);
    }
}

TEST(T4a1Writes, AnActionBitThatAppearsAfterStartStopsTheRun)
{
    for (uint32_t bit : {1u << 12, 1u << 13, 1u << 14, 1u << 15}) {
        Fake f;
        f.config_or_on_start = bit;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_READBACK) << bit;
        EXPECT_EQ(r.evidence, (unsigned)T4A1_EVIDENCE_NONE);
        expect_stopped(f, r);
    }
}

TEST(T4a1Confirm, ACountAboveThePeriodIsNotAPass)
{
    Fake f;
    f.count_start = SWITCH_T4A1_PERIOD + 10;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_NOT_COUNTING);
    expect_stopped(f, r);
}

TEST(T4a1Confirm, ACountThatDoesNotFallIsNotAPass)
{
    Fake f;
    f.status_frozen = true;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_NOT_COUNTING);
    EXPECT_EQ(r.evidence, (unsigned)T4A1_EVIDENCE_NONE);
    expect_stopped(f, r);
}

TEST(T4a1Confirm, AnInactiveStatusIsNotAPass)
{
    Fake f;
    f.status_inactive = true;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_NOT_COUNTING);
    EXPECT_EQ(r.evidence, (unsigned)T4A1_EVIDENCE_NONE);
    expect_stopped(f, r);
}

TEST(T4a1Confirm, AnExpiryFieldBeforeTheFirstPeriodIsEarlyExpiry)
{
    Fake f;
    f.armed_extra = 1u << 12;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_EARLY_EXPIRY);
    EXPECT_EQ(r.evidence, (unsigned)T4A1_EVIDENCE_NONE);
    expect_stopped(f, r);
}

TEST(T4a1Confirm, AllOnesIsABusAnswerAndNotRegisterState)
{
    Fake f;
    f.all_ones_on_status = true;
    const auto before = run(f);
    EXPECT_EQ(before.stop, SWITCH_T4A1_STOP_ALL_ONES);
    EXPECT_TRUE(f.writes.empty());
    Fake g;
    g.all_ones_when_armed = true;
    const auto after = run(g);
    EXPECT_EQ(after.stop, SWITCH_T4A1_STOP_ALL_ONES);
    EXPECT_EQ(after.evidence, (unsigned)T4A1_EVIDENCE_NONE);
    EXPECT_TRUE(after.stop_ran);
    expect_only_reviewed(g);
}

TEST(T4a1Stop, ADisableThatDoesNotTakeIsStopFailedAndTheTimerStaysMaybeCounting)
{
    Fake f;
    f.ignore_disable = true;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_STOP_FAILED);
    EXPECT_EQ(r.timer, (unsigned)T4A1_TIMER_MAYBE_COUNTING);
    EXPECT_TRUE(r.stop_ran);
    EXPECT_NE(r.stop_status & SWITCH_T4A1_STS_ACTIVE, 0u);
}

TEST(T4a1Stop, APtvThatStaysNonZeroIsStopFailed)
{
    Fake f;
    f.ignore_ptv_zero = true;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_STOP_FAILED);
    EXPECT_NE(r.stop_ptv, 0u);
    EXPECT_NE(r.timer, (unsigned)T4A1_TIMER_STOPPED);
}

TEST(T4a1Stop, StopFailedOverridesAnEarlierStopCode)
{
    Fake f;
    f.status_frozen = true;
    f.ignore_disable = true;
    EXPECT_EQ(run(f).stop, SWITCH_T4A1_STOP_FAILED);
}

TEST(T4a1Stop, ARefusedLineAtAnyStepStopsTheRunAndTheStopRunsIfAnythingWasSent)
{
    for (unsigned step = 0; step <= SWITCH_T4A1_STEP_COMPLETE; ++step) {
        Fake f;
        f.refuse_step = (int)step;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_NOT_SHOWN) << step;
        EXPECT_EQ(r.stop_ran, r.issued != 0) << step;
        if (r.issued)
            expect_stopped(f, r);
        else
            EXPECT_TRUE(f.writes.empty()) << step;
        expect_only_reviewed(f);
    }
}

TEST(T4a1Stop, TheArmedLimitEndsTheRunAndTheStopRuns)
{
    Fake f;
    f.jump_after_step = SWITCH_T4A1_STEP_DONE(T4A1_PHASE_START);
    f.jump_ticks = 6000 * kMs;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_ARMED_TIME);
    expect_stopped(f, r);
}

TEST(T4a1Stop, TheArmedLimitDoesNotApplyBeforeStart)
{
    Fake f;
    f.jump_after_step = SWITCH_T4A1_STEP_BEGIN(T4A1_PHASE_PRECHECK);
    f.jump_ticks = 6000 * kMs;
    EXPECT_EQ(run(f).stop, 0);
}

TEST(T4a1Report, EveryStepHasAFullWidthLineOnTheScreenRows)
{
    Fake f;
    run(f);
    for (unsigned step = 0; step <= SWITCH_T4A1_STEP_COMPLETE; ++step) {
        switch_t4a1_line line;
        switch_t4a1_screen_line(step, &f.seen.back(), &line);
        EXPECT_EQ(line.text.length, SWITCH_DIAG_LINE_MAX) << step;
        EXPECT_LT(line.row, SWITCH_T4A1_LINE_ROWS) << step;
    }
}

TEST(T4a1Report, AFailedStopIsRedAndTellsThePersonToHoldPower)
{
    Fake f;
    f.ignore_disable = true;
    const auto r = run(f);
    switch_t4a1_line line;
    switch_t4a1_screen_line(SWITCH_T4A1_STEP_DONE(T4A1_PHASE_STOP), &r, &line);
    EXPECT_TRUE(line.bad);
    EXPECT_NE(std::string(line.text.text).find("HOLD POWER"), std::string::npos);
    switch_t4a1_screen_line(SWITCH_T4A1_STEP_COMPLETE, &r, &line);
    EXPECT_TRUE(line.bad);
}

TEST(T4a1Report, APassIsWhiteAndAFailureIsRed)
{
    Fake f;
    const auto pass = run(f);
    switch_t4a1_line line;
    switch_t4a1_screen_line(SWITCH_T4A1_STEP_COMPLETE, &pass, &line);
    EXPECT_FALSE(line.bad);
    EXPECT_NE(std::string(line.text.text).find("PASS:"), std::string::npos);
    Fake g2;
    g2.status_frozen = true;
    const auto fail = run(g2);
    switch_t4a1_screen_line(SWITCH_T4A1_STEP_COMPLETE, &fail, &line);
    EXPECT_TRUE(line.bad);
    EXPECT_EQ(std::string(line.text.text).find("PASS:"), std::string::npos);
}

namespace {
bool armed_write(const Write &w)
{
    return w == Write(T4A1_TMR5_PTV, SWITCH_T4A1_PTV_WORD) || w == Write(T4A1_WDT0_CONFIG, SWITCH_T4A1_CONFIG_WORD) ||
           w == Write(T4A1_WDT0_COMMAND, SWITCH_T4A1_START_WORD);
}

void expect_no_arming_write_after_the_first_stop_write(const Fake &f)
{
    bool stopping = false;
    for (const auto &w : f.writes) {
        if (w == Write(T4A1_WDT0_UNLOCK, SWITCH_T4A1_UNLOCK_WORD))
            stopping = true;
        if (stopping) {
            EXPECT_FALSE(armed_write(w)) << w.first << " " << w.second;
        }
    }
}

unsigned count_writes(const Fake &f, const Write &which)
{
    return (unsigned)std::count(f.writes.begin(), f.writes.end(), which);
}

jmp_buf *trap_target;

struct Trapped {
    bool trapped;
    unsigned exception;
};

/* Runs until the trap fires on MMIO operation number `at` (before its effect, or after it), then calls the exception hook the
 * way the vector handler does, with the trap disarmed. */
Trapped run_with_exception(Fake &f, unsigned at, bool after_effect)
{
    jmp_buf target;
    trap_target = &target;
    auto trap = [at](unsigned op, bool) {
        if (op == at)
            longjmp(*trap_target, 1);
    };
    (after_effect ? f.after_op : f.before_op) = trap;
    switch_t4a1_io io = {&f, io_read, io_write, io_show, io_ticks, io_frequency};
    switch_t4a1_result result;
    if (setjmp(target) == 0) {
        switch_t4a1_run(&io, &result);
        return {false, T4A1_EXC_NOTHING};
    }
    f.before_op = nullptr;
    f.after_op = nullptr;
    return {true, switch_t4a1_exception_stop()};
}

} // namespace

namespace {
struct Ops {
    unsigned total = 0, first_write = 0, start = 0;
};

Ops measure_clean_run()
{
    Ops ops;
    Fake f;
    f.before_op = [&ops](unsigned op, bool is_write) {
        if (is_write && !ops.first_write)
            ops.first_write = op;
    };
    Fake g;
    g.before_op = [&g, &ops](unsigned op, bool is_write) {
        if (is_write && g.writes.size() == 2)
            ops.start = op;
    };
    run(f);
    run(g);
    ops.total = f.ops;
    return ops;
}

/* Every operation from just before the first write on, and a stride through the calibration and the wait, where thousands of
 * reads repeat the same step. */
std::vector<unsigned> exception_points(const Ops &ops)
{
    std::set<unsigned> at;
    for (unsigned op = ops.first_write - 3; op <= ops.first_write + 60; ++op)
        at.insert(op);
    for (unsigned op = ops.start - 6; op <= ops.start + 6; ++op)
        at.insert(op);
    for (unsigned op = ops.total - 12; op <= ops.total; ++op)
        at.insert(op);
    for (unsigned op = 1; op <= ops.total; op += 997)
        at.insert(op);
    return std::vector<unsigned>(at.begin(), at.end());
}
} // namespace

TEST(T4a1Exception, AnExceptionAtAnyMmioOperationStopsTheTimerOrHasNothingToStop)
{
    const Ops ops = measure_clean_run();
    EXPECT_GT(ops.total, 20u);
    for (unsigned at : exception_points(ops)) {
        for (bool after : {false, true}) {
            Fake f;
            const Trapped t = run_with_exception(f, at, after);
            EXPECT_TRUE(t.trapped) << at;
            expect_only_reviewed(f);
            expect_no_arming_write_after_the_first_stop_write(f);
            if (f.writes.empty()) {
                EXPECT_EQ(t.exception, (unsigned)T4A1_EXC_NOTHING) << at;
            } else if (at + 4 >= ops.total) {
                EXPECT_EQ(t.exception, (unsigned)T4A1_EXC_HALT) << at;
            } else {
                EXPECT_EQ(t.exception, (unsigned)T4A1_EXC_STOPPED) << at << " " << after;
                EXPECT_FALSE(f.armed) << at;
                EXPECT_EQ(f.ptv5, 0u) << at;
            }
        }
    }
}

TEST(T4a1Exception, JustBeforeAndJustAfterStartTheTimerEndsStopped)
{
    const unsigned start_op = measure_clean_run().start;
    EXPECT_GT(start_op, 0u);
    for (unsigned at : {start_op - 1, start_op, start_op + 1}) {
        for (bool after : {false, true}) {
            Fake f;
            const Trapped t = run_with_exception(f, at, after);
            EXPECT_EQ(t.exception, (unsigned)T4A1_EXC_STOPPED) << at;
            EXPECT_FALSE(f.armed) << at;
            EXPECT_EQ(f.ptv5, 0u) << at;
            EXPECT_LE(count_writes(f, Write(T4A1_WDT0_COMMAND, SWITCH_T4A1_START_WORD)), 1u);
        }
    }
}

TEST(T4a1Exception, AnExceptionInsideTheRunsOwnStopHaltsAndNeverReturnsToTheReset)
{
    const unsigned total = measure_clean_run().total;
    for (unsigned at = total - 4; at <= total; ++at) {
        Fake f;
        const Trapped t = run_with_exception(f, at, false);
        EXPECT_TRUE(t.trapped) << at;
        EXPECT_EQ(t.exception, (unsigned)T4A1_EXC_HALT) << at;
        expect_only_reviewed(f);
        expect_no_arming_write_after_the_first_stop_write(f);
    }
}

TEST(T4a1Exception, AnExceptionWhileTheHandlerStopsTheTimerHaltsWithoutTouchingTheBusAgain)
{
    const unsigned start_op = measure_clean_run().start;
    Fake f;
    jmp_buf run_target;
    jmp_buf handler_target;
    trap_target = &run_target;
    f.after_op = [start_op](unsigned op, bool) {
        if (op == start_op)
            longjmp(*trap_target, 1);
    };
    switch_t4a1_io io = {&f, io_read, io_write, io_show, io_ticks, io_frequency};
    switch_t4a1_result result;
    if (setjmp(run_target) == 0) {
        switch_t4a1_run(&io, &result);
        EXPECT_TRUE(false);
        return;
    }
    f.after_op = nullptr;
    trap_target = &handler_target;
    volatile unsigned nested = 99;
    volatile unsigned ops_at_nested = 0;
    volatile bool fired = false;
    f.before_op = [&](unsigned, bool is_write) {
        if (is_write && !fired) {
            fired = true;
            nested = switch_t4a1_exception_stop();
            ops_at_nested = f.ops;
            longjmp(*trap_target, 1);
        }
    };
    if (setjmp(handler_target) == 0)
        switch_t4a1_exception_stop();
    EXPECT_TRUE(fired);
    EXPECT_EQ(nested, (unsigned)T4A1_EXC_HALT_NO_DRAW);
    EXPECT_EQ(f.ops, ops_at_nested);
}

TEST(T4a1Exception, AStopThatTakesOnTheSecondAttemptRecovers)
{
    Fake f;
    f.ignore_disable_count = 1;
    const auto r = run(f);
    EXPECT_EQ(r.stop, 0);
    EXPECT_EQ(r.stop_attempts, 2u);
    EXPECT_TRUE(r.stop_confirmed);
    EXPECT_EQ(r.timer, (unsigned)T4A1_TIMER_STOPPED);
    EXPECT_TRUE(switch_t4a1_passed(&r));
    EXPECT_EQ(count_writes(f, Write(T4A1_WDT0_UNLOCK, SWITCH_T4A1_UNLOCK_WORD)), 2u);
    expect_no_arming_write_after_the_first_stop_write(f);
    expect_only_reviewed(f);
}

TEST(T4a1Exception, AStopThatTakesOnTheThirdAttemptRecoversAndNoFourthIsSent)
{
    Fake f;
    f.ignore_disable_count = 2;
    const auto r = run(f);
    EXPECT_EQ(r.stop_attempts, 3u);
    EXPECT_TRUE(r.stop_confirmed);
    EXPECT_EQ(count_writes(f, Write(T4A1_WDT0_UNLOCK, SWITCH_T4A1_UNLOCK_WORD)), 3u);
}

TEST(T4a1Exception, AConfirmedStopIsNeverSentAgain)
{
    Fake f;
    const auto r = run(f);
    EXPECT_EQ(r.stop_attempts, 1u);
    EXPECT_EQ(count_writes(f, Write(T4A1_WDT0_UNLOCK, SWITCH_T4A1_UNLOCK_WORD)), 1u);
    EXPECT_EQ(count_writes(f, Write(T4A1_WDT0_COMMAND, SWITCH_T4A1_DISABLE_WORD)), 1u);
    EXPECT_EQ(switch_t4a1_exception_stop(), (unsigned)T4A1_EXC_STOPPED);
    EXPECT_EQ(count_writes(f, Write(T4A1_WDT0_UNLOCK, SWITCH_T4A1_UNLOCK_WORD)), 1u);
}

TEST(T4a1Exception, EveryStopAttemptFailingIsStopFailedAfterThreeAttempts)
{
    Fake f;
    f.ignore_disable = true;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_STOP_FAILED);
    EXPECT_EQ(r.stop_attempts, SWITCH_T4A1_STOP_ATTEMPTS);
    EXPECT_FALSE(r.stop_confirmed);
    EXPECT_EQ(r.timer, (unsigned)T4A1_TIMER_MAYBE_COUNTING);
    EXPECT_FALSE(switch_t4a1_passed(&r));
    EXPECT_EQ(count_writes(f, Write(T4A1_WDT0_UNLOCK, SWITCH_T4A1_UNLOCK_WORD)), SWITCH_T4A1_STOP_ATTEMPTS);
    expect_no_arming_write_after_the_first_stop_write(f);
}

TEST(T4a1Exception, AnExceptionAfterAFailedRunStopHaltsAndTriesAgainOnlyBounded)
{
    Fake f;
    f.ignore_disable = true;
    run(f);
    const size_t before = f.writes.size();
    EXPECT_EQ(switch_t4a1_exception_stop(), (unsigned)T4A1_EXC_HALT);
    EXPECT_LE(f.writes.size() - before, 3u * SWITCH_T4A1_STOP_ATTEMPTS);
    EXPECT_EQ(switch_t4a1_exception_stop(), (unsigned)T4A1_EXC_HALT_NO_DRAW);
}

TEST(T4a1Exception, AnExceptionBeforeAnyWriteLeavesTheBusAlone)
{
    Fake f;
    switch_t4a1_io io = {&f, io_read, io_write, io_show, io_ticks, io_frequency};
    switch_t4a1_result result;
    f.refuse_step = SWITCH_T4A1_STEP_BEGIN(T4A1_PHASE_PTV);
    switch_t4a1_run(&io, &result);
    EXPECT_TRUE(f.writes.empty());
    EXPECT_EQ(switch_t4a1_exception_stop(), (unsigned)T4A1_EXC_NOTHING);
    EXPECT_TRUE(f.writes.empty());
}

TEST(T4a1Start, ARepeatedOrLateArmingWriteIsRefused)
{
    switch_t4a1_result r = {};
    for (unsigned w : {(unsigned)T4A1_W_PTV, (unsigned)T4A1_W_CONFIG, (unsigned)T4A1_W_START}) {
        EXPECT_EQ(switch_t4a1_arm_refused(&r, w), 0);
        switch_t4a1_result sent = {};
        sent.issued = 1u << w;
        EXPECT_EQ(switch_t4a1_arm_refused(&sent, w), SWITCH_T4A1_RESEND);
        switch_t4a1_result stopping = {};
        stopping.stopping = 1;
        EXPECT_EQ(switch_t4a1_arm_refused(&stopping, w), SWITCH_T4A1_RESEND);
        switch_t4a1_result stopped = {};
        stopped.stop = SWITCH_T4A1_WAIT;
        EXPECT_EQ(switch_t4a1_arm_refused(&stopped, w), SWITCH_T4A1_WAIT);
    }
    for (unsigned w : {(unsigned)T4A1_O_UNLOCK, (unsigned)T4A1_O_DISABLE, (unsigned)T4A1_O_PTV_ZERO}) {
        switch_t4a1_result held = {};
        held.stopping = 1;
        held.stop = SWITCH_T4A1_WAIT;
        held.issued = 0xffu;
        EXPECT_EQ(switch_t4a1_arm_refused(&held, w), 0);
    }
}

TEST(T4a1Start, AStartThatIsAlreadyMarkedSentIsRefusedAtRunTimeAndNotWritten)
{
    Fake f;
    f.on_show = [](unsigned step, switch_t4a1_result *r) {
        if (step == SWITCH_T4A1_STEP_BEGIN(T4A1_PHASE_START))
            r->issued |= 1u << T4A1_W_START;
    };
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_RESEND);
    EXPECT_EQ(count_writes(f, Write(T4A1_WDT0_COMMAND, SWITCH_T4A1_START_WORD)), 0u);
    EXPECT_FALSE(switch_t4a1_passed(&r));
    EXPECT_FALSE(f.armed);
    EXPECT_EQ(f.ptv5, 0u);
    EXPECT_TRUE(r.stop_confirmed);
}

TEST(T4a1Start, AnArmingWriteWhileTheStopIsUnderWayIsRefusedAndNotWritten)
{
    for (unsigned phase : {(unsigned)T4A1_PHASE_PTV, (unsigned)T4A1_PHASE_CONFIG, (unsigned)T4A1_PHASE_START}) {
        Fake f;
        f.on_show = [phase](unsigned step, switch_t4a1_result *r) {
            if (step == SWITCH_T4A1_STEP_BEGIN(phase))
                r->stopping = 1;
        };
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_RESEND) << phase;
        EXPECT_EQ(count_writes(f, Write(T4A1_WDT0_COMMAND, SWITCH_T4A1_START_WORD)), 0u) << phase;
    }
}

TEST(T4a1Start, StartIsSentOnceInEveryRun)
{
    for (int variant = 0; variant < 4; ++variant) {
        Fake f;
        f.ignore_disable_count = (unsigned)variant;
        run(f);
        EXPECT_LE(count_writes(f, Write(T4A1_WDT0_COMMAND, SWITCH_T4A1_START_WORD)), 1u);
        EXPECT_LE(count_writes(f, Write(T4A1_TMR5_PTV, SWITCH_T4A1_PTV_WORD)), 1u);
        EXPECT_LE(count_writes(f, Write(T4A1_WDT0_CONFIG, SWITCH_T4A1_CONFIG_WORD)), 1u);
    }
}

TEST(T4a1Wait, AReadPastTheDeadlineIsAFailedWaitEvenWhenTmrusReachedTheTarget)
{
    Fake f;
    f.slow_armed_tmrus_read = 2;
    f.slow_ticks = 2500 * kMs;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_WAIT);
    EXPECT_GE(r.interval_tmrus_us, SWITCH_T4A1_TARGET_US);
    EXPECT_EQ(r.evidence, (unsigned)T4A1_EVIDENCE_NONE);
    EXPECT_FALSE(switch_t4a1_passed(&r));
    expect_stopped(f, r);
}

TEST(T4a1Wait, TheArmedLimitIsJudgedOnEveryWaitRead)
{
    Fake f;
    f.slow_armed_tmrus_read = 1;
    f.slow_ticks = 4800 * kMs;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_ARMED_TIME);
    EXPECT_EQ(r.wait_reads, 1u);
    expect_stopped(f, r);
}

TEST(T4a1Confirm, AStatusBitOutsideActiveCountAndExpiryIsNotAPass)
{
    for (uint32_t bit : {0x2u, 0x4u, 0x8u, 0x4000u, 0x8000u, 0x10000u, 0x80000000u}) {
        Fake f;
        f.armed_extra = bit;
        const auto r = run(f);
        EXPECT_EQ(r.stop, SWITCH_T4A1_STATUS_BITS) << bit;
        EXPECT_FALSE(switch_t4a1_passed(&r)) << bit;
        expect_stopped(f, r);
    }
}

TEST(T4a1Report, AFailureToDrawTheFinalLineIsNeverAPass)
{
    Fake f;
    f.refuse_step = SWITCH_T4A1_STEP_COMPLETE;
    const auto r = run(f);
    EXPECT_EQ(r.stop, SWITCH_T4A1_NOT_SHOWN);
    EXPECT_EQ(r.evidence, (unsigned)T4A1_EVIDENCE_COUNT_DECREASED);
    EXPECT_FALSE(switch_t4a1_passed(&r));
    switch_t4a1_line line;
    switch_t4a1_screen_line(SWITCH_T4A1_STEP_COMPLETE, &r, &line);
    EXPECT_TRUE(line.bad);
}

TEST(T4a1Report, APassNeedsAConfirmedStopAndAStoppedTimer)
{
    Fake f;
    switch_t4a1_result r = run(f);
    EXPECT_TRUE(switch_t4a1_passed(&r));
    switch_t4a1_result a = r;
    a.stop_confirmed = 0;
    EXPECT_FALSE(switch_t4a1_passed(&a));
    switch_t4a1_result b = r;
    b.timer = T4A1_TIMER_MAYBE_COUNTING;
    EXPECT_FALSE(switch_t4a1_passed(&b));
    switch_t4a1_result c = r;
    c.stop = SWITCH_T4A1_WAIT;
    EXPECT_FALSE(switch_t4a1_passed(&c));
    switch_t4a1_result d = r;
    d.evidence = T4A1_EVIDENCE_NONE;
    EXPECT_FALSE(switch_t4a1_passed(&d));
}
