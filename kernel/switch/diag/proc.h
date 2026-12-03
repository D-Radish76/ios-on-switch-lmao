// SPDX-License-Identifier: GPL-2.0-only
/*
 * SwitchProc's decisions (proc.c), as pure functions the host tests run: when a round is due, which processes and
 * threads it looks at, how many lines it may write and when a thread is worth a line again. Nothing here touches the
 * kernel; every table is small and fixed.
 */
#ifndef SWITCH_DIAG_PROC_H
#define SWITCH_DIAG_PROC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SWITCH_PROC_NAMES            6u  /* backboardd, datamigrator, migrationpluginwrapper, lsd, installcoordinationd, locationd */
#define SWITCH_PROC_COMM             16u /* MAXCOMLEN: the longest name a process has when it set none (p_comm) */
#define SWITCH_PROC_CANDIDATES       32u /* matching processes looked at in one round */
#define SWITCH_PROC_TASKS            7u  /* processes reported in one round: up to six of the migration names and the watched one */
#define SWITCH_PROC_THREADS          64u /* threads of one process looked at */
#define SWITCH_PROC_THREAD_LINES     6u  /* thread lines for one process, at most */
#define SWITCH_PROC_MORE_FRAMES      2u  /* threads per process that get a second line of frames */
#define SWITCH_PROC_LINES_ROUND      48u
#define SWITCH_PROC_WATCH_FAMILY     5u  /* locationd: the process watched, not one of the migration chain */
#define SWITCH_PROC_WATCH_LINES      8u  /* lines a round adds for it, so the chain's processes keep their share */
#define SWITCH_PROC_WATCH_FROM_NS    350000000000ull
#define SWITCH_PROC_LINES_TOTAL      600u
#define SWITCH_PROC_LINES_LATE       240u /* kept for the rounds after the first SWITCH_PROC_EARLY_ROUNDS */
#define SWITCH_PROC_EARLY_ROUNDS     12u
#define SWITCH_PROC_GAP_NS           10000000000ull
#define SWITCH_PROC_HEARTBEAT_NS     30000000000ull
#define SWITCH_PROC_HEARTBEATS       24u
#define SWITCH_PROC_EVENT_ROUNDS     24u
#define SWITCH_PROC_AFTER_BOOT_NS    60000000000ull
#define SWITCH_PROC_REPRINT_NS       60000000000ull
#define SWITCH_PROC_CPU_REPRINT_NS   100000000ull
#define SWITCH_PROC_SEEN             64u
#define SWITCH_PROC_PIDS             32u
#define SWITCH_PROC_HINT_PARKED      15u /* kThreadWaitParkedWorkQueue */

/*
 * The names a process is told by. A process that set no name has its executable's file name cut to SWITCH_PROC_COMM
 * characters (com.apple.datami for com.apple.datamigrator), and that is all the kernel can read from a task. So a
 * name read at that length matches an alias that starts with it; a shorter one must be the whole alias. An alias is
 * a family: 0 backboardd, 1 datamigrator, 2 migrationpluginwrapper, 3 lsd, 4 installcoordinationd (seen as
 * installcoordinat), 5 locationd. Another binary with the same first 16
 * characters would be taken for it; the process line prints the name as the kernel has it.
 */
struct switch_proc_alias {
    const char *name;
    unsigned int family;
};

static const struct switch_proc_alias switch_proc_aliases[] = {
    {"backboardd", 0},
    {"datamigrator", 1},
    {"com.apple.datamigrator", 1},
    {"migrationpluginwrapper", 2},
    {"com.apple.migrationpluginwrapper", 2},
    {"lsd", 3},
    {"installcoordinationd", 4},
    {"locationd", 5},
};

/* The family of a process name, SWITCH_PROC_NAMES when it is not one. */
static inline unsigned int switch_proc_family(const char *name)
{
    const size_t len = strlen(name);

    for (size_t i = 0; i < sizeof(switch_proc_aliases) / sizeof(switch_proc_aliases[0]); i++) {
        const char *alias = switch_proc_aliases[i].name;

        if (strcmp(name, alias) == 0 ||
            (len == SWITCH_PROC_COMM && strlen(alias) > SWITCH_PROC_COMM && strncmp(name, alias, len) == 0)) {
            return switch_proc_aliases[i].family;
        }
    }
    return SWITCH_PROC_NAMES;
}

