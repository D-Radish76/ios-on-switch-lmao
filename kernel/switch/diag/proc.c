// SPDX-License-Identifier: GPL-2.0-only
/*
 * SwitchProc (debug kernels): a bounded look at the processes SpringBoard's start waits on, which SwitchStall (the
 * main threads of SpringBoard and backboardd) does not see: every thread of backboardd, datamigrator,
 * migrationpluginwrapper, lsd and installcoordinationd, and locationd as the watched one. Each round writes, for up to SWITCH_PROC_TASKS of them, the CPU time the process used
 * since its last round and the threads that are blocked, runnable or running, with the same wait, owner chain and user
 * frames (dsc <unslid> or main+<offset>) as a SwitchStall line (stall_snapshot.h). The decisions are in proc.h.
 *
 * When: no timer. A round is asked for from the scheduler's maintenance tick (switch_stall_tick) when a stall of
 * SpringBoard's main thread begins or ends, and as a heartbeat every 30 s of uptime from the first of these
 * processes' exec until System Boot Complete plus a minute, never closer than 10 s and never more than
 * SWITCH_PROC_HEARTBEATS and SWITCH_PROC_EVENT_ROUNDS times.
 *
 * Where: the rounds run on one ONCE thread call, so never two at once and every table below belongs to it; it can
 * sleep and fault (copyinmap of user frames). The tick only decides, under proc_lock, and enters the call.
 *
 * Locks, in the order taken, none held across another: tasks_threads_lock (the task list is walked and a reference
 * taken on each process of interest, nothing else); task_lock (up to SWITCH_PROC_THREADS thread references copied);
 * one thread lock at a time at splsched (the state and the snapshot, as SwitchStall takes them); then no lock for the
 * owner chain (switch_stall_take_owner, try-locks) and the user stack. Every task and thread reference taken is
 * dropped at the end of its process's turn, and every snapshot is released before the next thread.
 *
 * Bounds: SWITCH_PROC_CANDIDATES processes looked at, SWITCH_PROC_TASKS reported, SWITCH_PROC_THREADS threads of one
 * looked at, SWITCH_PROC_THREAD_LINES lines for it, SWITCH_PROC_LINES_ROUND for a round and SWITCH_PROC_LINES_TOTAL for the
 * boot; past the last, one line says so.
 */

#include <switch/diag.h>
#include <switch/sched.h>
#include <switch/xnu.h>

#include "proc.h"
#include "stall.h"
#include "stall_snapshot.h"

#include <kern/clock.h>
#include <kern/locks.h>
#include <kern/recount.h>
#include <kern/sched_prim.h>
#include <kern/simple_lock.h>
#include <kern/task.h>
#include <kern/thread.h>
#include <kern/thread_call.h>
#include <kern/block_hint.h>
#include <os/log.h>
#include <string.h>

#if DEVELOPMENT || DEBUG

void switch_proc_exec(thread_t thread);
void switch_proc_tick(uint64_t now, bool event);
void switch_proc_report(thread_call_param_t p0, thread_call_param_t p1);

_Static_assert(SWITCH_PROC_HINT_PARKED == kThreadWaitParkedWorkQueue, "proc.h's hint is block_hint.h's");

static SIMPLE_LOCK_DECLARE(proc_lock, 0);
static thread_call_t proc_call;
static struct switch_proc_clock proc_clock; /* proc_lock */
static enum switch_proc_why proc_why;       /* proc_lock: what the next round was asked for */

/* The report's own: only the thread call touches these. */
static struct switch_proc_seen proc_seen;
static struct switch_proc_pids proc_pids;
static struct switch_proc_budget proc_budget;
static uint64_t proc_round;
static struct stall_snapshot proc_snap;

struct proc_target {
    task_t task; /* +1 */
    int pid;
    unsigned int name;
};

struct proc_thread {
    thread_t thread; /* +1 */
    struct switch_proc_thread info;
};

