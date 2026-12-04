// C2's wait on the host: the loader arms WDT0 with the reset bit, parks the core, samples STATUS once a second and stops the timer
// at the cap. A reset of the model is a longjmp out of the run, because a real reset does not return either. Built with
// SWITCH_DIAG_T4A1 and SWITCH_DIAG_T4A3.
// The struct layouts below depend on the macros, so the test sets the same two the library is built with.
#ifndef SWITCH_DIAG_T4A3
#define SWITCH_DIAG_T4A3 1
#endif
#ifndef SWITCH_DIAG_T4A1
#define SWITCH_DIAG_T4A1 1
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <csetjmp>
#include <set>
#include <utility>
#include <vector>

extern "C" {
#include "../t4a1.h"
#include "../t4a1_report.h"
}

namespace {
constexpr uint64_t kHz = 19200000;
constexpr uint64_t kSecond = kHz;
constexpr uint64_t kEvent = 65536;
std::jmp_buf g_reset;

struct Fake {
    uint64_t now = 0;
    uint64_t frequency = kHz;
    uint64_t armed_at = 0;
    uint32_t ptv5 = 0, config = 0;
    bool armed = false, unlocked = false, ignore_disable = false, resets = true;
    uint32_t status_extra = 0;
    bool all_ones_when_armed = false, inactive = false;
    uint32_t count_override = 0;
    unsigned parks = 0, shows_after_start = 0, status_reads_armed = 0;
    int refuse_step = -1;
    uint64_t reset_ticks = 0;
    std::vector<std::pair<unsigned, uint32_t>> writes;
    std::vector<unsigned> steps;

    uint64_t elapsed_us() const { return (now - armed_at) * 5 / 96; }

    void maybe_reset()
    {
        if (armed && resets && (config & 0x8000u) && elapsed_us() >= 4 * 10 * 1000000ull) {
            reset_ticks = now - armed_at;
            std::longjmp(g_reset, 1);
        }
    }

    uint32_t status() const
    {
        if (!armed)
            return 0;
        if (all_ones_when_armed)
            return 0xffffffffu;
        const uint64_t ticks = elapsed_us() / SWITCH_T4A1_TICK_US;
        const uint32_t count = SWITCH_T4A1_PERIOD - (uint32_t)(ticks % SWITCH_T4A1_PERIOD);
        const uint32_t expiry = (uint32_t)std::min<uint64_t>(3, ticks / SWITCH_T4A1_PERIOD);
        return (inactive ? 0u : 1u) | (count_override ? count_override : count) << 4 | expiry << 12 | status_extra;
    }

    uint32_t read(unsigned reg)
    {
        now += 100;
        maybe_reset();
        switch (reg) {
        case T4A1_TMRUS: return (uint32_t)(now * 5 / 96);
        case T4A1_TMR5_PTV: return ptv5;
        case T4A1_TMR7_PTV: return 0;
        case T4A1_WDT0_CONFIG: return config;
        case T4A1_WDT0_STATUS:
            status_reads_armed += armed;
            return status();
        }
        return 0xdeadbeefu;
    }

    void write(unsigned reg, uint32_t value)
    {
        now += 100;
        maybe_reset();
        writes.emplace_back(reg, value);
        if (reg == T4A1_TMR5_PTV)
            ptv5 = value;
        else if (reg == T4A1_WDT0_CONFIG)
            config = value;
        else if (reg == T4A1_WDT0_UNLOCK)
            unlocked = value == SWITCH_T4A1_UNLOCK_WORD;
        else if (reg == T4A1_WDT0_COMMAND) {
            if (value == SWITCH_T4A1_START_WORD && ptv5 && config) {
                armed = true;
                armed_at = now;
            } else if (value == SWITCH_T4A1_DISABLE_WORD && unlocked && !ignore_disable)
                armed = false;
        }
    }

    void park()
    {
        ++parks;
        now += kEvent;
        maybe_reset();
    }

