// xnu_stall_harness.c: kernel/switch/diag/stall.h's decisions, compiled as the kernel compiles them (C), for
// xnu_stall_test.cpp.
#ifndef SWITCH_XNU_STALL_HARNESS_H
#define SWITCH_XNU_STALL_HARNESS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The sample's flags as the scheduler sets them; times in ticks.
struct xnu_stall_sample {
    bool waiting, runnable, running, run_loop_idle;
    uint64_t now, last_run, made_runnable;
};

uint64_t xnu_stall_threshold_ns(void);
uint64_t xnu_stall_not_runnable(void);
// 0 none, 1 waiting, 2 runnable.
int xnu_stall_kind(const struct xnu_stall_sample *s, uint64_t threshold);

// One episode tracker: xnu_stall_reset, then xnu_stall_step per sample. 0 quiet, 1 began, 2 ended.
void xnu_stall_reset(void);
int xnu_stall_step(const struct xnu_stall_sample *s, uint64_t threshold);
uint64_t xnu_stall_since(void);
int xnu_stall_episode_kind(void);

// The idle run loop line: xnu_stall_idle_reset, then xnu_stall_idle_due per sample. 1 when a line is due.
void xnu_stall_idle_reset(void);
int xnu_stall_idle_due(const struct xnu_stall_sample *s, uint64_t idle_after, uint64_t repeat_every);
uint64_t xnu_stall_idle_ns(void);
uint64_t xnu_stall_idle_repeat_ns(void);

// The owner chain's stop rule: 0 keep following, 1 the owner is already on the chain, 2 too deep.
int xnu_stall_chain_check(const uint64_t *visited, unsigned count, uint64_t next);
unsigned xnu_stall_chain_hops(void);

const char *xnu_stall_wait_name(unsigned hint);
unsigned xnu_stall_wait_names(void);
// 0 raw, 1 dsc, 2 main.
int xnu_stall_user_where(uint64_t pc, uint64_t sr_base, uint64_t sr_size, uint64_t sr_slide, uint64_t header,
                         uint64_t *value);

// The user frame walk over a model of memory: records {addr, next fp, return address}, anything else unreadable.
struct xnu_stall_record {
    uint64_t addr, next, ret;
};
// Steps at most `max` times from `fp`; the return addresses in `rets`, the count returned, why it stopped in `*end`
// (switch_stall_walk_end by value).
unsigned xnu_stall_walk(const struct xnu_stall_record *memory, unsigned n, uint64_t fp, unsigned max, uint64_t *rets,
                        int *end);
// The same steps as the loop the first line used before the walk was shared: the reference for its output.
unsigned xnu_stall_walk_reference(const struct xnu_stall_record *memory, unsigned n, uint64_t fp, unsigned max,
                                  uint64_t *rets);
const char *xnu_stall_walk_end_name(int end);
bool xnu_stall_walk_odd(int end);

const char *xnu_stall_sync_link_name(unsigned state);
// 0 task, 1 dead, 2 transit, 3 limbo, 4 kernel space, 5 reply space, 6 no task, 7 unknown.
int xnu_stall_receiver_kind(bool active, bool in_space, bool in_transit, bool in_limbo, bool kernel_space,
                            bool reply_space, bool has_task);
const char *xnu_stall_receiver_name(int kind);

// What ran while a stall lasted: a snapshot of `n` threads' times (`tids`, `cpus`), sorted as stall.c sorts it, then
// the `k` (at most 8) threads that gained the most when the threads now run `now_cpus`; their ids, most first, in
// `top_tids` and gains in `top_gains`, 0 past the last. Returns how many entered.
unsigned xnu_stall_most(const uint64_t *tids, const uint64_t *cpus, unsigned n, bool complete, const uint64_t *now_tids,
                        const uint64_t *now_cpus, unsigned now_n, unsigned k, uint64_t *top_tids, uint64_t *top_gains);

// A line buffer of `size` bytes: put `text` (what snprintf would write) after `at` bytes. Returns the new text length.
// `*cut` is set when the mark replaced the end.
unsigned xnu_stall_clip(char *buf, unsigned size, unsigned at, const char *text, bool *cut);
// The same for a snprintf that returned `wrote` (a negative value is an encoding error).
unsigned xnu_stall_clip_wrote(char *buf, unsigned size, unsigned at, int wrote);

// A line buffer of `size` bytes: put `text` (what snprintf would write) after `at` bytes. Returns the new text length;
// `*cut` is set when the mark replaced the end.
unsigned xnu_stall_clip(char *buf, unsigned size, unsigned at, const char *text, bool *cut);
// The same for a snprintf that returned `wrote` (a negative value is an encoding error).
unsigned xnu_stall_clip_wrote(char *buf, unsigned size, unsigned at, int wrote);

#ifdef __cplusplus
}
#endif

#endif  // SWITCH_XNU_STALL_HARNESS_H
