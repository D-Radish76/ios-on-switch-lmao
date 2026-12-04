// T2-L: the prelude once and a fixed number of temperature passes, over T2's model. No image links it yet.
#include <gtest/gtest.h>

#include "t2_model.h"

extern "C" {
#include "../t2l.h"
}
#include "../../../../kits/SwitchFan/SwitchFanAllowlist.h"

using namespace t2model;

namespace {
constexpr switch_fan_control_limits kLimits = {{60000, 10000}, 15000, 3};

struct Rig2 {
    Model model;
    switch_t2_io io{&model, SWITCH_T2_TIMING_0_PIN, SWITCH_T2_TIMING_1_PIN, io_read, io_write, io_now};
    Rig2()
    {
        model.conversion_us = 20000;
        model.sensor = {{0xfe, 0x55}, {0x03, 0xc0}, {0x11, 0}, {0x12, 0}, {0x02, 0}, {0x01, 44}, {0x10, 0x80}, {0x00, 31}, {0x15, 0}};
        model.after_conversion = {{0x01, 44}, {0x10, 0x80}, {0x02, 0}};
    }
    switch_t2l_result run(unsigned passes = 5, uint32_t period_us = 1000000, uint32_t max_runtime_us = 60000000)
    {
        switch_t2l_result r;
        switch_t2l_run_with(&io, &kLimits, passes, period_us, max_runtime_us, &r);
        return r;
    }
};
}  // namespace

TEST(T2l, AFiveSecondRunTakesFiveReadingsAndShowsTheDutyTheCurveWouldAsk)
{
    Rig2 rig;
    const auto r = rig.run();
    EXPECT_EQ(r.stop, T2L_STOP_NONE);
    EXPECT_EQ(r.passes, 5u);
    EXPECT_EQ(r.taken, 5u);
    EXPECT_EQ(r.refused_or_failed, 0u);
    EXPECT_EQ(r.first_millicelsius, 44500);
    EXPECT_EQ(r.last_millicelsius, 44500);
    EXPECT_EQ(r.highest_duty, 51u);
    EXPECT_EQ(rig.model.sensor_writes.size(), 5u);  // the one-shot, once a pass
}

TEST(T2l, EveryAccessOfTheRunIsInsideTheUnionAllowlistAndNoFanRegisterIsTouched)
{
    Rig2 rig;
    rig.run();
    for (const auto &w : rig.model.writes) {
        EXPECT_TRUE(switch_fanb_may_write(switch_t2_address(w.first), w.second)) << w.first;
        const uint32_t a = switch_t2_address(w.first);
        EXPECT_GE(a, 0x7000c000u);  // I2C1 only
        EXPECT_LT(a, 0x7000c100u);
    }
}

TEST(T2l, ADeadSensorEndsWithNoReadingAndAHotOneWithTheStopRequest)
{
    {
        Rig2 rig;
        rig.model.after_conversion = {{0x01, 44}, {0x02, T2_STATUS_OPEN}};
        const auto r = rig.run(4);
        EXPECT_EQ(r.stop, T2L_STOP_REQUESTED);  // three refused reads in a row, the third ends the run
        EXPECT_EQ(r.taken, 0u);
        EXPECT_EQ(r.passes, 3u);
    }
    {
        Rig2 rig;
        rig.model.sensor[0x01] = 70;
        rig.model.after_conversion = {{0x01, 70}, {0x02, 0}};
        const auto r = rig.run(5);
        EXPECT_EQ(r.stop, T2L_STOP_REQUESTED);
        EXPECT_EQ(r.passes, 1u);
        EXPECT_EQ(r.highest_millicelsius, 70500);
    }
}

TEST(T2l, ARunThatCannotStartTheBusStopsBeforeAnyPass)
{
    Rig2 rig;
    rig.model.never_busy = false;
    rig.model.car_enb = 0;  // the I2C1 clock is off: the prelude refuses
    const auto r = rig.run();
    EXPECT_NE(r.stop, 0);
    EXPECT_EQ(r.passes, 0u);
    EXPECT_EQ(r.prelude_ran, 0);
}

TEST(T2l, ZeroPassesWithAGoodPreludeIsNoReading)
{
    Rig2 rig;
    const auto r = rig.run(0);
    EXPECT_EQ(r.stop, T2L_STOP_NO_READING);
    EXPECT_EQ(r.prelude_ran, 1);
}

