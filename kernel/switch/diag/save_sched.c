// SPDX-License-Identifier: GPL-2.0-only
/*
 * SwitchSave's one look at scheduler internals (debug kernels): the calling thread's own run time and the time it was
 * runnable, which only the osfmk side can read. Both clocks advance when the thread is dispatched, so their difference
 * (time on a run queue) is good to about one quantum.
 */

#include <switch/diag.h>

#include <kern/clock.h>
#include <kern/recount.h>
#include <kern/thread.h>
#include <kern/timer.h>

#if DEVELOPMENT || DEBUG

void switch_save_thread_times(uint64_t *cpu_ns, uint64_t *runnable_ns)
{
    thread_t self = current_thread();

    absolutetime_to_nanoseconds(recount_thread_time_mach(self), cpu_ns);
    absolutetime_to_nanoseconds(timer_grab(&self->runnable_timer), runnable_ns);
}

#endif /* DEVELOPMENT || DEBUG */
