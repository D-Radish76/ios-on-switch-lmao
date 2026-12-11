// xnu_save_harness.c: kernel/switch/diag/save.h's decisions, compiled as the kernel compiles them (C), for xnu_save_test.cpp.
#ifndef SWITCH_XNU_SAVE_HARNESS_H
#define SWITCH_XNU_SAVE_HARNESS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct xnu_save_consts {
    unsigned slot_bytes, slots, header_bytes, body_bytes, pins, plan_max, period_ms, event_gap_ms, event_max, writes_max,
        retry_ms, fails_max, stall_lines, stall_bytes;
    unsigned first, first_crash, first_exit, boot_complete, periodic, crash, exit;
};
struct xnu_save_consts xnu_save_consts_get(void);

struct xnu_save_plan {
    unsigned n;
    unsigned slot[5];
    unsigned reason[5];
};

struct xnu_save_counters {
    bool mounted, disabled;
    unsigned pins_taken, ring_writes, seq, pending, requests, ok, failed, shorts, event_writes, writes, dropped,
        consecutive_fails;
    int last_errno, last_fsync, last_stage;
    unsigned max_io_ms, last_io_ms;
    uint64_t retry_at_ms;
};

void xnu_save_reset(void);
void xnu_save_mount(bool mounted);
unsigned xnu_save_take(uint64_t now_ms, unsigned asked);
struct xnu_save_plan xnu_save_plan_for(unsigned reasons);
void xnu_save_result(uint64_t now_ms, unsigned reasons, const struct xnu_save_plan *plan, unsigned written, int error,
                     int stage, int fsync_rc, bool short_write, unsigned io_ms);
struct xnu_save_counters xnu_save_counters_get(void);
unsigned xnu_save_ring_slot(unsigned ring_writes);
void xnu_save_pick_file(unsigned no0, unsigned no1, unsigned *file, unsigned *boot_no);

/* A record in `slot_buf` (xnu_save_consts.slot_bytes), the body being `lines` as they are (each ends in a newline). */
void xnu_save_build(uint8_t *slot_buf, unsigned reason, unsigned slot, unsigned boot_no, uint64_t uptime_ms,
                    uint64_t publish_ms, uint64_t boot_complete_ms, const char *boot_uuid, const char *kernel_uuid,
                    const char *body);
struct xnu_save_header_view {
    unsigned seq, slot, body_bytes, reason, boot_no, flags, looks;
    uint64_t uptime_ms, publish_ms, boot_complete_ms;
    unsigned requests, ok, failed, shorts, event_writes, ring_wraps, dropped, consecutive_fails;
    int last_errno, last_fsync, last_stage;
    unsigned max_io_ms, last_io_ms, retry_ms;
    char boot_uuid[40], kernel_uuid[40];
    unsigned io_wait_us, io_open_us, io_write_us, io_fsync_us, io_close_us, io_cpu_us, io_runq_us;
    unsigned version;
};
struct xnu_save_header_view xnu_save_header_get(const uint8_t *slot_buf);
size_t xnu_save_header_bytes(void);
int xnu_save_check(const uint8_t *slot_buf); /* 0 empty, 1 valid, 2 bad magic, 3 bad length, 4 bad CRC */
void xnu_save_stall_reset(void);
void xnu_save_stall_push(const char *text);
unsigned xnu_save_stall_count(void);
const char *xnu_save_stall_row(unsigned i);
bool xnu_save_stall_guards_intact(void); /* the bytes around the rows, and past the last row, are as they were */
bool xnu_save_board_allows(const char *name);
uint32_t xnu_save_crc(const void *data, size_t bytes);

void xnu_save_tally_exit(const char *name, int pid, int signal, int code);
void xnu_save_tally_crash(const char *name, int pid, int signal, uint64_t pc);
/* The body the kernel composes from three pages, the tally and `stalls` lines; returns its length, `cut` set when it did not fit. */
size_t xnu_save_compose(char *out, size_t capacity, bool *cut, const char *const *stall, unsigned stalls);

struct xnu_save_machine {
    bool sd_known;
    uint64_t sd_requests, sd_mib, sd_busy_ms, sd_wall_ms, sd_max_latency_us, sd_errors;
    bool display_known;
    unsigned frame_end_why;
};
void xnu_save_procs_reset(void);
void xnu_save_proc_put(const char *name, int pid, bool known, uint64_t cpu_ms, uint64_t delta_ms, uint64_t span_ms);
unsigned xnu_save_procs_count(void);
/* As xnu_save_compose, with the LOAD lines: the machine and the rows xnu_save_proc_put kept. */
size_t xnu_save_compose_load(char *out, size_t capacity, bool *cut, const char *const *stall, unsigned stalls,
                             const struct xnu_save_machine *machine);

struct xnu_save_phases {
    unsigned wait_us, open_us, write_us, fsync_us, close_us, cpu_us, runq_us;
};
void xnu_save_phases_note(const struct xnu_save_phases *phases);
/* A record the way run 6's kernel built it: version 1, the phase bytes zero, the CRC over that. */
void xnu_save_make_v1(uint8_t *slot_buf);

#ifdef __cplusplus
}
#endif

#endif