/*
 * The watched family is looked at once when it is first seen, to have its state from early in the boot, then again
 * only from SWITCH_PROC_WATCH_FROM_NS of uptime, when the wait it is watched for is long. Every other family is
 * always looked at. `last_round` is the round the pid was last reported in, 0 for never.
 */
static inline bool switch_proc_eligible(unsigned int family, uint64_t last_round, uint64_t now_ns)
{
    return family != SWITCH_PROC_WATCH_FAMILY || last_round == 0 || now_ns >= SWITCH_PROC_WATCH_FROM_NS;
}

/* Rounds: an event (a stall of SpringBoard's main thread began or ended) or a slow heartbeat, never closer than the gap. */
struct switch_proc_clock {
    uint64_t first_ns;          /* uptime of the first process of interest; 0 before */
    uint64_t last_round_ns;     /* 0 before the first round */
    uint64_t next_heartbeat_ns;
    unsigned int heartbeats, event_rounds;
    bool event_owed;            /* an event came inside the gap and is served when it ends */
};

enum switch_proc_why {
    SWITCH_PROC_NONE = 0,
    SWITCH_PROC_EVENT,
    SWITCH_PROC_HEARTBEAT,
};

static inline void switch_proc_first(struct switch_proc_clock *c, uint64_t now_ns)
{
    if (c->first_ns == 0) {
        c->first_ns = now_ns != 0 ? now_ns : 1;
        c->next_heartbeat_ns = c->first_ns + SWITCH_PROC_HEARTBEAT_NS;
    }
}

/* `boot_ns` is when System Boot Complete was seen, 0 before. Updates the clock only when a round is due. */
static inline enum switch_proc_why switch_proc_due(struct switch_proc_clock *c, uint64_t now_ns, bool event,
                                                   uint64_t boot_ns)
{
    if (c->first_ns == 0) {
        return SWITCH_PROC_NONE;
    }
    if (boot_ns != 0 && now_ns >= boot_ns && now_ns - boot_ns >= SWITCH_PROC_AFTER_BOOT_NS) {
        return SWITCH_PROC_NONE;
    }
    if (event && c->event_rounds < SWITCH_PROC_EVENT_ROUNDS) {
        c->event_owed = true;
    }
    if (c->last_round_ns != 0 && now_ns - c->last_round_ns < SWITCH_PROC_GAP_NS) {
        return SWITCH_PROC_NONE;
    }
    if (c->event_owed) {
        c->event_owed = false;
        c->event_rounds++;
        c->last_round_ns = now_ns;
        return SWITCH_PROC_EVENT;
    }
    if (c->heartbeats < SWITCH_PROC_HEARTBEATS && now_ns >= c->next_heartbeat_ns) {
        c->heartbeats++;
        c->next_heartbeat_ns = now_ns + SWITCH_PROC_HEARTBEAT_NS;
        c->last_round_ns = now_ns;
        return SWITCH_PROC_HEARTBEAT;
    }
    return SWITCH_PROC_NONE;
}

/*
 * Lines: a total for the boot, of which SWITCH_PROC_LINES_LATE are kept for the rounds after the first
 * SWITCH_PROC_EARLY_ROUNDS, so a busy start cannot spend what the later rounds (the ones that show whether a wait
 * ends) would have used.
 */
struct switch_proc_budget {
    unsigned int used;
    bool notified;
};

static inline unsigned int switch_proc_budget_take(struct switch_proc_budget *b, unsigned int round, unsigned int want)
{
    const unsigned int limit =
        round <= SWITCH_PROC_EARLY_ROUNDS ? SWITCH_PROC_LINES_TOTAL - SWITCH_PROC_LINES_LATE : SWITCH_PROC_LINES_TOTAL;
    const unsigned int left = b->used < limit ? limit - b->used : 0;
    const unsigned int got = want < left ? want : left;

    b->used += got;
    return got;
}

/* True once, when the total has run out: the one line that says output stops. */
static inline bool switch_proc_budget_notice(struct switch_proc_budget *b)
{
    if (b->used >= SWITCH_PROC_LINES_TOTAL && !b->notified) {
        b->notified = true;
        return true;
    }
    return false;
}

