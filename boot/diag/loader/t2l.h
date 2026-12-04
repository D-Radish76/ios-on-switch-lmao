#ifndef SWITCH_DIAG_T2L_H
#define SWITCH_DIAG_T2L_H
#include "t2_image.h"
#include "../t2/t2_loop.h"

/* T2-L: T2's prelude once, then the temperature loop over the T2 bus for a fixed number of passes. It reads the SoC temperature
 * and shows what the fan decision would be; it never writes a fan register (the allowlist is T2's own). The limits are the owner's
 * and have no default here (ERISTA_T3_B_PREP.md). */
enum {
    T2L_STOP_NONE = 0,
    T2L_STOP_REQUESTED = 0xc01, /* the control asked for the stop path: the run ends early, nothing to switch off */
    T2L_STOP_NO_READING = 0xc02, /* every pass failed or was refused: the loop never had a temperature */
    T2L_STOP_TIME_CAP = 0xc03    /* the run reached its time cap before its last pass */
};

struct switch_t2l_result {
    int stop;
    unsigned writes, transfers;
    struct switch_t2_probe probe;
    unsigned passes, taken, refused_or_failed;
    int32_t first_millicelsius, last_millicelsius, highest_millicelsius;
    uint32_t highest_duty;
    struct switch_t2_loop_pass last;
    int prelude_ran;
    struct switch_fan_control_limits limits;
    unsigned planned_passes;
    uint32_t period_us, max_runtime_us;
    uint64_t elapsed_us, longest_pass_us;
};

/* max_runtime_us is checked before each pass, so a run can pass it by at most one pass. */
void switch_t2l_run_with(const struct switch_t2_io *io, const struct switch_fan_control_limits *limits, unsigned passes,
                         uint32_t period_us, uint32_t max_runtime_us, struct switch_t2l_result *result);

/* On the loader's own io with the owner's limits from the build (SWITCH_T2L_* in t2_access.c, no default). */
void switch_t2l_run_on_hardware(struct switch_t2l_result *result);
#endif
