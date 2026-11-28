#include "ext_rig.h"

static void forwarded_only_allowlist(void)
{
    static const uint32_t ranges[][2] = {{0x60005000u, 0x60005200u}, {0x7000d000u, 0x7000d200u}, {0x7000e400u, 0x7000e500u}};
    for (int rcm = 0; rcm < 2; rcm++)
        for (unsigned w = 0; w < 2; w++)
            for (unsigned g = 0; g < 3; g++)
                for (uint32_t a = ranges[g][0]; a < ranges[g][1]; a += 4) {
                    xrig r;
                    uint64_t v = 0;
                    int ok;
                    xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 60, 0, rcm);
                    if (w == 0) {
                        int expect = a == T4A_TMRUS || a == 0x60005060u || a == 0x60005070u || a == T4A_CONFIG || a == T4A_STATUS ||
                                     (rcm && a == T4A_PMC_SCRATCH0);
                        ok = r.io.read(r.io.context, a, 32, &v) == T4A_OK;
                        XCHECK(ok == expect, "read %08x %s", a, expect ? "allowed" : "blocked");
                        XCHECK(r.sim.logged == (unsigned)expect, "read %08x reaches the model only when allowed", a);
                    } else {
                        for (uint64_t value = 0; value < 4; value++)
                            r.io.write(r.io.context, a, 32, value == 3 ? 0xc45a : value == 2 ? r.params.ptv_word : value);
                        XCHECK(xrig_stores_outside_allowlist(&r) == 0, "write %08x: no store outside the allowlist", a);
                    }
                }
    for (unsigned a = 0; a < 6; a++) {
        static const uint32_t forbidden[] = {0x7000d000u, 0x7000d03cu, 0x60005068u, 0x60005080u, 0x60005088u, 0x60005180u};
        xrig r;
        xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 60, 0, 1);
        uint64_t v;
        XCHECK(r.io.read(r.io.context, forbidden[a], 32, &v) != T4A_OK && r.io.write(r.io.context, forbidden[a], 32, 1) != T4A_OK &&
                   r.sim.logged == 0 && r.guard.blocked_reads == 1 && r.guard.blocked_writes == 1,
               "%08x: I2C5, TMR6, TMR9, TMR10 and WDT4 refused", forbidden[a]);
    }
    xrig r;
    uint64_t v;
    xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 60, 0, 0);
    XCHECK(r.io.write(r.io.context, T4A_PMC_SCRATCH0, 32, 2) != T4A_OK && r.io.read(r.io.context, T4A_PMC_SCRATCH0, 32, &v) != T4A_OK &&
               r.sim.logged == 0, "PMC_SCRATCH0 is closed while the RCM switch is off");
    xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 60, 0, 1);
    XCHECK(r.io.write(r.io.context, T4A_PMC_SCRATCH0, 32, 2) != T4A_OK && r.sim.logged == 0, "no PMC write before the value was read");
    for (unsigned width = 8; width <= 64; width *= 2)
        XCHECK(width == 32 || (r.io.read(r.io.context, T4A_STATUS, width, &v) != T4A_OK && r.io.write(r.io.context, T4A_CONFIG, width, r.params.config_word) != T4A_OK),
               "width %u refused by the guard", width);
}

static void default_off(void)
{
    xrig r;
    xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000, 0);
    xrig_pmc(&r, 0x40);
    t4a_ext_arm(&r.ext, &r.gate, &r.io);
    unsigned accesses = r.sim.accesses;
    XCHECK(t4a_gate_rcm_request(&r.gate, &r.io) == T4A_DENIED && r.sim.accesses == accesses && r.sim.pmc_scratch0 == 0x40,
           "a request without the switch is denied with no access");
    XCHECK(t4a_gate_finish(&r.gate, &r.io) == T4A_REFUSED_RUN && r.gate.state == T4A_STOPPED, "finish stops");
    for (unsigned i = 0; i < r.sim.logged; i++)
        XCHECK(r.sim.log[i].address != T4A_PMC_SCRATCH0, "RCM off: PMC_SCRATCH0 never touched");
    t4a_gate_enable_rcm(&r.gate);
    XCHECK(!r.gate.rcm_enabled, "the switch cannot be turned on after the run started");
}

static unsigned pmc_log(const xrig *r, unsigned *first_write, unsigned *unlock_at, unsigned *last_write)
{
    unsigned n = 0;
    *first_write = *unlock_at = *last_write = 0;
    for (unsigned i = 0; i < r->sim.logged; i++) {
        if (r->sim.log[i].address == T4A_PMC_SCRATCH0 && r->sim.log[i].is_write) {
            *first_write = n++ ? *first_write : i + 1;
            *last_write = i + 1;
        }
        if (r->sim.log[i].address == T4A_UNLOCK)
            *unlock_at = i + 1;
    }
    return n;
}

