#include "xnu_tally_harness.h"

#include "tally.h"

static struct switch_tally book;

static struct switch_tally_fault fault_of(const struct xnu_tally_fault *f)
{
    return (struct switch_tally_fault){.regs = f->regs, .signal = f->signal, .exception = f->exception,
                                       .code = f->code, .pc = f->pc, .lr = f->lr, .far = f->far, .esr = f->esr, .slide = f->slide};
}

struct xnu_tally_limits xnu_tally_limits_get(void)
{
    return (struct xnu_tally_limits){.names = SWITCH_TALLY_NAMES, .signatures = SWITCH_TALLY_SIGNATURES,
                                     .history = SWITCH_TALLY_HISTORY, .watched = SWITCH_TALLY_WATCHED};
}

void xnu_tally_reset(void)
{
    book = (struct switch_tally){0};
}

void xnu_tally_exit(const char *name, int pid, int signal, int code, uint64_t at_ms)
{
    switch_tally_exit(&book, name, pid, signal, code, at_ms);
}

void xnu_tally_crash(const char *name, int pid, const struct xnu_tally_fault *fault, uint64_t at_ms)
{
    const struct switch_tally_fault f = fault_of(fault);

    switch_tally_crash(&book, name, pid, &f, at_ms);
}

struct xnu_tally_totals xnu_tally_totals_get(void)
{
    return (struct xnu_tally_totals){.exits = book.exits, .crashes = book.crashes, .other_exits = book.other_exits,
                                     .other_crashes = book.other_crashes,
                                     .other_signatures = book.other_signatures, .names = book.used_names,
                                     .signatures = book.used_signatures};
}

bool xnu_tally_name(const char *name, struct xnu_tally_counts *out)
{
    const unsigned int slot = switch_tally_slot(&book, name, false);

    if (slot == SWITCH_TALLY_NAMES) {
        return false;
    }
    *out = (struct xnu_tally_counts){.exits = book.names[slot].exits, .crashes = book.names[slot].crashes,
                                   .last_signal = book.names[slot].last_signal,
                                   .last_code = book.names[slot].last_code};
    return true;
}

bool xnu_tally_top(uint32_t *count, unsigned *names)
{
    const struct switch_tally_signature *top = switch_tally_top(&book);

    if (top == NULL) {
        return false;
    }
    *count = top->count;
    *names = switch_tally_bits(top->names);
    return true;
}

void xnu_tally_watch(unsigned which, uint32_t *exits, uint32_t *crashes, int *newest_pid, bool *newest_crash)
{
    *exits = book.watch[which].exits;
    *crashes = book.watch[which].crashes;
    *newest_pid = book.watch[which].latest[0].used ? book.watch[which].latest[0].pid : 0;
    *newest_crash = book.watch[which].latest[0].crash;
}

unsigned xnu_tally_watched(const char *name)
{
    return switch_tally_watched(name);
}

void xnu_tally_page(unsigned page, int backboardd_pid, int springboard_pid, char out[][XNU_TALLY_TEXT])
{
    struct switch_status_text lines[SWITCH_STATUS_LINES];
    const int32_t pids[SWITCH_TALLY_WATCHED] = {backboardd_pid, springboard_pid};

    switch_tally_page(lines, page, &book, pids);
    for (unsigned int i = 0; i < SWITCH_STATUS_LINES; i++) {
        memcpy(out[i], lines[i].text, sizeof(lines[i].text));
    }
}
