// kits/SwitchFan: the fan word, the curve, the tachometer figure, the TMP451 words and the stop rules.
#include "kits/SwitchFan/SwitchFan.h"

#include <gtest/gtest.h>

namespace {
constexpr switch_fan_limits kLimits = {60000, 10000};

switch_tmp451_reading at(int32_t millicelsius)
{
    return {1, millicelsius};
}
}  // namespace

TEST(SwitchFan, ThePwmWordsAreHekatesAndTheT3DesignsOwn)
{
    EXPECT_EQ(switch_fan_pwm_word(0), 0x81000000u);
    EXPECT_EQ(switch_fan_pwm_word(51), 0x80B90000u);  // ERISTA_T3_FAN_DESIGN.md W2
    EXPECT_EQ(switch_fan_pwm_word(236), 0x80000000u);
    EXPECT_EQ(switch_fan_pwm_word(1000), 0x80000000u);  // capped, never wraps
    for (uint32_t duty = 1; duty <= 236; ++duty)
        EXPECT_EQ(switch_fan_pwm_word(duty) >> 16 & 0xffu, 236u - duty) << duty;
}

TEST(SwitchFan, TheCurveIsNyxsTableWithItsHysteresis)
{
    EXPECT_EQ(switch_fan_curve(52, 0), 102u);
    EXPECT_EQ(switch_fan_curve(51, 0), 76u);
    EXPECT_EQ(switch_fan_curve(47, 0), 76u);
    EXPECT_EQ(switch_fan_curve(46, 0), 51u);
    EXPECT_EQ(switch_fan_curve(42, 0), 51u);
    EXPECT_EQ(switch_fan_curve(39, 102), 0u);
    EXPECT_EQ(switch_fan_curve(-5, 51), 0u);
    for (uint32_t last : {0u, 51u, 76u, 102u}) {
        EXPECT_EQ(switch_fan_curve(40, last), last);
        EXPECT_EQ(switch_fan_curve(41, last), last);
    }
    EXPECT_EQ(switch_fan_curve(40, 77), 0u);  // not a step of the table
}

TEST(SwitchFan, TheCurveNeverFallsAsTheTemperatureRisesFromAHeldStep)
{
    uint32_t duty = 0;
    uint32_t highest = 0;
    for (int32_t c = 30; c <= 70; ++c) {
        duty = switch_fan_curve(c, duty);
        EXPECT_GE(duty, highest) << c;
        highest = duty;
    }
}

TEST(SwitchFan, TheTachometerFigureIsHekatesOverItsTwoSecondWindow)
{
    EXPECT_EQ(switch_fan_rpm(0, 2000), 0u);
    EXPECT_EQ(switch_fan_rpm(2, 2000), 30u);  // two edges a turn, one turn in two seconds
    EXPECT_EQ(switch_fan_rpm(100, 2000), 1500u);
    EXPECT_EQ(switch_fan_rpm(100, 0), 0u);
    EXPECT_EQ(switch_fan_rpm(0xffffffffu, 4000000u), 32212254u);  // the product does not wrap at 32 bits
}

TEST(SwitchFan, TheTmp451StepsAreSixtyTwoPointFiveMillidegrees)
{
    auto r = switch_tmp451_decode(0x23, 0x80, 0, 0x80, 1);
    ASSERT_TRUE(r.valid);
    EXPECT_EQ(r.millicelsius, 35500);
    r = switch_tmp451_decode(0x00, 0x00, 0, 0x80, 0);
    EXPECT_EQ(r.millicelsius, 0);
    r = switch_tmp451_decode(0x7f, 0xf0, 0, 0x80, 1);
    EXPECT_EQ(r.millicelsius, 127937);  // 127.9375 C: 0x7ff * 62.5 mC, the part's top
}

TEST(SwitchFan, ABusyConversionAnOpenDiodeOrTheExtendedRangeIsNoReading)
{
    EXPECT_FALSE(switch_tmp451_decode(0x23, 0x80, SWITCH_TMP451_BUSY, 0x80, 1).valid);
    EXPECT_FALSE(switch_tmp451_decode(0x23, 0x80, SWITCH_TMP451_OPEN, 0x80, 1).valid);
    EXPECT_TRUE(switch_tmp451_decode(0x23, 0x80, SWITCH_TMP451_OPEN, 0x80, 0).valid);  // open is the remote's fault only
    EXPECT_FALSE(switch_tmp451_decode(0x23, 0x80, 0, SWITCH_TMP451_CONFIG_EXTENDED, 1).valid);
}

TEST(SwitchFan, AFreshReadingBelowTheLimitFollowsTheCurve)
{
    const auto d = switch_fan_decide(&kLimits, at(48000), 100, 0);
    EXPECT_EQ(d.action, SWITCH_FAN_RUN);
    EXPECT_EQ(d.duty, 76u);
}

TEST(SwitchFan, ANoReadingNeverLowersTheFan)
{
    const switch_tmp451_reading bad = {0, 0};
    for (uint32_t last : {0u, 51u, 102u}) {
        auto d = switch_fan_decide(&kLimits, bad, 0, last);
        EXPECT_EQ(d.action, SWITCH_FAN_FULL);
        EXPECT_EQ(d.duty, 102u);
        d = switch_fan_decide(&kLimits, at(30000), 10001, last);  // cool but stale
        EXPECT_EQ(d.action, SWITCH_FAN_FULL);
        EXPECT_EQ(d.duty, 102u);
    }
    EXPECT_EQ(switch_fan_decide(&kLimits, at(30000), 10000, 0).action, SWITCH_FAN_RUN);  // exactly at the age limit is fresh
}

TEST(SwitchFan, TheStopLimitAsksForTheStopPathAndKeepsTheFanUp)
{
    EXPECT_EQ(switch_fan_decide(&kLimits, at(59999), 0, 0).action, SWITCH_FAN_RUN);
    for (int32_t m : {60000, 60001, 127937}) {
        const auto d = switch_fan_decide(&kLimits, at(m), 0, 0);
        EXPECT_EQ(d.action, SWITCH_FAN_STOP_REQUEST) << m;
        EXPECT_EQ(d.duty, 102u) << m;
    }
}
