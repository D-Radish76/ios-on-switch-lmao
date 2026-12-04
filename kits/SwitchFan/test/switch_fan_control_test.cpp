// kits/SwitchFan: the loop between the TMP451 bytes and the duty, and what it does when the reading cannot be trusted.
#include "kits/SwitchFan/SwitchFanControl.h"

#include <gtest/gtest.h>

namespace {
constexpr switch_fan_control_limits kLimits = {{60000, 10000}, 15000, 3};

// The TMP451 bytes for a whole-degree remote temperature (high byte), standard range.
constexpr uint8_t kCfg = 0xC0;

switch_fan_control started()
{
    switch_fan_control c;
    switch_fan_control_init(&c, &kLimits);
    return c;
}
}  // namespace

TEST(SwitchFanControl, NothingReadYetIsTheTopStepAndNeverAnAllClear)
{
    auto c = started();
    const auto d = switch_fan_control_decide(&c, 0);
    EXPECT_EQ(d.action, SWITCH_FAN_FULL);
    EXPECT_EQ(d.duty, 102u);
}

TEST(SwitchFanControl, TheT2WordsGiveTheOffStepAndAWarmReadingFollowsTheCurve)
{
    auto c = started();
    ASSERT_TRUE(switch_fan_control_feed(&c, 1000, 0x22, 0x50, 0x00, kCfg));  // 34.3 C, ERISTA_T2_RESULT.md
    auto d = switch_fan_control_decide(&c, 1000);
    EXPECT_EQ(d.action, SWITCH_FAN_RUN);
    EXPECT_EQ(d.duty, 0u);
    ASSERT_TRUE(switch_fan_control_feed(&c, 5000, 48, 0x00, 0x00, kCfg));
    d = switch_fan_control_decide(&c, 5000);
    EXPECT_EQ(d.duty, 76u);
}

TEST(SwitchFanControl, ABusyOpenOrExtendedRangeReadingIsRefusedAndKeepsTheLastGoodOne)
{
    auto c = started();
    ASSERT_TRUE(switch_fan_control_feed(&c, 1000, 48, 0, 0, kCfg));
    EXPECT_FALSE(switch_fan_control_feed(&c, 2000, 30, 0, SWITCH_TMP451_BUSY, kCfg));
    EXPECT_FALSE(switch_fan_control_feed(&c, 2000, 47, 0, SWITCH_TMP451_OPEN, kCfg));
    EXPECT_FALSE(switch_fan_control_feed(&c, 2000, 47, 0, 0, kCfg | SWITCH_TMP451_CONFIG_EXTENDED));
    EXPECT_EQ(c.bad_streak, 3u);
    const auto d = switch_fan_control_decide(&c, 2000);
    EXPECT_EQ(d.action, SWITCH_FAN_STOP_REQUEST);  // the third bad read in a row is the limit
    EXPECT_EQ(d.duty, 102u);
}

TEST(SwitchFanControl, ExactlyZeroDegreesIsRefusedBecauseAShortedDiodeReadsTheSame)
{
    auto c = started();
    EXPECT_FALSE(switch_fan_control_feed(&c, 1000, 0, 0, 0, kCfg));  // no earlier reading to compare with
    EXPECT_FALSE(c.last_good.valid);
    EXPECT_EQ(switch_fan_control_decide(&c, 1000).action, SWITCH_FAN_FULL);
    EXPECT_TRUE(switch_fan_control_feed(&c, 2000, 0, 0x10, 0, kCfg));  // 1 sixteenth above zero is a reading
}

TEST(SwitchFanControl, ADropUnderTheLimitIsAGlitchAndARiseIsNeverRefused)
{
    auto c = started();
    ASSERT_TRUE(switch_fan_control_feed(&c, 1000, 50, 0, 0, kCfg));
    EXPECT_FALSE(switch_fan_control_feed(&c, 2000, 30, 0, 0, kCfg));  // 20 C down in one second
    EXPECT_EQ(c.last_good.millicelsius, 50000);
    EXPECT_EQ(switch_fan_control_decide(&c, 2000).duty, 76u);  // still driven by 50 C
    EXPECT_TRUE(switch_fan_control_feed(&c, 3000, 36, 0, 0, kCfg));  // 14 C down is inside the limit
    EXPECT_TRUE(switch_fan_control_feed(&c, 4000, 100, 0, 0, kCfg));  // a rise of any size is taken
    EXPECT_EQ(switch_fan_control_decide(&c, 4000).action, SWITCH_FAN_STOP_REQUEST);
}

