// SPDX-License-Identifier: BSD-2-Clause-Patent
// The kernel's Erista fan service without registers: the limits, the one list of registers it may touch, and the plan that
// brings the fan rail and pad to a running state writing only what the reads show is different. SwitchEristaFan.cpp runs
// the plan; the host tests run it against the same list. The start state is T3-R's measurement (PWM block clocked and out
// of reset, PWM_CSR_1 0, LCD_GPIO2 0x74, USB_VBUS_EN0 0x101); the sequence is hekate's T210 fan-on (bdk/thermal/fan.c,
// bdk/power/regulator_5v.c).
#ifndef SWITCH_ERISTA_FAN_H
#define SWITCH_ERISTA_FAN_H

#include <stddef.h>
#include <stdint.h>

#include "SwitchFan.h"
#include "SwitchFanControl.h"

// The owner's values (2026-12-05 13:29 JST): stop 50 C, stale window 3 s. The 1 s period and the start cap are the
// implementation's proposals. Nothing in the repository measured an Erista iOS run's temperature.
#define SWITCH_ERISTA_FAN_STOP_MILLICELSIUS 50000
#define SWITCH_ERISTA_FAN_PERIOD_MS         1000u
#define SWITCH_ERISTA_FAN_STALE_MS          3000u
// The longest the kernel runs from the start of root boot preparation before the fan service has set its first duty. Past it the
// kernel panics: nothing watched the temperature for that long.
#define SWITCH_ERISTA_FAN_START_CAP_S       30u
#define SWITCH_ERISTA_FAN_MAX_DROP_MC       15000
#define SWITCH_ERISTA_FAN_MAX_BAD_READS     3u
// The first run never lets the fan stand still: below the curve's first step it runs at that step. A hung kernel leaves the
// last word in the PWM block, so the word the kernel ends on is never off.
#define SWITCH_ERISTA_FAN_FLOOR_DUTY 51u
#define SWITCH_ERISTA_FAN_SAFE_DUTY  102u

#define SWITCH_EFAN_PWM_CSR_1     0x7000a010u
#define SWITCH_EFAN_LCD_GPIO2     0x7000320cu
#define SWITCH_EFAN_SATA_LED      0x7000304cu
#define SWITCH_EFAN_VBUS_EN0      0x700031a8u
#define SWITCH_EFAN_GPIO_A_CNF    0x6000d000u
#define SWITCH_EFAN_GPIO_A_OE     0x6000d010u
#define SWITCH_EFAN_GPIO_A_OUT    0x6000d020u
#define SWITCH_EFAN_GPIO_A_MSK_CNF 0x6000d080u
#define SWITCH_EFAN_GPIO_A_MSK_OE  0x6000d090u
#define SWITCH_EFAN_GPIO_A_MSK_OUT 0x6000d0a0u
#define SWITCH_EFAN_GPIO_CC_CNF   0x6000d700u
#define SWITCH_EFAN_GPIO_CC_OE    0x6000d710u
#define SWITCH_EFAN_GPIO_CC_OUT   0x6000d720u
#define SWITCH_EFAN_GPIO_CC_MSK_CNF 0x6000d780u
#define SWITCH_EFAN_GPIO_CC_MSK_OE  0x6000d790u
#define SWITCH_EFAN_GPIO_CC_MSK_OUT 0x6000d7a0u
#define SWITCH_EFAN_GPIO_V_CNF    0x6000d504u
#define SWITCH_EFAN_GPIO_V_MSK_CNF 0x6000d584u
#define SWITCH_EFAN_PMC_BASE      0x7000e400u
#define SWITCH_EFAN_PMC_NO_IOPOWER 0x7000e444u
#define SWITCH_EFAN_PMC_PWR_DET   0x7000e4e4u
#define SWITCH_EFAN_CAR_RST_L     0x60006004u
#define SWITCH_EFAN_CAR_CLK_ENB_L 0x60006010u

#define SWITCH_EFAN_PWM_CLOCK_BIT (1u << 17)
#define SWITCH_EFAN_GPIO_BIT_A5   (1u << 5)
#define SWITCH_EFAN_GPIO_BIT_CC4  (1u << 4)
#define SWITCH_EFAN_GPIO_BIT_V4   (1u << 4)
#define SWITCH_EFAN_PMC_GPIO_BIT  (1u << 21)
#define SWITCH_EFAN_VBUS_EN0_WORD 0x101u
#define SWITCH_EFAN_LCD_GPIO2_PWM 0x1u

// A masked GPIO write: bits 15:8 select, bits 7:0 are the value (gpio-tegra).
#define SWITCH_EFAN_MASKED(bit, on) ((((bit) & 0xffu) << 8) | ((on) ? ((bit) & 0xffu) : 0u))

