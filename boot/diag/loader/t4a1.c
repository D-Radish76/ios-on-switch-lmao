#include "t4a1.h"

/* What the exception handler needs when the run is abandoned: the access functions and a few facts. Volatile because an
 * exception can arrive between any two statements of the run. Both objects sit in .data because the loader image has no
 * .bss. */
static struct {
    struct switch_t4a1_io io;
    volatile unsigned active;
    volatile unsigned issued;
    volatile unsigned confirmed;
    volatile unsigned run_stopping;
    volatile unsigned hook_stopping;
    volatile unsigned halt;
} hook SWITCH_T4A1_IMAGE_DATA;

static void clear_result(struct switch_t4a1_result *result)
{
    /* A struct assignment would call memset, which the loader image does not link. */
    for (volatile uint8_t *p = (volatile uint8_t *)result; p < (volatile uint8_t *)(result + 1); ++p)
        *p = 0;
}

static void stop(struct switch_t4a1_result *result, int code)
{
    if (!result->stop)
        result->stop = code;
}

static int armed_spent(const struct switch_t4a1_io *io, const struct switch_t4a1_result *result)
{
    if (result->timer != T4A1_TIMER_MAYBE_COUNTING)
        return 0;
    const uint64_t limit = switch_t4a1_ms_ticks(io->frequency(io->context), SWITCH_T4A1_ARMED_LIMIT_MS);
    return !limit || io->ticks(io->context) - result->armed_at >= limit;
}

/* Drawing and settling take time with the timer armed, so the armed limit is looked at after every step. */
static int shown(const struct switch_t4a1_io *io, struct switch_t4a1_result *result, unsigned step)
{
    const int drawn = !io->show || io->show(io->context, step, result);
    if (!drawn)
        stop(result, SWITCH_T4A1_NOT_SHOWN);
    if (armed_spent(io, result))
        stop(result, SWITCH_T4A1_ARMED_TIME);
    return drawn;
}

static int begin(const struct switch_t4a1_io *io, struct switch_t4a1_result *result, unsigned phase)
{
    return !result->stop && shown(io, result, SWITCH_T4A1_STEP_BEGIN(phase)) && !result->stop;
}

static void done(const struct switch_t4a1_io *io, struct switch_t4a1_result *result, unsigned phase)
{
    shown(io, result, SWITCH_T4A1_STEP_DONE(phase));
}

static int read32(const struct switch_t4a1_io *io, struct switch_t4a1_result *result, unsigned reg, uint32_t *value)
{
    if (!switch_t4a1_may_read(reg, T4A1_WIDTH)) {
        stop(result, SWITCH_T4A1_DENIED);
        return 0;
    }
    ++result->reads;
    *value = io->read(io->context, reg);
    if (*value == SWITCH_T4A1_ALL_ONES) {
        stop(result, SWITCH_T4A1_STOP_ALL_ONES);
        return 0;
    }
    return 1;
}

static int arms(unsigned write)
{
    return write == T4A1_W_PTV || write == T4A1_W_CONFIG || write == T4A1_W_START;
}

int switch_t4a1_arm_refused(const struct switch_t4a1_result *result, unsigned write)
{
    if (!arms(write))
        return 0;
    if ((result->issued & (1u << write)) || result->stopping)
        return SWITCH_T4A1_RESEND;
    return result->stop;
}

int switch_t4a1_passed(const struct switch_t4a1_result *result)
{
    return result->evidence == T4A1_EVIDENCE_COUNT_DECREASED && !result->stop && result->stop_confirmed &&
           result->timer == T4A1_TIMER_STOPPED;
}

/* Sends a write through the allowlist check and, for a register that may be read, reads it back. A write that arms is sent
 * once, and never after a stop code or while the stop sequence runs. */
static int write_checked(const struct switch_t4a1_io *io, struct switch_t4a1_result *result, unsigned write)
{
    const unsigned reg = switch_t4a1_write_reg(write);
    const uint32_t value = switch_t4a1_write_value(write);
    if (!switch_t4a1_may_write(reg, value)) {
        stop(result, SWITCH_T4A1_DENIED);
        return 0;
    }
    const int refused = switch_t4a1_arm_refused(result, write);
    if (refused) {
        stop(result, refused);
        return 0;
    }
    if (write == T4A1_W_START) {
        result->timer = T4A1_TIMER_MAYBE_COUNTING;
        result->armed_at = io->ticks(io->context);
    }
    hook.issued = 1;
    result->issued |= 1u << write;
    ++result->writes;
    io->write(io->context, reg, value);
    if (!switch_t4a1_may_read(reg, T4A1_WIDTH))
        return 1;
    ++result->reads;
    result->readback[write] = io->read(io->context, reg);
    if (result->readback[write] != value) {
        result->mismatched |= 1u << write;
        stop(result, SWITCH_T4A1_READBACK);
        return 0;
    }
    return 1;
}

