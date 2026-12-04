// The temperature loop: T2's real sequence over the T2 model, its bytes into SwitchFanControl, and every access checked
// against the union allowlist. Nothing here is a device run.
#include <gtest/gtest.h>

#include "t2_model.h"

extern "C" {
#include "../../t2/t2_loop.h"
}
#include "kits/SwitchFan/SwitchFanAllowlist.h"

using namespace t2model;

namespace {
constexpr switch_fan_control_limits kLimits = {{60000, 10000}, 15000, 3};

struct Logged {
    Model model;
    std::vector<unsigned> reads;
};

uint32_t logged_read(void *c, unsigned reg)
{
    static_cast<Logged *>(c)->reads.push_back(reg);
    return io_read(&static_cast<Logged *>(c)->model, reg);
}

void logged_write(void *c, unsigned reg, uint32_t v)
{
    io_write(&static_cast<Logged *>(c)->model, reg, v);
}

uint64_t logged_now(void *c)
{
    return io_now(&static_cast<Logged *>(c)->model);
}

struct Loop {
    Logged log;
    switch_t2_io io{&log, SWITCH_T2_TIMING_0_PIN, SWITCH_T2_TIMING_1_PIN, logged_read, logged_write, logged_now};
    switch_t2_hw hw{&io, 0, 0, 0};
    switch_t2_bus bus;
    switch_fan_control control;
    switch_t2_probe probe;

    Loop()
    {
        switch_t2_hw_bus(&hw, &bus);
        switch_fan_control_init(&control, &kLimits);
        log.model.conversion_us = 20000;
        log.model.sensor = {{0xfe, 0x55}, {0x03, 0xc0}, {0x11, 0}, {0x12, 0}, {0x02, 0}, {0x01, 40}, {0x10, 0}, {0x00, 31}, {0x15, 0}};
    }

    bool start() { return switch_t2_prelude(&hw, &probe) != 0; }

    // The sensor will report this whole-degree remote temperature after its next conversion.
    void sensor_reads(uint8_t degrees, uint8_t status = 0)
    {
        log.model.sensor[0x01] = degrees;
        log.model.after_conversion = {{0x01, degrees}, {0x10, 0x00}, {0x02, status}};
    }

    switch_t2_loop_pass step()
    {
        log.model.clock += 4000000;  // the four second cadence
        switch_t2_loop_pass pass;
        switch_t2_loop_step(&bus, &control, static_cast<uint32_t>(log.model.clock / 1000), &pass);
        return pass;
    }

    void every_access_is_allowed() const
    {
        for (unsigned reg : log.reads)
            EXPECT_TRUE(switch_fanb_may_read(switch_t2_address(reg))) << reg;
        for (const auto &w : log.model.writes)
            EXPECT_TRUE(switch_fanb_may_write(switch_t2_address(w.first), w.second)) << w.first << " " << w.second;
    }
};
}  // namespace

TEST(T2Loop, ASteadySensorGivesTheCurveStepByStepAndEveryAccessIsAllowed)
{
    Loop l;
    ASSERT_TRUE(l.start());
    const struct { uint8_t degrees; uint32_t duty; } plan[] = {{38, 0}, {43, 51}, {48, 76}, {53, 102}, {41, 102}, {38, 0}};
    for (const auto &p : plan) {
        l.sensor_reads(p.degrees);
        const auto pass = l.step();
        ASSERT_EQ(pass.sensor.stop, 0);
        EXPECT_TRUE(pass.reading_taken);
        EXPECT_EQ(pass.decision.action, SWITCH_FAN_RUN);
        EXPECT_EQ(pass.decision.duty, p.duty) << int(p.degrees);
    }
    EXPECT_EQ(l.log.model.sensor_writes.size(), 6u);  // the one-shot, once a pass
    l.every_access_is_allowed();
    size_t divisor_writes = 0;
    for (const auto &w : l.log.model.writes)
        divisor_writes += w.first == T2_HW_I2C1_CLK_DIVISOR ? 1 : 0;
    EXPECT_EQ(divisor_writes, 1u);  // the prelude's, not the loop's
}

