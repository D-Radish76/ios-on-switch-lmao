// SPDX-License-Identifier: GPL-2.0-only
/*
 * Switch UI stall reports (stall.c, stall_frame.c): the decisions, free of kernel types so kernel/tests can drive them.
 */
#ifndef SWITCH_DIAG_STALL_H
#define SWITCH_DIAG_STALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/*
 * A line is a fixed buffer. When what a put would write does not fit, the text ends in this mark, so a cut line is
 * told from one a reader of the log cut.
 */
#define SWITCH_STALL_CUT " [cut]"

/* After a snprintf of `wrote` characters (its return value) at text[*at]: advances, or ends the text with the mark. */
static inline void switch_stall_clip(char *text, size_t size, size_t *at, int wrote)
{
    const size_t mark = sizeof(SWITCH_STALL_CUT);

    if (wrote >= 0 && (size_t)wrote < size - *at) {
        *at += (size_t)wrote;
        return;
    }
    if (size >= mark) {
        memcpy(text + size - mark, SWITCH_STALL_CUT, mark);
    }
    *at = size;
}

/* A main thread off core this long, other than idle in its run loop, is stalled. */
#define SWITCH_STALL_NS 2000000000ull

/* thread.h THREAD_NOT_RUNNABLE */
#define SWITCH_STALL_NOT_RUNNABLE (~0ull)

enum switch_stall_kind {
    SWITCH_STALL_NONE = 0,
    SWITCH_STALL_WAITING,  /* blocked */
    SWITCH_STALL_RUNNABLE, /* on a run queue, not run */
};

/* The scheduler's view of one thread, taken under its thread lock (mach absolute time). */
struct switch_stall_sample {
    bool waiting;       /* TH_WAIT without TH_RUN */
    bool runnable;      /* TH_RUN without TH_WAIT, on a run queue */
    bool running;       /* TH_RUN, on no run queue: on a core, or being dispatched to one */
    bool run_loop_idle; /* waiting in a receive on a port set: its run loop, idle */
    uint64_t now;
    uint64_t last_run;      /* thread->last_run_time: when it last left a core */
    uint64_t made_runnable; /* thread->last_made_runnable_time */
    uint64_t threshold;     /* SWITCH_STALL_NS in mach absolute time */
};

static inline enum switch_stall_kind switch_stall_kind(const struct switch_stall_sample *s)
{
    if (s->waiting && !s->run_loop_idle && s->now > s->last_run && s->now - s->last_run >= s->threshold) {
        return SWITCH_STALL_WAITING;
    }
    if (s->runnable && s->made_runnable != SWITCH_STALL_NOT_RUNNABLE && s->now > s->made_runnable &&
        s->now - s->made_runnable >= s->threshold) {
        return SWITCH_STALL_RUNNABLE;
    }
    return SWITCH_STALL_NONE;
}

/*
 * One stall episode per time the thread left a core: last_run_time only changes when it runs again, so a stall is
 * reported once however long it lasts, and its end is the first sample that finds it running or with a new
 * last_run_time.
 */
struct switch_stall_episode {
    bool open;
    uint64_t key;   /* last_run_time of the episode reported */
    uint64_t since; /* when it began: blocked (last_run_time) or made runnable */
    enum switch_stall_kind kind;
};

enum switch_stall_event {
    SWITCH_STALL_QUIET = 0,
    SWITCH_STALL_BEGAN,
    SWITCH_STALL_ENDED,
};

static inline enum switch_stall_event switch_stall_step(struct switch_stall_episode *e,
                                                        const struct switch_stall_sample *s)
{
    enum switch_stall_kind kind;

    if (e->open) {
        if (s->running || s->last_run != e->key) {
            e->open = false;
            return SWITCH_STALL_ENDED;
        }
        return SWITCH_STALL_QUIET;
    }
    kind = switch_stall_kind(s);
    if (kind == SWITCH_STALL_NONE || s->last_run == e->key) {
        return SWITCH_STALL_QUIET;
    }
    e->open = true;
    e->key = s->last_run;
    e->since = kind == SWITCH_STALL_RUNNABLE ? s->made_runnable : s->last_run;
    e->kind = kind;
    return SWITCH_STALL_BEGAN;
}

/*
 * A main thread parked in its idle run loop is never a stall, which also makes a thread that stopped making progress
 * look the same as one with nothing to do. One line after SWITCH_STALL_IDLE_NS parked, then one per SWITCH_STALL_IDLE_REPEAT_NS
 * for as long as the same park (last_run_time) lasts, tells a reader of the log which of the two a 0 run window was.
 */
