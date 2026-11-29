#include "ext_rig.h"

unsigned ext_checks, ext_failures;
void run_profile_tests(void);
void run_rcm_tests(void);
void run_counter_tests(void);

static int arm(xrig *r)
{
    return t4a_ext_arm(&r->ext, &r->gate, &r->io);
}

static void nominal(void)
{
    for (uint32_t source = 5; source <= 7; source += 2) {
        xrig n, m;
        xrig_init(&n, T4A_PROFILE_NVIDIA, source, 120, 1000000, 0);
        xrig_init(&m, T4A_PROFILE_MAINLINE, source, 120, 250000, 0);
        XCHECK(arm(&n) == T4A_ALLOWED && n.gate.state == T4A_ARMED && t4a_gate_may_park(&n.gate), "NVIDIA arms, source %u", source);
        XCHECK(n.ext.evidence == T4A_EVIDENCE_ACTIVE_ONLY && n.ext.interval_us >= 1000000u, "NVIDIA ends with active-only evidence");
        XCHECK(arm(&m) == T4A_ALLOWED && m.gate.state == T4A_ARMED, "mainline arms, source %u", source);
        XCHECK(m.ext.evidence == T4A_EVIDENCE_COUNT_DECREASED && m.ext.interval_us >= 250000u, "mainline sees the count decrease");
        for (xrig *r = &n; r; r = r == &n ? &m : 0) {
            XCHECK(xrig_writes(r) == 3 && r->sim.starts == 1 && r->sim.stray_writes == 0 && r->guard.blocked_writes == 0, "three writes, one START");
            XCHECK(r->guard.blocked_reads == 0 && xrig_stores_outside_allowlist(r) == 0 && !r->sim.reset_taken, "no blocked access, no stray store");
        }
    }
}

static void status_transitions(void)
{
    static const struct { enum t4a_profile kind; uint32_t timeout, tick_us, period; } cases[] = {
        {T4A_PROFILE_MAINLINE, 3, 250000, 3}, {T4A_PROFILE_MAINLINE, 8, 250000, 8}, {T4A_PROFILE_NVIDIA, 8, 2000000, 1},
        {T4A_PROFILE_NVIDIA, 255, 63750000, 1},
    };
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        xrig r;
        uint64_t step = cases[c].tick_us / 2, last_count = 0;
        xrig_init(&r, cases[c].kind, 7, cases[c].timeout, 0, 0);
        XCHECK(t4a_model_run(&r.gate, &r.io) == T4A_ALLOWED, "armed for case %u", c);
        for (uint64_t e = 0; !r.sim.reset_taken && e < 2 + 5 * cases[c].timeout * 1000000ull / step; e++) {
            uint64_t ticks = r.sim.elapsed_us / cases[c].tick_us, expiries = ticks / cases[c].period;
            uint32_t sts = t4a_sim_status(&r.sim);
            uint32_t count = cases[c].period - ticks % cases[c].period;
            if (expiries < 4) {
                XCHECK((sts & 1) && ((sts >> 4) & 0xff) == count && ((sts >> 12) & 3) == (expiries > 3 ? 3 : expiries),
                       "case %u at %llu us: active, count %u, expiry %llu, got %08x", c, (unsigned long long)r.sim.elapsed_us, count,
                       (unsigned long long)expiries, sts);
                XCHECK(count <= cases[c].period && count >= 1, "count stays within its period");
                if (e)
                    XCHECK(count <= last_count || count == cases[c].period, "count only decreases inside a period, reloads at an expiry");
                last_count = count;
            }
            t4a_sim_advance(&r.sim, step);
        }
        XCHECK(r.sim.reset_taken && r.sim.elapsed_us >= 4ull * cases[c].period * cases[c].tick_us &&
                   r.sim.elapsed_us < 4ull * cases[c].period * cases[c].tick_us + step,
               "case %u: the model resets on the fourth expiry and not before", c);
        XCHECK(!(t4a_sim_status(&r.sim) & 1) && !r.sim.landing_rcm, "case %u: after the reset STS is idle and no RCM request was set", c);
    }
}

