#include "xnu_save_harness.h"

#include <stdio.h>

#include "save.h"

static struct switch_save_state state;
static struct switch_tally book;

struct xnu_save_consts xnu_save_consts_get(void)
{
    return (struct xnu_save_consts){.slot_bytes = SWITCH_SAVE_SLOT_BYTES, .slots = SWITCH_SAVE_SLOTS,
                                    .header_bytes = SWITCH_SAVE_HEADER_BYTES, .body_bytes = SWITCH_SAVE_BODY_BYTES,
                                    .pins = SWITCH_SAVE_PINS, .plan_max = SWITCH_SAVE_PLAN_MAX,
                                    .period_ms = SWITCH_SAVE_PERIOD_MS, .event_gap_ms = SWITCH_SAVE_EVENT_GAP_MS,
                                    .event_max = SWITCH_SAVE_EVENT_MAX, .writes_max = SWITCH_SAVE_WRITES_MAX,
                                    .retry_ms = SWITCH_SAVE_RETRY_MS, .fails_max = SWITCH_SAVE_FAILS_MAX,
                                    .stall_lines = SWITCH_SAVE_STALL_LINES, .stall_bytes = SWITCH_SAVE_STALL_BYTES,
                                    .first = SWITCH_SAVE_FIRST, .first_crash = SWITCH_SAVE_FIRST_CRASH,
                                    .first_exit = SWITCH_SAVE_FIRST_EXIT, .boot_complete = SWITCH_SAVE_BOOT_COMPLETE,
                                    .periodic = SWITCH_SAVE_PERIODIC, .crash = SWITCH_SAVE_CRASH, .exit = SWITCH_SAVE_EXIT};
}

void xnu_save_reset(void)
{
    switch_save_state_init(&state);
    book = (struct switch_tally){0};
}

void xnu_save_mount(bool mounted)
{
    state.mounted = mounted;
}

unsigned xnu_save_take(uint64_t now_ms, unsigned asked)
{
    return switch_save_take(&state, now_ms, asked);
}

static struct xnu_save_plan plan_out(const struct switch_save_plan *p)
{
    struct xnu_save_plan out = {.n = p->n};

    for (unsigned i = 0; i < p->n; i++) {
        out.slot[i] = p->slot[i];
        out.reason[i] = p->reason[i];
    }
    return out;
}

struct xnu_save_plan xnu_save_plan_for(unsigned reasons)
{
    const struct switch_save_plan p = switch_save_plan_for(&state, reasons);

    return plan_out(&p);
}

void xnu_save_result(uint64_t now_ms, unsigned reasons, const struct xnu_save_plan *plan, unsigned written, int error,
                     int stage, int fsync_rc, bool short_write, unsigned io_ms)
{
    struct switch_save_plan p = {.n = plan->n};

    for (unsigned i = 0; i < plan->n; i++) {
        p.slot[i] = plan->slot[i];
        p.reason[i] = plan->reason[i];
    }
    switch_save_result(&state, now_ms, reasons, &p, written, error, stage, fsync_rc, short_write, io_ms);
}

struct xnu_save_counters xnu_save_counters_get(void)
{
    return (struct xnu_save_counters){.mounted = state.mounted, .disabled = state.disabled,
                                      .pins_taken = state.pins_taken, .ring_writes = state.ring_writes,
                                      .seq = state.seq, .pending = state.pending, .requests = state.requests,
                                      .ok = state.ok, .failed = state.failed, .shorts = state.shorts,
                                      .event_writes = state.event_writes, .writes = state.writes,
                                      .dropped = state.dropped, .consecutive_fails = state.consecutive_fails,
                                      .last_errno = state.last_errno, .last_fsync = state.last_fsync,
                                      .last_stage = state.last_stage, .max_io_ms = state.max_io_ms,
                                      .last_io_ms = state.last_io_ms, .retry_at_ms = state.retry_at_ms};
}

unsigned xnu_save_ring_slot(unsigned ring_writes)
{
    return switch_save_ring_slot(ring_writes);
}

void xnu_save_pick_file(unsigned no0, unsigned no1, unsigned *file, unsigned *boot_no)
{
    switch_save_pick_file(no0, no1, file, boot_no);
}