TEST(SwitchFanControl, ADropAfterTheStaleWindowIsTakenBecauseTheOldReadingNoLongerCounts)
{
    auto c = started();
    ASSERT_TRUE(switch_fan_control_feed(&c, 1000, 50, 0, 0, kCfg));
    EXPECT_TRUE(switch_fan_control_feed(&c, 12000, 30, 0, 0, kCfg));
    EXPECT_EQ(switch_fan_control_decide(&c, 12000).duty, 0u);
}

TEST(SwitchFanControl, AStaleReadingAndABackwardsClockGoToTheTopStep)
{
    auto c = started();
    ASSERT_TRUE(switch_fan_control_feed(&c, 1000, 30, 0, 0, kCfg));
    EXPECT_EQ(switch_fan_control_decide(&c, 11000).action, SWITCH_FAN_RUN);  // exactly at the age limit
    EXPECT_EQ(switch_fan_control_decide(&c, 11001).action, SWITCH_FAN_FULL);
    EXPECT_EQ(switch_fan_control_decide(&c, 500).action, SWITCH_FAN_FULL);  // now before the reading
    EXPECT_EQ(switch_fan_control_decide(&c, 500).duty, 102u);
}

TEST(SwitchFanControl, AGoodReadingClearsTheBadStreakAndTheFanFollowsTheCurveAgain)
{
    auto c = started();
    ASSERT_TRUE(switch_fan_control_feed(&c, 1000, 30, 0, 0, kCfg));
    EXPECT_FALSE(switch_fan_control_feed(&c, 2000, 30, 0, SWITCH_TMP451_BUSY, kCfg));
    EXPECT_FALSE(switch_fan_control_feed(&c, 3000, 30, 0, SWITCH_TMP451_BUSY, kCfg));
    EXPECT_EQ(switch_fan_control_decide(&c, 3000).action, SWITCH_FAN_RUN);  // two bad of three allowed
    ASSERT_TRUE(switch_fan_control_feed(&c, 4000, 30, 0, 0, kCfg));
    EXPECT_EQ(c.bad_streak, 0u);
    EXPECT_FALSE(switch_fan_control_feed(&c, 5000, 30, 0, SWITCH_TMP451_BUSY, kCfg));
    EXPECT_EQ(switch_fan_control_decide(&c, 5000).action, SWITCH_FAN_RUN);
}

TEST(SwitchFanControl, TheHeldDutyIsTheLastAnswerAndAFailureNeverLowersIt)
{
    auto c = started();
    ASSERT_TRUE(switch_fan_control_feed(&c, 1000, 53, 0, 0, kCfg));
    EXPECT_EQ(switch_fan_control_decide(&c, 1000).duty, 102u);
    EXPECT_EQ(c.duty, 102u);
    ASSERT_TRUE(switch_fan_control_feed(&c, 2000, 41, 0, 0, kCfg));  // 12 C down: allowed, and 41 C holds
    EXPECT_EQ(switch_fan_control_decide(&c, 2000).duty, 102u);
    EXPECT_FALSE(switch_fan_control_feed(&c, 3000, 20, 0, SWITCH_TMP451_OPEN, kCfg));
    EXPECT_GE(switch_fan_control_decide(&c, 3000).duty, 102u);
}

TEST(SwitchFanControl, TheStopLimitWinsOverAFreshGoodReading)
{
    auto c = started();
    ASSERT_TRUE(switch_fan_control_feed(&c, 1000, 60, 0, 0, kCfg));
    const auto d = switch_fan_control_decide(&c, 1000);
    EXPECT_EQ(d.action, SWITCH_FAN_STOP_REQUEST);
    EXPECT_EQ(d.duty, 102u);
}

TEST(SwitchFanControl, AFailedReadCountsAsABadReadAndAGoodOneClearsTheCount)
{
    auto c = started();
    switch_fan_control_fail(&c);
    switch_fan_control_fail(&c);
    EXPECT_EQ(c.bad_streak, 2u);
    EXPECT_NE(switch_fan_control_decide(&c, 0).action, SWITCH_FAN_STOP_REQUEST);
    switch_fan_control_fail(&c);
    EXPECT_EQ(switch_fan_control_decide(&c, 0).action, SWITCH_FAN_STOP_REQUEST);
    ASSERT_TRUE(switch_fan_control_feed(&c, 1000, 30, 0, 0, kCfg));
    EXPECT_EQ(c.bad_streak, 0u);
    c.bad_streak = 0xffffffffu;
    switch_fan_control_fail(&c);
    EXPECT_EQ(c.bad_streak, 0xffffffffu);  // saturates, never wraps to zero
}
