// SPDX-License-Identifier: GPL-2.0-only
/*
 * SwitchSave (debug kernels, Erista, boot-arg switch-status-file=1): the strip's pages, the crash ledger and the last
 * stall reports, kept in /private/var/Switch/status-0.bin and status-1.bin for a Mac to read after a run (save.h has the
 * layout, tools/package/read_status_file.py the reader).
 *
 * It never decides anything about the boot. The hooks only set a bit; the look (status.c) copies its pages under a lock that
 * nothing nests in; one thread call does every file operation with no lock held. Nothing here panics: a
 * failed open, write or fsync is counted and tried again later, and five in a row end the writes for the boot. The one
 * panic on the way to this point is kern_exec.c's, when the Data volume itself will not mount, and it is older than this file.
 */

#include <switch/board.h>
#include <switch/diag.h>

#include "save.h"

#include <kern/clock.h>
#include <kern/debug.h>
#include <kern/locks.h>
#include <kern/thread_call.h>
#include <mach/thread_policy.h>
#include <os/log.h>
#include <pexpert/device_tree.h>
#include <pexpert/pexpert.h>
#include <string.h>
#include <sys/errno.h>
#include <sys/fcntl.h>
#include <sys/kauth.h>
#include <sys/proc_internal.h>
#include <sys/uio.h>
#include <sys/vnode_internal.h>
#include <uuid/uuid.h>

#if DEVELOPMENT || DEBUG

#define SAVE_DIRECTORY "/private/var/Switch/"
#define SAVE_FILE_0    SAVE_DIRECTORY "status-0.bin"
#define SAVE_FILE_1    SAVE_DIRECTORY "status-1.bin"

extern uuid_string_t bootsessionuuid_string;

/* One published set of what the look saw, and the stall lines the stall code has seen. */
struct save_published {
    bool valid;
    uint64_t publish_ms, boot_complete_ms;
    uint32_t looks;
    struct switch_status_text pages[SWITCH_STATUS_PAGES][SWITCH_STATUS_LINES];
    struct switch_tally tally;
    struct switch_save_machine machine;
    struct switch_save_proc procs[SWITCH_SAVE_PROCS];
    unsigned int nprocs;
    unsigned int stalls;
    char stall[SWITCH_SAVE_STALL_LINES][SWITCH_SAVE_STALL_BYTES];
};

/* What the writer reports back for the log line: copied under the same lock. */
struct save_stats {
    uint32_t requests, ok, failed, shorts, writes, consecutive_fails;
    int32_t last_errno, last_fsync, last_stage;
    uint32_t last_io_ms, max_io_ms;
    bool disabled;
};

static LCK_GRP_DECLARE(save_grp, "SwitchSave");
static LCK_SPIN_DECLARE(save_lock, &save_grp); /* leaf: held only to copy, never across a call or I/O */
static struct save_published save_pub;         /* save_lock */
static struct save_stats save_stats;           /* save_lock */
static uint32_t save_enabled;                  /* set once, at launchd's exec */
static uint32_t save_mounted;                  /* set once, when Data is mounted */
static uint32_t save_asked;                    /* reasons the hooks set, the look takes */
static uint32_t save_hint;                     /* the writer still has reasons pending */
static uint32_t save_crashes, save_watched_exits;
static uint64_t save_io_since_ms;               /* when the request in flight began, 0 when the writer is idle */
static uint64_t save_enter_us;                  /* when the look first asked for the writer while it was idle, 0 once it ran */
static thread_call_t save_call;

/* The writer's own: touched only by the one thread call (THREAD_CALL_OPTIONS_ONCE). */
static struct switch_save_state save_state;
static struct save_published save_work;
static uint8_t save_slot_buffer[SWITCH_SAVE_SLOT_BYTES];
static char save_body_text[SWITCH_SAVE_BODY_BYTES];
static bool save_file_chosen;
static uint32_t save_file_index, save_boot_no;

