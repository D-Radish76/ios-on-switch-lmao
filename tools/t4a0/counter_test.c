#include "ext_rig.h"

static void counter_rig(xrig *r, enum t4a_profile profile, uint32_t source, uint32_t timeout, uint32_t us)
{
    xrig_init(r, profile, source, timeout, us, 0);
    XCHECK(t4a_profile_make_counter_only(&r->params, profile, source, timeout) == 0, "counter only params");
    t4a_sim_init(&r->sim, r->params.ptv_address);
    r->sim.other_ptv_address = r->params.other_ptv_address;
    r->sim.us_per_access = us;
    r->sim_io = t4a_sim_io(&r->sim);
    t4a_guard_init(&r->guard, &r->params, &r->sim_io, 0);
    r->io = t4a_guard_io(&r->guard);
    r->ext = (t4a_ext){0};
    r->once = 0;
    t4a_gate_init(&r->gate, &r->params, &r->once);
}

static void words(void)
{
    for (int kind = 0; kind < 2; kind++)
        for (uint32_t source = 5; source <= 7; source += 2)
            for (uint32_t timeout = 1; timeout <= 255; timeout++) {
                t4a_params on, off, p;
                XCHECK(t4a_profile_make(&on, kind, source, timeout) == 0 && t4a_profile_make_counter_only(&off, kind, source, timeout) == 0, "make");
                XCHECK(on.reset_output == 1 && off.reset_output == 0, "the mode is recorded");
                XCHECK(off.config_word == (on.config_word & ~T4A_CFG_EXPIRY_ACTION_BITS) && !(off.config_word & T4A_CFG_EXPIRY_ACTION_BITS),
                       "counter only: bits 12 to 15 clear, everything else as the reset profile");
                XCHECK(off.ptv_word == on.ptv_word && t4a_params_total_us(&off) == t4a_params_total_us(&on), "same PTV and total");
                XCHECK(t4a_params_consistent(&off) && t4a_params_consistent(&on), "both consistent");
                if (timeout % 31 != 1)
                    continue;
                for (int bit = 12; bit < 16; bit++) {
                    p = off;
                    p.config_word |= 1u << bit;
                    XCHECK(!t4a_params_consistent(&p), "bit %d set on counter only params is refused", bit);
                    p = on;
                    p.config_word &= ~(1u << bit);
                    XCHECK(bit == 12 || bit == 13 || bit == 14 || !t4a_params_consistent(&p), "bit %d cleared on reset params", bit);
                }
                p = on;
                p.reset_output = 0;
                XCHECK(!t4a_params_consistent(&p), "reset params relabelled counter only");
                p = off;
                p.reset_output = 1;
                XCHECK(!t4a_params_consistent(&p), "counter only params relabelled reset");
                for (uint32_t v = 2; v < 6; v++) {
                    p = off;
                    p.reset_output = v;
                    XCHECK(!t4a_params_consistent(&p), "reset_output %u refused", v);
                }
                for (int bit = 0; bit < 32; bit++) {
                    p = off;
                    p.config_word ^= 1u << bit;
                    XCHECK(!t4a_params_consistent(&p), "counter only config bit %d flipped", bit);
                    p = off;
                    p.ptv_word ^= 1u << bit;
                    XCHECK(!t4a_params_consistent(&p), "counter only PTV bit %d flipped", bit);
                }
            }
    t4a_params p;
    XCHECK(t4a_profile_make_counter_only(&p, 2, 5, 60) != 0 && t4a_profile_make_counter_only(&p, 0, 0, 60) != 0 &&
               t4a_profile_make_counter_only(&p, 0, 5, 0) != 0 && t4a_profile_make_counter_only(&p, 0, 5, 256) != 0,
           "the counter only builder refuses what the other refuses");
}

static void arming(void)
{
    for (int kind = 0; kind < 2; kind++) {
        xrig r;
        counter_rig(&r, kind, 5, 120, kind ? 250000 : 1000000);
        XCHECK(t4a_ext_arm(&r.ext, &r.gate, &r.io) == T4A_ALLOWED && r.gate.state == T4A_ARMED, "counter only arms without the reset switch");
        XCHECK(r.sim.config == r.params.config_word && !(r.sim.config & T4A_CFG_EXPIRY_ACTION_BITS), "CFG written without bits 12 to 15");
        XCHECK(r.ext.evidence == (kind ? T4A_EVIDENCE_COUNT_DECREASED : T4A_EVIDENCE_ACTIVE_ONLY), "evidence as with the reset profile");
        XCHECK(t4a_gate_finish(&r.gate, &r.io) == T4A_REFUSED_RUN && r.gate.state == T4A_STOPPED && !(t4a_sim_status(&r.sim) & 1), "stops cleanly");
    }
    for (int kind = 0; kind < 2; kind++) {
        xrig r;
        xrig_init(&r, kind, 5, 120, 250000, 0);
        r.ext.allow_reset_output = 0;
        XCHECK(t4a_ext_arm(&r.ext, &r.gate, &r.io) == T4A_REFUSED_RUN && r.gate.cause == T4A_CAUSE_RESET_NOT_ALLOWED && r.sim.accesses == 0 &&
                   r.gate.state == T4A_REFUSED, "reset params without the switch are refused before any access");
        xrig_init(&r, kind, 5, 120, 250000, 0);
        XCHECK(t4a_ext_arm(&r.ext, &r.gate, &r.io) == T4A_ALLOWED, "with the switch they arm (model only)");
    }
}

