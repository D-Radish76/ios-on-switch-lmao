// SPDX-License-Identifier: GPL-2.0-only
// The kernel's save.c, run on the host. The kernel calls it uses are replaced here by an in-memory pair of files and a
// thread call that the test runs; nothing of save.c is replaced.
#include "xnu_save_run.h"

#include "save.h"
#include "save_kernel_stubs.h"

#include <switch/diag.h>

#define FILES 2u
#define FILE_BYTES SWITCH_SAVE_FILE_BYTES

static uint8_t files[FILES][FILE_BYTES];
static size_t file_bytes[FILES];
static bool file_exists[FILES];
static uint64_t now_ns;
static thread_call_func_t call_func;
static int call_qos;
static bool call_pending, call_held;
static unsigned writer_runs, fsyncs;
static int fsync_rc;
static int spin_depth, spin_underflow;
static uint64_t thread_cpu_ns, thread_runnable_ns;
char kernel_uuid_string[40] = "8D3E945E-8981-3D32-BEB6-9B8C4C02932A";
uuid_string_t bootsessionuuid_string = "4C7CD5F6-EF3D-4541-937F-1ADD93D8C1AE";

void lck_spin_lock(lck_spin_t *lock)
{
    lock->word = 1;
    spin_depth++;
}

void lck_spin_unlock(lck_spin_t *lock)
{
    lock->word = 0;
    if (--spin_depth < 0) {
        spin_underflow++;
    }
}

thread_call_t thread_call_allocate_with_options(thread_call_func_t func, thread_call_param_t p0, int priority,
                                               int options)
{
    (void)p0;
    (void)options;
    call_func = func;
    call_qos = -priority;
    return (thread_call_t)&call_func;
}

thread_call_t thread_call_allocate_with_qos(thread_call_func_t func, thread_call_param_t p0, int qos_tier, int options)
{
    (void)p0;
    (void)options;
    call_func = func;
    call_qos = qos_tier;
    return (thread_call_t)&call_func;
}

bool thread_call_enter(thread_call_t call)
{
    const bool was = call_pending;

    (void)call;
    call_pending = true;
    return was;
}

uint64_t mach_absolute_time(void)
{
    return now_ns;
}

void absolutetime_to_nanoseconds(uint64_t absolute, uint64_t *nanoseconds)
{
    *nanoseconds = absolute;
}

void os_log(int log, const char *format, ...)
{
    (void)log;
    (void)format;
}

bool PE_parse_boot_argn(const char *name, void *value, size_t size)
{
    if (strcmp(name, "switch-status-file") != 0 || size != sizeof(int)) {
        return false;
    }
    *(int *)value = 1;
    return true;
}

int SecureDTLookupEntry(void *from, const char *path, DTEntry *entry)
{
    (void)from;
    (void)path;
    *entry = (DTEntry)&files;
    return kSuccess;
}

int SecureDTGetProperty(DTEntry entry, const char *name, const void **value, unsigned int *size)
{
    (void)entry;
    (void)name;
    *value = "erista";
    *size = 7;
    return kSuccess;
}

const struct switch_board *switch_board_by_compatible(const void *list, unsigned int bytes)
{
    static const struct switch_board board = {"erista"};

    (void)list;
    (void)bytes;
    return &board;
}

vfs_context_t vfs_context_kernel(void)
{
    return (vfs_context_t)&files;
}

kauth_cred_t vfs_context_ucred(vfs_context_t ctx)
{
    return (kauth_cred_t)ctx;
}

proc_t vfs_context_proc(vfs_context_t ctx)
{
    return (proc_t)ctx;
}

static unsigned file_of(const char *path)
{
    return strstr(path, "status-1.bin") != NULL ? 1u : 0u;
}

int vnode_open(const char *path, int fmode, int cmode, int flags, vnode_t *vpp, vfs_context_t ctx)
{
    const unsigned file = file_of(path);

    (void)cmode;
    (void)flags;
    (void)ctx;
    if (!file_exists[file] && (fmode & O_CREAT) == 0) {
        return ENOENT;
    }
    if (!file_exists[file] || (fmode & O_TRUNC) != 0) {
        file_exists[file] = true;
        file_bytes[file] = 0;
        memset(files[file], 0, FILE_BYTES);
    }
    *vpp = (vnode_t)(uintptr_t)(file + 1u);
    return 0;
}

int vnode_close(vnode_t vp, int flags, vfs_context_t ctx)
{
    (void)vp;
    (void)flags;
    (void)ctx;
    return 0;
}