void xnu_save_build(uint8_t *slot_buf, unsigned reason, unsigned slot, unsigned boot_no, uint64_t uptime_ms,
                    uint64_t publish_ms, uint64_t boot_complete_ms, const char *boot_uuid, const char *kernel_uuid,
                    const char *body)
{
    char text[SWITCH_SAVE_BODY_BYTES];
    struct switch_save_body b = {.text = text, .cap = sizeof(text), .at = 0, .cut = false};
    const struct switch_save_stamp stamp = {.reason = reason, .slot = slot, .boot_no = boot_no, .uptime_ms = uptime_ms,
                                            .publish_ms = publish_ms, .boot_complete_ms = boot_complete_ms,
                                            .looks = 7, .boot_uuid = boot_uuid, .kernel_uuid = kernel_uuid};
    size_t n = strlen(body);

    if (n > sizeof(text)) {
        n = sizeof(text);
        b.cut = true;
    }
    memcpy(text, body, n);
    b.at = (uint32_t)n;
    switch_save_build(slot_buf, &state, &stamp, &b);
}

struct xnu_save_header_view xnu_save_header_get(const uint8_t *slot_buf)
{
    struct switch_save_header h;
    struct xnu_save_header_view v;

    memcpy(&h, slot_buf, sizeof(h));
    memset(&v, 0, sizeof(v));
    v.seq = h.seq;
    v.slot = h.slot;
    v.body_bytes = h.body_bytes;
    v.reason = h.reason;
    v.boot_no = h.boot_no;
    v.flags = h.flags;
    v.looks = h.looks;
    v.uptime_ms = h.uptime_ms;
    v.publish_ms = h.publish_ms;
    v.boot_complete_ms = h.boot_complete_ms;
    v.requests = h.requests;
    v.ok = h.ok;
    v.failed = h.failed;
    v.shorts = h.shorts;
    v.event_writes = h.event_writes;
    v.ring_wraps = h.ring_wraps;
    v.dropped = h.dropped;
    v.consecutive_fails = h.consecutive_fails;
    v.last_errno = h.last_errno;
    v.last_fsync = h.last_fsync;
    v.last_stage = h.last_stage;
    v.max_io_ms = h.max_io_ms;
    v.last_io_ms = h.last_io_ms;
    v.retry_ms = h.retry_ms;
    v.io_wait_us = h.io_wait_us;
    v.io_open_us = h.io_open_us;
    v.io_write_us = h.io_write_us;
    v.io_fsync_us = h.io_fsync_us;
    v.io_close_us = h.io_close_us;
    v.io_cpu_us = h.io_cpu_us;
    v.io_runq_us = h.io_runq_us;
    v.version = h.version;
    memcpy(v.boot_uuid, h.boot_uuid, sizeof(v.boot_uuid));
    memcpy(v.kernel_uuid, h.kernel_uuid, sizeof(v.kernel_uuid));
    return v;
}

size_t xnu_save_header_bytes(void)
{
    return sizeof(struct switch_save_header);
}

int xnu_save_check(const uint8_t *slot_buf)
{
    return (int)switch_save_check_slot(slot_buf);
}

static struct {
    char before[32];
    char rows[SWITCH_SAVE_STALL_LINES][SWITCH_SAVE_STALL_BYTES];
    char after[32];
    unsigned int count;
} ring;

void xnu_save_stall_reset(void)
{
    memset(&ring, 0, sizeof(ring));
    memset(ring.before, 0x5a, sizeof(ring.before));
    memset(ring.after, 0xa5, sizeof(ring.after));
}

void xnu_save_stall_push(const char *text)
{
    switch_save_stall_push(ring.rows, &ring.count, text);
}

unsigned xnu_save_stall_count(void)
{
    return ring.count;
}

const char *xnu_save_stall_row(unsigned i)
{
    return ring.rows[i];
}

bool xnu_save_stall_guards_intact(void)
{
    for (size_t i = 0; i < sizeof(ring.before); i++) {
        if ((unsigned char)ring.before[i] != 0x5au || (unsigned char)ring.after[i] != 0xa5u) {
            return false;
        }
    }
    return true;
}

bool xnu_save_board_allows(const char *name)
{
    return switch_save_board_allows(name);
}

uint32_t xnu_save_crc(const void *data, size_t bytes)
{
    return switch_save_crc32(0, data, bytes);
}

void xnu_save_tally_exit(const char *name, int pid, int signal, int code)
{
    switch_tally_exit(&book, name, pid, signal, code, 1000);
}