#define SWITCH_STALL_IDLE_NS        10000000000ull
#define SWITCH_STALL_IDLE_REPEAT_NS 20000000000ull

struct switch_stall_idle {
    bool seen;
    uint64_t key;      /* last_run_time of the park reported */
    uint64_t reported; /* when the last line for it was due */
};

static inline bool switch_stall_idle_due(struct switch_stall_idle *i, const struct switch_stall_sample *s,
                                         uint64_t idle_after, uint64_t repeat_every)
{
    if (!s->waiting || !s->run_loop_idle || s->now < s->last_run || s->now - s->last_run < idle_after) {
        return false;
    }
    if (i->seen && i->key == s->last_run && s->now - i->reported < repeat_every) {
        return false;
    }
    i->seen = true;
    i->key = s->last_run;
    i->reported = s->now;
    return true;
}

/* How far the owner of a wait is followed: owner of the waiter's owner, and so on. */
#define SWITCH_STALL_CHAIN_HOPS 4

enum switch_stall_chain_verdict { SWITCH_STALL_CHAIN_MORE, SWITCH_STALL_CHAIN_CYCLE, SWITCH_STALL_CHAIN_DEEP };

/* `visited` holds the waiter and every owner so far (count of them); `next` is the owner just found. */
static inline enum switch_stall_chain_verdict switch_stall_chain_check(const uint64_t *visited, unsigned count,
                                                                       uint64_t next)
{
    for (unsigned i = 0; i < count; i++) {
        if (visited[i] == next) {
            return SWITCH_STALL_CHAIN_CYCLE;
        }
    }
    return count >= SWITCH_STALL_CHAIN_HOPS + 2 ? SWITCH_STALL_CHAIN_DEEP : SWITCH_STALL_CHAIN_MORE;
}

/*
 * What ran while a stall lasted: every thread's time on a core (mach absolute time) when its first line is written,
 * sorted by thread id, and at its end the threads that gained the most since. A thread the snapshot never saw began
 * after it, so all its time counts, unless the snapshot was cut short (`complete` false) and may have missed it.
 */
struct switch_stall_used {
    uint64_t tid;
    uint64_t cpu;
};

static inline int switch_stall_used_cmp(const void *a, const void *b)
{
    const uint64_t x = ((const struct switch_stall_used *)a)->tid, y = ((const struct switch_stall_used *)b)->tid;

    return x < y ? -1 : x > y ? 1 : 0;
}