int vn_rdwr(enum uio_rw rw, vnode_t vp, caddr_t base, int len, off_t offset, int segflg, int ioflg, kauth_cred_t cred,
            int *aresid, proc_t p)
{
    const unsigned file = (unsigned)(uintptr_t)vp - 1u;
    size_t take = (size_t)len;

    (void)segflg;
    (void)ioflg;
    (void)cred;
    (void)p;
    if (offset < 0 || (size_t)offset + take > FILE_BYTES) {
        return EFBIG;
    }
    if (rw == UIO_READ) {
        const size_t left = (size_t)offset >= file_bytes[file] ? 0 : file_bytes[file] - (size_t)offset;

        take = left < take ? left : take;
        memcpy(base, files[file] + offset, take);
    } else {
        memcpy(files[file] + offset, base, take);
        if ((size_t)offset + take > file_bytes[file]) {
            file_bytes[file] = (size_t)offset + take;
        }
    }
    *aresid = len - (int)take;
    return 0;
}

int VNOP_FSYNC(vnode_t vp, int waitfor, vfs_context_t ctx)
{
    (void)vp;
    (void)waitfor;
    (void)ctx;
    fsyncs++;
    return fsync_rc;
}

void switch_save_thread_times(uint64_t *cpu_ns, uint64_t *runnable_ns)
{
    thread_cpu_ns += 1000000;
    thread_runnable_ns += 1500000;
    *cpu_ns = thread_cpu_ns;
    *runnable_ns = thread_runnable_ns;
}

static void run_writer(void)
{
    while (call_pending && !call_held) {
        call_pending = false;
        writer_runs++;
        call_func(NULL, NULL);
    }
}

void xnu_run_reset(void)
{
    memset(files, 0, sizeof(files));
    memset(file_bytes, 0, sizeof(file_bytes));
    memset(file_exists, 0, sizeof(file_exists));
    now_ns = 0;
    call_pending = call_held = false;
    writer_runs = fsyncs = 0;
    fsync_rc = 0;
    spin_depth = spin_underflow = 0;
}

bool xnu_run_start(void)
{
    switch_save_exec();
    if (call_func == NULL) {
        return false;
    }
    switch_save_data_mounted();
    return true;
}

void xnu_run_proc(const char *name, int pid, uint64_t cpu_ms, bool known, uint64_t delta_ms, uint64_t span_ms)
{
    switch_save_proc_note(name, pid, cpu_ms, known, delta_ms, span_ms);
}

void xnu_run_stall(const char *text)
{
    switch_save_stall_note(text);
}

void xnu_run_crash(void)
{
    switch_save_note_crash();
    run_writer();
}

void xnu_run_look(uint64_t now_ms, unsigned looks, bool periodic, const struct xnu_run_machine *machine,
                  const char *line)
{
    static struct switch_status_text pages[SWITCH_STATUS_PAGES][SWITCH_STATUS_LINES];
    static struct switch_tally tally;
    struct switch_save_machine view = {
        .sd_known = machine->sd_known,
        .sd_requests = machine->sd_requests,
        .sd_mib = machine->sd_mib,
        .sd_busy_ms = machine->sd_busy_ms,
        .sd_wall_ms = machine->sd_wall_ms,
        .sd_max_latency_us = machine->sd_max_latency_us,
        .sd_errors = machine->sd_errors,
        .display_known = machine->display_known,
        .frame_end_why = machine->frame_end_why,
    };

    memset(pages, 0, sizeof(pages));
    for (size_t i = 0; line[i] != 0 && i < SWITCH_STATUS_COLUMNS; i++) {
        pages[0][0].text[pages[0][0].at++] = line[i];
    }
    now_ns = now_ms * 1000000ull;
    switch_save_look(pages, &tally, &view, now_ms, 0, looks, periodic);
    run_writer();
}

void xnu_run_hold(bool hold)
{
    call_held = hold;
}

void xnu_run_release(void)
{
    call_held = false;
    run_writer();
}

void xnu_run_fsync_result(int rc)
{
    fsync_rc = rc;
}

unsigned xnu_run_writer_runs(void)
{
    return writer_runs;
}

unsigned xnu_run_fsyncs(void)
{
    return fsyncs;
}

int xnu_run_qos(void)
{
    return call_qos;
}

bool xnu_run_spin_balanced(void)
{
    return spin_depth == 0 && spin_underflow == 0;
}

unsigned xnu_run_file_index(void)
{
    return file_bytes[1] > file_bytes[0] ? 1u : 0u;
}

const uint8_t *xnu_run_slot(unsigned file, unsigned slot)
{
    if (file >= FILES || slot >= SWITCH_SAVE_SLOTS || (size_t)(slot + 1u) * SWITCH_SAVE_SLOT_BYTES > file_bytes[file]) {
        return NULL;
    }
    return files[file] + (size_t)slot * SWITCH_SAVE_SLOT_BYTES;
}

size_t xnu_run_file_bytes(unsigned file)
{
    return file < FILES ? file_bytes[file] : 0;
}
