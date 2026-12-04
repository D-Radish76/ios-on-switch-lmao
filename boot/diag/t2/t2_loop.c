#include "t2_loop.h"

static int clean(const struct switch_t2_result *r)
{
    return r->stop == T2_STOP_NONE && !r->inconsistent && !r->not_in_shutdown && r->done_us != 0;
}

void switch_t2_loop_step(const struct switch_t2_bus *bus, struct switch_fan_control *control, uint32_t now_ms,
                         struct switch_t2_loop_pass *pass)
{
    switch_t2_run(bus, &pass->sensor);
    pass->reading_taken = 0;
    if (clean(&pass->sensor))
        pass->reading_taken = switch_fan_control_feed(control, now_ms, pass->sensor.new_sample.remote_high,
                                                      pass->sensor.new_sample.remote_low, pass->sensor.status_last,
                                                      pass->sensor.config_after);
    else
        switch_fan_control_fail(control);
    pass->decision = switch_fan_control_decide(control, now_ms);
}
