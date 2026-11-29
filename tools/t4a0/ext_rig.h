#ifndef T4A0_EXT_RIG_H
#define T4A0_EXT_RIG_H

#include <stdio.h>
#include <string.h>

#include "ext.h"
#include "gate.h"
#include "guard.h"
#include "profile.h"
#include "sequence.h"
#include "sim.h"

extern unsigned ext_checks, ext_failures;

#define XCHECK(condition, ...) \
    do { \
        ext_checks++; \
        if (!(condition)) { \
            ext_failures++; \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

typedef struct xrig {
    t4a_sim sim;
    t4a_io sim_io, io;
    t4a_guard guard;
    t4a_gate gate;
    t4a_params params;
    t4a_ext ext;
    int once, rcm;
    uint32_t pmc_before;
} xrig;

static inline void xrig_init(xrig *r, enum t4a_profile profile, uint32_t source, uint32_t timeout, uint32_t us_per_access, int rcm)
{
    XCHECK(t4a_profile_make(&r->params, profile, source, timeout) == 0, "profile %d source %u timeout %u", profile, source, timeout);
    t4a_sim_init(&r->sim, r->params.ptv_address);
    r->sim.other_ptv_address = r->params.other_ptv_address;
    r->sim.us_per_access = us_per_access;
    r->sim_io = t4a_sim_io(&r->sim);
    t4a_guard_init(&r->guard, &r->params, &r->sim_io, rcm);
    r->io = t4a_guard_io(&r->guard);
    r->once = 0;
    r->rcm = rcm;
    r->pmc_before = 0;
    r->ext = (t4a_ext){.allow_reset_output = 1};
    t4a_gate_init(&r->gate, &r->params, &r->once);
    if (rcm)
        t4a_gate_enable_rcm(&r->gate);
}

static inline void xrig_pmc(xrig *r, uint32_t value)
{
    r->sim.pmc_scratch0 = r->pmc_before = value;
}

static inline unsigned xrig_writes(const xrig *r)
{
    unsigned n = 0;
    for (unsigned i = 0; i < r->sim.logged; i++)
        n += r->sim.log[i].is_write;
    return n;
}

/* The allowlist written out again, independently of the guard. */
static inline int xrig_write_allowed(const xrig *r, const t4a_access *w)
{
    const t4a_params *p = &r->params;
    if (w->width != 32)
        return 0;
    if (w->address == p->ptv_address)
        return w->value == p->ptv_word || w->value == 0;
    if (w->address == T4A_CONFIG)
        return w->value == p->config_word;
    if (w->address == T4A_COMMAND)
        return w->value == T4A_START || w->value == T4A_DISABLE;
    if (w->address == T4A_UNLOCK)
        return w->value == T4A_UNLOCK_KEY;
    return r->rcm && w->address == T4A_PMC_SCRATCH0 && (w->value == r->pmc_before || w->value == (r->pmc_before | 2u));
}

static inline unsigned xrig_stores_outside_allowlist(const xrig *r)
{
    unsigned n = 0;
    for (unsigned i = 0; i < r->sim.logged; i++)
        n += r->sim.log[i].is_write && !xrig_write_allowed(r, &r->sim.log[i]);
    return n;
}

#endif
