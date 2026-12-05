#include "xnu_status_harness.h"

#include "switch_status.h"

static struct switch_status_proc table[SWITCH_STATUS_PROCS];

struct xnu_status_limits xnu_status_limits_get(void)
{
    return (struct xnu_status_limits){
        SWITCH_STATUS_PROCS, SWITCH_STATUS_LINES,         SWITCH_STATUS_COLUMNS, SWITCH_STATUS_COMM,
        SWITCH_STATUS_PERIOD_NS, SWITCH_STATUS_AFTER_BOOT_NS, SWITCH_STATUS_STALE_MS,
    };
}

unsigned xnu_status_slot(const char *name)
{
    return switch_status_slot(name);
}

const char *xnu_status_label(unsigned slot)
{
    return switch_status_labels[slot];
}

void xnu_status_reset(void)
{
    for (unsigned i = 0; i < SWITCH_STATUS_PROCS; i++) {
        table[i] = (struct switch_status_proc){0};
    }
}

void xnu_status_note(unsigned slot, int pid, uint32_t threads, uint32_t running, uint32_t blocked, uint64_t cpu_ns)
{
    switch_status_note(&table[slot], pid, threads, running, blocked, cpu_ns);
}

uint64_t xnu_status_delta_ns(unsigned slot)
{
    return table[slot].delta_ns;
}

bool xnu_status_due(uint64_t now_ns, uint64_t last_ns)
{
    return switch_status_due(now_ns, last_ns);
}

bool xnu_status_strip_on(uint64_t now_ns, uint64_t boot_ns)
{
    return switch_status_strip_on(now_ns, boot_ns);
}

void xnu_status_lines(const struct xnu_status_view *v, char out[][XNU_STATUS_TEXT])
{
    struct switch_status_text lines[SWITCH_STATUS_LINES];
    const struct switch_status_view view = {
        .uptime_ns = v->uptime_ns,
        .ticks = v->ticks,
        .fan = v->fan,
        .read_ever = v->read_ever,
        .soc_mc = v->soc_mc,
        .max_mc = v->max_mc,
        .pwm = v->pwm,
        .read_age_ms = v->read_age_ms,
        .boot_complete = v->boot_complete,
        .crashes = v->crashes,
        .crashed = v->crashed,
        .exits = v->exits,
        .exited = v->exited,
        .exited_pid = v->exited_pid,
        .exited_signal = v->exited_signal,
        .exited_code = v->exited_code,
        .display_owned = v->display_owned,
        .frames = v->frames,
        .display = {.known = v->display_known,
                    .frame_ends = v->frame_ends,
                    .swizzled = v->swizzled,
                    .swaps = v->swaps,
                    .presents = v->presents,
                    .direct = v->direct,
                    .gpu = v->gpu,
                    .bytes = v->bytes,
                    .underflows = v->underflows,
                    .rejected = v->rejected,
                    .refused = v->refused,
                    .hw_rotate = v->hw_rotate,
                    .rotated = v->rotated,
                    .double_buffered = v->double_buffered,
                    .direct_on = v->direct_on},
        .others = v->others,
        .previous = v->previous,
        .previous_code = v->previous_code,
        .previous_count = v->previous_count,
        .event = v->event,
    };

    switch_status_lines(lines, &view, table);
    for (unsigned i = 0; i < SWITCH_STATUS_LINES; i++) {
        for (unsigned c = 0; c <= lines[i].at; c++) {
            out[i][c] = lines[i].text[c];
        }
    }
}

static struct switch_status_text other;

void xnu_status_other_reset(void)
{
    other = (struct switch_status_text){.at = 0};
}

bool xnu_status_other_add(int pid, const char *name)
{
    return switch_status_other_add(&other, pid, name);
}

const char *xnu_status_other_text(void)
{
    return other.text;
}