namespace {
struct Rising {
    Model model;
    std::vector<uint8_t> plan;
    size_t sent = 0;
    static void write(void *c, unsigned reg, uint32_t v)
    {
        auto *self = static_cast<Rising *>(c);
        io_write(&self->model, reg, v);
        if (self->model.sensor_writes.size() > self->sent) {
            self->sent = self->model.sensor_writes.size();
            const uint8_t t = self->plan[std::min(self->sent, self->plan.size()) - 1];
            self->model.after_conversion = {{0x01, t}, {0x10, 0x00}, {0x02, 0}};
        }
    }
    static uint32_t read(void *c, unsigned reg) { return io_read(&static_cast<Rising *>(c)->model, reg); }
    static uint64_t now(void *c) { return io_now(&static_cast<Rising *>(c)->model); }
};
}  // namespace

TEST(T2l, TheHighestReadingAndTheHighestDutyFollowTheWholeRunNotTheFirstPass)
{
    Rising rig;
    rig.plan = {40, 43, 55, 49, 47};
    rig.model.conversion_us = 20000;
    rig.model.sensor = {{0xfe, 0x55}, {0x03, 0xc0}, {0x11, 0}, {0x12, 0}, {0x02, 0}, {0x01, 40}, {0x10, 0}, {0x00, 31}, {0x15, 0}};
    rig.model.after_conversion = {{0x01, 40}, {0x10, 0}, {0x02, 0}};
    switch_t2_io io{&rig, SWITCH_T2_TIMING_0_PIN, SWITCH_T2_TIMING_1_PIN, Rising::read, Rising::write, Rising::now};
    switch_t2l_result r;
    switch_t2l_run_with(&io, &kLimits, 5, 1000000, 60000000, &r);
    EXPECT_EQ(r.stop, T2L_STOP_NONE);
    EXPECT_EQ(r.taken, 5u);
    EXPECT_EQ(r.first_millicelsius, 40000);
    EXPECT_EQ(r.last_millicelsius, 47000);
    EXPECT_EQ(r.highest_millicelsius, 55000);
    EXPECT_EQ(r.highest_duty, 102u);
}

TEST(T2l, ThirtyThirtyFiveThirtyTwoFortyEndsWithFortyAsTheHighest)
{
    Rising rig;
    rig.plan = {30, 35, 32, 40};
    rig.model.conversion_us = 20000;
    rig.model.sensor = {{0xfe, 0x55}, {0x03, 0xc0}, {0x11, 0}, {0x12, 0}, {0x02, 0}, {0x01, 30}, {0x10, 0}, {0x00, 31}, {0x15, 0}};
    rig.model.after_conversion = {{0x01, 30}, {0x10, 0}, {0x02, 0}};
    switch_t2_io io{&rig, SWITCH_T2_TIMING_0_PIN, SWITCH_T2_TIMING_1_PIN, Rising::read, Rising::write, Rising::now};
    switch_t2l_result r;
    switch_t2l_run_with(&io, &kLimits, 4, 1000000, 60000000, &r);
    EXPECT_EQ(r.stop, T2L_STOP_NONE);
    EXPECT_EQ(r.taken, 4u);
    EXPECT_EQ(r.first_millicelsius, 30000);
    EXPECT_EQ(r.last_millicelsius, 40000);
    EXPECT_EQ(r.highest_millicelsius, 40000);
}

TEST(T2l, ATimeCapEndsTheRunBeforeTheNextPassAndIsAStop)
{
    Rig2 rig;
    const auto r = rig.run(10, 1000000, 2500000);
    EXPECT_EQ(r.stop, T2L_STOP_TIME_CAP);
    EXPECT_GE(r.passes, 2u);
    EXPECT_LE(r.passes, 4u);
    EXPECT_EQ(r.taken, r.passes);
    EXPECT_EQ(rig.model.sensor_writes.size(), r.passes);
    EXPECT_GE(r.elapsed_us, 1000000u);
}

TEST(T2l, ACapThatIsAlreadyOverWritesNothingToTheSensor)
{
    Rig2 rig;
    const auto r = rig.run(5, 1000000, 0);
    EXPECT_EQ(r.stop, T2L_STOP_TIME_CAP);
    EXPECT_EQ(r.passes, 0u);
    EXPECT_EQ(rig.model.sensor_writes.size(), 0u);
}

TEST(T2l, TheRunRecordsItsPlanElapsedTimeAndLongestPass)
{
    Rig2 rig;
    const auto r = rig.run(5, 1000000, 60000000);
    EXPECT_EQ(r.planned_passes, 5u);
    EXPECT_EQ(r.period_us, 1000000u);
    EXPECT_EQ(r.max_runtime_us, 60000000u);
    EXPECT_GE(r.elapsed_us, 4u * 1000000u);
    EXPECT_GT(r.longest_pass_us, 0u);
    EXPECT_LT(r.longest_pass_us, 1000000u);
    EXPECT_GE(r.elapsed_us, r.longest_pass_us);
}
