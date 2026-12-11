// xnu_save_run.c: kernel/switch/diag/save.c itself, linked against an in-memory file system and a thread call that runs
// when the test says, for xnu_save_run_test.cpp. What the look publishes is what the writer puts in the file.
#ifndef SWITCH_XNU_SAVE_RUN_H
#define SWITCH_XNU_SAVE_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct xnu_run_machine {
    bool sd_known, display_known;
    uint64_t sd_requests, sd_mib, sd_busy_ms, sd_wall_ms, sd_max_latency_us, sd_errors;
    uint32_t frame_end_why;
};

/* Empties both files, the clock and the counters. save.c's own statics are kept: it is one boot per test binary run, so
 * xnu_run_start is called once and the tests that follow share its state. */
void xnu_run_reset(void);
/* switch_save_exec, then switch_save_data_mounted. False when the writer was not enabled. */
bool xnu_run_start(void);

void xnu_run_proc(const char *name, int pid, uint64_t cpu_ms, bool known, uint64_t delta_ms, uint64_t span_ms);
void xnu_run_stall(const char *text);
void xnu_run_crash(void);
/* One look at `now_ms`: page 1 line 1 reads `line`; the writer runs afterwards when it was asked for (unless held). */
void xnu_run_look(uint64_t now_ms, unsigned looks, bool periodic, const struct xnu_run_machine *machine,
                  const char *line);
/* True: a look's thread_call_enter is remembered and the writer does not run until xnu_run_release. */
void xnu_run_hold(bool hold);
void xnu_run_release(void);

void xnu_run_fsync_result(int rc);
unsigned xnu_run_writer_runs(void);
unsigned xnu_run_fsyncs(void);
int xnu_run_qos(void);
bool xnu_run_spin_balanced(void);
/* The file the writer chose (0 or 1) and its bytes; the slot's bytes, or NULL when the slot was never written. */
unsigned xnu_run_file_index(void);
const uint8_t *xnu_run_slot(unsigned file, unsigned slot);
size_t xnu_run_file_bytes(unsigned file);

#ifdef __cplusplus
}
#endif

#endif