/*
 * A process's lines in a round, out of its share of the round (SWITCH_PROC_LINES_ROUND less the round line, split by
 * tasks): its header, `quota` thread lines, and the rest for extra lines, which are second lines of a thread's user
 * frames. The thread lines come first and are never given up for an extra line. One line of the share is kept for the
 * note that says extra lines were left out, so the quota leaves at least the second frames lines of
 * SWITCH_PROC_MORE_FRAMES threads and that note.
 */
static inline unsigned int switch_proc_share(unsigned int tasks)
{
    return tasks == 0 || tasks >= SWITCH_PROC_LINES_ROUND ? 0 : (SWITCH_PROC_LINES_ROUND - 1) / tasks;
}

static inline unsigned int switch_proc_quota_in(unsigned int share)
{
    unsigned int quota;

    for (quota = SWITCH_PROC_THREAD_LINES; quota > 0; quota--) {
        const unsigned int more = quota < SWITCH_PROC_MORE_FRAMES ? quota : SWITCH_PROC_MORE_FRAMES;

        if (share > 0 && 1 + quota + more + 1 <= share) {
            break;
        }
    }
    return quota;
}

/* `tasks` counts the processes of the migration chain; the watched one has lines of its own. */
static inline unsigned int switch_proc_thread_quota(unsigned int tasks)
{
    return switch_proc_quota_in(switch_proc_share(tasks));
}

/* Lines a process may write beyond its header and thread lines, the note included. */
static inline unsigned int switch_proc_extras_in(unsigned int share, unsigned int quota)
{
    return share > 1 + quota ? share - 1 - quota : 0;
}

static inline unsigned int switch_proc_extra_cap(unsigned int tasks, unsigned int quota)
{
    return switch_proc_extras_in(switch_proc_share(tasks), quota);
}

/* A round's lines: the round line and the migration chain's processes share SWITCH_PROC_LINES_ROUND; the watched one adds its own. */
static inline unsigned int switch_proc_round_lines(bool watched)
{
    return SWITCH_PROC_LINES_ROUND + (watched ? SWITCH_PROC_WATCH_LINES : 0);
}

/* How many of `wanted` extra lines are written: all that fit, else one less than the cap, the note taking the last line. */
static inline unsigned int switch_proc_extras_written(unsigned int wanted, unsigned int cap)
{
    if (wanted <= cap) {
        return wanted;
    }
    return cap > 0 ? cap - 1 : 0;
}

/* Where a thread's user frames go: on its line when the whole text fits, else a line of their own. */
enum switch_proc_place {
    SWITCH_PROC_PLACE_NONE = 0, /* no user frames were read: nothing to place */
    SWITCH_PROC_PLACE_INLINE,
    SWITCH_PROC_PLACE_SEPARATE,
};

static inline enum switch_proc_place switch_proc_place_frames(size_t main_len, size_t frames_len, size_t line_max)
{
    if (frames_len == 0) {
        return SWITCH_PROC_PLACE_NONE;
    }
    return main_len + frames_len < line_max ? SWITCH_PROC_PLACE_INLINE : SWITCH_PROC_PLACE_SEPARATE;
}

/*
 * Which processes a round looks at. The names are the fixed list; a process is any live task with one of them, and
 * there can be several of one name (migrationpluginwrapper runs once for each plugin). Each name present gets one
 * place first, then the rest go to whichever was reported longest ago, so no process of a name that has many is
 * passed over round after round. last_round is the round it was last reported in, 0 for never.
 */
struct switch_proc_candidate {
    int pid;
    unsigned int name;
    uint64_t last_round;
};

static inline bool switch_proc_older(const struct switch_proc_candidate *a, const struct switch_proc_candidate *b)
{
    return a->last_round < b->last_round || (a->last_round == b->last_round && a->pid < b->pid);
}

