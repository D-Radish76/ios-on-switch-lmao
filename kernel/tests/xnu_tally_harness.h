// xnu_tally_harness.c: kernel/switch/diag/tally.h's decisions, compiled as the kernel compiles them (C), for
// xnu_tally_test.cpp.
#ifndef SWITCH_XNU_TALLY_HARNESS_H
#define SWITCH_XNU_TALLY_HARNESS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XNU_TALLY_TEXT 101u
#define XNU_TALLY_LINES 7u

struct xnu_tally_fault {
    bool regs;
    int signal, exception;
    int64_t code;
    uint64_t pc, lr, far;
    uint32_t esr, slide;
};

struct xnu_tally_totals {
    uint32_t exits, crashes, other_exits, other_crashes, other_signatures;
    unsigned names, signatures;
};

struct xnu_tally_counts {
    uint32_t exits, crashes;
    int last_signal, last_code;
};

struct xnu_tally_limits {
    unsigned names, signatures, history, watched;
};
struct xnu_tally_limits xnu_tally_limits_get(void);

void xnu_tally_reset(void);
void xnu_tally_exit(const char *name, int pid, int signal, int code, uint64_t at_ms);
void xnu_tally_crash(const char *name, int pid, const struct xnu_tally_fault *fault, uint64_t at_ms);
struct xnu_tally_totals xnu_tally_totals_get(void);
// The name's counts; false when it has no slot.
bool xnu_tally_name(const char *name, struct xnu_tally_counts *out);
// The signature most crashes share: its count and the number of different names; false before a crash.
bool xnu_tally_top(uint32_t *count, unsigned *names);
// The watched process's exits, crashes and the pid of its newest recorded exit (0 when none).
void xnu_tally_watch(unsigned which, uint32_t *exits, uint32_t *crashes, int *newest_pid, bool *newest_crash);
// Which watched slot a name is, or the number of them when it is neither.
unsigned xnu_tally_watched(const char *name);
// One strip page (1 is the ledger, 2 the exits of backboardd and SpringBoard): XNU_TALLY_LINES lines of XNU_TALLY_TEXT.
void xnu_tally_page(unsigned page, int backboardd_pid, int springboard_pid, char out[][XNU_TALLY_TEXT]);

#ifdef __cplusplus
}
#endif

#endif