static const uint32_t switch_efan_reads[] = {
    SWITCH_EFAN_CAR_RST_L,    SWITCH_EFAN_CAR_CLK_ENB_L, SWITCH_EFAN_PWM_CSR_1,      SWITCH_EFAN_LCD_GPIO2,
    SWITCH_EFAN_SATA_LED,     SWITCH_EFAN_VBUS_EN0,      SWITCH_EFAN_GPIO_A_CNF,     SWITCH_EFAN_GPIO_A_OE,
    SWITCH_EFAN_GPIO_A_OUT,   SWITCH_EFAN_GPIO_CC_CNF,   SWITCH_EFAN_GPIO_CC_OE,     SWITCH_EFAN_GPIO_CC_OUT,
    SWITCH_EFAN_GPIO_V_CNF,   SWITCH_EFAN_PMC_NO_IOPOWER, SWITCH_EFAN_PMC_PWR_DET,
};

static inline int switch_efan_may_read(uint32_t address)
{
    for (size_t i = 0; i < sizeof(switch_efan_reads) / sizeof(switch_efan_reads[0]); ++i)
        if (switch_efan_reads[i] == address)
            return 1;
    return 0;
}

// The rail is never switched off here: no write clears GPIO A5. The PWM off word is written once, by the plan, while the
// pad is still not routed to the PWM block; after that the kernel's duty never goes under the floor.
static inline int switch_efan_may_write(uint32_t address, uint32_t value)
{
    switch (address) {
    case SWITCH_EFAN_PWM_CSR_1:
        return value == switch_fan_pwm_word(0) || value == switch_fan_pwm_word(SWITCH_ERISTA_FAN_FLOOR_DUTY) ||
               value == switch_fan_pwm_word(76) || value == switch_fan_pwm_word(SWITCH_ERISTA_FAN_SAFE_DUTY);
    case SWITCH_EFAN_LCD_GPIO2:
        return value == SWITCH_EFAN_LCD_GPIO2_PWM;
    case SWITCH_EFAN_SATA_LED:
        return value == 1u;
    case SWITCH_EFAN_VBUS_EN0:
        return value == SWITCH_EFAN_VBUS_EN0_WORD;
    case SWITCH_EFAN_GPIO_A_MSK_CNF:
    case SWITCH_EFAN_GPIO_A_MSK_OE:
    case SWITCH_EFAN_GPIO_A_MSK_OUT:
        return value == SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_A5, 1);
    case SWITCH_EFAN_GPIO_CC_MSK_CNF:
    case SWITCH_EFAN_GPIO_CC_MSK_OE:
        return value == SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_CC4, 1);
    case SWITCH_EFAN_GPIO_CC_MSK_OUT:
        return value == SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_CC4, 0);
    case SWITCH_EFAN_GPIO_V_MSK_CNF:
        return value == SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_V4, 0);
    default:
        return 0;
    }
}

// PMC bit 21 clears go through switch_pmc_rmw (the PMC pages are not plainly writable); only that bit may be cleared.
static inline int switch_efan_may_pmc_clear(uint32_t address, uint32_t clear_mask)
{
    return (address == SWITCH_EFAN_PMC_NO_IOPOWER || address == SWITCH_EFAN_PMC_PWR_DET) &&
           clear_mask == SWITCH_EFAN_PMC_GPIO_BIT;
}

// TMP451 over I2C1 (0x4c). One write only: configuration 0x80 takes the sensor out of hekate's shutdown (0xC0) with ALERT
// masked, as hekate's own tmp451_init leaves it. The offsets and the rate stay as the boot chain left them.
#define SWITCH_EFAN_TMP451_CONFIG_WRITE 0x09u
#define SWITCH_EFAN_TMP451_CONFIG_RUN   0x80u
#define SWITCH_EFAN_TMP451_SHUTDOWN_BIT 0x40u

static inline int switch_efan_may_i2c_write(uint8_t reg, uint8_t value)
{
    return reg == SWITCH_EFAN_TMP451_CONFIG_WRITE && value == SWITCH_EFAN_TMP451_CONFIG_RUN;
}

static inline int switch_efan_may_i2c_read(uint8_t reg)
{
    return reg == 0xfeu || reg == 0x03u || reg == 0x02u || reg == 0x01u || reg == 0x10u || reg == 0x00u ||
           reg == 0x15u || reg == 0x11u || reg == 0x12u;
}

struct switch_efan_state {
    uint32_t rst_l, clk_enb_l, pwm_csr, lcd_gpio2, sata_led, vbus_en0;
    uint32_t a_cnf, a_oe, a_out, cc_cnf, cc_oe, cc_out, v_cnf, no_iopower, pwr_det;
};

enum switch_efan_kind { SWITCH_EFAN_WRITE, SWITCH_EFAN_PMC_CLEAR };

struct switch_efan_step {
    enum switch_efan_kind kind;
    uint32_t address;
    uint32_t value;  // WRITE: the word; PMC_CLEAR: the bits to clear
};

