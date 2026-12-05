// kits/SwitchFan: the Erista kernel fan service's limits, its register list and the rail plan.
#include "kits/SwitchFan/SwitchEristaFan.h"

#include <gtest/gtest.h>

namespace {
// T3-R's measurement at the loader: PWM clocked and out of reset, PWM_CSR_1 0, LCD_GPIO2 0x74, SATA_LED 1, VBUS_EN0 0x101.
switch_efan_state measured()
{
    switch_efan_state s = {};
    s.clk_enb_l = SWITCH_EFAN_PWM_CLOCK_BIT;
    s.lcd_gpio2 = 0x74;
    s.sata_led = 1;
    s.vbus_en0 = 0x101;
    return s;
}

int plan(const switch_efan_state &s, switch_efan_step *steps)
{
    return switch_efan_plan(&s, steps);
}
}  // namespace

TEST(SwitchEristaFan, TheLimitsAreCoherent)
{
    const auto l = switch_efan_limits();
    EXPECT_LT(l.max_drop_millicelsius, l.fan.stop_millicelsius);
    EXPECT_LE(l.fan.stop_millicelsius, 127000);
    EXPECT_GE(l.fan.stale_after_ms, 3 * SWITCH_ERISTA_FAN_PERIOD_MS);
    EXPECT_GE(l.max_bad_reads * SWITCH_ERISTA_FAN_PERIOD_MS, 2 * SWITCH_ERISTA_FAN_PERIOD_MS);
    EXPECT_LE(l.max_bad_reads * SWITCH_ERISTA_FAN_PERIOD_MS, l.fan.stale_after_ms);
    EXPECT_EQ(SWITCH_ERISTA_FAN_SAFE_DUTY, 102u);
    EXPECT_EQ(l.fan.stop_millicelsius, 50000);
    EXPECT_EQ(l.fan.stale_after_ms, 3000u);
    EXPECT_GE(SWITCH_ERISTA_FAN_START_CAP_S, 10u);
    EXPECT_LE(SWITCH_ERISTA_FAN_START_CAP_S, 60u);
    EXPECT_GT(SWITCH_ERISTA_FAN_FLOOR_DUTY, 0u);
}

TEST(SwitchEristaFan, TheDutyNeverGoesUnderTheFloor)
{
    for (uint32_t d : {0u, 1u, 50u}) {
        const switch_fan_decision decision = {SWITCH_FAN_RUN, d};
        EXPECT_EQ(switch_efan_duty(&decision), SWITCH_ERISTA_FAN_FLOOR_DUTY);
    }
    for (uint32_t d : {51u, 76u, 102u}) {
        const switch_fan_decision decision = {SWITCH_FAN_RUN, d};
        EXPECT_EQ(switch_efan_duty(&decision), d);
    }
}

TEST(SwitchEristaFan, EveryDutyTheServiceCanAskForIsAWordTheListAllows)
{
    for (uint32_t d : {0u, 51u, 76u, 102u})
        EXPECT_TRUE(switch_efan_may_write(SWITCH_EFAN_PWM_CSR_1, switch_fan_pwm_word(d))) << d;
    EXPECT_FALSE(switch_efan_may_write(SWITCH_EFAN_PWM_CSR_1, switch_fan_pwm_word(103)));
    EXPECT_FALSE(switch_efan_may_write(SWITCH_EFAN_PWM_CSR_1, 0));
    EXPECT_FALSE(switch_efan_may_write(SWITCH_EFAN_PWM_CSR_1, switch_fan_pwm_word(236)));
}

TEST(SwitchEristaFan, TheMeasuredStartStateNeedsTheOffWordTheRailAndThePadOnly)
{
    switch_efan_step steps[SWITCH_EFAN_MAX_STEPS];
    switch_efan_state s = measured();
    s.a_out = 0;
    s.cc_out = 0;
    const int n = plan(s, steps);
    ASSERT_GT(n, 0);
    ASSERT_TRUE(n <= static_cast<int>(SWITCH_EFAN_MAX_STEPS));
    EXPECT_EQ(steps[0].address, SWITCH_EFAN_PWM_CSR_1);
    EXPECT_EQ(steps[0].value, switch_fan_pwm_word(0));
    EXPECT_EQ(steps[n - 1].address, SWITCH_EFAN_LCD_GPIO2) << "the pad is routed last, after the PWM word and the rail";
    EXPECT_EQ(steps[n - 1].value, 1u);
    for (int i = 0; i < n; ++i) {
        EXPECT_NE(steps[i].address, SWITCH_EFAN_SATA_LED) << "already 1";
        EXPECT_NE(steps[i].address, SWITCH_EFAN_VBUS_EN0) << "already 0x101";
    }
}