static unsigned int proc_name_index(task_t task)
{
    char name[2 * SWITCH_PROC_COMM + 1]; /* p_name when set (32), else p_comm (16) */

    if (get_bsdtask_info(task) == NULL) {
        return SWITCH_PROC_NAMES;
    }
    switch_task_name(task, name, sizeof(name));
    return switch_proc_family(name);
}

static uint64_t proc_uptime_ns(uint64_t abs)
{
    uint64_t ns = 0;

    absolutetime_to_nanoseconds(abs, &ns);
    return ns;
}

/* kern_exec.c (through switch_stall_exec): the first process of interest starts the heartbeat. */
void switch_proc_exec(thread_t thread)
{
    thread_call_t call;

    if (proc_name_index(get_threadtask(thread)) == SWITCH_PROC_NAMES) {
        return;
    }
    if (os_atomic_load(&proc_call, acquire) == NULL) {
        call = thread_call_allocate_with_options(switch_proc_report, NULL, THREAD_CALL_PRIORITY_KERNEL,
                                                 THREAD_CALL_OPTIONS_ONCE);
        if (call != NULL && !os_atomic_cmpxchg(&proc_call, NULL, call, release)) {
            thread_call_free(call);
        }
    }
    simple_lock(&proc_lock, LCK_GRP_NULL);
    switch_proc_first(&proc_clock, proc_uptime_ns(mach_absolute_time()));
    simple_unlock(&proc_lock);
}

/* switch_stall_tick, on the scheduler's maintenance thread; `event` is a stall of SpringBoard's main thread beginning or ending. */
void switch_proc_tick(uint64_t now, bool event)
{
    enum switch_proc_why why;
    thread_call_t call = os_atomic_load(&proc_call, acquire);

    if (call == NULL) {
        return;
    }
    simple_lock(&proc_lock, LCK_GRP_NULL);
    why = switch_proc_due(&proc_clock, proc_uptime_ns(now), event, switch_sched_boot_complete_ns());
    if (why != SWITCH_PROC_NONE) {
        proc_why = why;
    }
    simple_unlock(&proc_lock);
    if (why != SWITCH_PROC_NONE) {
        thread_call_enter(call);
    }
}

/* One line, or none when the budget is spent. The first word of the text is the process's name. */
static void proc_log(const struct stall_line *l, unsigned int *round_left)
{
    if (*round_left == 0 || switch_proc_budget_take(&proc_budget, (unsigned int)proc_round, 1) == 0) {
        return;
    }
    (*round_left)--;
    os_log(OS_LOG_DEFAULT, "SwitchProc: %s", l->text);
}

static unsigned int proc_candidates(struct proc_target *out, struct switch_proc_candidate *cand, uint64_t now_ns)
{
    unsigned int n = 0;
    task_t task;

    lck_mtx_lock(&tasks_threads_lock);
    queue_iterate(&tasks, task, task_t, tasks)
    {
        const unsigned int name = proc_name_index(task);

        if (name == SWITCH_PROC_NAMES) {
            continue;
        }
        const int pid = task_pid(task);
        const uint64_t last_round = switch_proc_last_round(&proc_pids, pid);

        if (!switch_proc_eligible(name, last_round, now_ns)) {
            continue;
        }
        if (n == SWITCH_PROC_CANDIDATES) {
            break;
        }
        task_reference(task);
        out[n] = (struct proc_target){.task = task, .pid = pid, .name = name};
        cand[n] = (struct switch_proc_candidate){.pid = pid, .name = name, .last_round = last_round};
        n++;
    }
    lck_mtx_unlock(&tasks_threads_lock);
    return n;
}

/* The threads of `task` with a reference each, at most SWITCH_PROC_THREADS; `*total` counts all of them. */
static unsigned int proc_threads(task_t task, struct proc_thread *out, unsigned int *total)
{
    unsigned int n = 0;
    thread_t t;

    *total = 0;
    task_lock(task);
    if (task->active) {
        queue_iterate(&task->threads, t, thread_t, task_threads)
        {
            (*total)++;
            if (n < SWITCH_PROC_THREADS) {
                thread_reference(t);
                out[n++].thread = t;
            }
        }
    }
    task_unlock(task);
    return n;
}