#define SWITCH_EFAN_MAX_STEPS 16u

// The PWM block must already run: this plan never touches the PWM clock or reset (a reset pulse zeroes PWM_CSR_0, which
// holds the backlight). Returns the number of steps, or -1 when the clock is off or the block is in reset.
static inline int switch_efan_plan(const struct switch_efan_state *s, struct switch_efan_step *out)
{
    if (!(s->clk_enb_l & SWITCH_EFAN_PWM_CLOCK_BIT) || (s->rst_l & SWITCH_EFAN_PWM_CLOCK_BIT))
        return -1;
    unsigned n = 0;
#define STEP(k, a, v)         \
    do {                      \
        out[n].kind = (k);    \
        out[n].address = (a); \
        out[n].value = (v);   \
        ++n;                  \
    } while (0)
    if (s->pwm_csr != switch_fan_pwm_word(0))
        STEP(SWITCH_EFAN_WRITE, SWITCH_EFAN_PWM_CSR_1, switch_fan_pwm_word(0));
    if (s->sata_led != 1u)
        STEP(SWITCH_EFAN_WRITE, SWITCH_EFAN_SATA_LED, 1u);
    if (!(s->a_cnf & SWITCH_EFAN_GPIO_BIT_A5))
        STEP(SWITCH_EFAN_WRITE, SWITCH_EFAN_GPIO_A_MSK_CNF, SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_A5, 1));
    if (!(s->a_out & SWITCH_EFAN_GPIO_BIT_A5))
        STEP(SWITCH_EFAN_WRITE, SWITCH_EFAN_GPIO_A_MSK_OUT, SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_A5, 1));
    if (!(s->a_oe & SWITCH_EFAN_GPIO_BIT_A5))
        STEP(SWITCH_EFAN_WRITE, SWITCH_EFAN_GPIO_A_MSK_OE, SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_A5, 1));
    if (s->vbus_en0 != SWITCH_EFAN_VBUS_EN0_WORD)
        STEP(SWITCH_EFAN_WRITE, SWITCH_EFAN_VBUS_EN0, SWITCH_EFAN_VBUS_EN0_WORD);
    if (!(s->cc_cnf & SWITCH_EFAN_GPIO_BIT_CC4))
        STEP(SWITCH_EFAN_WRITE, SWITCH_EFAN_GPIO_CC_MSK_CNF, SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_CC4, 1));
    if (s->cc_out & SWITCH_EFAN_GPIO_BIT_CC4)
        STEP(SWITCH_EFAN_WRITE, SWITCH_EFAN_GPIO_CC_MSK_OUT, SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_CC4, 0));
    if (!(s->cc_oe & SWITCH_EFAN_GPIO_BIT_CC4))
        STEP(SWITCH_EFAN_WRITE, SWITCH_EFAN_GPIO_CC_MSK_OE, SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_CC4, 1));
    if (s->no_iopower & SWITCH_EFAN_PMC_GPIO_BIT)
        STEP(SWITCH_EFAN_PMC_CLEAR, SWITCH_EFAN_PMC_NO_IOPOWER, SWITCH_EFAN_PMC_GPIO_BIT);
    if (s->pwr_det & SWITCH_EFAN_PMC_GPIO_BIT)
        STEP(SWITCH_EFAN_PMC_CLEAR, SWITCH_EFAN_PMC_PWR_DET, SWITCH_EFAN_PMC_GPIO_BIT);
    if (s->v_cnf & SWITCH_EFAN_GPIO_BIT_V4)
        STEP(SWITCH_EFAN_WRITE, SWITCH_EFAN_GPIO_V_MSK_CNF, SWITCH_EFAN_MASKED(SWITCH_EFAN_GPIO_BIT_V4, 0));
    if (s->lcd_gpio2 != SWITCH_EFAN_LCD_GPIO2_PWM)
        STEP(SWITCH_EFAN_WRITE, SWITCH_EFAN_LCD_GPIO2, SWITCH_EFAN_LCD_GPIO2_PWM);
#undef STEP
    return (int)n;
}

// The duty the kernel writes for a decision: the curve's step, never under the floor.
static inline uint32_t switch_efan_duty(const struct switch_fan_decision *d)
{
    return d->duty < SWITCH_ERISTA_FAN_FLOOR_DUTY ? SWITCH_ERISTA_FAN_FLOOR_DUTY : d->duty;
}

static inline struct switch_fan_control_limits switch_efan_limits(void)
{
    struct switch_fan_control_limits l = {{SWITCH_ERISTA_FAN_STOP_MILLICELSIUS, SWITCH_ERISTA_FAN_STALE_MS},
                                          SWITCH_ERISTA_FAN_MAX_DROP_MC, SWITCH_ERISTA_FAN_MAX_BAD_READS};
    return l;
}

#endif
