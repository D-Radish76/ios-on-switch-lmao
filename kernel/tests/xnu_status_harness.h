// xnu_status_harness.c: kernel/switch/diag/status.h's decisions, compiled as the kernel compiles them (C), for
// xnu_status_test.cpp.
#ifndef SWITCH_XNU_STATUS_HARNESS_H
#define SWITCH_XNU_STATUS_HARNESS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XNU_STATUS_TEXT 101u
#define XNU_STATUS_MAX_LINES 8u

struct xnu_status_limits {
    unsigned procs, lines, columns, comm;
    uint64_t period_ns, after_boot_ns;
    unsigned stale_ms;
};
struct xnu_status_limits xnu_status_limits_get(void);

unsigned xnu_status_slot(const char *name);
const char *xnu_status_label(unsigned slot);

// The table of the last look: reset, then note per slot, and what the note kept.
void xnu_status_reset(void);
void xnu_status_note(unsigned slot, int pid, uint32_t threads, uint32_t running, uint32_t blocked, uint64_t cpu_ns);
uint64_t xnu_status_delta_ns(unsigned slot);

bool xnu_status_due(uint64_t now_ns, uint64_t last_ns);
bool xnu_status_strip_on(uint64_t now_ns, uint64_t boot_ns);

struct xnu_status_view {
    uint64_t uptime_ns;
    uint32_t ticks;
    bool fan, read_ever;
    int32_t soc_mc, max_mc;
    uint32_t pwm;
    uint64_t read_age_ms;
    bool boot_complete;
    uint32_t crashes;
    const char *crashed;
    uint32_t exits;
    const char *exited;
    int exited_pid, exited_signal, exited_code;
    bool display_owned;
    uint32_t frames;
    bool display_known;
    uint64_t frame_ends;
    uint32_t swizzled, swaps, presents, direct, gpu, bytes, underflows, rejected, refused;
    bool hw_rotate, rotated, double_buffered, direct_on;
    const char *others;
    bool previous;
    uint32_t previous_code, previous_count;
    const char *event;
};

// "OTHER" line items: pid and name, false for one that does not fit the columns.
void xnu_status_other_reset(void);
bool xnu_status_other_add(int pid, const char *name);
const char *xnu_status_other_text(void);

// The lines of the table and `view`, each NUL ended.
void xnu_status_lines(const struct xnu_status_view *view, char out[][XNU_STATUS_TEXT]);

#ifdef __cplusplus
}
#endif

#endif