/* The scheduler's view of the thread under its lock; false when it is going away. */
static bool proc_sample(struct proc_thread *pt, uint64_t now, uint64_t *wait_event)
{
    thread_t t = pt->thread;
    struct switch_stall_sample s;
    unsigned int hint;
    spl_t spl = splsched();

    thread_lock(t);
    if (t->state & TH_TERMINATE) {
        thread_unlock(t);
        splx(spl);
        return false;
    }
    switch_stall_sample_thread(t, now, 0, &s);
    hint = t->block_hint;
    *wait_event = (uint64_t)t->wait_event;
    thread_unlock(t);
    splx(spl);
    pt->info.tid = thread_tid(t);
    pt->info.state = switch_proc_classify(s.waiting, s.runnable, s.run_loop_idle, hint);
    pt->info.blocked_ns = 0;
    if (s.waiting && now > s.last_run) {
        pt->info.blocked_ns = proc_uptime_ns(now - s.last_run);
    } else if (s.runnable && s.made_runnable != SWITCH_STALL_NOT_RUNNABLE && now > s.made_runnable) {
        pt->info.blocked_ns = proc_uptime_ns(now - s.made_runnable);
    }
    pt->info.cpu_ns = proc_uptime_ns(recount_thread_time_mach(t));
    pt->info.fingerprint = switch_proc_fingerprint(pt->info.state, hint, *wait_event, s.last_run);
    return true;
}

static const char *proc_state_name(enum switch_proc_state state)
{
    switch (state) {
    case SWITCH_PROC_RUNNING:
        return "running";
    case SWITCH_PROC_RUNNABLE:
        return "runnable, not run, for";
    case SWITCH_PROC_BLOCKED:
        return "blocked";
    case SWITCH_PROC_IDLE:
        return "idle in its run loop";
    case SWITCH_PROC_PARKED:
        return "parked";
    }
    return "?";
}

/* Lines that wait until every thread line of the process is written; they are written while its share lasts. */
struct proc_extras {
    unsigned int n;
    struct stall_line line[2 * SWITCH_PROC_THREAD_LINES];
};

static struct proc_extras proc_extras;

static struct stall_line *proc_extra_line(const char *process, int pid, uint64_t tid)
{
    struct stall_line *l = &proc_extras.line[proc_extras.n++];

    *l = (struct stall_line){.at = 0};
    switch_stall_put(l, "%s[%d] thread 0x%llx", process, pid, tid);
    return l;
}

/*
 * One thread's line, the snapshot released before returning. Its user frames follow on the line when the whole text
 * fits, else they are an extra line (a long chain leaves no room); so is the second line of frames of the longest waits.
 */