static uint64_t save_ms(void)
{
    uint64_t ns = 0;

    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns / 1000000ull;
}

static uint64_t save_us(void)
{
    uint64_t ns = 0;

    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns / 1000ull;
}

static uint32_t save_us32(uint64_t from, uint64_t to)
{
    return to > from && to - from < UINT32_MAX ? (uint32_t)(to - from) : (to > from ? UINT32_MAX : 0u);
}

/* The three conditions, once: this is a debug kernel (the file is not built otherwise), the word is 1, and the device tree says Erista. */
static bool save_gate(void)
{
    int word = 0;
    DTEntry entry;
    const void *property = NULL;
    unsigned int size = 0;

    if (!PE_parse_boot_argn("switch-status-file", &word, sizeof(word)) || word != 1) {
        return false;
    }
    if (SecureDTLookupEntry(NULL, "/", &entry) != kSuccess ||
        SecureDTGetProperty(entry, "compatible", &property, &size) != kSuccess || property == NULL || size == 0 ||
        size > 1024) {
        printf("SwitchStatusFile: off, no board in the device tree\n");
        return false;
    }
    if (!switch_save_board_allows(switch_board_by_compatible(property, size)->name)) {
        printf("SwitchStatusFile: off, this is not an Erista\n");
        return false;
    }
    return true;
}

static void save_writer(thread_call_param_t p0, thread_call_param_t p1);

/* status.c's switch_status_exec, on launchd's exec. */
void switch_save_exec(void)
{
    thread_call_t call;

    if (os_atomic_load(&save_enabled, acquire) != 0 || !save_gate()) {
        return;
    }
    /* Not LOW (priority 4, Clutch's BG bucket, which may wait 250 ms to run each time an fsync wakes it): IN waits 37.5 ms and
     * the writer runs a few ms per 30 s. Not KERNEL (81): nothing here needs to preempt a program. */
    call = thread_call_allocate_with_qos(save_writer, NULL, THREAD_QOS_USER_INITIATED, THREAD_CALL_OPTIONS_ONCE);
    if (call == NULL) {
        printf("SwitchStatusFile: off, no thread call\n");
        return;
    }
    switch_save_state_init(&save_state);
    save_call = call;
    os_atomic_store(&save_enabled, 1, release);
    printf("SwitchStatusFile: on\n");
}

/* kern_exec.c, after /private/var/Switch is made: from here the Data volume is there. A flag and nothing else. */
void switch_save_data_mounted(void)
{
    os_atomic_store(&save_mounted, 1, release);
}

/* diag/status.c's crash hook: the first crash of the boot is pinned, the later ones go to the ring. */
void switch_save_note_crash(void)
{
    if (os_atomic_load(&save_enabled, relaxed) != 0) {
        const uint32_t before = os_atomic_inc_orig(&save_crashes, relaxed);

        os_atomic_or(&save_asked, before == 0 ? SWITCH_SAVE_FIRST_CRASH : SWITCH_SAVE_CRASH, relaxed);
    }
}

/* diag/status.c's exit hook: backboardd and SpringBoard are the two the GUI needs. */
void switch_save_note_exit(const char *name)
{
    const unsigned int slot = switch_status_slot(name);

    if (os_atomic_load(&save_enabled, relaxed) != 0 && (slot == SWITCH_STATUS_BACKBOARDD || slot == SWITCH_STATUS_SPRINGBOARD)) {
        const uint32_t before = os_atomic_inc_orig(&save_watched_exits, relaxed);

        os_atomic_or(&save_asked, before == 0 ? SWITCH_SAVE_FIRST_EXIT : SWITCH_SAVE_EXIT, relaxed);
    }
}