TEST(T2Loop, AnOpenDiodeIsNoReadingAndThreeInARowAskForTheStopPath)
{
    Loop l;
    ASSERT_TRUE(l.start());
    l.sensor_reads(45);
    ASSERT_TRUE(l.step().reading_taken);
    l.sensor_reads(45, T2_STATUS_OPEN);
    auto pass = l.step();
    EXPECT_FALSE(pass.reading_taken);
    EXPECT_EQ(pass.decision.action, SWITCH_FAN_RUN);  // one bad read: the last good one is still fresh
    pass = l.step();
    EXPECT_EQ(pass.decision.action, SWITCH_FAN_RUN);  // 8 s since the good reading: still inside the 10 s window
    pass = l.step();  // 12 s: stale, and the third bad read
    EXPECT_EQ(pass.decision.action, SWITCH_FAN_STOP_REQUEST);
    EXPECT_EQ(pass.decision.duty, 102u);
    l.every_access_is_allowed();
}

TEST(T2Loop, ASensorThatNeverFinishesNoAckAndAWrongIdAreFailedReadsNotReadings)
{
    {
        Loop l;
        ASSERT_TRUE(l.start());
        l.log.model.conversion_us = 500000;  // past T2's 100 ms bound
        const auto pass = l.step();
        EXPECT_EQ(pass.sensor.stop, T2_STOP_TIMEOUT);
        EXPECT_FALSE(pass.reading_taken);
        EXPECT_EQ(pass.decision.action, SWITCH_FAN_FULL);
        l.every_access_is_allowed();
    }
    {
        Loop l;
        ASSERT_TRUE(l.start());
        l.log.model.noack = true;
        const auto pass = l.step();
        EXPECT_NE(pass.sensor.stop, 0);
        EXPECT_FALSE(pass.reading_taken);
        EXPECT_EQ(pass.decision.duty, 102u);
    }
    {
        Loop l;
        ASSERT_TRUE(l.start());
        l.log.model.sensor[0xfe] = 0x00;
        const auto pass = l.step();
        EXPECT_EQ(pass.sensor.stop, T2_STOP_ID);
        EXPECT_FALSE(pass.reading_taken);
        EXPECT_EQ(pass.decision.action, SWITCH_FAN_FULL);
    }
}

TEST(T2Loop, ADropFromAFreshReadingIsRefusedAndARiseToTheLimitAsksForTheStopPath)
{
    Loop l;
    ASSERT_TRUE(l.start());
    l.sensor_reads(55);
    ASSERT_TRUE(l.step().reading_taken);
    l.sensor_reads(25);  // 30 C in four seconds: not physical
    auto pass = l.step();
    EXPECT_FALSE(pass.reading_taken);
    EXPECT_EQ(pass.decision.duty, 102u);  // still 55 C
    l.sensor_reads(61);
    pass = l.step();
    EXPECT_TRUE(pass.reading_taken);
    EXPECT_EQ(pass.decision.action, SWITCH_FAN_STOP_REQUEST);
    l.every_access_is_allowed();
}

TEST(T2Loop, TheAccessCheckSeesAWriteOutsideTheList)
{
    Loop l;
    ASSERT_TRUE(l.start());
    l.step();
    EXPECT_TRUE(switch_fanb_may_write(switch_t2_address(T2_HW_I2C1_CMD_ADDR0), 0x98));
    EXPECT_FALSE(switch_fanb_may_write(switch_t2_address(T2_HW_I2C1_CMD_ADDR0), 0x9a));  // the one wrong device on the bus
    EXPECT_FALSE(switch_fanb_may_write(switch_t2_address(T2_HW_CAR_CLK_OUT_ENB_L), 0));  // a clock gate: never written
    EXPECT_FALSE(switch_fanb_may_write(0x60005108u, 2));  // WDT0 command
}

TEST(T2Loop, ThreeFailedRunsInARowAskForTheStopPathEvenWithNoReadingYet)
{
    Loop l;
    ASSERT_TRUE(l.start());
    l.log.model.conversion_us = 500000;
    EXPECT_EQ(l.step().decision.action, SWITCH_FAN_FULL);
    EXPECT_EQ(l.step().decision.action, SWITCH_FAN_FULL);
    EXPECT_EQ(l.step().decision.action, SWITCH_FAN_STOP_REQUEST);
}