void xnu_save_tally_crash(const char *name, int pid, int signal, uint64_t pc)
{
    const struct switch_tally_fault f = {.regs = true, .signal = signal, .exception = 1, .code = 0, .pc = pc,
                                         .lr = pc + 4, .far = 0x10, .esr = 0x82000005u, .slide = 0x1234000u};

    switch_tally_crash(&book, name, pid, &f, 1000);
}

static struct switch_save_proc proc_rows[SWITCH_SAVE_PROCS];
static unsigned int proc_count;

void xnu_save_procs_reset(void)
{
    memset(proc_rows, 0, sizeof(proc_rows));
    proc_count = 0;
}

void xnu_save_proc_put(const char *name, int pid, bool known, uint64_t cpu_ms, uint64_t delta_ms, uint64_t span_ms)
{
    switch_save_proc_put(proc_rows, &proc_count, name, pid, known, cpu_ms, delta_ms, span_ms);
}

unsigned xnu_save_procs_count(void)
{
    return proc_count;
}

void xnu_save_phases_note(const struct xnu_save_phases *p)
{
    const struct switch_save_phases phases = {.wait_us = p->wait_us, .open_us = p->open_us, .write_us = p->write_us,
                                              .fsync_us = p->fsync_us, .close_us = p->close_us, .cpu_us = p->cpu_us,
                                              .runq_us = p->runq_us};

    switch_save_phases_note(&state, &phases);
}

void xnu_save_make_v1(uint8_t *slot_buf)
{
    struct switch_save_header h;

    memcpy(&h, slot_buf, sizeof(h));
    h.version = 1;
    memset(&h.io_wait_us, 0, sizeof(h.io_wait_us) * 7);
    h.crc = 0;
    memcpy(slot_buf, &h, sizeof(h));
    h.crc = switch_save_crc32(0, slot_buf, SWITCH_SAVE_SLOT_BYTES);
    memcpy(slot_buf + offsetof(struct switch_save_header, crc), &h.crc, sizeof(h.crc));
}

static size_t compose(char *out, size_t capacity, bool *cut, const char *const *stall, unsigned stalls,
                      const struct switch_save_machine *machine)
{
    static struct switch_status_text pages[SWITCH_STATUS_PAGES][SWITCH_STATUS_LINES];
    static char lines[SWITCH_SAVE_STALL_LINES][SWITCH_SAVE_STALL_BYTES];
    const int32_t watched[SWITCH_TALLY_WATCHED] = {0, 0};
    struct switch_save_body b = {.text = out, .cap = (uint32_t)capacity, .at = 0, .cut = false};

    for (unsigned i = 0; i < SWITCH_STATUS_LINES; i++) {
        pages[0][i] = (struct switch_status_text){.at = 0};
        switch_status_str(&pages[0][i], "PAGE ONE LINE ");
        switch_status_dec(&pages[0][i], i);
    }
    switch_tally_page(pages[1], 1, &book, watched);
    switch_tally_page(pages[2], 2, &book, watched);
    for (unsigned i = 0; i < stalls && i < SWITCH_SAVE_STALL_LINES; i++) {
        snprintf(lines[i], sizeof(lines[i]), "%s", stall[i]);
    }
    {
        const struct switch_save_view view = {.pages = (const struct switch_status_text (*)[SWITCH_STATUS_LINES])pages,
                                              .tally = &book, .stall = (const char (*)[SWITCH_SAVE_STALL_BYTES])lines,
                                              .stalls = stalls, .machine = machine, .procs = proc_rows,
                                              .nprocs = proc_count};

        switch_save_compose(&b, &view);
    }
    out[b.at] = 0;
    *cut = b.cut;
    return b.at;
}

size_t xnu_save_compose(char *out, size_t capacity, bool *cut, const char *const *stall, unsigned stalls)
{
    return compose(out, capacity, cut, stall, stalls, NULL);
}

size_t xnu_save_compose_load(char *out, size_t capacity, bool *cut, const char *const *stall, unsigned stalls,
                             const struct xnu_save_machine *m)
{
    const struct switch_save_machine machine = {.sd_known = m->sd_known, .sd_requests = m->sd_requests,
                                                .sd_mib = m->sd_mib, .sd_busy_ms = m->sd_busy_ms,
                                                .sd_wall_ms = m->sd_wall_ms, .sd_max_latency_us = m->sd_max_latency_us,
                                                .sd_errors = m->sd_errors, .display_known = m->display_known,
                                                .frame_end_why = m->frame_end_why};

    return compose(out, capacity, cut, stall, stalls, &machine);
}