/* The stall reports' text, as they log it: a ring of the last few, copied under the leaf lock. */
void switch_save_stall_note(const char *text)
{
    if (os_atomic_load(&save_enabled, relaxed) == 0) {
        return;
    }
    lck_spin_lock(&save_lock);
    switch_save_stall_push(save_pub.stall, &save_pub.stalls, text);
    lck_spin_unlock(&save_lock);
}

/* diag/proc.c, once per process per round: the CPU time it has used and, from the round before, the interval. */
void switch_save_proc_note(const char *name, int pid, uint64_t cpu_ms, bool known, uint64_t delta_ms, uint64_t span_ms)
{
    if (os_atomic_load(&save_enabled, relaxed) == 0) {
        return;
    }
    lck_spin_lock(&save_lock);
    switch_save_proc_put(save_pub.procs, &save_pub.nprocs, name, pid, known, cpu_ms, delta_ms, span_ms);
    lck_spin_unlock(&save_lock);
}

/*
 * status.c's look, after it has composed its pages and released every lock of its own. `periodic` is true on every
 * SWITCH_SAVE_PERIOD_MS look.
 */
void switch_save_look(struct switch_status_text pages[SWITCH_STATUS_PAGES][SWITCH_STATUS_LINES],
                      const struct switch_tally *tally, const struct switch_save_machine *machine, uint64_t now_ms,
                      uint64_t boot_complete_ms, uint32_t looks, bool periodic)
{
    static bool boot_complete_seen;
    struct save_stats stats;
    uint32_t asked;

    if (os_atomic_load(&save_enabled, acquire) == 0) {
        return;
    }
    lck_spin_lock(&save_lock);
    memcpy(save_pub.pages, pages, sizeof(save_pub.pages));
    memcpy(&save_pub.tally, tally, sizeof(save_pub.tally));
    save_pub.machine = *machine;
    save_pub.publish_ms = now_ms;
    save_pub.boot_complete_ms = boot_complete_ms;
    save_pub.looks = looks;
    save_pub.valid = true;
    stats = save_stats;
    lck_spin_unlock(&save_lock);
    if (boot_complete_ms != 0 && !boot_complete_seen) {
        boot_complete_seen = true;
        os_atomic_or(&save_asked, SWITCH_SAVE_BOOT_COMPLETE, relaxed);
    }
    if (periodic) {
        const uint64_t since = os_atomic_load(&save_io_since_ms, relaxed);

        os_atomic_or(&save_asked, SWITCH_SAVE_PERIODIC, relaxed);
        os_log(OS_LOG_DEFAULT,
               "SwitchStatusFile: requests %u ok %u failed %u short %u records %u in a row %u errno %d stage %d fsync %d io %u ms (longest %u)%s writer %s %llu ms",
               stats.requests, stats.ok, stats.failed, stats.shorts, stats.writes, stats.consecutive_fails, stats.last_errno,
               stats.last_stage, stats.last_fsync, stats.last_io_ms, stats.max_io_ms, stats.disabled ? " OFF" : "",
               since != 0 ? "in I/O for" : "idle", since != 0 && now_ms > since ? now_ms - since : 0ull);
    }
    asked = os_atomic_load(&save_asked, relaxed);
    if (asked != 0 || os_atomic_load(&save_hint, relaxed) != 0) {
        if (os_atomic_load(&save_io_since_ms, relaxed) == 0) {
            os_atomic_cmpxchg(&save_enter_us, 0, save_us(), relaxed);
        }
        thread_call_enter(save_call);
    }
}

/* One file's boot number from its first slot's header: 0 for a file that is missing or holds no record. */
static uint32_t save_read_boot_no(const char *path, vfs_context_t ctx)
{
    struct switch_save_header h;
    vnode_t vp = NULLVP;
    int resid = 0;
    uint32_t boot_no = 0;

    if (vnode_open(path, FREAD | O_NOFOLLOW, 0, 0, &vp, ctx) != 0) {
        return 0;
    }
    if (vn_rdwr(UIO_READ, vp, (caddr_t)&h, (int)sizeof(h), 0, UIO_SYSSPACE, IO_NOAUTH, vfs_context_ucred(ctx), &resid,
                vfs_context_proc(ctx)) == 0 && resid == 0 && memcmp(h.magic, SWITCH_SAVE_MAGIC, sizeof(h.magic)) == 0 &&
        h.version >= SWITCH_SAVE_VERSION_MIN && h.version <= SWITCH_SAVE_VERSION) {
        boot_no = h.boot_no;
    }
    vnode_close(vp, FREAD, ctx);
    return boot_no;
}

