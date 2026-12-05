// SPDX-License-Identifier: GPL-2.0-only
/*
 * SwitchStatus (debug kernels): what a real device can show of the userspace boot when nothing reads the unified log.
 * Every SWITCH_STATUS_PERIOD_NS of uptime, from launchd's exec on, one thread call looks at launchd, backboardd,
 * SpringBoard, datamigrator, migrationpluginwrapper, locationd and lsd (status.h's table) and composes five lines:
 * uptime, the scheduler's tick counter, the SoC temperature and its maximum, the fan duty and the age of the last
 * TMP451 reading; each process's pid, threads, running, blocked and the CPU it used since the look before; the crash
 * count, who owns the scanout and the last step the kernel named. SwitchBootTrace.c draws them (diagnostics/switch).
 *
 * Nothing here changes what runs: the walk takes the locks SwitchProc takes, in the order it takes them (tasks list,
 * then task lock for thread references, then one thread lock at a time at splsched), and releases every reference it
 * takes before the next process.
 */

#include <switch/diag.h>
#include <switch/sched.h>
#include <switch/xnu.h>

#include "SwitchBootMark.h"
#include "proc.h"
#include "stall.h"
#include "stall_snapshot.h"
#include "status.h"

#include <kern/clock.h>
#include <kern/locks.h>
#include <kern/recount.h>
#include <kern/sched_prim.h>
#include <kern/simple_lock.h>
#include <kern/task.h>
#include <kern/thread.h>
#include <kern/thread_call.h>
#include <os/log.h>
#include <pexpert/pexpert.h>
#include <string.h>

#if DEVELOPMENT || DEBUG

void switch_status_look(thread_call_param_t p0, thread_call_param_t p1);

#define STATUS_LOG_EVERY 15u /* looks: one set of lines to the unified log about every 30 s */

static SIMPLE_LOCK_DECLARE(status_lock, 0);
static thread_call_t status_call;
static uint64_t status_last_ns;        /* status_lock */
static uint32_t status_ticks;          /* maintenance ticks seen */
static uint32_t status_crashes;
static char status_crashed[SWITCH_STATUS_COMM + 1];
static bool status_overlay_off;

static uint64_t status_ns(uint64_t abs)
{
    uint64_t ns = 0;

    absolutetime_to_nanoseconds(abs, &ns);
    return ns;
}

/* stall.c's switch_stall_exec, on the exec'ing thread: the first exec (launchd's) allocates the call. */
void switch_status_exec(void)
{
    thread_call_t call;
    int off = 0;

    if (os_atomic_load(&status_call, acquire) != NULL) {
        return;
    }
    call = thread_call_allocate_with_options(switch_status_look, NULL, THREAD_CALL_PRIORITY_KERNEL,
                                             THREAD_CALL_OPTIONS_ONCE);
    if (call != NULL && !os_atomic_cmpxchg(&status_call, NULL, call, release)) {
        thread_call_free(call);
    }
    if (PE_parse_boot_argn("switch-no-diag-overlay", &off, sizeof(off)) && off != 0) {
        status_overlay_off = true;
        switch_boot_panel_enable(0);
    }
}

/* switch_stall_tick, on the scheduler's maintenance thread. */
void switch_status_tick(uint64_t now)
{
    thread_call_t call = os_atomic_load(&status_call, acquire);
    uint64_t now_ns;
    bool due;

    os_atomic_inc(&status_ticks, relaxed);
    if (call == NULL) {
        return;
    }
    now_ns = status_ns(now);
    simple_lock(&status_lock, LCK_GRP_NULL);
    due = switch_status_due(now_ns, status_last_ns);
    if (due) {
        status_last_ns = now_ns != 0 ? now_ns : 1;
    }
    simple_unlock(&status_lock);
    if (due) {
        thread_call_enter(call);
    }
}

void switch_status_crash(const char *name)
{
    os_atomic_inc(&status_crashes, relaxed);
    strlcpy(status_crashed, name, sizeof(status_crashed));
}

static void status_find(task_t out[SWITCH_STATUS_PROCS])
{
    task_t task;
    char name[2 * SWITCH_STATUS_COMM + 1];

    for (unsigned int i = 0; i < SWITCH_STATUS_PROCS; i++) {
        out[i] = TASK_NULL;
    }
    lck_mtx_lock(&tasks_threads_lock);
    queue_iterate(&tasks, task, task_t, tasks)
    {
        unsigned int slot;

        if (get_bsdtask_info(task) == NULL) {
            continue;
        }
        switch_task_name(task, name, sizeof(name));
        slot = switch_status_slot(name);
        if (slot < SWITCH_STATUS_PROCS && out[slot] == TASK_NULL) {
            task_reference(task);
            out[slot] = task;
        }
    }
    lck_mtx_unlock(&tasks_threads_lock);
}

