#ifndef SWITCH_DIAG_T2_LOOP_H
#define SWITCH_DIAG_T2_LOOP_H
#include "../../../kits/SwitchFan/SwitchFanControl.h"
#include "t2.h"

/* One pass of the temperature loop: T2's one-shot sequence on the bus, its bytes into the fan control, the control's answer.
 * The bus is the T2 bus (controller already set up by the prelude). Nothing here touches a register but through the bus, and
 * the only sensor write is T2's one-shot. A run that did not end cleanly is a failed read, never a reading. */
struct switch_t2_loop_pass {
    struct switch_t2_result sensor;
    int reading_taken;
    struct switch_fan_decision decision;
};

void switch_t2_loop_step(const struct switch_t2_bus *bus, struct switch_fan_control *control, uint32_t now_ms,
                         struct switch_t2_loop_pass *pass);
#endif
