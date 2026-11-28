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

static int confirm(t4a_ext *ext, t4a_gate *gate, const t4a_io *io)
{
    uint64_t t0, s0, t1, s1;
    uint32_t delta;
    int verdict, cause;

    if ((verdict = read32(gate, io, T4A_TMRUS, &t0)) != T4A_ALLOWED ||
        (verdict = read32(gate, io, T4A_STATUS, &s0)) != T4A_ALLOWED ||
        (verdict = read32(gate, io, T4A_TMRUS, &t1)) != T4A_ALLOWED ||
        (verdict = read32(gate, io, T4A_STATUS, &s1)) != T4A_ALLOWED)
        return verdict;
    delta = (uint32_t)(t1 - t0);
    ext->interval_us = delta;
    cause = delta == 0 || delta >= 0x80000000u ? T4A_CAUSE_NOT_COUNTING : evidence_from(ext, &gate->params, s0, s1);
    if (cause != T4A_CAUSE_NONE)
        return t4a_gate_abort(gate, io, (enum t4a_cause)cause);
    return T4A_ALLOWED;
}

int t4a_ext_arm(t4a_ext *ext, t4a_gate *gate, const t4a_io *io)
{
    uint64_t other;
    int verdict;

    *ext = (t4a_ext){0};
    if (!t4a_params_consistent(&gate->params))
        return t4a_gate_abort(gate, io, T4A_CAUSE_BAD_PARAMS);
    if ((verdict = t4a_gate_read(gate, io, gate->params.other_ptv_address, 32, &other)) != T4A_ALLOWED)
        return verdict;
    if (other)
        return t4a_gate_abort(gate, io, T4A_CAUSE_CONFLICT);
    if ((verdict = t4a_model_run(gate, io)) != T4A_ALLOWED)
        return verdict;
    return confirm(ext, gate, io);
}