    int show(unsigned step)
    {
        steps.push_back(step);
        shows_after_start += armed && step > SWITCH_T4A1_STEP_BEGIN(T4A1_PHASE_CONFIRM);
        now += 2000000;
        return (int)step != refuse_step;
    }
};

uint32_t io_read(void *c, unsigned reg) { return static_cast<Fake *>(c)->read(reg); }
void io_write(void *c, unsigned reg, uint32_t v) { static_cast<Fake *>(c)->write(reg, v); }
int io_show(void *c, unsigned step, const switch_t4a1_result *) { return static_cast<Fake *>(c)->show(step); }
uint64_t io_ticks(void *c) { return static_cast<Fake *>(c)->now; }
uint64_t io_frequency(void *c) { return static_cast<Fake *>(c)->frequency; }
void io_park(void *c) { static_cast<Fake *>(c)->park(); }

struct Outcome {
    bool reset;
    switch_t4a1_result result;
};

Outcome run(Fake &f, bool with_park = true)
{
    switch_t4a1_io io = {&f, io_read, io_write, io_show, io_ticks, io_frequency, with_park ? io_park : nullptr};
    Outcome out{};
    if (setjmp(g_reset)) {
        out.reset = true;
        return out;
    }
    switch_t4a1_run(&io, &out.result);
    return out;
}

using Write = std::pair<unsigned, uint32_t>;
const std::vector<Write> kArm = {{T4A1_TMR5_PTV, SWITCH_T4A1_PTV_WORD}, {T4A1_WDT0_CONFIG, 0x8285u}, {T4A1_WDT0_COMMAND, 1u}};
const std::vector<Write> kStop = {{T4A1_WDT0_UNLOCK, SWITCH_T4A1_UNLOCK_WORD}, {T4A1_WDT0_COMMAND, SWITCH_T4A1_DISABLE_WORD}, {T4A1_TMR5_PTV, 0u}};
} // namespace

TEST(T4a3Words, ConfigIsTimer5Period40AndOnlyTheResetBit)
{
    EXPECT_EQ(SWITCH_T4A1_CONFIG_WORD, 0x8285u);
    EXPECT_EQ(SWITCH_T4A1_PERIOD, 40u);
    EXPECT_EQ(SWITCH_T4A1_CONFIG_WORD & SWITCH_T4A1_ACTION_BITS, 0x8000u);
}

TEST(T4a3Allowlist, OnlyTheSixPairsAndNoOtherActionBitsOrPeriod)
{
    std::set<Write> allowed;
    for (unsigned reg = 0; reg < T4A1_REG_COUNT + 2; ++reg)
        for (uint32_t value : {0u, 1u, 2u, 0x285u, 0x785u, 0x1285u, 0x2285u, 0x4285u, 0x8285u, 0x8785u, 0xf285u, 0xc003d090u, 0xc45au, 0xffffffffu})
            if (switch_t4a1_may_write(reg, value))
                allowed.emplace(reg, value);
    std::set<Write> reviewed(kArm.begin(), kArm.end());
    reviewed.insert(kStop.begin(), kStop.end());
    EXPECT_TRUE(allowed == reviewed);
}

TEST(T4a3Reset, TheConsoleResetsAtFortySecondsAfterArmingAndOnlyTheArmingWritesWereSent)
{
    Fake f;
    const Outcome out = run(f);
    ASSERT_TRUE(out.reset);
    EXPECT_TRUE(f.writes == kArm);
    EXPECT_TRUE(std::fabs(((double)f.reset_ticks / kSecond) - 40.0) <= 0.5);
}

TEST(T4a3Reset, TheScreenIsNotDrawnDuringTheWaitAndStatusIsReadOnceASecond)
{
    Fake f;
    run(f);
    EXPECT_EQ(f.shows_after_start, 0u);
    EXPECT_TRUE(std::fabs(((double)f.status_reads_armed) - 40.0) <= 3.0);
    EXPECT_LE(f.parks, 40 * kSecond / kEvent + 40);
}

TEST(T4a3NoReset, TheWaitEndsAtTheCapStopsTheTimerAndSaysNoReset)
{
    Fake f;
    f.resets = false;
    const Outcome out = run(f);
    ASSERT_FALSE(out.reset);
    const auto &r = out.result;
    EXPECT_EQ(r.stop, SWITCH_T4A1_NO_RESET);
    EXPECT_TRUE(std::fabs((r.wait_elapsed_us / 1e6) - 55.0) <= 0.2);
    EXPECT_EQ(r.expiry_max, 3u);
    EXPECT_TRUE(std::fabs(((double)r.wait_samples) - 55.0) <= 3.0);
    EXPECT_TRUE(r.stop_confirmed);
    EXPECT_EQ(r.timer, (unsigned)T4A1_TIMER_STOPPED);
    EXPECT_FALSE(f.armed);
    EXPECT_FALSE(switch_t4a1_passed(&r));
    std::vector<Write> expected = kArm;
    expected.insert(expected.end(), kStop.begin(), kStop.end());
    EXPECT_TRUE(f.writes == expected);
}

