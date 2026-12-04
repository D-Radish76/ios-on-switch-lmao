// SPDX-License-Identifier: BSD-2-Clause-Patent
// The Erista's fan and heat decisions, free of registers, so a loader or driver step and the host tests make the same
// ones. The curve and the PWM word are hekate 8e1392d's (bdk/thermal/fan.c, Nyx's fan loop); the TMP451 words are the
// part's data sheet as ERISTA_T2_DESIGN.md reads it. The limits are the caller's: the owner sets them, and nothing here
// has a default that a run could pick up.
#ifndef SWITCH_FAN_H
#define SWITCH_FAN_H

#include <stdint.h>

#define SWITCH_FAN_DUTY_MAX     236u
#define SWITCH_FAN_PWM_ENABLE   0x80000000u
#define SWITCH_FAN_PWM_OFF_WORD 0x81000000u

// PWM_CSR_1 is inverted: the field is 236 minus the duty. Duty 0 is hekate's off word, not field 236.
static inline uint32_t switch_fan_pwm_word(uint32_t duty)
{
    if (duty == 0u)
        return SWITCH_FAN_PWM_OFF_WORD;
    if (duty > SWITCH_FAN_DUTY_MAX)
        duty = SWITCH_FAN_DUTY_MAX;
    return SWITCH_FAN_PWM_ENABLE | ((SWITCH_FAN_DUTY_MAX - duty) << 16);
}

// Nyx's table on the SoC temperature in whole degrees. 40 and 41 keep the last duty (the hysteresis); a last duty that
// is not a step of the table is treated as off, so an unknown start never holds a duty nobody chose.
static inline uint32_t switch_fan_curve(int32_t celsius, uint32_t last_duty)
{
    if (celsius >= 52)
        return 102u;
    if (celsius >= 47)
        return 76u;
    if (celsius >= 42)
        return 51u;
    if (celsius <= 39)
        return 0u;
    return last_duty == 51u || last_duty == 76u || last_duty == 102u ? last_duty : 0u;
}

// hekate counts edges for a window and takes two edges per turn: rpm = edges / 2 * 60 s / window. A polled count loses
// edges on a fast fan, so the figure is a floor.
static inline uint32_t switch_fan_rpm(uint32_t edges, uint32_t window_ms)
{
    return window_ms ? (uint32_t)((uint64_t)edges * 30000u / window_ms) : 0u;
}

// TMP451 status bits.
#define SWITCH_TMP451_BUSY 0x80u
#define SWITCH_TMP451_OPEN 0x04u
// Configuration bit 2 selects the extended range (+64 C offset); hekate runs the standard range.
#define SWITCH_TMP451_CONFIG_EXTENDED 0x04u

struct switch_tmp451_reading {
    int valid;
    int32_t millicelsius;
};

// One channel from its high and low data bytes (the 12 bit value is the high byte and the low byte's upper nibble, 62.5
// mC a step). Not valid: the remote diode is open, a conversion is in flight, or the extended range is on (this decoder
// is for the standard range, where a short and 0 C read the same and are not told apart).
static inline struct switch_tmp451_reading switch_tmp451_decode(uint8_t high, uint8_t low, uint8_t status, uint8_t config,
                                                                int remote)
{
    struct switch_tmp451_reading r = {0, 0};
    if ((status & SWITCH_TMP451_BUSY) || (remote && (status & SWITCH_TMP451_OPEN)) ||
        (config & SWITCH_TMP451_CONFIG_EXTENDED))
        return r;
    r.valid = 1;
    r.millicelsius = (int32_t)(((uint32_t)high << 4 | (low >> 4)) * 625u / 10u);
    return r;
}

enum switch_fan_action {
    SWITCH_FAN_RUN,          // follow the curve
    SWITCH_FAN_FULL,         // the sensor cannot be trusted: fan at the table's top step, and keep asking for a stop
    SWITCH_FAN_STOP_REQUEST, // the SoC is at or over the owner's limit: end the run through the stop path
};

struct switch_fan_limits {
    int32_t stop_millicelsius;   // the SoC diode's stop limit, set by the owner for this run
    uint32_t stale_after_ms;     // a reading older than this is no reading
};

struct switch_fan_decision {
    enum switch_fan_action action;
    uint32_t duty;
};

// What to do with the latest remote (SoC) reading. A reading that is not valid or is stale never lowers the fan: the
// answer is the top step. A reading at the stop limit asks for the stop path and keeps the fan at the top step while
// it is taken. Nothing here switches a safety mechanism off.
static inline struct switch_fan_decision switch_fan_decide(const struct switch_fan_limits *limits,
                                                           struct switch_tmp451_reading reading, uint32_t age_ms,
                                                           uint32_t last_duty)
{
    struct switch_fan_decision d = {SWITCH_FAN_FULL, 102u};
    if (!reading.valid || age_ms > limits->stale_after_ms)
        return d;
    if (reading.millicelsius >= limits->stop_millicelsius) {
        d.action = SWITCH_FAN_STOP_REQUEST;
        return d;
    }
    d.action = SWITCH_FAN_RUN;
    d.duty = switch_fan_curve(reading.millicelsius / 1000, last_duty);
    return d;
}

#endif