/* Fills picks (indexes into c) and returns how many. */
static inline unsigned int switch_proc_select(const struct switch_proc_candidate *c, unsigned int n,
                                              unsigned int *picks, unsigned int max)
{
    bool taken[SWITCH_PROC_CANDIDATES] = {false};
    unsigned int count = 0;

    if (n > SWITCH_PROC_CANDIDATES) {
        n = SWITCH_PROC_CANDIDATES;
    }
    for (unsigned int name = 0; name < SWITCH_PROC_NAMES && count < max; name++) {
        unsigned int best = n;

        for (unsigned int i = 0; i < n; i++) {
            if (c[i].name == name && (best == n || switch_proc_older(&c[i], &c[best]))) {
                best = i;
            }
        }
        if (best != n) {
            taken[best] = true;
            picks[count++] = best;
        }
    }
    while (count < max) {
        unsigned int best = n;

        for (unsigned int i = 0; i < n; i++) {
            if (!taken[i] && (best == n || switch_proc_older(&c[i], &c[best]))) {
                best = i;
            }
        }
        if (best == n) {
            break;
        }
        taken[best] = true;
        picks[count++] = best;
    }
    return count;
}

/* A thread as the scheduler shows it. */
enum switch_proc_state {
    SWITCH_PROC_RUNNING = 0,
    SWITCH_PROC_RUNNABLE,
    SWITCH_PROC_BLOCKED,
    SWITCH_PROC_IDLE,   /* waiting in a receive on a port set: a run loop with nothing to do */
    SWITCH_PROC_PARKED, /* a workqueue thread with no work */
};

static inline enum switch_proc_state switch_proc_classify(bool waiting, bool runnable, bool run_loop_idle,
                                                          unsigned int hint)
{
    if (waiting) {
        if (run_loop_idle) {
            return SWITCH_PROC_IDLE;
        }
        return hint == SWITCH_PROC_HINT_PARKED ? SWITCH_PROC_PARKED : SWITCH_PROC_BLOCKED;
    }
    return runnable ? SWITCH_PROC_RUNNABLE : SWITCH_PROC_RUNNING;
}

/* What makes a thread's line the same line: its state, the wait and when it last ran. */
static inline uint64_t switch_proc_fingerprint(unsigned int state, unsigned int hint, uint64_t event, uint64_t last_run)
{
    uint64_t h = 1469598103934665603ull;
    const uint64_t parts[4] = {state, hint, event, last_run};

    for (unsigned int i = 0; i < 4; i++) {
        h = (h ^ parts[i]) * 1099511628211ull;
        h ^= h >> 29;
    }
    return h;
}

struct switch_proc_seen_entry {
    uint64_t tid, fingerprint, cpu_ns, printed_ns;
};

struct switch_proc_seen {
    struct switch_proc_seen_entry e[SWITCH_PROC_SEEN];
};

/* A thread prints when it is new, when its line would differ, when it used CPU since, and at least once a minute. */
static inline bool switch_proc_should_print(const struct switch_proc_seen *s, uint64_t tid, uint64_t fingerprint,
                                            uint64_t cpu_ns, uint64_t now_ns)
{
    for (unsigned int i = 0; i < SWITCH_PROC_SEEN; i++) {
        const struct switch_proc_seen_entry *e = &s->e[i];

        if (e->tid != tid) {
            continue;
        }
        return e->fingerprint != fingerprint || cpu_ns < e->cpu_ns ||
               cpu_ns - e->cpu_ns >= SWITCH_PROC_CPU_REPRINT_NS || now_ns < e->printed_ns ||
               now_ns - e->printed_ns >= SWITCH_PROC_REPRINT_NS;
    }
    return true;
}

/* Replaces the thread's entry, else the one printed longest ago. */
static inline void switch_proc_mark(struct switch_proc_seen *s, uint64_t tid, uint64_t fingerprint, uint64_t cpu_ns,
                                    uint64_t now_ns)
{
    unsigned int slot = 0;

    for (unsigned int i = 0; i < SWITCH_PROC_SEEN; i++) {
        if (s->e[i].tid == tid) {
            slot = i;
            break;
        }
        if (s->e[i].tid == 0) {
            slot = i;
            break;
        }
        if (s->e[i].printed_ns < s->e[slot].printed_ns) {
            slot = i;
        }
    }
    s->e[slot] = (struct switch_proc_seen_entry){tid, fingerprint, cpu_ns, now_ns};
}

struct switch_proc_thread {
    uint64_t tid;
    enum switch_proc_state state;
    uint64_t blocked_ns; /* how long it has been off a core */
    uint64_t cpu_ns;
    uint64_t fingerprint;
};

struct switch_proc_picks {
    unsigned int idx[SWITCH_PROC_THREAD_LINES];
    unsigned int n;
    unsigned int idle, parked, unchanged, over; /* the threads not printed, by why */
};