/* The I/O of one request; returns the number of slots written. `*error`, `*stage`, `*fsync_rc` and `*short_write` say how it went. */
static unsigned int save_io(const struct switch_save_plan *plan, int32_t *error, int32_t *stage, int32_t *fsync_rc,
                            bool *short_write, struct switch_save_phases *phases)
{
    vfs_context_t ctx = vfs_context_kernel();
    vnode_t vp = NULLVP;
    unsigned int written = 0;
    uint64_t began = save_us(), mark;
    int rc;

    if (!save_file_chosen) {
        *stage = SWITCH_SAVE_STAGE_READ;
        switch_save_pick_file(save_read_boot_no(SAVE_FILE_0, ctx), save_read_boot_no(SAVE_FILE_1, ctx), &save_file_index,
                              &save_boot_no);
    }
    *stage = SWITCH_SAVE_STAGE_OPEN;
    rc = vnode_open(save_file_index == 0 ? SAVE_FILE_0 : SAVE_FILE_1,
                    O_CREAT | FREAD | FWRITE | O_NOFOLLOW | (save_file_chosen ? 0 : O_TRUNC), 0600, 0, &vp, ctx);
    mark = save_us();
    phases->open_us = save_us32(began, mark);
    if (rc != 0) {
        *error = rc;
        return 0;
    }
    save_file_chosen = true;
    *stage = SWITCH_SAVE_STAGE_WRITE;
    for (unsigned int i = 0; i < plan->n; i++) {
        const struct switch_save_stamp stamp = {.reason = plan->reason[i], .slot = plan->slot[i], .boot_no = save_boot_no,
                                                .uptime_ms = save_ms(), .publish_ms = save_work.publish_ms,
                                                .boot_complete_ms = save_work.boot_complete_ms, .looks = save_work.looks,
                                                .boot_uuid = bootsessionuuid_string, .kernel_uuid = kernel_uuid_string};
        struct switch_save_body body = {.text = save_body_text, .cap = sizeof(save_body_text), .at = 0, .cut = false};
        const struct switch_save_view view = {.pages = (const struct switch_status_text(*)[SWITCH_STATUS_LINES])save_work.pages,
                                              .tally = &save_work.tally,
                                              .stall = (const char(*)[SWITCH_SAVE_STALL_BYTES])save_work.stall,
                                              .stalls = save_work.stalls,
                                              .machine = &save_work.machine,
                                              .procs = save_work.procs,
                                              .nprocs = save_work.nprocs};
        int resid = 0;

        switch_save_compose(&body, &view);
        switch_save_build(save_slot_buffer, &save_state, &stamp, &body);
        rc = vn_rdwr(UIO_WRITE, vp, (caddr_t)save_slot_buffer, (int)SWITCH_SAVE_SLOT_BYTES,
                     (off_t)plan->slot[i] * (off_t)SWITCH_SAVE_SLOT_BYTES, UIO_SYSSPACE, IO_NOAUTH | IO_UNIT,
                     vfs_context_ucred(ctx), &resid, vfs_context_proc(ctx));
        if (rc == 0 && resid != 0) {
            *short_write = true;
            rc = EIO;
        }
        if (rc != 0) {
            *error = rc;
            break;
        }
        written++;
    }
    began = save_us();
    phases->write_us = save_us32(mark, began);
    if (*error == 0) {
        *stage = SWITCH_SAVE_STAGE_FSYNC;
        *fsync_rc = VNOP_FSYNC(vp, MNT_WAIT, ctx);
        if (*fsync_rc != 0) {
            *error = *fsync_rc;
        }
    }
    mark = save_us();
    phases->fsync_us = save_us32(began, mark);
    rc = vnode_close(vp, FREAD | FWRITE, ctx);
    phases->close_us = save_us32(mark, save_us());
    if (rc != 0 && *error == 0) {
        *error = rc;
        *stage = SWITCH_SAVE_STAGE_CLOSE;
    }
    return written;
}

