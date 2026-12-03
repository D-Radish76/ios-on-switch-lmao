#include "xnu_stall_harness.h"

#include <stdio.h>
#include <stdlib.h>

#include "switch_stall.h"

static struct switch_stall_episode episode;

static struct switch_stall_sample convert(const struct xnu_stall_sample *s, uint64_t threshold)
{
    struct switch_stall_sample out = {
        .waiting = s->waiting,
        .runnable = s->runnable,
        .running = s->running,
        .run_loop_idle = s->run_loop_idle,
        .now = s->now,
        .last_run = s->last_run,
        .made_runnable = s->made_runnable,
        .threshold = threshold,
    };
    return out;
}

uint64_t xnu_stall_threshold_ns(void)
{
    return SWITCH_STALL_NS;
}

uint64_t xnu_stall_not_runnable(void)
{
    return SWITCH_STALL_NOT_RUNNABLE;
}

int xnu_stall_kind(const struct xnu_stall_sample *s, uint64_t threshold)
{
    const struct switch_stall_sample sample = convert(s, threshold);
    return (int)switch_stall_kind(&sample);
}

void xnu_stall_reset(void)
{
    const struct switch_stall_episode none = {0};
    episode = none;
}

int xnu_stall_step(const struct xnu_stall_sample *s, uint64_t threshold)
{
    const struct switch_stall_sample sample = convert(s, threshold);
    return (int)switch_stall_step(&episode, &sample);
}

static struct switch_stall_idle idle_state;

void xnu_stall_idle_reset(void)
{
    const struct switch_stall_idle none = {0};
    idle_state = none;
}

int xnu_stall_idle_due(const struct xnu_stall_sample *s, uint64_t idle_after, uint64_t repeat_every)
{
    const struct switch_stall_sample sample = convert(s, 0);
    return switch_stall_idle_due(&idle_state, &sample, idle_after, repeat_every);
}

uint64_t xnu_stall_idle_ns(void)
{
    return SWITCH_STALL_IDLE_NS;
}

uint64_t xnu_stall_idle_repeat_ns(void)
{
    return SWITCH_STALL_IDLE_REPEAT_NS;
}

int xnu_stall_chain_check(const uint64_t *visited, unsigned count, uint64_t next)
{
    return (int)switch_stall_chain_check(visited, count, next);
}

unsigned xnu_stall_chain_hops(void)
{
    return SWITCH_STALL_CHAIN_HOPS;
}

uint64_t xnu_stall_since(void)
{
    return episode.since;
}

int xnu_stall_episode_kind(void)
{
    return (int)episode.kind;
}

const char *xnu_stall_wait_name(unsigned hint)
{
    return switch_stall_wait_name(hint);
}

unsigned xnu_stall_wait_names(void)
{
    return SWITCH_STALL_WAIT_NAMES;
}

unsigned xnu_stall_most(const uint64_t *tids, const uint64_t *cpus, unsigned n, bool complete, const uint64_t *now_tids,
                        const uint64_t *now_cpus, unsigned now_n, unsigned k, uint64_t *top_tids, uint64_t *top_gains)
{
    struct switch_stall_used seen[64];
    struct switch_stall_top top[8] = {{0}};
    unsigned entered = 0;

    for (unsigned i = 0; i < n; i++) {
        seen[i].tid = tids[i];
        seen[i].cpu = cpus[i];
    }
    qsort(seen, n, sizeof(seen[0]), switch_stall_used_cmp);
    for (unsigned i = 0; i < now_n; i++) {
        const struct switch_stall_top e = {
            .tid = now_tids[i],
            .cpu = switch_stall_gained(seen, n, complete, now_tids[i], now_cpus[i]),
            .ref = &seen[0],
        };
        switch_stall_rank(top, k, e);
    }
    for (unsigned i = 0; i < k; i++) {
        top_tids[i] = top[i].ref != NULL ? top[i].tid : 0;
        top_gains[i] = top[i].ref != NULL ? top[i].cpu : 0;
        if (top[i].ref != NULL) {
            entered++;
        }
    }
    return entered;
}

int xnu_stall_user_where(uint64_t pc, uint64_t sr_base, uint64_t sr_size, uint64_t sr_slide, uint64_t header,
                         uint64_t *value)
{
    return (int)switch_stall_user_where(pc, sr_base, sr_size, sr_slide, header, value);
}

struct memory {
    const struct xnu_stall_record *records;
    unsigned n;
};

static bool read_model(void *ctx, uint64_t addr, uint64_t record[2])
{
    const struct memory *m = ctx;

    for (unsigned i = 0; i < m->n; i++) {
        if (m->records[i].addr == addr) {
            record[0] = m->records[i].next;
            record[1] = m->records[i].ret;
            return true;
        }
    }
    return false;
}

unsigned xnu_stall_walk(const struct xnu_stall_record *memory, unsigned n, uint64_t fp, unsigned max, uint64_t *rets,
                        int *end)
{
    struct memory m = {memory, n};
    struct switch_stall_walk w = {.fp = fp};
    unsigned count = 0;

    while (count < max && switch_stall_walk_step(&w, read_model, &m, &rets[count])) {
        count++;
    }
    *end = (int)w.end;
    return count;
}

unsigned xnu_stall_walk_reference(const struct xnu_stall_record *memory, unsigned n, uint64_t fp, unsigned max,
                                  uint64_t *rets)
{
    struct memory m = {memory, n};
    unsigned count = 0;

    for (unsigned i = 0; i < max && fp != 0 && (fp & 7) == 0; i++) {
        uint64_t frame[2];

        if (!read_model(&m, fp, frame) || frame[1] == 0) {
            break;
        }
        rets[count++] = frame[1];
        if (frame[0] <= fp) {
            break;
        }
        fp = frame[0];
    }
    return count;
}

const char *xnu_stall_walk_end_name(int end)
{
    return switch_stall_walk_end_name((enum switch_stall_walk_end)end);
}

bool xnu_stall_walk_odd(int end)
{
    return switch_stall_walk_odd((enum switch_stall_walk_end)end);
}

const char *xnu_stall_sync_link_name(unsigned state)
{
    return switch_stall_sync_link_name(state);
}

int xnu_stall_receiver_kind(bool active, bool in_space, bool in_transit, bool in_limbo, bool kernel_space,
                            bool reply_space, bool has_task)
{
    struct switch_stall_port_facts f = {active, in_space, in_transit, in_limbo, kernel_space, reply_space, has_task};

    return (int)switch_stall_receiver_kind(&f);
}

const char *xnu_stall_receiver_name(int kind)
{
    return switch_stall_receiver_name((enum switch_stall_receiver)kind);
}

unsigned xnu_stall_clip(char *buf, unsigned size, unsigned at, const char *text, bool *cut)
{
    size_t pos = at;
    const int wrote = snprintf(buf + at, size - at, "%s", text);

    switch_stall_clip(buf, size, &pos, wrote);
    *cut = pos == size;
    return (unsigned)pos;
}

unsigned xnu_stall_clip_wrote(char *buf, unsigned size, unsigned at, int wrote)
{
    size_t pos = at;

    switch_stall_clip(buf, size, &pos, wrote);
    return (unsigned)pos;
}