/* The ones that wait longest first, then the busiest, then the lowest id. */
static inline bool switch_proc_worse(const struct switch_proc_thread *a, const struct switch_proc_thread *b)
{
    if (a->blocked_ns != b->blocked_ns) {
        return a->blocked_ns > b->blocked_ns;
    }
    if (a->cpu_ns != b->cpu_ns) {
        return a->cpu_ns > b->cpu_ns;
    }
    return a->tid < b->tid;
}

static inline void switch_proc_pick_threads(const struct switch_proc_thread *t, unsigned int n,
                                            const struct switch_proc_seen *seen, uint64_t now_ns, unsigned int quota,
                                            struct switch_proc_picks *out)
{
    bool taken[SWITCH_PROC_THREADS] = {false};
    unsigned int eligible = 0;

    *out = (struct switch_proc_picks){0};
    if (n > SWITCH_PROC_THREADS) {
        n = SWITCH_PROC_THREADS;
    }
    if (quota > SWITCH_PROC_THREAD_LINES) {
        quota = SWITCH_PROC_THREAD_LINES;
    }
    for (unsigned int i = 0; i < n; i++) {
        if (t[i].state == SWITCH_PROC_IDLE) {
            out->idle++;
        } else if (t[i].state == SWITCH_PROC_PARKED) {
            out->parked++;
        } else if (!switch_proc_should_print(seen, t[i].tid, t[i].fingerprint, t[i].cpu_ns, now_ns)) {
            out->unchanged++;
        } else {
            eligible++;
        }
    }
    while (out->n < quota) {
        unsigned int best = n;

        for (unsigned int i = 0; i < n; i++) {
            if (taken[i] || t[i].state == SWITCH_PROC_IDLE || t[i].state == SWITCH_PROC_PARKED ||
                !switch_proc_should_print(seen, t[i].tid, t[i].fingerprint, t[i].cpu_ns, now_ns)) {
                continue;
            }
            if (best == n || switch_proc_worse(&t[i], &t[best])) {
                best = i;
            }
        }
        if (best == n) {
            break;
        }
        taken[best] = true;
        out->idx[out->n++] = best;
    }
    out->over = eligible - out->n;
}

/* A process's CPU time between two rounds, by pid. */
struct switch_proc_pid {
    int pid;
    uint64_t last_round; /* the round it was last reported in */
    uint64_t cpu_ns;
    uint64_t at_ns;
};

struct switch_proc_pids {
    struct switch_proc_pid e[SWITCH_PROC_PIDS];
};

struct switch_proc_delta {
    bool known;       /* there was an earlier round to compare with */
    uint64_t cpu_ns;  /* used since it */
    uint64_t span_ns; /* how long since it */
};

static inline uint64_t switch_proc_last_round(const struct switch_proc_pids *p, int pid)
{
    for (unsigned int i = 0; i < SWITCH_PROC_PIDS; i++) {
        if (p->e[i].pid == pid) {
            return p->e[i].last_round;
        }
    }
    return 0;
}

/* Records the pid as reported in `round` with its CPU time; the entry of the process reported longest ago gives way. */
static inline struct switch_proc_delta switch_proc_note(struct switch_proc_pids *p, int pid, uint64_t round,
                                                        uint64_t cpu_ns, uint64_t now_ns)
{
    struct switch_proc_delta d = {false, 0, 0};
    unsigned int slot = 0;

    for (unsigned int i = 0; i < SWITCH_PROC_PIDS; i++) {
        if (p->e[i].pid == pid) {
            slot = i;
            if (cpu_ns >= p->e[i].cpu_ns && now_ns >= p->e[i].at_ns) {
                d = (struct switch_proc_delta){true, cpu_ns - p->e[i].cpu_ns, now_ns - p->e[i].at_ns};
            }
            goto store;
        }
    }
    for (unsigned int i = 0; i < SWITCH_PROC_PIDS; i++) {
        if (p->e[i].pid == 0) {
            slot = i;
            goto store;
        }
        if (p->e[i].last_round < p->e[slot].last_round) {
            slot = i;
        }
    }
store:
    p->e[slot] = (struct switch_proc_pid){pid, round, cpu_ns, now_ns};
    return d;
}

#endif /* SWITCH_DIAG_PROC_H */