TEST(T2Loop, ARunThatLeftTheSensorOutOfShutdownIsNotATrustedReadingEvenWithGoodBytes)
{
    Loop l;
    ASSERT_TRUE(l.start());
    l.sensor_reads(45);
    l.log.model.after_conversion[0x03] = 0x80;  // SD cleared: the run says the sensor did not stay in shutdown
    const auto pass = l.step();
    EXPECT_NE(pass.sensor.not_in_shutdown, 0);
    EXPECT_FALSE(pass.reading_taken);
    EXPECT_FALSE(l.control.last_good.valid);
}

namespace {
// A scripted bus for the cases the T2 model cannot make: a failure after the first bytes were read, and a remote high byte
// that changes between its two reads.
struct Scripted {
    uint32_t clock = 0;
    int reads = 0;
    int fail_at_read = -1;
    bool one_shot_sent = false;
    int remote_high_reads_after = 0;
    bool second_remote_differs = false;
};

int s_read(void *c, unsigned reg, uint8_t *value)
{
    auto *s = static_cast<Scripted *>(c);
    if (++s->reads == s->fail_at_read)
        return 1;
    switch (reg) {
    case T2_MANUFACTURER: *value = T2_MANUFACTURER_TI; break;
    case T2_CONFIG: *value = T2_CONFIG_SHUTDOWN; break;
    case T2_STATUS: *value = s->one_shot_sent && s->clock < 40000 ? T2_STATUS_BUSY : 0; break;
    case T2_REMOTE_HIGH:
        *value = 45;
        if (s->one_shot_sent && ++s->remote_high_reads_after == 2 && s->second_remote_differs)
            *value = 46;
        break;
    default: *value = 0; break;
    }
    return 0;
}

int s_write(void *c, unsigned reg, uint8_t)
{
    static_cast<Scripted *>(c)->one_shot_sent = reg == T2_ONE_SHOT;
    return 0;
}

uint32_t s_now(void *c)
{
    return static_cast<Scripted *>(c)->clock += 1000;
}

void s_wait(void *c, uint32_t us)
{
    static_cast<Scripted *>(c)->clock += us;
}

switch_t2_loop_pass scripted_pass(Scripted &s, switch_fan_control &control)
{
    const switch_t2_bus bus = {&s, s_read, s_write, s_now, s_wait};
    switch_t2_loop_pass pass;
    switch_t2_loop_step(&bus, &control, 5000, &pass);
    return pass;
}
}  // namespace

TEST(T2Loop, AScriptedGoodRunIsTakenAndTheTwoRemoteReadsMustAgree)
{
    switch_fan_control control;
    switch_fan_control_init(&control, &kLimits);
    Scripted good;
    auto pass = scripted_pass(good, control);
    ASSERT_EQ(pass.sensor.stop, 0);
    EXPECT_TRUE(pass.reading_taken);
    EXPECT_EQ(control.last_good.millicelsius, 45000);

    switch_fan_control other;
    switch_fan_control_init(&other, &kLimits);
    Scripted moving;
    moving.second_remote_differs = true;
    pass = scripted_pass(moving, other);
    EXPECT_NE(pass.sensor.inconsistent, 0);
    EXPECT_FALSE(pass.reading_taken);
    EXPECT_FALSE(other.last_good.valid);
}

TEST(T2Loop, ABusFailureAfterTheFirstBytesWereReadLeavesNoReading)
{
    // The one-shot sequence reads the manufacturer, config, offsets, status, an old sample (5 reads), polls status, config, then
    // the new sample. Fail each read from the first poll on and none may become a reading.
    for (int fail = 12; fail <= 22; ++fail) {
        switch_fan_control control;
        switch_fan_control_init(&control, &kLimits);
        Scripted s;
        s.fail_at_read = fail;
        const auto pass = scripted_pass(s, control);
        if (pass.sensor.stop == 0)
            continue;  // the read count did not reach this one
        EXPECT_FALSE(pass.reading_taken) << fail;
        EXPECT_FALSE(control.last_good.valid) << fail;
        EXPECT_EQ(control.bad_streak, 1u) << fail;
    }
}
