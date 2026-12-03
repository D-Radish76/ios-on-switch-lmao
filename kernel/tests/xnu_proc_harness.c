#include "xnu_proc_harness.h"

#include "switch_proc.h"

static struct switch_proc_clock clock_;
static struct switch_proc_budget budget;
static struct switch_proc_seen seen;
static struct switch_proc_pids pids;

struct xnu_proc_limits xnu_proc_limits_get(void)
{
    return (struct xnu_proc_limits){
        SWITCH_PROC_NAMES,        SWITCH_PROC_CANDIDATES,  SWITCH_PROC_TASKS,        SWITCH_PROC_THREADS,
        SWITCH_PROC_THREAD_LINES, SWITCH_PROC_MORE_FRAMES, SWITCH_PROC_LINES_ROUND,  SWITCH_PROC_LINES_TOTAL,
        SWITCH_PROC_EVENT_ROUNDS, SWITCH_PROC_HEARTBEATS,  SWITCH_PROC_LINES_LATE,   SWITCH_PROC_EARLY_ROUNDS,
        SWITCH_PROC_GAP_NS,       SWITCH_PROC_HEARTBEAT_NS,
        SWITCH_PROC_AFTER_BOOT_NS,
    };
}

void xnu_proc_clock_reset(void)
{
    clock_ = (struct switch_proc_clock){0};
}

void xnu_proc_clock_first(uint64_t now_ns)
{
    switch_proc_first(&clock_, now_ns);
}

int xnu_proc_clock_due(uint64_t now_ns, bool event, uint64_t boot_ns)
{
    return (int)switch_proc_due(&clock_, now_ns, event, boot_ns);
}

void xnu_proc_budget_reset(void)
{
    budget = (struct switch_proc_budget){0};
}

unsigned xnu_proc_budget_take(unsigned round, unsigned want)
{
    return switch_proc_budget_take(&budget, round, want);
}

bool xnu_proc_budget_notice(void)
{
    return switch_proc_budget_notice(&budget);
}

unsigned xnu_proc_thread_quota(unsigned tasks)
{
    return switch_proc_thread_quota(tasks);
}

unsigned xnu_proc_select(const int *pid, const unsigned *name, const uint64_t *last, unsigned n, unsigned *picks,
                         unsigned max)
{
    struct switch_proc_candidate c[SWITCH_PROC_CANDIDATES];

    if (n > SWITCH_PROC_CANDIDATES) {
        n = SWITCH_PROC_CANDIDATES;
    }
    for (unsigned i = 0; i < n; i++) {
        c[i] = (struct switch_proc_candidate){pid[i], name[i], last[i]};
    }
    return switch_proc_select(c, n, picks, max);
}

int xnu_proc_classify(bool waiting, bool runnable, bool run_loop_idle, unsigned hint)
{
    return (int)switch_proc_classify(waiting, runnable, run_loop_idle, hint);
}

uint64_t xnu_proc_fingerprint(unsigned state, unsigned hint, uint64_t event, uint64_t last_run)
{
    return switch_proc_fingerprint(state, hint, event, last_run);
}

void xnu_proc_seen_reset(void)
{
    seen = (struct switch_proc_seen){0};
}

void xnu_proc_seen_mark(uint64_t tid, uint64_t fingerprint, uint64_t cpu_ns, uint64_t now_ns)
{
    switch_proc_mark(&seen, tid, fingerprint, cpu_ns, now_ns);
}

bool xnu_proc_should_print(uint64_t tid, uint64_t fingerprint, uint64_t cpu_ns, uint64_t now_ns)
{
    return switch_proc_should_print(&seen, tid, fingerprint, cpu_ns, now_ns);
}

void xnu_proc_pick(const struct xnu_proc_thread *t, unsigned n, uint64_t now_ns, unsigned quota,
                   struct xnu_proc_picked *out)
{
    struct switch_proc_thread in[SWITCH_PROC_THREADS];
    struct switch_proc_picks p;

    if (n > SWITCH_PROC_THREADS) {
        n = SWITCH_PROC_THREADS;
    }
    for (unsigned i = 0; i < n; i++) {
        in[i] = (struct switch_proc_thread){t[i].tid, (enum switch_proc_state)t[i].state, t[i].blocked_ns, t[i].cpu_ns,
                                            t[i].fingerprint};
    }
    switch_proc_pick_threads(in, n, &seen, now_ns, quota, &p);
    *out = (struct xnu_proc_picked){0};
    for (unsigned i = 0; i < p.n; i++) {
        out->idx[i] = p.idx[i];
    }
    out->n = p.n;
    out->idle = p.idle;
    out->parked = p.parked;
    out->unchanged = p.unchanged;
    out->over = p.over;
}

void xnu_proc_pids_reset(void)
{
    pids = (struct switch_proc_pids){0};
}

struct xnu_proc_delta xnu_proc_note(int pid, uint64_t round, uint64_t cpu_ns, uint64_t now_ns)
{
    const struct switch_proc_delta d = switch_proc_note(&pids, pid, round, cpu_ns, now_ns);

    return (struct xnu_proc_delta){d.known, d.cpu_ns, d.span_ns};
}

uint64_t xnu_proc_last_round(int pid)
{
    return switch_proc_last_round(&pids, pid);
}

unsigned xnu_proc_family(const char *name)
{
    return switch_proc_family(name);
}

unsigned xnu_proc_share(unsigned tasks)
{
    return switch_proc_share(tasks);
}

unsigned xnu_proc_extra_cap(unsigned tasks, unsigned quota)
{
    return switch_proc_extra_cap(tasks, quota);
}

unsigned xnu_proc_extras_written(unsigned wanted, unsigned cap)
{
    return switch_proc_extras_written(wanted, cap);
}

int xnu_proc_place_frames(unsigned long main_len, unsigned long frames_len, unsigned long line_max)
{
    return (int)switch_proc_place_frames(main_len, frames_len, line_max);
}

struct xnu_proc_watch xnu_proc_watch_get(void)
{
    return (struct xnu_proc_watch){SWITCH_PROC_WATCH_FAMILY, SWITCH_PROC_WATCH_LINES, SWITCH_PROC_WATCH_FROM_NS};
}

bool xnu_proc_eligible(unsigned family, uint64_t last_round, uint64_t now_ns)
{
    return switch_proc_eligible(family, last_round, now_ns);
}

unsigned xnu_proc_round_lines(bool watched)
{
    return switch_proc_round_lines(watched);
}

unsigned xnu_proc_quota_in(unsigned share)
{
    return switch_proc_quota_in(share);
}

unsigned xnu_proc_extras_in(unsigned share, unsigned quota)
{
    return switch_proc_extras_in(share, quota);
}
