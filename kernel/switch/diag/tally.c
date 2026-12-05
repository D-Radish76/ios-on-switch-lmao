// SPDX-License-Identifier: GPL-2.0-only
/*
 * SwitchTally (debug kernels): the process exits and crashes of the run, kept per name and per fault (tally.h) for the
 * strip's second and third page. The hooks run on the exiting thread; the one lock is held only to copy a few hundred
 * bytes, never across a call.
 */

#include <switch/diag.h>

#include "tally.h"

#include <kern/clock.h>
#include <kern/locks.h>
#include <string.h>

#if DEVELOPMENT || DEBUG

static LCK_GRP_DECLARE(tally_grp, "switch_tally");
static LCK_SPIN_DECLARE(tally_lock, &tally_grp);
static struct switch_tally tally_book;

static uint64_t tally_ms(void)
{
    uint64_t ns = 0;

    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns / 1000000ull;
}

void switch_tally_note_exit(const char *name, int pid, int signal, int code)
{
    const uint64_t at = tally_ms();

    lck_spin_lock(&tally_lock);
    switch_tally_exit(&tally_book, name, pid, signal, code, at);
    lck_spin_unlock(&tally_lock);
}

void switch_tally_note_crash(const char *name, int pid, int signal, int exception, int64_t code, const uint64_t *regs)
{
    const uint64_t at = tally_ms();
    struct switch_tally_fault fault = {.regs = regs != NULL, .signal = signal, .exception = exception, .code = code};

    if (regs != NULL) {
        fault.pc = regs[0];
        fault.lr = regs[1];
        fault.far = regs[2];
        fault.esr = (uint32_t)regs[3];
        fault.slide = (uint32_t)regs[4];
    }
    lck_spin_lock(&tally_lock);
    switch_tally_crash(&tally_book, name, pid, &fault, at);
    lck_spin_unlock(&tally_lock);
}

void switch_tally_snapshot(struct switch_tally *out)
{
    lck_spin_lock(&tally_lock);
    *out = tally_book;
    lck_spin_unlock(&tally_lock);
}

#endif