static void proc_report_thread(const struct proc_target *tg, struct proc_thread *pt, bool more_frames,
                               unsigned int *round_left)
{
    thread_t t = pt->thread;
    struct stall_line l = {.at = 0}, frames = {.at = 0}, rest = {.at = 0};
    char thread_name[64]; /* thread_get_thread_name copies MAXTHREADNAMESIZE bytes */
    char process[STALL_NAME];
    uint64_t ms = pt->info.blocked_ns / 1000000ull;
    spl_t spl;
    bool more = false;

    proc_snap = (struct stall_snapshot){0};
    spl = splsched();
    thread_lock(t);
    switch_stall_take(t, &proc_snap);
    thread_unlock(t);
    splx(spl);
    if (pt->info.state == SWITCH_PROC_BLOCKED) {
        switch_stall_take_owner(&proc_snap);
    }
    switch_task_name(tg->task, process, sizeof(process));
    thread_get_thread_name(t, thread_name);
    switch_stall_put(&l, "%s[%d] thread 0x%llx %s %s", process, tg->pid, pt->info.tid, thread_name[0] ? thread_name : "-",
                     proc_state_name(pt->info.state));
    if (pt->info.state == SWITCH_PROC_BLOCKED || pt->info.state == SWITCH_PROC_RUNNABLE) {
        switch_stall_put(&l, " %llu.%llu s,", ms / 1000, ms / 100 % 10);
    }
    switch_stall_put(&l, " cpu %llu ms, pri %d:", pt->info.cpu_ns / 1000000ull, proc_snap.wait.sched_pri);
    if (pt->info.state == SWITCH_PROC_BLOCKED) {
        switch_stall_put_wait(&l, &proc_snap);
        switch_stall_put_kernel(&l, "kernel", &proc_snap.wait);
    }
    switch_stall_put_user(&frames, &proc_snap);
    if (more_frames) {
        more = switch_stall_put_user_more(&rest, &proc_snap);
    }
    switch_stall_release(&proc_snap);
    switch (switch_proc_place_frames(l.at, frames.at, sizeof(l.text))) {
    case SWITCH_PROC_PLACE_INLINE:
        switch_stall_put(&l, "%s", frames.text);
        break;
    case SWITCH_PROC_PLACE_SEPARATE:
        switch_stall_put(proc_extra_line(process, tg->pid, pt->info.tid), "%s", frames.text);
        break;
    case SWITCH_PROC_PLACE_NONE:
        break;
    }
    proc_log(&l, round_left);
    if (more) {
        switch_stall_put(proc_extra_line(process, tg->pid, pt->info.tid), " more user frames:%s", rest.text);
    }
}

/* The extra lines that fit the process's share, then one line that counts the ones left out. */
static void proc_flush_extras(const struct proc_target *tg, unsigned int cap, unsigned int *round_left)
{
    const unsigned int wanted = proc_extras.n;
    const unsigned int written = switch_proc_extras_written(wanted, cap);
    char process[STALL_NAME];

    for (unsigned int i = 0; i < written; i++) {
        proc_log(&proc_extras.line[i], round_left);
    }
    if (written < wanted && cap > 0) {
        struct stall_line l = {.at = 0};

        switch_task_name(tg->task, process, sizeof(process));
        switch_stall_put(&l, "%s[%d] %u frame lines not written (the process's share of the round is spent)", process,
                         tg->pid, wanted - written);
        proc_log(&l, round_left);
    }
    proc_extras.n = 0;
}

static void proc_report_task(const struct proc_target *tg, unsigned int quota, unsigned int extra_cap, uint64_t now_ns,
                             unsigned int *round_left)
{
    static struct proc_thread threads[SWITCH_PROC_THREADS];
    struct switch_proc_thread infos[SWITCH_PROC_THREADS];
    struct switch_proc_picks picks;
    struct switch_proc_delta d;
    struct recount_times_mach times = recount_task_times(tg->task);
    const uint64_t cpu_ns = proc_uptime_ns(times.rtm_user + times.rtm_system);
    struct stall_line h = {.at = 0};
    char process[STALL_NAME];
    unsigned int total, n, used = 0;
    const uint64_t now = mach_absolute_time();

    n = proc_threads(tg->task, threads, &total);
    for (unsigned int i = 0; i < n; i++) {
        uint64_t event;

        if (proc_sample(&threads[i], now, &event)) {
            threads[used++] = threads[i];
        } else {
            thread_deallocate(threads[i].thread);
        }
    }
    for (unsigned int i = 0; i < used; i++) {
        infos[i] = threads[i].info;
    }
    switch_proc_pick_threads(infos, used, &proc_seen, now_ns, quota, &picks);
    d = switch_proc_note(&proc_pids, tg->pid, proc_round, cpu_ns, now_ns);
    switch_task_name(tg->task, process, sizeof(process));
    switch_save_proc_note(process, tg->pid, cpu_ns / 1000000ull, d.known, d.cpu_ns / 1000000ull, d.span_ns / 1000000ull);
    switch_stall_put(&h, "%s[%d] cpu %llu ms", process, tg->pid, cpu_ns / 1000000ull);
    if (d.known) {
        switch_stall_put(&h, " (+%llu ms in %llu.%llu s)", d.cpu_ns / 1000000ull, d.span_ns / 1000000000ull,
                         d.span_ns / 100000000ull % 10);
    } else {
        switch_stall_put(&h, " (first look)");
    }
    switch_stall_put(&h, ", %u threads%s: %u idle in a run loop, %u parked, %u unchanged, %u not shown%s", total,
                     total > n ? " (the first 64 looked at)" : "", picks.idle, picks.parked, picks.unchanged, picks.over,
                     picks.n ? ";" : "");
    proc_log(&h, round_left);
    for (unsigned int i = 0; i < picks.n; i++) {
        const unsigned int k = picks.idx[i];

        proc_report_thread(tg, &threads[k], i < SWITCH_PROC_MORE_FRAMES, round_left);
        switch_proc_mark(&proc_seen, infos[k].tid, infos[k].fingerprint, infos[k].cpu_ns, now_ns);
    }
    proc_flush_extras(tg, extra_cap, round_left);
    for (unsigned int i = 0; i < used; i++) {
        thread_deallocate(threads[i].thread);
    }
}