static void forced_reset_enable(void)
{
    xrig r;
    counter_rig(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000);
    for (int bit = 12; bit < 16; bit++) {
        counter_rig(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000);
        XCHECK(r.io.write(r.io.context, T4A_CONFIG, 32, r.params.config_word | (1u << bit)) != T4A_OK && r.sim.logged == 0,
               "the guard refuses a CFG write with bit %d", bit);
        counter_rig(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000);
        t4a_gate_checked(&r.gate, &r.io);
        t4a_gate_draw(&r.gate);
        t4a_gate_write(&r.gate, &r.io, r.params.ptv_address, 32, r.params.ptv_word);
        t4a_gate_verify(&r.gate, &r.io);
        t4a_gate_draw(&r.gate);
        XCHECK(t4a_gate_write(&r.gate, &r.io, T4A_CONFIG, 32, r.params.config_word | (1u << bit)) == T4A_REFUSED_RUN && !(r.sim.config & 0xf000u) &&
                   r.gate.state == T4A_STOPPED, "the gate refuses and stops on a CFG word with bit %d", bit);
    }
    for (int bit = 12; bit < 16; bit++) {
        counter_rig(&r, T4A_PROFILE_NVIDIA, 7, 120, 1000000);
        r.sim.us_per_access = 0;
        t4a_model_run(&r.gate, &r.io);
        XCHECK((r.sim.config & 0xf000u) == 0 && r.guard.blocked_writes == 0, "no run writes an expiry action bit");
    }
}

static void expiry_without_reset(void)
{
    for (int kind = 0; kind < 2; kind++) {
        xrig on, off;
        xrig_init(&on, kind, 5, 8, 0, 0);
        counter_rig(&off, kind, 5, 8, 0);
        t4a_model_run(&on.gate, &on.io);
        t4a_model_run(&off.gate, &off.io);
        for (int step = 0; step < 40; step++) {
            t4a_sim_advance(&on.sim, 500000);
            t4a_sim_advance(&off.sim, 500000);
        }
        XCHECK(on.sim.reset_taken && !on.sim.expired_without_reset, "reset profile: the model resets");
        XCHECK(!off.sim.reset_taken && off.sim.expired_without_reset && !off.sim.landing_rcm, "counter only: four expiries, no reset in the model");
        XCHECK((t4a_sim_status(&off.sim) & 1) && ((t4a_sim_status(&off.sim) >> 12) & 3) == 3, "counter only: STS still active, expiry saturated at 3");
        t4a_gate_finish(&off.gate, &off.io);
        XCHECK(off.gate.state == T4A_STOPPED && !(t4a_sim_status(&off.sim) & 1), "an expired counter still stops");
    }
}

static void waits(void)
{
    xrig r;
    for (uint32_t us = 7000; us <= 9000; us += 500) {
        uint32_t per = us + 100, k = (500000 + per - 1) / per - 1;
        counter_rig(&r, T4A_PROFILE_MAINLINE, 5, 120, us);
        int verdict = t4a_ext_arm(&r.ext, &r.gate, &r.io);
        if (k >= 1 && k <= T4A_WAIT_READS_MAX)
            XCHECK(verdict == T4A_ALLOWED && r.ext.wait_reads == k, "%u us per access: %u wait reads, got %u", us, k, r.ext.wait_reads);
        else
            XCHECK(verdict == T4A_REFUSED_RUN && r.gate.cause == T4A_CAUSE_WAIT_CAP && r.ext.wait_reads == T4A_WAIT_READS_MAX,
                   "%u us per access: the cap ends the wait", us);
        XCHECK(r.ext.wait_reads <= T4A_WAIT_READS_MAX && xrig_stores_outside_allowlist(&r) == 0, "never more than the cap");
    }
    counter_rig(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000);
    r.sim.tmrus_backwards = 1;
    XCHECK(t4a_ext_arm(&r.ext, &r.gate, &r.io) == T4A_REFUSED_RUN && r.gate.cause == T4A_CAUSE_NOT_COUNTING && r.gate.state == T4A_STOPPED,
           "a TMRUS that runs backwards is not accepted");
    counter_rig(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000);
    r.sim.tmrus_frozen = 1;
    XCHECK(t4a_ext_arm(&r.ext, &r.gate, &r.io) == T4A_REFUSED_RUN && r.gate.state == T4A_STOPPED && xrig_writes(&r) == 6 && !(t4a_sim_status(&r.sim) & 1),
           "a frozen TMRUS stops the timer after the cap");
    for (unsigned index = 0; index < 40; index++)
        for (int kind = T4A_FAULT_BUS; kind < T4A_FAULT_KINDS; kind++) {
            counter_rig(&r, T4A_PROFILE_MAINLINE, 5, 120, 250000);
            t4a_sim_inject(&r.sim, index, kind);
            t4a_ext_arm(&r.ext, &r.gate, &r.io);
            XCHECK(r.ext.wait_reads <= T4A_WAIT_READS_MAX && xrig_stores_outside_allowlist(&r) == 0 && !(r.sim.config & 0xf000u) && r.sim.starts <= 1,
                   "counter only, fault %u kind %d: cap kept, no stray store, no action bit", index, kind);
            XCHECK(r.gate.state == T4A_ARMED || t4a_gate_is_terminal(&r.gate), "counter only, fault %u kind %d settles", index, kind);
        }
}

void run_counter_tests(void)
{
    words();
    arming();
    forced_reset_enable();
    expiry_without_reset();
    waits();
}