/* TMRUS and CNTPCT are read over the same reads before anything is written. They must agree, TMRUS must move forward, and the
 * reads per unit of time size the cap on every later wait. */
static void calibrate(const struct switch_t4a1_io *io, struct switch_t4a1_result *result)
{
    const uint64_t frequency = io->frequency(io->context);
    const uint64_t window = switch_t4a1_ms_ticks(frequency, SWITCH_T4A1_CALIBRATE_MS);
    uint32_t first, last = 0;
    if (!window) {
        stop(result, SWITCH_T4A1_CLOCK);
        return;
    }
    if (!read32(io, result, T4A1_TMRUS, &first))
        return;
    const uint64_t start = io->ticks(io->context);
    uint64_t spent = 0;
    uint32_t reads = 0;
    do {
        if (reads >= SWITCH_T4A1_CALIBRATE_READS) {
            stop(result, SWITCH_T4A1_CLOCK);
            return;
        }
        if (!read32(io, result, T4A1_TMRUS, &last))
            return;
        ++reads;
        spent = io->ticks(io->context) - start;
    } while (spent < window);
    const uint32_t delta = last - first;
    result->calibrate_reads = reads;
    result->calibrate_tmrus_us = delta;
    result->calibrate_cnt_us = (uint32_t)switch_t4a1_ticks_us(spent, frequency);
    result->read_cap = switch_t4a1_read_cap(reads, spent, frequency);
    if (delta >= 0x80000000u || !result->read_cap)
        stop(result, SWITCH_T4A1_CLOCK);
    else if (!switch_t4a1_clocks_agree(delta, result->calibrate_cnt_us))
        stop(result, SWITCH_T4A1_TIME_MISMATCH);
}

static void precheck(const struct switch_t4a1_io *io, struct switch_t4a1_result *result)
{
    static const unsigned regs[4] = {T4A1_TMR7_PTV, T4A1_TMR5_PTV, T4A1_WDT0_CONFIG, T4A1_WDT0_STATUS};
    for (unsigned i = 0; i < 4; ++i)
        if (!read32(io, result, regs[i], &result->before[i]))
            return;
    for (unsigned i = 0; i < 4; ++i)
        if (result->before[i])
            stop(result, SWITCH_T4A1_BUSY);
}

static void verify_armed(const struct switch_t4a1_io *io, struct switch_t4a1_result *result)
{
    uint32_t ptv, config;
    if (!read32(io, result, T4A1_TMR5_PTV, &ptv) || !read32(io, result, T4A1_WDT0_CONFIG, &config))
        return;
    if (ptv != SWITCH_T4A1_PTV_WORD || config != SWITCH_T4A1_CONFIG_WORD)
        stop(result, SWITCH_T4A1_READBACK);
}

#ifndef SWITCH_DIAG_T4A3
/* Waits for TMRUS to move by the target while CNTPCT holds a deadline and a read cap holds the count, so a counter that
 * stopped, ran backwards or ran slow ends the wait. Nothing here can end a read that hangs. */
static int wait_interval(const struct switch_t4a1_io *io, struct switch_t4a1_result *result)
{
    const uint64_t frequency = io->frequency(io->context);
    const uint64_t deadline = switch_t4a1_ms_ticks(frequency, SWITCH_T4A1_DEADLINE_MS);
    uint32_t now = result->tmrus0;
    const uint64_t start = io->ticks(io->context);
    uint64_t spent = 0;
    for (result->wait_reads = 0; result->wait_reads < result->read_cap;) {
        ++result->wait_reads;
        if (!read32(io, result, T4A1_TMRUS, &now))
            return 0;
        spent = io->ticks(io->context) - start;
        const uint32_t delta = now - result->tmrus0;
        result->tmrus1 = now;
        result->interval_tmrus_us = delta;
        result->interval_cnt_us = (uint32_t)switch_t4a1_ticks_us(spent, frequency);
        if (!deadline || spent >= deadline) {
            stop(result, SWITCH_T4A1_WAIT);
            return 0;
        }
        if (armed_spent(io, result)) {
            stop(result, SWITCH_T4A1_ARMED_TIME);
            return 0;
        }
        if (delta >= 0x80000000u) {
            stop(result, SWITCH_T4A1_CLOCK);
            return 0;
        }
        if (delta >= SWITCH_T4A1_TARGET_US)
            break;
    }
    if (result->interval_tmrus_us < SWITCH_T4A1_TARGET_US) {
        stop(result, SWITCH_T4A1_WAIT);
        return 0;
    }
    return 1;
}

