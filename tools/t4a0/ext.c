#include "ext.h"
#include "profile.h"
#include "sequence.h"

#define STS_ACTIVE 1u
#define STS_COUNT(sts) (((sts) >> 4) & 0xffu)
#define STS_EXPIRY(sts) (((sts) >> 12) & 0x3u)

static int settle(t4a_gate *gate, const t4a_io *io, int verdict)
{
    if (verdict == T4A_DENIED && gate->state == T4A_ARMED)
        return t4a_gate_abort(gate, io, T4A_CAUSE_READ_FAULT);
    return verdict;
}

static int read32(t4a_gate *gate, const t4a_io *io, uint32_t address, uint64_t *value)
{
    return settle(gate, io, t4a_gate_read(gate, io, address, 32, value));
}

static int evidence_from(t4a_ext *ext, const t4a_params *params, uint64_t s0, uint64_t s1)
{
    uint32_t period = t4a_params_period(params);

    if (!(s0 & STS_ACTIVE) || !(s1 & STS_ACTIVE) || STS_COUNT(s0) > period || STS_COUNT(s1) > period)
        return T4A_CAUSE_NOT_COUNTING;
    if (STS_EXPIRY(s0) || STS_EXPIRY(s1))
        return T4A_CAUSE_EARLY_EXPIRY;
    if (STS_COUNT(s1) < STS_COUNT(s0)) {
        ext->evidence = T4A_EVIDENCE_COUNT_DECREASED;
        return T4A_CAUSE_NONE;
    }
    if (period == 1 && STS_COUNT(s1) == STS_COUNT(s0)) {
        ext->evidence = T4A_EVIDENCE_ACTIVE_ONLY;
        return T4A_CAUSE_NONE;
    }
    return T4A_CAUSE_NOT_COUNTING;
}

static uint32_t wait_target_us(const t4a_params *params)
{
    return t4a_params_period(params) > 1 ? 2 * t4a_params_ptv_count(params) : T4A_ACTIVE_ONLY_WAIT_US;
}

/* Reads TMRUS until the target interval has passed or the read cap is spent, so a stopped TMRUS ends the wait. */
static int wait_interval(t4a_ext *ext, t4a_gate *gate, const t4a_io *io, uint64_t t0, uint64_t *t1)
{
    uint32_t target = wait_target_us(&gate->params);
    int verdict;

    for (ext->wait_reads = 0; ext->wait_reads < T4A_WAIT_READS_MAX;) {
        ext->wait_reads++;
        if ((verdict = read32(gate, io, T4A_TMRUS, t1)) != T4A_ALLOWED)
            return verdict;
        if ((uint32_t)(*t1 - t0) >= target)
            return T4A_ALLOWED;
    }
    return t4a_gate_abort(gate, io, T4A_CAUSE_WAIT_CAP);
}

static int confirm(t4a_ext *ext, t4a_gate *gate, const t4a_io *io)
{
    uint64_t t0, s0, t1, s1;
    uint32_t delta;
    int verdict, cause;

    if ((verdict = read32(gate, io, T4A_TMRUS, &t0)) != T4A_ALLOWED ||
        (verdict = read32(gate, io, T4A_STATUS, &s0)) != T4A_ALLOWED ||
        (verdict = wait_interval(ext, gate, io, t0, &t1)) != T4A_ALLOWED ||
        (verdict = read32(gate, io, T4A_STATUS, &s1)) != T4A_ALLOWED)
        return verdict;
    delta = (uint32_t)(t1 - t0);
    ext->interval_us = delta;
    cause = delta >= 0x80000000u ? T4A_CAUSE_NOT_COUNTING : evidence_from(ext, &gate->params, s0, s1);
    if (cause != T4A_CAUSE_NONE)
        return t4a_gate_abort(gate, io, (enum t4a_cause)cause);
    return T4A_ALLOWED;
}

int t4a_ext_arm(t4a_ext *ext, t4a_gate *gate, const t4a_io *io)
{
    uint64_t other;
    int verdict;

    ext->evidence = T4A_EVIDENCE_NONE;
    ext->interval_us = ext->wait_reads = 0;
    if (!t4a_params_consistent(&gate->params))
        return t4a_gate_abort(gate, io, T4A_CAUSE_BAD_PARAMS);
    if (gate->params.reset_output && !ext->allow_reset_output)
        return t4a_gate_abort(gate, io, T4A_CAUSE_RESET_NOT_ALLOWED);
    if ((verdict = t4a_gate_read(gate, io, gate->params.other_ptv_address, 32, &other)) != T4A_ALLOWED)
        return verdict;
    if (other)
        return t4a_gate_abort(gate, io, T4A_CAUSE_CONFLICT);
    if ((verdict = t4a_model_run(gate, io)) != T4A_ALLOWED)
        return verdict;
    return confirm(ext, gate, io);
}
