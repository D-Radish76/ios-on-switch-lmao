// T3-W's watchdog plan: the period covers the rail-on window with a margin and fits the field, and an unconfirmed rail never
// stops a timer that may be the only way out.
#include <gtest/gtest.h>

extern "C" {
#include "../t3.h"
#include "../t3w.h"
}

TEST(T3wPeriod, CoversTheWindowWithTheMarginAndFitsTheField)
{
    EXPECT_EQ(switch_t3w_period(15), 25u);
    EXPECT_EQ(switch_t3w_period(1), 11u);
    EXPECT_EQ(switch_t3w_period(245), 255u);
    EXPECT_EQ(switch_t3w_period(246), 0u);
    EXPECT_EQ(switch_t3w_period(0), 0u);
    EXPECT_EQ(switch_t3w_period(0xffffffffu), 0u);
}

TEST(T3wPeriod, T3sOwnRailLimitFitsWithRoomForTheStopSequence)
{
    const uint32_t period = switch_t3w_period(SWITCH_T3_RAIL_LIMIT_MS / 1000);
    EXPECT_GT(period, SWITCH_T3_RAIL_LIMIT_MS / 1000 + 5);
    EXPECT_LE(period, SWITCH_T3W_PERIOD_MAX);
}

TEST(T3wAfterRail, OnlyAConfirmedRailOffStopsTheTimer)
{
    EXPECT_EQ(switch_t3w_after_rail(1, 0), (unsigned)T3W_STOP_TIMER);
    EXPECT_EQ(switch_t3w_after_rail(1, 1), (unsigned)T3W_STOP_TIMER);
    EXPECT_EQ(switch_t3w_after_rail(0, 1), (unsigned)T3W_LEAVE_ARMED);
    EXPECT_EQ(switch_t3w_after_rail(0, 0), (unsigned)T3W_HOLD_POWER);
}