static void confirm(const struct switch_t4a1_io *io, struct switch_t4a1_result *result)
{
    if (!read32(io, result, T4A1_TMRUS, &result->tmrus0) || !read32(io, result, T4A1_WDT0_STATUS, &result->status0) ||
        !wait_interval(io, result) || !read32(io, result, T4A1_WDT0_STATUS, &result->status1))
        return;
    if (!switch_t4a1_clocks_agree(result->interval_tmrus_us, result->interval_cnt_us))
        stop(result, SWITCH_T4A1_TIME_MISMATCH);
    else if ((result->status0 | result->status1) & ~SWITCH_T4A1_STS_KNOWN)
        stop(result, SWITCH_T4A1_STATUS_BITS);
    else if (!(result->status0 & result->status1 & SWITCH_T4A1_STS_ACTIVE))
        stop(result, SWITCH_T4A1_NOT_COUNTING);
    else if (SWITCH_T4A1_STS_EXPIRY(result->status0) || SWITCH_T4A1_STS_EXPIRY(result->status1))
        stop(result, SWITCH_T4A1_EARLY_EXPIRY);
    else if (SWITCH_T4A1_STS_COUNT(result->status0) > SWITCH_T4A1_PERIOD ||
             SWITCH_T4A1_STS_COUNT(result->status1) >= SWITCH_T4A1_STS_COUNT(result->status0))
        stop(result, SWITCH_T4A1_NOT_COUNTING);
    else
        result->evidence = T4A1_EVIDENCE_COUNT_DECREASED;
}

#else
/* The CPU is parked between samples and the screen is not drawn. A reset ends the run, so reaching the end of the wait means the
 * console did not reset in the time given. */
static void wait_for_reset(const struct switch_t4a1_io *io, struct switch_t4a1_result *result)
{
    const uint64_t frequency = io->frequency(io->context);
    const uint64_t cap = switch_t4a1_ms_ticks(frequency, SWITCH_T4A3_WAIT_CAP_MS);
    const uint64_t step = switch_t4a1_ms_ticks(frequency, SWITCH_T4A3_SAMPLE_MS);
    if (!cap || !step || !io->park) {
        stop(result, SWITCH_T4A1_CLOCK);
        return;
    }
    const uint64_t start = io->ticks(io->context);
    uint64_t next = 0, spent;
    uint32_t status;
    while ((spent = io->ticks(io->context) - start) < cap) {
        result->wait_elapsed_us = (uint32_t)switch_t4a1_ticks_us(spent, frequency);
        if (spent >= next) {
            next = spent + step;
            if (!read32(io, result, T4A1_WDT0_STATUS, &status))
                return;
            ++result->wait_samples;
            result->wait_status_last = status;
            if (status & ~SWITCH_T4A1_STS_KNOWN || !(status & SWITCH_T4A1_STS_ACTIVE) ||
                SWITCH_T4A1_STS_COUNT(status) > SWITCH_T4A1_PERIOD) {
                stop(result, status & ~SWITCH_T4A1_STS_KNOWN ? SWITCH_T4A1_STATUS_BITS : SWITCH_T4A1_NOT_COUNTING);
                return;
            }
            if (SWITCH_T4A1_STS_EXPIRY(status) > result->expiry_max)
                result->expiry_max = SWITCH_T4A1_STS_EXPIRY(status);
        }
        io->park(io->context);
    }
    result->wait_elapsed_us = (uint32_t)switch_t4a1_ticks_us(spent, frequency);
    stop(result, SWITCH_T4A1_NO_RESET);
}
#endif

static void send_stop(const struct switch_t4a1_io *io, struct switch_t4a1_result *result, unsigned write)
{
    const unsigned reg = switch_t4a1_write_reg(write);
    const uint32_t value = switch_t4a1_write_value(write);
    if (!switch_t4a1_may_write(reg, value)) {
        stop(result, SWITCH_T4A1_DENIED);
        return;
    }
    result->issued |= 1u << write;
    ++result->writes;
    io->write(io->context, reg, value);
}

/* A read for the stop check. It records no stop code: a word that is not idle only costs another attempt. */
static int idle_read(const struct switch_t4a1_io *io, struct switch_t4a1_result *result, unsigned reg, uint32_t *value)
{
    if (!switch_t4a1_may_read(reg, T4A1_WIDTH))
        return 0;
    ++result->reads;
    *value = io->read(io->context, reg);
    return 1;
}

