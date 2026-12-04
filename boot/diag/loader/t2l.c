#include "t2l.h"

/* No struct assignment below: it would call memcpy, which the loader image does not link. */

static void clear(struct switch_t2l_result *result)
{
    for (volatile uint8_t *b = (volatile uint8_t *)result; b < (volatile uint8_t *)(result + 1); ++b)
        *b = 0;
}

static void note(struct switch_t2l_result *result, const struct switch_t2_loop_pass *pass,
                 const struct switch_fan_control *control)
{
    ++result->passes;
    if (!pass->reading_taken) {
        ++result->refused_or_failed;
        return;
    }
    const int32_t mc = control->last_good.millicelsius;
    if (!result->taken)
        result->first_millicelsius = mc;
    ++result->taken;
    result->last_millicelsius = mc;
    if (mc > result->highest_millicelsius || result->taken == 1)
        result->highest_millicelsius = mc;
    if (pass->decision.duty > result->highest_duty)
        result->highest_duty = pass->decision.duty;
}

void switch_t2l_run_with(const struct switch_t2_io *io, const struct switch_fan_control_limits *limits, unsigned passes,
                         uint32_t period_us, uint32_t max_runtime_us, struct switch_t2l_result *result)
{
    clear(result);
    result->limits.fan.stop_millicelsius = limits->fan.stop_millicelsius;
    result->limits.fan.stale_after_ms = limits->fan.stale_after_ms;
    result->limits.max_drop_millicelsius = limits->max_drop_millicelsius;
    result->limits.max_bad_reads = limits->max_bad_reads;
    result->planned_passes = passes;
    result->period_us = period_us;
    result->max_runtime_us = max_runtime_us;
    struct switch_t2_hw hw = {io, 0, 0, 0};
    if (switch_t2_prelude(&hw, &result->probe)) {
        result->prelude_ran = 1;
        struct switch_t2_bus bus;
        switch_t2_hw_bus(&hw, &bus);
        struct switch_fan_control control;
        switch_fan_control_init(&control, limits);
        const uint64_t start = bus.now_us(bus.context);
        for (unsigned pass = 0; pass < passes && !hw.stop && !result->stop; ++pass) {
            if (pass)
                bus.wait_us(bus.context, period_us);
            const uint64_t pass_start = bus.now_us(bus.context);
            if (pass_start - start >= max_runtime_us) {
                result->stop = T2L_STOP_TIME_CAP;
                break;
            }
            switch_t2_loop_step(&bus, &control, bus.now_us(bus.context) / 1000u, &result->last);
            note(result, &result->last, &control);
            const uint64_t pass_us = bus.now_us(bus.context) - pass_start;
            if (pass_us > result->longest_pass_us)
                result->longest_pass_us = pass_us;
            if (result->last.decision.action == SWITCH_FAN_STOP_REQUEST)
                result->stop = T2L_STOP_REQUESTED;
        }
        if (!result->stop && !result->taken)
            result->stop = T2L_STOP_NO_READING;
        result->elapsed_us = bus.now_us(bus.context) - start;
    }
    if (hw.stop)
        result->stop = hw.stop;
    result->writes = hw.writes;
    result->transfers = hw.transfers;
}