TEST(SwitchEristaFan, EveryPlannedStepIsOnTheListForAnyStartState)
{
    switch_efan_step steps[SWITCH_EFAN_MAX_STEPS];
    for (uint32_t bits = 0; bits < (1u << 12); ++bits) {
        switch_efan_state s = measured();
        s.pwm_csr = (bits & 1) ? 0 : switch_fan_pwm_word(0);
        s.lcd_gpio2 = (bits & 2) ? 0x74 : 1;
        s.sata_led = (bits & 4) ? 0 : 1;
        s.vbus_en0 = (bits & 8) ? 0 : 0x101;
        s.a_cnf = (bits & 16) ? 0 : SWITCH_EFAN_GPIO_BIT_A5;
        s.a_oe = (bits & 32) ? 0 : SWITCH_EFAN_GPIO_BIT_A5;
        s.a_out = (bits & 64) ? 0 : SWITCH_EFAN_GPIO_BIT_A5;
        s.cc_cnf = (bits & 128) ? 0 : SWITCH_EFAN_GPIO_BIT_CC4;
        s.cc_oe = (bits & 256) ? 0 : SWITCH_EFAN_GPIO_BIT_CC4;
        s.cc_out = (bits & 512) ? SWITCH_EFAN_GPIO_BIT_CC4 : 0;
        s.no_iopower = (bits & 1024) ? SWITCH_EFAN_PMC_GPIO_BIT : 0;
        s.pwr_det = (bits & 2048) ? SWITCH_EFAN_PMC_GPIO_BIT : 0;
        const int n = plan(s, steps);
        ASSERT_TRUE(n >= 0);
        ASSERT_TRUE(n <= static_cast<int>(SWITCH_EFAN_MAX_STEPS));
        for (int i = 0; i < n; ++i) {
            if (steps[i].kind == SWITCH_EFAN_PMC_CLEAR)
                EXPECT_TRUE(switch_efan_may_pmc_clear(steps[i].address, steps[i].value));
            else
                EXPECT_TRUE(switch_efan_may_write(steps[i].address, steps[i].value))
                    << std::hex << steps[i].address << " " << steps[i].value;
        }
    }
}

TEST(SwitchEristaFan, ARailAlreadyRunningWithTheOffWordAndThePadNeedsNoWrite)
{
    switch_efan_state s = measured();
    s.a_cnf = s.a_oe = s.a_out = SWITCH_EFAN_GPIO_BIT_A5;
    s.cc_cnf = s.cc_oe = SWITCH_EFAN_GPIO_BIT_CC4;
    s.pwm_csr = switch_fan_pwm_word(0);
    s.lcd_gpio2 = 1;
    switch_efan_step steps[SWITCH_EFAN_MAX_STEPS];
    EXPECT_EQ(plan(s, steps), 0);
}

TEST(SwitchEristaFan, APwmBlockThatIsNotRunningIsRefusedAndNeverClockedOrReset)
{
    switch_efan_step steps[SWITCH_EFAN_MAX_STEPS];
    switch_efan_state s = measured();
    s.clk_enb_l = 0;
    EXPECT_EQ(plan(s, steps), -1);
    s = measured();
    s.rst_l = SWITCH_EFAN_PWM_CLOCK_BIT;
    EXPECT_EQ(plan(s, steps), -1);
    EXPECT_FALSE(switch_efan_may_read(0x60006110u)) << "CLK_SOURCE_PWM is not read";
    EXPECT_FALSE(switch_efan_may_write(0x60006304u, SWITCH_EFAN_PWM_CLOCK_BIT)) << "RST_DEV_L_CLR";
    EXPECT_FALSE(switch_efan_may_write(0x60006110u, 0));
}

