#ifndef SWITCH_FAN_CONTROL_H
#define SWITCH_FAN_CONTROL_H

#include "kits/SwitchFan/SwitchFan.h"

// The loop that sits between the TMP451 bytes a loader reads (the T2 path) and the duty it may write: it screens each
// reading, remembers the last good one and its time, and asks switch_fan_decide. Every doubt ends at the top step, and a
// run of doubts ends in a stop request. No register access, no clock of its own: the caller passes milliseconds.
struct switch_fan_control_limits {
    struct switch_fan_limits fan;
    int32_t max_drop_millicelsius;  // a reading this far under the last good one inside the stale window is a glitch
    uint32_t max_bad_reads;         // this many bad reads in a row ask for the stop path
};

struct switch_fan_control {
    struct switch_fan_control_limits limits;
    struct switch_tmp451_reading last_good;
    uint32_t last_good_ms;
    uint32_t bad_streak;
    uint32_t duty;
};

static inline void switch_fan_control_init(struct switch_fan_control *c, const struct switch_fan_control_limits *limits)
{
    c->limits = *limits;
    c->last_good.valid = 0;
    c->last_good.millicelsius = 0;
    c->last_good_ms = 0;
    c->bad_streak = 0;
    c->duty = 0;
}

static inline uint32_t switch_fan_control_age_ms(const struct switch_fan_control *c, uint32_t now_ms)
{
    return now_ms >= c->last_good_ms ? now_ms - c->last_good_ms : 0xffffffffu;  // a clock that went back is stale
}

// A read that did not produce a conversion at all (a bus error, a timeout, a wrong sensor id). It counts as a bad read.
static inline void switch_fan_control_fail(struct switch_fan_control *c)
{
    if (c->bad_streak < 0xffffffffu)
        ++c->bad_streak;
}

// One conversion's bytes from the SoC (remote) channel. Returns 1 if the reading was taken, 0 if it was refused.
// Refused: not a reading (busy, open diode, extended range); exactly 0 C, which a shorted diode also reads; a drop under
// max_drop from a fresh good reading. A rise is never refused: a hot reading must not be ignored.
static inline int switch_fan_control_feed(struct switch_fan_control *c, uint32_t now_ms, uint8_t high, uint8_t low,
                                          uint8_t status, uint8_t config)
{
    const struct switch_tmp451_reading r = switch_tmp451_decode(high, low, status, config, 1);
    int ok = r.valid && r.millicelsius != 0;
    if (ok && c->last_good.valid && switch_fan_control_age_ms(c, now_ms) <= c->limits.fan.stale_after_ms &&
        c->last_good.millicelsius - r.millicelsius > c->limits.max_drop_millicelsius)
        ok = 0;
    if (!ok) {
        switch_fan_control_fail(c);
        return 0;
    }
    c->last_good = r;
    c->last_good_ms = now_ms;
    c->bad_streak = 0;
    return 1;
}

// The answer for now. The held duty is the last one this function returned.
static inline struct switch_fan_decision switch_fan_control_decide(struct switch_fan_control *c, uint32_t now_ms)
{
    struct switch_fan_decision d =
        switch_fan_decide(&c->limits.fan, c->last_good, switch_fan_control_age_ms(c, now_ms), c->duty);
    if (c->bad_streak >= c->limits.max_bad_reads && d.action != SWITCH_FAN_STOP_REQUEST) {
        d.action = SWITCH_FAN_STOP_REQUEST;
        d.duty = 102u;
    }
    c->duty = d.duty;
    return d;
}

#endif