void switch_proc_report(__unused thread_call_param_t p0, __unused thread_call_param_t p1)
{
    static struct proc_target targets[SWITCH_PROC_CANDIDATES];
    struct switch_proc_candidate cand[SWITCH_PROC_CANDIDATES];
    unsigned int picks[SWITCH_PROC_TASKS], found, npicks, chain = 0, round_left, quota;
    bool watched = false;
    bool picked[SWITCH_PROC_CANDIDATES] = {false};
    struct stall_line l = {.at = 0};
    enum switch_proc_why why;
    uint64_t now_ns = proc_uptime_ns(mach_absolute_time());

    simple_lock(&proc_lock, LCK_GRP_NULL);
    why = proc_why;
    simple_unlock(&proc_lock);
    proc_round++;
    found = proc_candidates(targets, cand, now_ns);
    npicks = switch_proc_select(cand, found, picks, SWITCH_PROC_TASKS);
    for (unsigned int i = 0; i < npicks; i++) {
        picked[picks[i]] = true;
        if (cand[picks[i]].name == SWITCH_PROC_WATCH_FAMILY) {
            watched = true;
        } else {
            chain++;
        }
    }
    round_left = switch_proc_round_lines(watched);
    for (unsigned int i = 0; i < found; i++) {
        if (!picked[i]) {
            task_deallocate(targets[i].task);
        }
    }
    switch_stall_put(&l, "round %llu at %llu.%llu s (%s): %u of %u processes", proc_round, now_ns / 1000000000ull,
                     now_ns / 100000000ull % 10, why == SWITCH_PROC_EVENT ? "a SpringBoard stall began or ended" : "heartbeat",
                     npicks, found);
    proc_log(&l, &round_left);
    quota = switch_proc_thread_quota(chain);
    for (unsigned int i = 0; i < npicks; i++) {
        const struct proc_target *tg = &targets[picks[i]];

        if (tg->name == SWITCH_PROC_WATCH_FAMILY) {
            const unsigned int own = switch_proc_quota_in(SWITCH_PROC_WATCH_LINES);

            proc_report_task(tg, own, switch_proc_extras_in(SWITCH_PROC_WATCH_LINES, own), now_ns, &round_left);
        } else {
            proc_report_task(tg, quota, switch_proc_extra_cap(chain, quota), now_ns, &round_left);
        }
        task_deallocate(tg->task);
    }
    if (switch_proc_budget_notice(&proc_budget)) {
        os_log(OS_LOG_DEFAULT, "SwitchProc: output limit of %u lines reached, no more rounds are written",
               SWITCH_PROC_LINES_TOTAL);
    }
}

#endif /* DEVELOPMENT || DEBUG */
