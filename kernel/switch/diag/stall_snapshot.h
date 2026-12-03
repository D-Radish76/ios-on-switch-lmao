// SPDX-License-Identifier: GPL-2.0-only
/*
 * One thread's scheduling state at a stall, for the UI main-thread reports (stall.c) and the display's frame stalls
 * (stall_frame.c), and its text (stall_snapshot.c). Debug kernels only.
 *
 * Taken in two steps: switch_stall_take under the thread's own lock (its wait, the kernel half of its stack, its user
 * registers and who it waits for), then switch_stall_take_owner with no thread lock held, under the owner's: whether
 * that thread is on a core and, off one, its own wait and kernel frames. The text is written later on a thread call
 * (switch_stall_put), since reading a user stack can fault.
 */
#ifndef SWITCH_DIAG_STALL_SNAPSHOT_H
#define SWITCH_DIAG_STALL_SNAPSHOT_H

#include <kern/kern_types.h>
#include <kern/task.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/cdefs.h>

#include "stall.h"

#define STALL_KFRAMES 6
#define STALL_UFRAMES      8  /* in the first line, which older tools read */
#define STALL_UFRAMES_MORE 16 /* then in a second line */
#define STALL_LINE    900 /* under the 1 KiB os_log record */
#define STALL_CPUS    4
#define STALL_NAME    17

struct stall_owner {
    int pid;
    uint64_t tid; /* 0: a process, not a thread */
    const char *via;
};

/* A thread's wait as the scheduler holds it. */
struct stall_wait {
    int state;
    int sched_pri;
    unsigned int hint;
    int wq_type;
    uintptr_t wq_object;
    uint64_t event;
    uintptr_t continuation;
    uintptr_t kframes[STALL_KFRAMES];
    unsigned int nkframes;
};

/* A thread further along a wait chain than the first owner. */
struct stall_hop {
    struct stall_owner who;
    thread_t thread; /* +1 */
    bool on_core;
    struct stall_wait wait;
};

struct stall_snapshot {
    uint64_t taken;
    uint64_t tid;
    struct stall_wait wait;
    uint64_t pc, lr, fp;
    bool user_regs; /* pc, lr and fp are a thread's registers even when pc is 0 (a crash); else pc 0 means none */
    bool special_reply;
    unsigned int sync_link; /* ip_sync_link_state of that port, read with it */
    bool receiver_seen;     /* receiver says where the receive right of the port the request is queued at is */
    enum switch_stall_receiver receiver;
    int transit_pid;        /* receiver == in transit: who receives the port the message carrying it is queued at, 0 unknown */
    bool transit_seen, transit_locked;
    enum switch_stall_receiver transit; /* ... and where that port's receive right is when no task holds it */
    bool srp_seen;                      /* DEVELOPMENT or DEBUG: the special reply port's own bits */
    bool srp_msg_sent, srp_lost_link;
    bool locked; /* a lock on the way was held: the owner may be missing */
    struct stall_owner owner;
    thread_t owner_thread; /* +1 between the two steps: the turnstile chain's end, when a thread */
    bool owner_taken;      /* owner_wait holds that thread's state */
    bool owner_on_core;
    struct stall_wait owner_wait;
    struct stall_hop chain[SWITCH_STALL_CHAIN_HOPS]; /* what the first owner waits for, and so on */
    unsigned int nchain;
    const char *chain_end; /* why the chain stops where it does; NULL when the first owner was not waiting */
    task_t task;           /* +1 */
};

/* What each other core was running when a report found a thread runnable and not run. */
struct stall_cpu {
    bool seen;
    bool idle;
    int pid;
    uint64_t tid;
    int sched_pri;
    int mode;
    char process[STALL_NAME];
    char thread[STALL_NAME];
};

struct stall_line {
    char text[STALL_LINE];
    size_t at;
};

/* Under t's thread lock, at splsched. Takes ss->task +1 and, when the wait ends at a thread, ss->owner_thread +1. */
void switch_stall_take(thread_t t, struct stall_snapshot *ss);
/* The thread's owner under its lock (the caller holds it, at splsched) and its wait. */
void switch_stall_owner_of(thread_t t, struct stall_snapshot *ss);
void switch_stall_take_wait(thread_t t, struct stall_wait *w);
/* No thread lock held: follows the first owner's own wait up to SWITCH_STALL_CHAIN_HOPS further. */
void switch_stall_follow(struct stall_snapshot *ss);
void switch_stall_put_blocked(struct stall_line *l, const struct stall_wait *w, bool special);
/* " then waits for ..." per hop and why the chain ends. */
void switch_stall_put_chain(struct stall_line *l, const struct stall_snapshot *ss);
/* No thread lock held: the owner's state under its own lock. Keeps the reference for switch_stall_release. */
void switch_stall_take_owner(struct stall_snapshot *ss);
/* On a thread call: the references the snapshot holds. */
void switch_stall_release(struct stall_snapshot *ss);
/* On a thread call (blocks while the other cores answer): each other core's thread now. */
void switch_stall_census(struct stall_cpu cpus[STALL_CPUS]);

bool switch_stall_on_core(thread_t t);
struct switch_stall_sample;
void switch_stall_sample_thread(thread_t t, uint64_t now, uint64_t threshold, struct switch_stall_sample *s);
bool switch_stall_off_core_waiting(int state);

void switch_stall_put(struct stall_line *l, const char *fmt, ...) __printflike(2, 3);
/* "<wait> on <queue> 0x..., event 0x...; waits for <process>[pid] thread 0x... (<via>); it is on core | blocked: ..." */
void switch_stall_put_wait(struct stall_line *l, const struct stall_snapshot *ss);
/* "<label> continuation 0x...;" or "<label> 0x... 0x...;" (unslid) */
void switch_stall_put_kernel(struct stall_line *l, const char *label, const struct stall_wait *w);
/* " user pc ... lr ..., frames ..." (copyin: thread context) */
void switch_stall_put_address(struct stall_line *l, task_t task, const char *label, uint64_t pc);
void switch_stall_put_user(struct stall_line *l, const struct stall_snapshot *ss);
/* The frames after those, up to STALL_UFRAMES_MORE, into an empty line; false (the line is not worth writing) when the chain ended within the first STALL_UFRAMES in the ordinary way. */
bool switch_stall_put_user_more(struct stall_line *l, const struct stall_snapshot *ss);
void switch_stall_put_census(struct stall_line *l, const struct stall_cpu cpus[STALL_CPUS]);
/* "RT", "FX", "TS" or "-" for a thread's sched_mode */
const char *switch_stall_mode_name(int mode);

#endif /* SWITCH_DIAG_STALL_SNAPSHOT_H */