TEST(T4a3NoReset, ARunThatCannotStopTheTimerSaysSoAndDoesNotReset)
{
    Fake f;
    f.resets = false;
    f.ignore_disable = true;
    const Outcome out = run(f);
    EXPECT_EQ(out.result.stop, SWITCH_T4A1_STOP_FAILED);
    EXPECT_FALSE(out.result.stop_confirmed);
    EXPECT_EQ(out.result.stop_attempts, SWITCH_T4A1_STOP_ATTEMPTS);
}

TEST(T4a3Safety, ANonStandardCounterFrequencyWritesNothing)
{
    Fake f;
    f.frequency = 24000000;
    const Outcome out = run(f);
    EXPECT_NE(out.result.stop, 0);
    EXPECT_TRUE(f.writes.empty());
}

TEST(T4a3Safety, AStepThatWasNotDrawnArmsNothing)
{
    for (unsigned phase : {T4A1_PHASE_PTV, T4A1_PHASE_CONFIG, T4A1_PHASE_START}) {
        Fake f;
        f.refuse_step = (int)SWITCH_T4A1_STEP_BEGIN(phase);
        const Outcome out = run(f);
        EXPECT_FALSE(out.reset);
        EXPECT_EQ(out.result.stop, SWITCH_T4A1_NOT_SHOWN) << phase;
        EXPECT_FALSE(f.armed) << phase;
        for (const auto &w : f.writes)
            EXPECT_NE(w, (Write{T4A1_WDT0_COMMAND, 1u})) << phase;
    }
}

TEST(T4a3Safety, ANoParkRoutineEndsTheWaitAndStopsTheTimer)
{
    Fake f;
    f.resets = false;
    const Outcome out = run(f, false);
    EXPECT_EQ(out.result.stop, SWITCH_T4A1_CLOCK);
    EXPECT_TRUE(out.result.stop_confirmed);
    EXPECT_FALSE(f.armed);
}

TEST(T4a3Safety, AStatusBitOutsideTheKnownFieldsOrAllOnesStopsTheWaitEarly)
{
    {
        Fake f;
        f.resets = false;
        f.status_extra = 1u << 20;
        const Outcome out = run(f);
        EXPECT_EQ(out.result.stop, SWITCH_T4A1_STATUS_BITS);
        EXPECT_LT(out.result.wait_elapsed_us, 3000000u);
        EXPECT_TRUE(out.result.stop_confirmed);
    }
    {
        Fake f;
        f.resets = false;
        f.all_ones_when_armed = true;
        const Outcome out = run(f);
        EXPECT_EQ(out.result.stop, SWITCH_T4A1_STOP_ALL_ONES);
        EXPECT_LT(out.result.wait_elapsed_us, 3000000u);
    }
}

TEST(T4a3Safety, AnInactiveStatusOrACountAbovePeriod40StopsTheWaitAsNotCounting)
{
    for (int variant = 0; variant < 2; ++variant) {
        Fake f;
        f.resets = false;
        f.inactive = variant == 0;
        f.count_override = variant == 1 ? 41 : 0;
        const Outcome out = run(f);
        EXPECT_EQ(out.result.stop, SWITCH_T4A1_NOT_COUNTING);
        EXPECT_LT(out.result.wait_elapsed_us, 3000000u);
        EXPECT_TRUE(out.result.stop_confirmed);
    }
}

TEST(T4a3Screen, TheWaitLineSaysNoResetAndIsMarkedBad)
{
    Fake f;
    f.resets = false;
    const Outcome out = run(f);
    switch_t4a1_line line;
    switch_t4a1_screen_line(SWITCH_T4A1_STEP_DONE(T4A1_PHASE_CONFIRM), &out.result, &line);
    EXPECT_NE(std::string(line.text.text).find("NO RESET."), std::string::npos);
    EXPECT_NE(std::string(line.text.text).find("EXPIRY MAX 3"), std::string::npos);
    EXPECT_TRUE(line.bad);
    switch_t4a1_screen_line(SWITCH_T4A1_STEP_BEGIN(T4A1_PHASE_CONFIRM), &out.result, &line);
    EXPECT_NE(std::string(line.text.text).find("40 S"), std::string::npos);
    switch_t4a1_screen_line(SWITCH_T4A1_STEP_BEGIN(T4A1_PHASE_CONFIG), &out.result, &line);
    EXPECT_NE(std::string(line.text.text).find("00008285"), std::string::npos);
}
