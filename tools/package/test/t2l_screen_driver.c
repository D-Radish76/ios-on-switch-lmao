/* Draws the T2-L screen lines the loader's own report code makes, from a scripted result, as the owner would transcribe them. The
 * result is scripted (the loop logic is tested on the host model); the lines and the curve are the real code. Build with the T2-L
 * parameters as -DSWITCH_T2L_* (tools/package/t2l_params.py --defines). */
#include <stdio.h>
#include <string.h>

#include "../../../kits/SwitchFan/SwitchFan.h"
#include "t2l_report.h"

int main(int argc, char **argv)
{
    const char *scenario = argc > 1 ? argv[1] : "normal";
    struct switch_t2l_result r;
    memset(&r, 0, sizeof r);
    r.probe.rst_devices_l = 0x049102ca;
    r.probe.clk_out_enb_l = 0x9802d131;
    r.probe.source_i2c1 = 3;
    r.probe.pllp_base = 0x48115408;
    r.probe.cnfg = 0x2842;
    r.probe.divisor = 0x50001;
    r.probe.divisor_after = 0xff0001;
    r.limits.fan.stop_millicelsius = SWITCH_T2L_STOP_MILLICELSIUS;
    r.limits.fan.stale_after_ms = SWITCH_T2L_STALE_MS;
    r.limits.max_drop_millicelsius = SWITCH_T2L_MAX_DROP_MILLICELSIUS;
    r.limits.max_bad_reads = SWITCH_T2L_MAX_BAD_READS;
    r.planned_passes = SWITCH_T2L_PASSES;
    r.period_us = SWITCH_T2L_PERIOD_US;
    r.max_runtime_us = SWITCH_T2L_MAX_RUNTIME_US;
    r.passes = r.taken = SWITCH_T2L_PASSES;
    r.first_millicelsius = 34312;
    r.last_millicelsius = 35250;
    r.highest_millicelsius = 35562;
    r.elapsed_us = (uint64_t)(SWITCH_T2L_PASSES - 1) * SWITCH_T2L_PERIOD_US + 400000;
    r.longest_pass_us = 61000;
    r.prelude_ran = 1;
    if (!strcmp(scenario, "warm")) {
        r.highest_millicelsius = 47875;
        r.last_millicelsius = 47500;
    } else if (!strcmp(scenario, "refused")) {
        r.taken -= 2;
        r.refused_or_failed = 2;
        r.last.sensor.stop = 0x0401;
    } else if (!strcmp(scenario, "hot")) {
        r.passes = 4;
        r.taken = 4;
        r.highest_millicelsius = SWITCH_T2L_STOP_MILLICELSIUS;
        r.last_millicelsius = SWITCH_T2L_STOP_MILLICELSIUS;
        r.stop = T2L_STOP_REQUESTED;
        r.elapsed_us = 3 * SWITCH_T2L_PERIOD_US + 200000;
    } else if (!strcmp(scenario, "cap")) {
        r.passes = r.taken = 3;
        r.stop = T2L_STOP_TIME_CAP;
        r.elapsed_us = SWITCH_T2L_MAX_RUNTIME_US + 1000;
    } else if (!strcmp(scenario, "short")) {
        r.passes = r.taken = SWITCH_T2L_PASSES - 1;
    }
    r.highest_duty = switch_fan_curve(r.highest_millicelsius / 1000, 0);
    struct switch_t2l_line lines[SWITCH_T2L_LINES];
    switch_t2l_lines(&r, lines);
    for (unsigned i = 0; i < SWITCH_T2L_LINES; ++i)
        if (lines[i].text.length)
            puts(lines[i].text.text);
    return 0;
}