/* Unlock, disable, PTV zero, then PTV and STS must read idle. Up to three attempts and none after one read idle. The stop
 * writes carry no readback of their own: the idle reads are the check. */
static int stop_attempts(const struct switch_t4a1_io *io, struct switch_t4a1_result *result)
{
    result->stopping = 1;
    for (unsigned attempt = 0; attempt < SWITCH_T4A1_STOP_ATTEMPTS; ++attempt) {
        send_stop(io, result, T4A1_O_UNLOCK);
        send_stop(io, result, T4A1_O_DISABLE);
        send_stop(io, result, T4A1_O_PTV_ZERO);
        result->stop_ran = 1;
        ++result->stop_attempts;
        const int ptv_read = idle_read(io, result, T4A1_TMR5_PTV, &result->stop_ptv);
        const int status_read = idle_read(io, result, T4A1_WDT0_STATUS, &result->stop_status);
        if (ptv_read && status_read && !result->stop_ptv && !(result->stop_status & SWITCH_T4A1_STS_ACTIVE)) {
            result->stop_confirmed = 1;
            return 1;
        }
    }
    return 0;
}

/* A failed stop is STOP_FAILED over any earlier stop code, and the loader does not reset. */
static void stop_sequence(const struct switch_t4a1_io *io, struct switch_t4a1_result *result)
{
    hook.run_stopping = 1;
    if (stop_attempts(io, result)) {
        hook.confirmed = 1;
        if (result->timer == T4A1_TIMER_MAYBE_COUNTING)
            result->timer = T4A1_TIMER_STOPPED;
        return;
    }
    result->stop = SWITCH_T4A1_STOP_FAILED;
}

unsigned switch_t4a1_exception_stop(void)
{
    if (hook.hook_stopping || hook.halt)
        return T4A1_EXC_HALT_NO_DRAW;
    if (!hook.active || !hook.issued)
        return T4A1_EXC_NOTHING;
    if (hook.confirmed)
        return T4A1_EXC_STOPPED;
    static struct switch_t4a1_result scratch SWITCH_T4A1_IMAGE_DATA;
    hook.hook_stopping = 1;
    clear_result(&scratch);
    const int stopped = stop_attempts(&hook.io, &scratch);
    if (stopped)
        hook.confirmed = 1;
    hook.hook_stopping = 0;
    if (stopped && !hook.run_stopping)
        return T4A1_EXC_STOPPED;
    hook.halt = 1;
    return T4A1_EXC_HALT;
}

void switch_t4a1_run(const struct switch_t4a1_io *io, struct switch_t4a1_result *result)
{
    clear_result(result);
    hook.active = 0;
    hook.issued = hook.confirmed = hook.run_stopping = hook.hook_stopping = hook.halt = 0;
    hook.io.context = io->context;
    hook.io.read = io->read;
    hook.io.write = io->write;
    hook.io.show = 0;
    hook.io.ticks = io->ticks;
    hook.io.frequency = io->frequency;
    hook.active = 1;
    if (shown(io, result, SWITCH_T4A1_STEP_START) && begin(io, result, T4A1_PHASE_CALIBRATE)) {
        calibrate(io, result);
        done(io, result, T4A1_PHASE_CALIBRATE);
    }
    if (begin(io, result, T4A1_PHASE_PRECHECK)) {
        precheck(io, result);
        done(io, result, T4A1_PHASE_PRECHECK);
    }
    if (begin(io, result, T4A1_PHASE_PTV)) {
        write_checked(io, result, T4A1_W_PTV);
        done(io, result, T4A1_PHASE_PTV);
    }
    if (begin(io, result, T4A1_PHASE_CONFIG)) {
        write_checked(io, result, T4A1_W_CONFIG);
        done(io, result, T4A1_PHASE_CONFIG);
    }
    if (begin(io, result, T4A1_PHASE_START)) {
        if (write_checked(io, result, T4A1_W_START))
            verify_armed(io, result);
        done(io, result, T4A1_PHASE_START);
    }
    if (begin(io, result, T4A1_PHASE_CONFIRM)) {
#ifdef SWITCH_DIAG_T4A3
        wait_for_reset(io, result);
#else
        confirm(io, result);
#endif
        done(io, result, T4A1_PHASE_CONFIRM);
    }
    if (result->issued) {
        shown(io, result, SWITCH_T4A1_STEP_BEGIN(T4A1_PHASE_STOP));
        stop_sequence(io, result);
        shown(io, result, SWITCH_T4A1_STEP_DONE(T4A1_PHASE_STOP));
    }
    shown(io, result, SWITCH_T4A1_STEP_COMPLETE);
}
