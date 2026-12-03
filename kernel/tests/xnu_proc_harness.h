// xnu_proc_harness.c: kernel/switch/diag/proc.h's decisions, compiled as the kernel compiles them (C), for
// xnu_proc_test.cpp.
#ifndef SWITCH_XNU_PROC_HARNESS_H
#define SWITCH_XNU_PROC_HARNESS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct xnu_proc_limits {
    unsigned names, candidates, tasks, threads, thread_lines, more_frames, lines_round, lines_total, events, heartbeats,
        lines_late, early_rounds;
    uint64_t gap_ns, heartbeat_ns, after_boot_ns;
};
struct xnu_proc_limits xnu_proc_limits_get(void);

// Rounds: reset, first, then due per tick. 0 none, 1 event, 2 heartbeat.
void xnu_proc_clock_reset(void);
void xnu_proc_clock_first(uint64_t now_ns);
int xnu_proc_clock_due(uint64_t now_ns, bool event, uint64_t boot_ns);

// Lines.
void xnu_proc_budget_reset(void);
unsigned xnu_proc_budget_take(unsigned round, unsigned want);
bool xnu_proc_budget_notice(void);
unsigned xnu_proc_thread_quota(unsigned tasks);

// A process's lines: the share of a round for each of `tasks`, the extra lines it may write beyond header and thread
// lines, how many of `wanted` extra lines are written, and where user frames go (0 nowhere, 1 on the line, 2 own line).
unsigned xnu_proc_share(unsigned tasks);
unsigned xnu_proc_extra_cap(unsigned tasks, unsigned quota);
unsigned xnu_proc_extras_written(unsigned wanted, unsigned cap);
int xnu_proc_place_frames(unsigned long main_len, unsigned long frames_len, unsigned long line_max);

// The watched family (locationd): looked at once when first seen, then from watch_from_ns of uptime. The round's lines
// with and without it, and what a process gets out of a share of `share` lines.
struct xnu_proc_watch {
    unsigned family, lines;
    uint64_t from_ns;
};
struct xnu_proc_watch xnu_proc_watch_get(void);
bool xnu_proc_eligible(unsigned family, uint64_t last_round, uint64_t now_ns);
unsigned xnu_proc_round_lines(bool watched);
unsigned xnu_proc_quota_in(unsigned share);
unsigned xnu_proc_extras_in(unsigned share, unsigned quota);

// Which processes: candidate i has pid[i], name[i], last[i]; returns how many are picked, indexes in picks.
unsigned xnu_proc_select(const int *pid, const unsigned *name, const uint64_t *last, unsigned n, unsigned *picks,
                         unsigned max);

// Thread state: 0 running, 1 runnable, 2 blocked, 3 idle, 4 parked.
int xnu_proc_classify(bool waiting, bool runnable, bool run_loop_idle, unsigned hint);

struct xnu_proc_thread {
    uint64_t tid;
    int state;
    uint64_t blocked_ns, cpu_ns, fingerprint;
};
struct xnu_proc_picked {
    unsigned idx[16], n, idle, parked, unchanged, over;
};
uint64_t xnu_proc_fingerprint(unsigned state, unsigned hint, uint64_t event, uint64_t last_run);
void xnu_proc_seen_reset(void);
void xnu_proc_seen_mark(uint64_t tid, uint64_t fingerprint, uint64_t cpu_ns, uint64_t now_ns);
bool xnu_proc_should_print(uint64_t tid, uint64_t fingerprint, uint64_t cpu_ns, uint64_t now_ns);
void xnu_proc_pick(const struct xnu_proc_thread *t, unsigned n, uint64_t now_ns, unsigned quota,
                   struct xnu_proc_picked *out);

// The family of a process name: 0 backboardd, 1 datamigrator, 2 migrationpluginwrapper, 3 lsd, 4 installcoordinationd,
// 5 locationd, names (6) none.
unsigned xnu_proc_family(const char *name);

// CPU between rounds, by pid.
struct xnu_proc_delta {
    bool known;
    uint64_t cpu_ns, span_ns;
};
void xnu_proc_pids_reset(void);
struct xnu_proc_delta xnu_proc_note(int pid, uint64_t round, uint64_t cpu_ns, uint64_t now_ns);
uint64_t xnu_proc_last_round(int pid);

#ifdef __cplusplus
}
#endif

#endif
