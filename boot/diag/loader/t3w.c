#include "t3w.h"

uint32_t switch_t3w_period(uint32_t window_s)
{
    const uint32_t period = window_s + SWITCH_T3W_MARGIN_S;
    return window_s && period >= window_s && period <= SWITCH_T3W_PERIOD_MAX ? period : 0;
}

unsigned switch_t3w_after_rail(int rail_off, int reset_seen)
{
    if (rail_off)
        return T3W_STOP_TIMER;
    return reset_seen ? T3W_LEAVE_ARMED : T3W_HOLD_POWER;
}
