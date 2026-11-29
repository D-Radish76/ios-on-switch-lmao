#include "t4a1.h"

/* A counter that is not the expected 19.2 MHz one gives no time at all, so a wait or a limit ends instead of running on. */
uint64_t switch_t4a1_ms_ticks(uint64_t cntfrq, unsigned milliseconds)
{
    return cntfrq == SWITCH_T4A1_CNTFRQ ? cntfrq / 1000u * milliseconds : 0;
}

uint64_t switch_t4a1_ticks_us(uint64_t ticks, uint64_t cntfrq)
{
    if (cntfrq != SWITCH_T4A1_CNTFRQ)
        return 0;
    return ticks > UINT64_MAX / 5u ? UINT64_MAX : ticks * 5u / 96u;
}

uint32_t switch_t4a1_read_cap(uint32_t reads, uint64_t ticks, uint64_t cntfrq)
{
    const uint64_t deadline = switch_t4a1_ms_ticks(cntfrq, SWITCH_T4A1_DEADLINE_MS);
    if (!reads || !ticks || !deadline || reads > SWITCH_T4A1_CALIBRATE_READS)
        return 0;
    const uint64_t per_deadline = (uint64_t)reads * deadline / ticks;
    if (!per_deadline)
        return 0;
    const uint64_t cap = per_deadline * 2u;
    return cap < SWITCH_T4A1_CAP_MIN ? SWITCH_T4A1_CAP_MIN : cap > SWITCH_T4A1_CAP_MAX ? SWITCH_T4A1_CAP_MAX : (uint32_t)cap;
}

int switch_t4a1_clocks_agree(uint64_t tmrus_us, uint64_t cnt_us)
{
    if (!tmrus_us || !cnt_us)
        return 0;
    const uint64_t difference = tmrus_us > cnt_us ? tmrus_us - cnt_us : cnt_us - tmrus_us;
    return difference <= cnt_us / SWITCH_T4A1_AGREE_DIVISOR;
}