static void failure_models(void)
{
    static const struct { enum t4a_profile kind; uint32_t us; enum t4a_sts_fault fault; enum t4a_cause cause; } cases[] = {
        {T4A_PROFILE_MAINLINE, 250000, T4A_STS_NEVER_ACTIVE, T4A_CAUSE_NOT_COUNTING},
        {T4A_PROFILE_MAINLINE, 250000, T4A_STS_STATIC_COUNT, T4A_CAUSE_NOT_COUNTING},
        {T4A_PROFILE_MAINLINE, 250000, T4A_STS_EARLY_EXPIRY, T4A_CAUSE_EARLY_EXPIRY},
        {T4A_PROFILE_MAINLINE, 250000, T4A_STS_IDLE_ON_SECOND_READ, T4A_CAUSE_NOT_COUNTING},
        {T4A_PROFILE_MAINLINE, 1000, T4A_STS_TRUTHFUL, T4A_CAUSE_WAIT_CAP},
        {T4A_PROFILE_NVIDIA, 1000000, T4A_STS_NEVER_ACTIVE, T4A_CAUSE_NOT_COUNTING},
        {T4A_PROFILE_NVIDIA, 1000000, T4A_STS_EARLY_EXPIRY, T4A_CAUSE_EARLY_EXPIRY},
        {T4A_PROFILE_NVIDIA, 10000000, T4A_STS_TRUTHFUL, T4A_CAUSE_EARLY_EXPIRY},
    };
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        xrig r;
        xrig_init(&r, cases[c].kind, 5, 120, cases[c].us, 0);
        r.sim.sts_fault = cases[c].fault;
        XCHECK(arm(&r) == T4A_REFUSED_RUN && r.gate.state == T4A_STOPPED && r.gate.cause == cases[c].cause, "failure case %u stops, cause %d got %d", c, cases[c].cause, r.gate.cause);
        XCHECK(xrig_writes(&r) == 6 && !t4a_sim_counting(&r.sim) && !(t4a_sim_status(&r.sim) & 1) && r.ext.evidence == T4A_EVIDENCE_NONE,
               "failure case %u: arm writes then stop writes, nothing counting", c);
    }
    xrig r;
    xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000, 0);
    r.sim.tmrus_frozen = 1;
    XCHECK(arm(&r) == T4A_REFUSED_RUN && r.gate.cause == T4A_CAUSE_WAIT_CAP && r.ext.wait_reads == T4A_WAIT_READS_MAX, "a frozen TMRUS ends the wait at the read cap");
    xrig_init(&r, T4A_PROFILE_NVIDIA, 5, 120, 1000000, 0);
    r.sim.sts_fault = T4A_STS_STATIC_COUNT;
    XCHECK(arm(&r) == T4A_ALLOWED && r.ext.evidence == T4A_EVIDENCE_ACTIVE_ONLY, "period 1 cannot tell a static count from a live one");
}

static void refusals(void)
{
    for (uint32_t source = 5; source <= 7; source += 2)
        for (int field = 0; field < 4; field++)
            for (int bit = 0; bit < 32; bit++) {
                xrig r;
                xrig_init(&r, T4A_PROFILE_MAINLINE, source, 60, 250000, 0);
                uint32_t v = 1u << bit;
                if (field == 0)
                    r.sim.ptv = v;
                else if (field == 1)
                    r.sim.config = v;
                else if (field == 2)
                    r.sim.status = v;
                else
                    r.sim.other_ptv = v;
                XCHECK(arm(&r) == T4A_REFUSED_RUN && r.gate.state == T4A_REFUSED && xrig_writes(&r) == 0 && !r.sim.started,
                       "source %u field %d bit %d busy: refused with no write", source, field, bit);
                XCHECK(r.gate.cause == (field == 3 ? T4A_CAUSE_CONFLICT : T4A_CAUSE_NOT_IDLE), "field %d bit %d cause %d", field, bit, r.gate.cause);
            }
    xrig r;
    for (int mutate = 0; mutate < 6; mutate++) {
        xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 60, 250000, 0);
        if (mutate == 0)
            r.gate.params.ptv_address = 0x60005070u;
        else if (mutate == 1)
            r.gate.params.config_word = (r.gate.params.config_word & ~0xfu) | 7;
        else if (mutate == 2)
            r.gate.params.config_word |= 1u << 14;
        else if (mutate == 3)
            r.gate.params.config_word &= ~0xfu;
        else if (mutate == 4)
            r.gate.params.profile = T4A_PROFILE_NVIDIA;
        else
            r.gate.params.other_ptv_address = 0x60005088u;
        XCHECK(arm(&r) == T4A_REFUSED_RUN && r.gate.cause == T4A_CAUSE_BAD_PARAMS && r.sim.accesses == 0 && xrig_writes(&r) == 0,
               "inconsistent params %d are refused before any access", mutate);
    }
}