static void save_writer(__unused thread_call_param_t p0, __unused thread_call_param_t p1)
{
    uint32_t asked = os_atomic_xchg(&save_asked, 0, relaxed);
    uint32_t reasons;
    struct switch_save_plan plan;
    int32_t error = 0, stage = SWITCH_SAVE_STAGE_NONE, fsync_rc = 0;
    bool short_write = false;
    unsigned int written = 0;
    uint64_t start, end, enter_us = os_atomic_xchg(&save_enter_us, 0, relaxed), cpu0, runnable0, cpu1, runnable1;
    struct switch_save_phases phases = {0};

    save_state.mounted = os_atomic_load(&save_mounted, acquire) != 0;
    reasons = switch_save_take(&save_state, save_ms(), asked);
    os_atomic_store(&save_hint, save_state.pending != 0 ? 1u : 0u, relaxed);
    if (reasons == 0) {
        return;
    }
    lck_spin_lock(&save_lock);
    memcpy(&save_work, &save_pub, sizeof(save_work));
    lck_spin_unlock(&save_lock);
    if (!save_work.valid) {
        save_state.pending |= reasons;
        os_atomic_store(&save_hint, 1u, relaxed);
        return;
    }
    plan = switch_save_plan_for(&save_state, reasons);
    start = save_ms();
    os_atomic_store(&save_io_since_ms, start != 0 ? start : 1, relaxed);
    phases.wait_us = enter_us != 0 ? save_us32(enter_us, save_us()) : 0u;
    switch_save_thread_times(&cpu0, &runnable0);
    written = save_io(&plan, &error, &stage, &fsync_rc, &short_write, &phases);
    switch_save_thread_times(&cpu1, &runnable1);
    end = save_ms();
    phases.cpu_us = save_us32(0, (cpu1 - cpu0) / 1000ull);
    phases.runq_us = runnable1 - runnable0 > cpu1 - cpu0 ? save_us32(0, ((runnable1 - runnable0) - (cpu1 - cpu0)) / 1000ull) : 0u;
    os_atomic_store(&save_io_since_ms, 0, relaxed);
    switch_save_result(&save_state, end, reasons, &plan, written, error, stage, fsync_rc, short_write,
                       (uint32_t)(end - start));
    switch_save_phases_note(&save_state, &phases);
    os_atomic_store(&save_hint, save_state.pending != 0 ? 1u : 0u, relaxed);
    lck_spin_lock(&save_lock);
    save_stats = (struct save_stats){.requests = save_state.requests, .ok = save_state.ok, .failed = save_state.failed,
                                     .shorts = save_state.shorts, .writes = save_state.writes,
                                     .consecutive_fails = save_state.consecutive_fails, .last_errno = save_state.last_errno,
                                     .last_fsync = save_state.last_fsync, .last_stage = save_state.last_stage,
                                     .last_io_ms = save_state.last_io_ms, .max_io_ms = save_state.max_io_ms,
                                     .disabled = save_state.disabled};
    lck_spin_unlock(&save_lock);
    if (save_state.disabled) {
        printf("SwitchStatusFile: off after %u failures in a row (errno %d, stage %d)\n", save_state.consecutive_fails,
               save_state.last_errno, save_state.last_stage);
    }
}

#endif /* DEVELOPMENT || DEBUG */