static void request_and_clear(void)
{
    static const uint32_t before[] = {0, 8, 0x40000000u, 0xfffffffdu};
    for (unsigned b = 0; b < 4; b++) {
        xrig r;
        unsigned first, unlock, last;
        xrig_init(&r, T4A_PROFILE_MAINLINE, 7, 120, 250000, 1);
        xrig_pmc(&r, before[b]);
        XCHECK(t4a_ext_arm(&r.ext, &r.gate, &r.io) == T4A_ALLOWED && t4a_gate_rcm_request(&r.gate, &r.io) == T4A_ALLOWED, "armed and requested");
        XCHECK(r.sim.pmc_scratch0 == (before[b] | 2u) && r.gate.rcm_set, "other bits kept, bit 1 set");
        XCHECK(t4a_gate_rcm_request(&r.gate, &r.io) == T4A_DENIED, "one request per run");
        XCHECK(t4a_gate_finish(&r.gate, &r.io) == T4A_REFUSED_RUN && r.gate.state == T4A_STOPPED && r.sim.pmc_scratch0 == before[b] && !r.gate.rcm_set,
               "finish restores PMC_SCRATCH0 and stops");
        XCHECK(pmc_log(&r, &first, &unlock, &last) == 2 && first < last && last < unlock, "set, then clear, and the clear comes before the stop order");
        XCHECK(xrig_stores_outside_allowlist(&r) == 0 && r.guard.blocked_writes == 0, "no stray store");
        XCHECK(t4a_gate_rcm_request(&r.gate, &r.io) == T4A_DENIED, "no request after the stop");
    }
    xrig r;
    xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000, 1);
    XCHECK(t4a_gate_rcm_request(&r.gate, &r.io) == T4A_DENIED && r.sim.accesses == 0, "no request before the gate is armed");
    xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000, 1);
    xrig_pmc(&r, 2);
    t4a_ext_arm(&r.ext, &r.gate, &r.io);
    XCHECK(t4a_gate_rcm_request(&r.gate, &r.io) == T4A_REFUSED_RUN && r.gate.cause == T4A_CAUSE_RCM_PRESET && r.gate.state == T4A_STOPPED &&
               r.sim.pmc_scratch0 == 2 && !r.gate.rcm_set, "a request bit already set stops the model and is left alone");
}

static void abort_path(void)
{
    xrig r;
    unsigned first, unlock, last;
    xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000, 1);
    t4a_ext_arm(&r.ext, &r.gate, &r.io);
    t4a_gate_rcm_request(&r.gate, &r.io);
    t4a_gate_abort(&r.gate, &r.io, T4A_CAUSE_REFUSAL);
    XCHECK(r.gate.state == T4A_STOPPED && r.sim.pmc_scratch0 == 0 && pmc_log(&r, &first, &unlock, &last) == 2 && first < unlock && last > unlock,
           "an abort stops the timer first and clears the request after");
}

static void landing(void)
{
    for (int request = 0; request < 2; request++) {
        xrig r;
        xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 8, 250000, request);
        t4a_ext_arm(&r.ext, &r.gate, &r.io);
        if (request)
            t4a_gate_rcm_request(&r.gate, &r.io);
        t4a_sim_advance(&r.sim, 9000000);
        XCHECK(r.sim.reset_taken && r.sim.landing_rcm == request, "request %d: the model reset lands %s", request, request ? "in RCM" : "without an RCM request");
    }
}

static void rcm_faults(void)
{
    xrig base;
    unsigned stopped = 0, failed = 0, hung = 0;
    xrig_init(&base, T4A_PROFILE_MAINLINE, 5, 120, 250000, 1);
    xrig_pmc(&base, 0x10);
    t4a_ext_arm(&base.ext, &base.gate, &base.io);
    t4a_gate_rcm_request(&base.gate, &base.io);
    t4a_gate_finish(&base.gate, &base.io);
    for (unsigned index = 0; index < base.sim.accesses + 3; index++)
        for (int kind = T4A_FAULT_BUS; kind < T4A_FAULT_KINDS; kind++) {
            xrig r;
            xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000, 1);
            xrig_pmc(&r, 0x10);
            t4a_sim_inject(&r.sim, index, kind);
            if (t4a_ext_arm(&r.ext, &r.gate, &r.io) == T4A_ALLOWED && t4a_gate_rcm_request(&r.gate, &r.io) == T4A_ALLOWED)
                t4a_gate_finish(&r.gate, &r.io);
            XCHECK(xrig_stores_outside_allowlist(&r) == 0 && r.sim.starts <= 1, "access %u kind %d: no stray store", index, kind);
            XCHECK(r.gate.state == T4A_ARMED || t4a_gate_is_terminal(&r.gate), "access %u kind %d settles", index, kind);
            if (r.gate.state == T4A_STOPPED)
                XCHECK(r.sim.pmc_scratch0 == 0x10 && !r.gate.rcm_set, "access %u kind %d: STOPPED leaves no RCM request", index, kind);
            stopped += r.gate.state == T4A_STOPPED, failed += r.gate.state == T4A_STOP_FAILED, hung += r.gate.state == T4A_HUNG;
            if (r.gate.state == T4A_STOP_FAILED && r.gate.rcm_set)
                XCHECK(r.sim.pmc_scratch0 != 0x10 || kind == T4A_FAULT_CORRUPT, "access %u kind %d: rcm_set is only kept while the request may be live", index, kind);
        }
    XCHECK(stopped && failed && hung, "RCM faults reach stopped, stop failed and hung");
    printf("rcm faults: stopped %u, stop failed %u, hung %u\n", stopped, failed, hung);
}

void run_rcm_tests(void)
{
    forwarded_only_allowlist();
    default_off();
    request_and_clear();
    abort_path();
    landing();
    rcm_faults();
}