static int log_is_arm_then_stop(const xrig *r)
{
    int stopping = 0;
    for (unsigned i = 0; i < r->sim.logged; i++) {
        const t4a_access *a = &r->sim.log[i];
        if (!a->is_write)
            continue;
        if (a->address == T4A_UNLOCK)
            stopping = 1;
        if (!stopping && a->address != r->params.ptv_address && a->address != T4A_CONFIG && a->address != T4A_COMMAND)
            return 0;
    }
    return 1;
}

static void faults(void)
{
    xrig base;
    unsigned seen[10] = {0};
    xrig_init(&base, T4A_PROFILE_MAINLINE, 5, 120, 250000, 0);
    arm(&base);
    for (unsigned index = 0; index < base.sim.accesses + 3; index++)
        for (int kind = T4A_FAULT_BUS; kind < T4A_FAULT_KINDS; kind++) {
            xrig r;
            xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000, 0);
            t4a_sim_inject(&r.sim, index, kind);
            arm(&r);
            seen[r.gate.state]++;
            XCHECK(r.gate.state == T4A_ARMED || t4a_gate_is_terminal(&r.gate), "access %u kind %d settles, got %d", index, kind, r.gate.state);
            XCHECK(r.sim.starts <= 1 && xrig_stores_outside_allowlist(&r) == 0 && r.guard.blocked_writes == 0, "access %u kind %d: no stray store", index, kind);
            XCHECK(log_is_arm_then_stop(&r), "access %u kind %d: arm order then stop order", index, kind);
            XCHECK(r.gate.state != T4A_STOPPED || (kind != T4A_FAULT_DROP && kind != T4A_FAULT_CORRUPT) || !(t4a_sim_status(&r.sim) & 1) ||
                       index >= r.sim.accesses, "access %u kind %d: STOPPED never leaves STS active", index, kind);
            if (r.gate.state == T4A_STOPPED)
                XCHECK(!(t4a_sim_status(&r.sim) & 1) && !t4a_sim_counting(&r.sim), "access %u kind %d: STOPPED means STS idle", index, kind);
        }
    XCHECK(seen[T4A_ARMED] && seen[T4A_STOPPED] && seen[T4A_REFUSED] && seen[T4A_HUNG], "faults reach every outcome");
    printf("ext faults: armed %u, stopped %u, stop failed %u, refused %u, hung %u\n", seen[T4A_ARMED], seen[T4A_STOPPED], seen[T4A_STOP_FAILED],
           seen[T4A_REFUSED], seen[T4A_HUNG]);
}

static void abnormal_stop(void)
{
    static const struct { unsigned step; const char *what; } drops[] = {{0, "UNLOCK"}, {1, "DISABLE"}, {2, "PTV zero"}};
    for (unsigned i = 0; i < 3; i++) {
        xrig r;
        xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000, 0);
        XCHECK(t4a_model_run(&r.gate, &r.io) == T4A_ALLOWED, "armed");
        t4a_sim_inject(&r.sim, r.sim.accesses + drops[i].step, T4A_FAULT_DROP);
        t4a_gate_abort(&r.gate, &r.io, T4A_CAUSE_REFUSAL);
        XCHECK(r.gate.state == T4A_STOP_FAILED, "a dropped %s write leaves STOP_FAILED, got %d", drops[i].what, r.gate.state);
        XCHECK((t4a_sim_status(&r.sim) & 1) || r.sim.ptv != 0, "a dropped %s write is visible in the model", drops[i].what);
    }
    xrig r;
    xrig_init(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000, 0);
    t4a_sim_inject(&r.sim, 4, T4A_FAULT_CORRUPT);
    t4a_model_run(&r.gate, &r.io);
    XCHECK(r.gate.state == T4A_STOPPED && r.gate.cause == T4A_CAUSE_READBACK && xrig_writes(&r) == 4,
           "a corrupt read-back of the first PTV write stops with three stop writes");
}

int main(void)
{
    nominal();
    status_transitions();
    failure_models();
    refusals();
    faults();
    abnormal_stop();
    run_profile_tests();
    run_rcm_tests();
    run_counter_tests();
    printf("t4a0 ext: %u checks, %u failures\n", ext_checks, ext_failures);
    return ext_failures != 0;
}
