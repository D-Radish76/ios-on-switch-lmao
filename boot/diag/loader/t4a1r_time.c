#include "t4a1r.h"

/* A counter that is not the expected 19.2 MHz one gives no time at all, so a measurement or a limit ends instead of running on. */
uint64_t switch_t4a1r_ms_ticks(uint64_t cntfrq, unsigned milliseconds)
{
    return cntfrq == SWITCH_T4A1R_CNTFRQ ? cntfrq / 1000u * milliseconds : 0;
}

/* TMRUS counts microseconds from 19.2 MHz: times 5 over 96 (USEC_CFG 0x045f in Linux), the same ratio as 1 MHz over 19.2 MHz. */
uint64_t switch_t4a1r_ticks_us(uint64_t ticks, uint64_t cntfrq)
{
    if (cntfrq != SWITCH_T4A1R_CNTFRQ)
        return 0;
    return ticks > UINT64_MAX / 5u ? UINT64_MAX : ticks * 5u / 96u;
}

/* One tick is 625/12 ns. */
uint64_t switch_t4a1r_ticks_ns(uint64_t ticks, uint64_t cntfrq)
{
    if (cntfrq != SWITCH_T4A1R_CNTFRQ)
        return 0;
    return ticks > UINT64_MAX / 625u ? UINT64_MAX : ticks * 625u / 12u;
}

uint32_t switch_t4a1r_deviation_permille(uint64_t tmrus_us, uint64_t cnt_us)
{
    if (!cnt_us)
        return 1000000u;
    const uint64_t difference = tmrus_us > cnt_us ? tmrus_us - cnt_us : cnt_us - tmrus_us;
    const uint64_t permille = difference > UINT64_MAX / 1000u ? UINT64_MAX / 1000u : difference * 1000u / cnt_us;
    return permille > 1000000u ? 1000000u : (uint32_t)permille;
}

uint32_t switch_t4a1r_worst_deviation(const struct switch_t4a1r_result *result)
{
    uint32_t worst = 0;
    for (unsigned w = 0; w < result->windows_done && w < SWITCH_T4A1R_WINDOWS; ++w)
        if (result->window[w].deviation_permille > worst)
            worst = result->window[w].deviation_permille;
    return worst;
}

uint32_t switch_t4a1r_latency_avg_ns(const struct switch_t4a1r_result *result)
{
    if (!result->latency_count)
        return 0;
    return (uint32_t)switch_t4a1r_ticks_ns(result->latency_sum / result->latency_count, result->cntfrq);
}

uint32_t switch_t4a1r_latency_max_ns(const struct switch_t4a1r_result *result)
{
    return (uint32_t)switch_t4a1r_ticks_ns(result->latency_max, result->cntfrq);
}

unsigned switch_t4a1r_not_ready(const struct switch_t4a1r_result *result)
{
    unsigned bits = 0;
    if (result->stop || result->rounds_done < SWITCH_T4A1R_ROUNDS || result->windows_done < SWITCH_T4A1R_WINDOWS)
        bits |= T4A1R_NOT_READY_STOPPED;
    if (result->windows_done) {
        if (switch_t4a1r_worst_deviation(result) > SWITCH_T4A1R_AGREE_PERMILLE)
            bits |= T4A1R_NOT_READY_CLOCK;
        for (unsigned w = 0; w < result->windows_done && w < SWITCH_T4A1R_WINDOWS; ++w)
            if (!result->window[w].tmrus_us)
                bits |= T4A1R_NOT_READY_CLOCK;
    }
    if (result->nonzero_mask)
        bits |= T4A1R_NOT_READY_BUSY;
    if (result->all_ones_reads)
        bits |= T4A1R_NOT_READY_ALL_ONES;
    if (result->changed_mask)
        bits |= T4A1R_NOT_READY_CHANGED;
    if (switch_t4a1r_ticks_us(result->latency_max, result->cntfrq) > SWITCH_T4A1R_SLOW_READ_US)
        bits |= T4A1R_NOT_READY_SLOW;
    return bits;
}
