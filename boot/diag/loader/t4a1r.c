#include "t4a1r.h"

static const unsigned window_ms[SWITCH_T4A1R_WINDOWS] = {10u, 50u, 200u};
static const unsigned word_reg[T4A1R_WORDS] = {T4A1R_TMR7_PTV, T4A1R_TMR5_PTV, T4A1R_WDT0_CONFIG, T4A1R_WDT0_STATUS};

/* More polls than a round's wait needs on any clock this core runs at; a counter that stopped ends the wait by count. */
#define WAIT_ITERATION_LIMIT 200000000u

static void stop(struct switch_t4a1r_result *result, int code)
{
    if (!result->stop)
        result->stop = code;
}

static void clear_result(struct switch_t4a1r_result *result)
{
    /* A struct assignment would call memset, which the loader image does not link. */
    for (volatile uint8_t *p = (volatile uint8_t *)result; p < (volatile uint8_t *)(result + 1); ++p)
        *p = 0;
}

static int shown(const struct switch_t4a1r_io *io, struct switch_t4a1r_result *result, unsigned step)
{
    const uint64_t spent = io->ticks(io->context) - result->start_ticks;
    result->spent_us = (uint32_t)switch_t4a1r_ticks_us(spent, result->cntfrq);
    const int drawn = !io->show || io->show(io->context, step, result);
    if (!drawn)
        stop(result, SWITCH_T4A1R_NOT_SHOWN);
    const uint64_t limit = switch_t4a1r_ms_ticks(result->cntfrq, SWITCH_T4A1R_TIME_LIMIT_MS);
    if (limit && io->ticks(io->context) - result->start_ticks >= limit)
        stop(result, SWITCH_T4A1R_TIME_LIMIT);
    return drawn;
}

static int begin(const struct switch_t4a1r_io *io, struct switch_t4a1r_result *result, unsigned phase)
{
    return !result->stop && shown(io, result, SWITCH_T4A1R_STEP_BEGIN(phase)) && !result->stop;
}

static void done(const struct switch_t4a1r_io *io, struct switch_t4a1r_result *result, unsigned phase)
{
    shown(io, result, SWITCH_T4A1R_STEP_DONE(phase));
}

/* One read, timed in CNTPCT ticks. The two counter reads are inside the figure. */
static uint32_t timed_read(const struct switch_t4a1r_io *io, struct switch_t4a1r_result *result, unsigned reg)
{
    if (!switch_t4a1r_may_read(reg, T4A1R_WIDTH)) {
        stop(result, SWITCH_T4A1R_DENIED);
        return 0;
    }
    const uint64_t before = io->ticks(io->context);
    const uint32_t value = io->read(io->context, reg);
    const uint64_t cost = io->ticks(io->context) - before;
    const uint32_t ticks = cost > UINT32_MAX ? UINT32_MAX : (uint32_t)cost;
    ++result->reads;
    if (!result->latency_count || ticks < result->latency_min)
        result->latency_min = ticks;
    if (ticks > result->latency_max)
        result->latency_max = ticks;
    if (ticks > result->latency_max_reg[reg])
        result->latency_max_reg[reg] = ticks;
    result->latency_sum += ticks;
    ++result->latency_count;
    if (value == SWITCH_T4A1R_ALL_ONES)
        ++result->all_ones_reads;
    return value;
}

static void clocks(const struct switch_t4a1r_io *io, struct switch_t4a1r_result *result)
{
    result->cntfrq = (uint32_t)io->frequency(io->context);
    if (result->cntfrq != SWITCH_T4A1R_CNTFRQ)
        stop(result, SWITCH_T4A1R_CLOCK);
}

static void calibrate(const struct switch_t4a1r_io *io, struct switch_t4a1r_result *result)
{
    for (unsigned w = 0; w < SWITCH_T4A1R_WINDOWS && !result->stop; ++w) {
        const uint64_t ticks = switch_t4a1r_ms_ticks(result->cntfrq, window_ms[w]);
        const uint32_t first = timed_read(io, result, T4A1R_TMRUS);
        const uint64_t start = io->ticks(io->context);
        uint64_t spent = 0;
        uint32_t last = first, reads = 0;
        do {
            if (reads >= SWITCH_T4A1R_WINDOW_READS) {
                stop(result, SWITCH_T4A1R_WINDOW);
                return;
            }
            last = timed_read(io, result, T4A1R_TMRUS);
            ++reads;
            spent = io->ticks(io->context) - start;
        } while (!result->stop && spent < ticks);
        struct switch_t4a1r_window *window = &result->window[w];
        window->reads = reads;
        window->tmrus_us = last - first;
        window->cnt_us = (uint32_t)switch_t4a1r_ticks_us(spent, result->cntfrq);
        window->deviation_permille = switch_t4a1r_deviation_permille(window->tmrus_us, window->cnt_us);
        ++result->windows_done;
    }
}

static void read_round(const struct switch_t4a1r_io *io, struct switch_t4a1r_result *result)
{
    const unsigned round = result->rounds_done;
    for (unsigned i = 0; i < T4A1R_WORDS && !result->stop; ++i)
        result->words[round][i] = timed_read(io, result, word_reg[i]);
    if (result->stop)
        return;
    for (unsigned i = 0; i < T4A1R_WORDS; ++i) {
        if (result->words[round][i])
            result->nonzero_mask |= 1u << i;
        if (result->words[round][i] != result->words[0][i])
            result->changed_mask |= 1u << i;
    }
    ++result->rounds_done;
}

static void wait_ms(const struct switch_t4a1r_io *io, struct switch_t4a1r_result *result, unsigned milliseconds)
{
    const uint64_t ticks = switch_t4a1r_ms_ticks(result->cntfrq, milliseconds);
    const uint64_t start = io->ticks(io->context);
    for (uint32_t i = 0; i < WAIT_ITERATION_LIMIT; ++i)
        if (io->ticks(io->context) - start >= ticks)
            return;
    stop(result, SWITCH_T4A1R_TIME_LIMIT);
}

static void repeat(const struct switch_t4a1r_io *io, struct switch_t4a1r_result *result)
{
    while (!result->stop && result->rounds_done < SWITCH_T4A1R_ROUNDS) {
        wait_ms(io, result, SWITCH_T4A1R_ROUND_MS);
        if (!result->stop)
            read_round(io, result);
    }
}

void switch_t4a1r_run(const struct switch_t4a1r_io *io, struct switch_t4a1r_result *result)
{
    clear_result(result);
    result->cntfrq = (uint32_t)io->frequency(io->context);
    result->start_ticks = io->ticks(io->context);
    if (shown(io, result, SWITCH_T4A1R_STEP_START) && begin(io, result, T4A1R_PHASE_CLOCKS)) {
        clocks(io, result);
        done(io, result, T4A1R_PHASE_CLOCKS);
    }
    if (begin(io, result, T4A1R_PHASE_CALIBRATE)) {
        calibrate(io, result);
        done(io, result, T4A1R_PHASE_CALIBRATE);
    }
    if (begin(io, result, T4A1R_PHASE_LATENCY))
        done(io, result, T4A1R_PHASE_LATENCY);
    if (begin(io, result, T4A1R_PHASE_WORDS)) {
        read_round(io, result);
        done(io, result, T4A1R_PHASE_WORDS);
    }
    if (begin(io, result, T4A1R_PHASE_REPEAT)) {
        repeat(io, result);
        done(io, result, T4A1R_PHASE_REPEAT);
    }
    shown(io, result, SWITCH_T4A1R_STEP_COMPLETE);
}
