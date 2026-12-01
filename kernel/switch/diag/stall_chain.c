// SPDX-License-Identifier: GPL-2.0-only
/*
 * What a stalled thread's owner waits for in turn (stall_snapshot.h). Debug kernels only.
 *
 * Each hop is read under that thread's own lock and nothing else: the next hop's thread is referenced while the
 * current one is locked, and the lock is dropped before the next is taken, so two thread locks never nest. The wait
 * queue, port and turnstile locks inside a hop are try-locked by switch_stall_owner_of; a held one ends the chain and
 * says so. Every hop carries a reference until switch_stall_release, so a thread that exits cannot be freed under
 * the report. The depth is bounded (SWITCH_STALL_CHAIN_HOPS) and a thread already on the chain ends it.
 */

#include <switch/xnu.h>

#include "stall_snapshot.h"

#include <kern/sched_prim.h>
#include <kern/thread.h>

#if DEVELOPMENT || DEBUG

extern void proc_name(int pid, char *buf, int size);

static const char *const END_CYCLE = "the owner is a thread already on the chain (a cycle)";
static const char *const END_DEEP = "the depth limit";
static const char *const END_LOCKED = "a lock on the way was held, the next owner was not read";
static const char *const END_NO_OWNER = "the wait names no owner thread";
static const char *const END_PROCESS = "the owner is a process or a workqueue, not a thread";
static const char *const END_GONE = "the thread was terminating";
static const char *const END_RUNS = "that thread is on core or on a run queue";

/* The current thread's owner under its lock: ss->owner_thread is +1 when one was found. */
static const char *owner_under_lock(thread_t current, struct stall_snapshot *next)
{
    spl_t s = splsched();

    thread_lock(current);
    if (current->state & TH_TERMINATE) {
        thread_unlock(current);
        splx(s);
        return END_GONE;
    }
    if (!switch_stall_off_core_waiting(current->state)) {
        thread_unlock(current);
        splx(s);
        return END_RUNS;
    }
    switch_stall_owner_of(current, next);
    thread_unlock(current);
    splx(s);
    if (next->owner_thread != THREAD_NULL) {
        return NULL;
    }
    return next->locked ? END_LOCKED : next->owner.pid != 0 ? END_PROCESS : END_NO_OWNER;
}

static void take_hop(thread_t thread, struct stall_hop *hop)
{
    spl_t s = splsched();

    thread_lock(thread);
    hop->on_core = switch_stall_on_core(thread);
    switch_stall_take_wait(thread, &hop->wait);
    thread_unlock(thread);
    splx(s);
}

void switch_stall_follow(struct stall_snapshot *ss)
{
    uint64_t visited[SWITCH_STALL_CHAIN_HOPS + 2];
    unsigned int count = 0;
    thread_t current = ss->owner_thread;

    if (current == THREAD_NULL || !ss->owner_taken || ss->owner_on_core ||
        !switch_stall_off_core_waiting(ss->owner_wait.state)) {
        return;
    }
    visited[count++] = ss->tid;
    visited[count++] = ss->owner.tid;
    for (;;) {
        struct stall_snapshot next = {0};
        const char *stop = owner_under_lock(current, &next);
        struct stall_hop *hop;

        if (stop == NULL) {
            switch (switch_stall_chain_check(visited, count, next.owner.tid)) {
            case SWITCH_STALL_CHAIN_CYCLE:
                stop = END_CYCLE;
                break;
            case SWITCH_STALL_CHAIN_DEEP:
                stop = END_DEEP;
                break;
            case SWITCH_STALL_CHAIN_MORE:
            default:
                break;
            }
            if (stop != NULL) {
                thread_deallocate(next.owner_thread);
            }
        }
        if (stop != NULL) {
            ss->chain_end = stop;
            return;
        }
        hop = &ss->chain[ss->nchain++];
        hop->who = next.owner;
        hop->thread = next.owner_thread;
        take_hop(hop->thread, hop);
        visited[count++] = hop->who.tid;
        current = hop->thread;
    }
}

void switch_stall_put_chain(struct stall_line *l, const struct stall_snapshot *ss)
{
    for (unsigned int i = 0; i < ss->nchain; i++) {
        const struct stall_hop *hop = &ss->chain[i];
        char name[32] = "";

        proc_name(hop->who.pid, name, sizeof(name));
        switch_stall_put(l, " then waits for %s[%d] thread 0x%llx (%s);", name, hop->who.pid, hop->who.tid,
                         hop->who.via);
        if (hop->on_core) {
            switch_stall_put(l, " it is on core (pri %d);", hop->wait.sched_pri);
        } else if (switch_stall_off_core_waiting(hop->wait.state)) {
            switch_stall_put(l, " it is blocked (pri %d):", hop->wait.sched_pri);
            switch_stall_put_blocked(l, &hop->wait, false);
            switch_stall_put_kernel(l, "its kernel", &hop->wait);
        } else {
            switch_stall_put(l, " it is on a run queue (pri %d);", hop->wait.sched_pri);
        }
    }
    if (ss->chain_end != NULL) {
        switch_stall_put(l, " chain ends: %s;", ss->chain_end);
    }
}

#endif /* DEVELOPMENT || DEBUG */