static void status_threads(task_t task, uint64_t now, uint32_t *total, uint32_t *running, uint32_t *blocked)
{
    static thread_t threads[SWITCH_STATUS_THREADS];
    unsigned int n = 0;
    thread_t t;

    *total = *running = *blocked = 0;
    task_lock(task);
    if (task->active) {
        queue_iterate(&task->threads, t, thread_t, task_threads)
        {
            (*total)++;
            if (n < SWITCH_STATUS_THREADS) {
                thread_reference(t);
                threads[n++] = t;
            }
        }
    }
    task_unlock(task);
    for (unsigned int i = 0; i < n; i++) {
        struct switch_stall_sample s;
        unsigned int hint = 0;
        bool gone;
        spl_t spl = splsched();

        thread_lock(threads[i]);
        gone = (threads[i]->state & TH_TERMINATE) != 0;
        if (!gone) {
            switch_stall_sample_thread(threads[i], now, 0, &s);
            hint = threads[i]->block_hint;
        }
        thread_unlock(threads[i]);
        splx(spl);
        if (!gone) {
            switch (switch_proc_classify(s.waiting, s.runnable, s.run_loop_idle, hint)) {
            case SWITCH_PROC_RUNNING:
            case SWITCH_PROC_RUNNABLE:
                (*running)++;
                break;
            case SWITCH_PROC_BLOCKED:
            case SWITCH_PROC_PARKED:
                (*blocked)++;
                break;
            default:
                break;
            }
        }
        thread_deallocate(threads[i]);
    }
}

void switch_status_look(__unused thread_call_param_t p0, __unused thread_call_param_t p1)
{
    static struct switch_status_proc procs[SWITCH_STATUS_PROCS];
    static struct switch_status_text lines[SWITCH_STATUS_LINES];
    static unsigned int looks;
    task_t targets[SWITCH_STATUS_PROCS];
    const char *text[SWITCH_STATUS_LINES];
    struct switch_boot_fan fan;
    struct switch_boot_panel_state panel;
    struct switch_status_view view = {0};
    char event[SWITCH_STATUS_COLUMNS + 1];
    const uint64_t now = mach_absolute_time();
    const uint64_t now_ns = status_ns(now);
    const uint64_t boot_ns = switch_sched_boot_complete_ns();

    status_find(targets);
    for (unsigned int slot = 0; slot < SWITCH_STATUS_PROCS; slot++) {
        uint32_t total, running, blocked;

        if (targets[slot] == TASK_NULL) {
            switch_status_note(&procs[slot], 0, 0, 0, 0, 0);
            continue;
        }
        struct recount_times_mach times = recount_task_times(targets[slot]);

        status_threads(targets[slot], now, &total, &running, &blocked);
        switch_status_note(&procs[slot], task_pid(targets[slot]), total, running, blocked,
                           status_ns(times.rtm_user + times.rtm_system));
        task_deallocate(targets[slot]);
    }
    switch_boot_fan_get(&fan);
    switch_boot_panel_state(&panel);
    switch_boot_last_event(event, sizeof(event));
    view.uptime_ns = now_ns;
    view.ticks = os_atomic_load(&status_ticks, relaxed);
    view.fan = fan.started != 0;
    view.read_ever = fan.reads != 0;
    view.soc_mc = fan.soc_mc;
    view.max_mc = fan.max_mc;
    view.pwm = fan.duty;
    view.read_age_ms = fan.read_ms != 0 && now_ns / 1000000ull > fan.read_ms ? now_ns / 1000000ull - fan.read_ms : 0;
    view.boot_complete = boot_ns != 0;
    view.crashes = os_atomic_load(&status_crashes, relaxed);
    view.crashed = status_crashed;
    view.display_owned = panel.display_owned != 0;
    view.frames = panel.frames;
    view.event = event;
    switch_status_lines(lines, &view, procs);
    for (unsigned int i = 0; i < SWITCH_STATUS_LINES; i++) {
        text[i] = lines[i].text;
    }
    if (!status_overlay_off) {
        switch_boot_panel_enable(switch_status_strip_on(now_ns, boot_ns));
    }
    switch_boot_panel_set(text, SWITCH_STATUS_LINES);
    if (looks++ % STATUS_LOG_EVERY == 0) {
        for (unsigned int i = 0; i < SWITCH_STATUS_LINES; i++) {
            os_log(OS_LOG_DEFAULT, "SwitchStatus: %s", text[i]);
        }
    }
}

#endif /* DEVELOPMENT || DEBUG */