static inline uint64_t switch_stall_gained(const struct switch_stall_used *seen, unsigned int n, bool complete,
                                           uint64_t tid, uint64_t cpu)
{
    unsigned int lo = 0, hi = n;

    while (lo < hi) {
        const unsigned int mid = lo + (hi - lo) / 2;

        if (seen[mid].tid == tid) {
            return cpu > seen[mid].cpu ? cpu - seen[mid].cpu : 0;
        }
        if (seen[mid].tid < tid) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return complete ? cpu : 0;
}

/* One of the threads that gained the most, `ref` the caller's handle for it. */
struct switch_stall_top {
    uint64_t tid;
    uint64_t cpu;
    void *ref;
};

/* Keeps top[0..k) the k largest gains, largest first; a gain of 0 never enters. */
static inline void switch_stall_rank(struct switch_stall_top *top, unsigned int k, struct switch_stall_top entry)
{
    unsigned int at = k;

    if (entry.cpu == 0) {
        return;
    }
    while (at > 0 && (top[at - 1].ref == NULL || top[at - 1].cpu < entry.cpu)) {
        at--;
    }
    if (at == k) {
        return;
    }
    for (unsigned int i = k - 1; i > at; i--) {
        top[i] = top[i - 1];
    }
    top[at] = entry;
}

/* block_hint.h's thread_snapshot_wait_flags, by value. */
static inline const char *switch_stall_wait_name(unsigned int hint)
{
    static const char *const names[] = {
        "no hint",
        "kernel mutex",
        "mach_msg receive",
        "mach_msg receive on a port set",
        "mach_msg send",
        "mach_msg send, in transit",
        "semaphore",
        "kernel rwlock read",
        "kernel rwlock write",
        "kernel rwlock upgrade",
        "ulock",
        "pthread mutex",
        "pthread rwlock read",
        "pthread rwlock write",
        "pthread condvar",
        "parked workqueue",
        "workloop sync wait",
        "wait4",
        "sleep with inheritor",
        "eventlink",
        "compressor",
    };
    return hint < sizeof(names) / sizeof(names[0]) ? names[hint] : "unknown wait";
}

#define SWITCH_STALL_WAIT_NAMES 21u

/* A user address as the host can name it: dyld shared cache (unslid) or main executable + offset. */
enum switch_stall_where {
    SWITCH_STALL_RAW = 0,
    SWITCH_STALL_DSC,
    SWITCH_STALL_MAIN,
};

static inline enum switch_stall_where switch_stall_user_where(uint64_t pc, uint64_t sr_base, uint64_t sr_size,
                                                              uint64_t sr_slide, uint64_t header, uint64_t *value)
{
    if (sr_size != 0 && pc >= sr_base && pc - sr_base < sr_size) {
        *value = pc - sr_slide;
        return SWITCH_STALL_DSC;
    }
    if (header != 0 && pc >= header && pc - header < (256ull << 20)) {
        *value = pc - header;
        return SWITCH_STALL_MAIN;
    }
    *value = pc;
    return SWITCH_STALL_RAW;
}

/*
 * A user stack as a frame-pointer chain: each record is {next fp, return address}. A step reads one record and says
 * why the chain stopped when it does. Nothing in the chain is trusted: a pointer that is not aligned, not in user
 * space, not above the last, or far above it ends the walk, so a loop or a stack that is not a chain cannot run it
 * on (the caller bounds the number of steps too).
 */
#define SWITCH_STALL_USER_VA_LIMIT (1ull << 48)
#define SWITCH_STALL_FRAME_STEP_MAX (16ull << 20)

enum switch_stall_walk_end {
    SWITCH_STALL_WALK_MORE = 0,
    SWITCH_STALL_WALK_TOP,       /* the outermost frame: its next pointer is 0 */
    SWITCH_STALL_WALK_NO_RETURN, /* a record whose return address is 0 */
    SWITCH_STALL_WALK_UNALIGNED,
    SWITCH_STALL_WALK_OUTSIDE,
    SWITCH_STALL_WALK_UNREADABLE,
    SWITCH_STALL_WALK_BACKWARDS, /* the next record is not above this one: a loop */
    SWITCH_STALL_WALK_FAR,       /* more than SWITCH_STALL_FRAME_STEP_MAX above this one */
};

struct switch_stall_walk {
    uint64_t fp;
    enum switch_stall_walk_end end;
};

typedef bool (*switch_stall_read_fn)(void *ctx, uint64_t addr, uint64_t record[2]);

/*
 * True with *ret the next return address; false when the walk has ended (w->end). A step that returns true can set
 * w->end for the one after it.
 */
static inline bool switch_stall_walk_step(struct switch_stall_walk *w, switch_stall_read_fn read, void *ctx,
                                          uint64_t *ret)
{
    uint64_t record[2];

    if (w->end != SWITCH_STALL_WALK_MORE) {
        return false;
    }
    if (w->fp == 0) {
        w->end = SWITCH_STALL_WALK_TOP;
    } else if ((w->fp & 7) != 0) {
        w->end = SWITCH_STALL_WALK_UNALIGNED;
    } else if (w->fp >= SWITCH_STALL_USER_VA_LIMIT) {
        w->end = SWITCH_STALL_WALK_OUTSIDE;
    } else if (!read(ctx, w->fp, record)) {
        w->end = SWITCH_STALL_WALK_UNREADABLE;
    } else if (record[1] == 0) {
        w->end = SWITCH_STALL_WALK_NO_RETURN;
    } else {
        *ret = record[1];
        if (record[0] == 0) {
            w->end = SWITCH_STALL_WALK_TOP;
        } else if (record[0] <= w->fp) {
            w->end = SWITCH_STALL_WALK_BACKWARDS;
        } else if (record[0] - w->fp > SWITCH_STALL_FRAME_STEP_MAX) {
            w->end = SWITCH_STALL_WALK_FAR;
        } else {
            w->fp = record[0];
        }
        return true;
    }
    return false;
}

static inline const char *switch_stall_walk_end_name(enum switch_stall_walk_end end)
{
    switch (end) {
    case SWITCH_STALL_WALK_MORE:
        return "the bound";
    case SWITCH_STALL_WALK_TOP:
        return "the outermost frame";
    case SWITCH_STALL_WALK_NO_RETURN:
        return "a return address of 0";
    case SWITCH_STALL_WALK_UNALIGNED:
        return "an unaligned frame pointer";
    case SWITCH_STALL_WALK_OUTSIDE:
        return "a frame pointer outside user space";
    case SWITCH_STALL_WALK_UNREADABLE:
        return "an unreadable frame";
    case SWITCH_STALL_WALK_BACKWARDS:
        return "a frame pointer not above the last (a loop)";
    case SWITCH_STALL_WALK_FAR:
        return "a frame pointer too far above the last";
    }
    return "an unknown end";
}

/* Ends that say the stack is not an ordinary chain; the others are how a chain normally stops. */
static inline bool switch_stall_walk_odd(enum switch_stall_walk_end end)
{
    return end != SWITCH_STALL_WALK_MORE && end != SWITCH_STALL_WALK_TOP && end != SWITCH_STALL_WALK_NO_RETURN;
}

/* ip_sync_link_state, by ipc_port.h's PORT_SYNC_LINK_* value (a 3-bit field). */
enum {
    SWITCH_STALL_LINK_ANY = 0,
    SWITCH_STALL_LINK_PORT = 1,
    SWITCH_STALL_LINK_WORKLOOP_KNOTE = 2,
    SWITCH_STALL_LINK_WORKLOOP_STASH = 3,
    SWITCH_STALL_LINK_NO_LINKAGE = 4,
    SWITCH_STALL_LINK_RCV_THREAD = 5,
};

static inline const char *switch_stall_sync_link_name(unsigned int state)
{
    switch (state) {
    case SWITCH_STALL_LINK_ANY:
        return "ANY";
    case SWITCH_STALL_LINK_PORT:
        return "PORT";
    case SWITCH_STALL_LINK_WORKLOOP_KNOTE:
        return "WORKLOOP_KNOTE";
    case SWITCH_STALL_LINK_WORKLOOP_STASH:
        return "WORKLOOP_STASH";
    case SWITCH_STALL_LINK_NO_LINKAGE:
        return "NO_LINKAGE";
    case SWITCH_STALL_LINK_RCV_THREAD:
        return "RCV_THREAD";
    }
    return "unknown";
}

/* Where a port's receive right is, as far as the port itself says. */
enum switch_stall_receiver {
    SWITCH_STALL_RECV_TASK = 0,
    SWITCH_STALL_RECV_DEAD,
    SWITCH_STALL_RECV_TRANSIT,
    SWITCH_STALL_RECV_LIMBO,
    SWITCH_STALL_RECV_KERNEL_SPACE,
    SWITCH_STALL_RECV_REPLY_SPACE,
    SWITCH_STALL_RECV_NO_TASK,
    SWITCH_STALL_RECV_UNKNOWN,
};

struct switch_stall_port_facts {
    bool active, in_space, in_transit, in_limbo, kernel_space, reply_space, has_task;
};

static inline enum switch_stall_receiver switch_stall_receiver_kind(const struct switch_stall_port_facts *f)
{
    if (!f->active) {
        return SWITCH_STALL_RECV_DEAD;
    }
    if (f->in_space) {
        if (f->kernel_space) {
            return SWITCH_STALL_RECV_KERNEL_SPACE;
        }
        if (f->reply_space) {
            return SWITCH_STALL_RECV_REPLY_SPACE;
        }
        return f->has_task ? SWITCH_STALL_RECV_TASK : SWITCH_STALL_RECV_NO_TASK;
    }
    if (f->in_transit) {
        return SWITCH_STALL_RECV_TRANSIT;
    }
    return f->in_limbo ? SWITCH_STALL_RECV_LIMBO : SWITCH_STALL_RECV_UNKNOWN;
}

static inline const char *switch_stall_receiver_name(enum switch_stall_receiver kind)
{
    switch (kind) {
    case SWITCH_STALL_RECV_TASK:
        return "its receive right is held by a task";
    case SWITCH_STALL_RECV_DEAD:
        return "the port is dead";
    case SWITCH_STALL_RECV_TRANSIT:
        return "its receive right is in transit (in a message queued at another port)";
    case SWITCH_STALL_RECV_LIMBO:
        return "its receive right is in limbo (held by no space and no message)";
    case SWITCH_STALL_RECV_KERNEL_SPACE:
        return "its receive right is in the kernel's space";
    case SWITCH_STALL_RECV_REPLY_SPACE:
        return "its receive right is in the reply space";
    case SWITCH_STALL_RECV_NO_TASK:
        return "its receive right is in a space with no task";
    case SWITCH_STALL_RECV_UNKNOWN:
        break;
    }
    return "its receive right is in no state the port names";
}

#endif /* SWITCH_DIAG_STALL_H */
