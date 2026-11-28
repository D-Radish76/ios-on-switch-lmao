#ifndef T4A0_GUARD_H
#define T4A0_GUARD_H

#include "gate.h"

/* An io layer between the gate and the model that forwards only the allowlist and fails everything else, so a gate bug
 * cannot reach I2C5, the PMIC, WDT4, TMR6, TMR9 or any other address. */
typedef struct t4a_guard {
    t4a_params params;
    t4a_io inner;
    int rcm_enabled;
    int pmc_before_known;
    uint32_t pmc_before;
    unsigned blocked_reads, blocked_writes, forwarded_writes;
} t4a_guard;

void t4a_guard_init(t4a_guard *guard, const t4a_params *params, const t4a_io *inner, int rcm_enabled);
t4a_io t4a_guard_io(t4a_guard *guard);

#endif