TEST(SwitchEristaFan, TheRailIsNeverSwitchedOffAndNoWriteTouchesAnotherPin)
{
    for (uint32_t v = 0; v < 0x10000u; ++v) {
        if (switch_efan_may_write(SWITCH_EFAN_GPIO_A_MSK_OUT, v))
            EXPECT_EQ(v, SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_A5, 1));
        if (switch_efan_may_write(SWITCH_EFAN_GPIO_A_MSK_CNF, v))
            EXPECT_EQ(v, SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_A5, 1));
    }
    EXPECT_FALSE(switch_efan_may_write(SWITCH_EFAN_GPIO_A_OUT, 0x20)) << "the whole-port register is never written";
    EXPECT_FALSE(switch_efan_may_pmc_clear(SWITCH_EFAN_PMC_NO_IOPOWER, 0xffffffffu));
    EXPECT_FALSE(switch_efan_may_pmc_clear(SWITCH_EFAN_PMC_BASE, SWITCH_EFAN_PMC_GPIO_BIT));
}

TEST(SwitchEristaFan, TheSensorHasOneWriteAndTheReadsAreTheNineRegistersT2Used)
{
    unsigned writes = 0;
    for (unsigned reg = 0; reg < 256; ++reg)
        for (unsigned value = 0; value < 256; ++value)
            writes += switch_efan_may_i2c_write(static_cast<uint8_t>(reg), static_cast<uint8_t>(value));
    EXPECT_EQ(writes, 1u);
    unsigned reads = 0;
    for (unsigned reg = 0; reg < 256; ++reg)
        reads += switch_efan_may_i2c_read(static_cast<uint8_t>(reg));
    EXPECT_EQ(reads, 9u);
    EXPECT_FALSE(switch_efan_may_i2c_write(0x0f, 0)) << "no one-shot, no offset, no limit, no rate write";
    EXPECT_FALSE(switch_efan_may_i2c_read(0x0f));
}

TEST(SwitchEristaFan, ASensorStillInShutdownGivesNoReadingSoTheTopStepHolds)
{
    switch_fan_control c;
    const auto limits = switch_efan_limits();
    switch_fan_control_init(&c, &limits);
    EXPECT_EQ(switch_fan_control_decide(&c, 0).duty, 102u);
    EXPECT_EQ(switch_fan_control_feed(&c, 100, 0, 0, 0x80, 0xC0), 0) << "BUSY";
    EXPECT_EQ(switch_fan_control_feed(&c, 200, 35, 0, 0x00, 0x84), 0) << "extended range";
    EXPECT_EQ(switch_fan_control_decide(&c, 300).duty, 102u);
    EXPECT_EQ(switch_fan_control_feed(&c, 400, 35, 0, 0x00, 0x80), 1);
    EXPECT_EQ(switch_fan_control_decide(&c, 500).action, SWITCH_FAN_RUN);
}

TEST(SwitchEristaFan, ThreeBadReadsInARowOrTheStopLimitAskForTheStopPath)
{
    switch_fan_control c;
    const auto limits = switch_efan_limits();
    switch_fan_control_init(&c, &limits);
    ASSERT_EQ(switch_fan_control_feed(&c, 0, 40, 0, 0, 0x80), 1);
    for (unsigned i = 0; i < SWITCH_ERISTA_FAN_MAX_BAD_READS; ++i) {
        EXPECT_NE(switch_fan_control_decide(&c, SWITCH_ERISTA_FAN_PERIOD_MS * (i + 1)).action, SWITCH_FAN_STOP_REQUEST) << i;
        switch_fan_control_fail(&c);
    }
    EXPECT_EQ(switch_fan_control_decide(&c, 8000).action, SWITCH_FAN_STOP_REQUEST);
    switch_fan_control_init(&c, &limits);
    ASSERT_EQ(switch_fan_control_feed(&c, 0, 50, 0, 0, 0x80), 1);
    EXPECT_EQ(switch_fan_control_decide(&c, 10).action, SWITCH_FAN_STOP_REQUEST);
    switch_fan_control_init(&c, &limits);
    ASSERT_EQ(switch_fan_control_feed(&c, 0, 49, 0xf0, 0, 0x80), 1);
    EXPECT_EQ(switch_fan_control_decide(&c, 10).action, SWITCH_FAN_RUN) << "49.9 C is under the limit";
}
