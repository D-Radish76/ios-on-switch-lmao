// SPDX-License-Identifier: GPL-2.0-only
/*
 * The body of a SwitchSave record (save.h has the rest): the text lines a slot carries after its header, as pure functions the
 * host tests run. Lines are appended whole into a bounded buffer; a line that does not fit ends the body and marks it cut.
 */
#ifndef SWITCH_DIAG_SAVE_BODY_H
#define SWITCH_DIAG_SAVE_BODY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "status.h"
#include "tally.h"

#define SWITCH_SAVE_STALL_LINES  5u
#define SWITCH_SAVE_STALL_BYTES  600u

/* A bounded body: lines are appended whole, and a line that does not fit is left out and marks the body cut. */
struct switch_save_body {
    char *text;
    uint32_t cap, at;
    bool cut;
};

static inline void switch_save_line(struct switch_save_body *b, const char *line)
{
    const size_t n = strlen(line);

    if (b->cut || n + 1u > b->cap - b->at) {
        b->cut = true;
        return;
    }
    memcpy(b->text + b->at, line, n);
    b->at += (uint32_t)n;
    b->text[b->at++] = '\n';
}

static inline void switch_save_text_line(struct switch_save_body *b, const struct switch_status_text *t)
{
    switch_save_line(b, t->text);
}

/* What SwitchProc last saw of a process: its CPU time, and the interval since the round before when there was one. */
#define SWITCH_SAVE_PROCS     6u
#define SWITCH_SAVE_PROC_NAME 16u

struct switch_save_proc {
    char name[SWITCH_SAVE_PROC_NAME];
    int32_t pid;
    bool known;
    uint64_t cpu_ms, delta_ms, span_ms;
};

/* One row per process name: a round of the same name replaces its row; a seventh name is dropped. */
static inline void switch_save_proc_put(struct switch_save_proc rows[SWITCH_SAVE_PROCS], unsigned int *count,
                                        const char *name, int32_t pid, bool known, uint64_t cpu_ms, uint64_t delta_ms,
                                        uint64_t span_ms)
{
    unsigned int at = *count;

    for (unsigned int i = 0; i < *count; i++) {
        if (strncmp(rows[i].name, name, SWITCH_SAVE_PROC_NAME - 1u) == 0) {
            at = i;
            break;
        }
    }
    if (at >= SWITCH_SAVE_PROCS) {
        return;
    }
    memset(&rows[at], 0, sizeof(rows[at]));
    strncpy(rows[at].name, name, SWITCH_SAVE_PROC_NAME - 1u);
    rows[at].pid = pid;
    rows[at].known = known;
    rows[at].cpu_ms = cpu_ms;
    rows[at].delta_ms = delta_ms;
    rows[at].span_ms = span_ms;
    if (at == *count) {
        (*count)++;
    }
}

/* What the look reads off the machine: the card's counters and why the display wants its frame end interrupt. */
struct switch_save_machine {
    bool sd_known;
    uint64_t sd_requests, sd_mib, sd_busy_ms, sd_wall_ms, sd_max_latency_us, sd_errors;
    bool display_known;
    uint32_t frame_end_why;
};

/*
 * The body of a record: the strip's three pages as the strip shows them, then what the screen has no room for: every name's
 * exits and crashes with how its last exit ended, every fault signature (a line for the count and one for the fault), the
 * crash and exit totals the table could not hold, and the last stall lines, oldest first.
 */
struct switch_save_view {
    const struct switch_status_text (*pages)[SWITCH_STATUS_LINES];
    const struct switch_tally *tally;
    const char (*stall)[SWITCH_SAVE_STALL_BYTES];
    unsigned int stalls;
    const struct switch_save_machine *machine; /* NULL: no LOAD lines */
    const struct switch_save_proc *procs;
    unsigned int nprocs;
};

/* The LOAD lines: SwitchProc's CPU times, the card's counters, the display's frame end reasons. */
static inline void switch_save_compose_load(struct switch_save_body *b, const struct switch_save_view *v)
{
    struct switch_status_text t;

    if (v->machine == NULL) {
        return;
    }
    switch_save_line(b, "LOAD");
    for (unsigned int i = 0; i < v->nprocs && i < SWITCH_SAVE_PROCS; i++) {
        const struct switch_save_proc *p = &v->procs[i];

        t = (struct switch_status_text){.at = 0};
        switch_status_str(&t, "PROC ");
        switch_status_str(&t, p->name);
        switch_status_str(&t, " ");
        switch_status_dec(&t, (uint64_t)(p->pid < 0 ? 0 : p->pid));
        switch_status_str(&t, " CPU ");
        switch_status_dec(&t, p->cpu_ms);
        if (p->known) {
            switch_status_str(&t, " MS +");
            switch_status_dec(&t, p->delta_ms);
            switch_status_str(&t, " IN ");
            switch_status_dec(&t, p->span_ms);
        } else {
            switch_status_str(&t, " FIRST");
        }
        switch_status_str(&t, " MS");
        switch_save_text_line(b, &t);
    }
    t = (struct switch_status_text){.at = 0};
    if (v->machine->sd_known) {
        switch_status_str(&t, "SD RQ ");
        switch_status_dec(&t, v->machine->sd_requests);
        switch_status_str(&t, " MIB ");
        switch_status_dec(&t, v->machine->sd_mib);
        switch_status_str(&t, " BUSY ");
        switch_status_dec(&t, v->machine->sd_busy_ms);
        switch_status_str(&t, " OF ");
        switch_status_dec(&t, v->machine->sd_wall_ms);
        switch_status_str(&t, " MS MAXLAT ");
        switch_status_dec(&t, v->machine->sd_max_latency_us);
        switch_status_str(&t, " US ERR ");
        switch_status_dec(&t, v->machine->sd_errors);
    } else {
        switch_status_str(&t, "SD NONE");
    }
    switch_save_text_line(b, &t);
    t = (struct switch_status_text){.at = 0};
    if (v->machine->display_known) {
        switch_status_str(&t, "FEWHY ");
        switch_status_dec(&t, v->machine->frame_end_why);
    } else {
        switch_status_str(&t, "FEWHY NONE");
    }
    switch_save_text_line(b, &t);
}

static inline void switch_save_compose(struct switch_save_body *b, const struct switch_save_view *v)
{
    struct switch_status_text t;

    for (unsigned int page = 0; page < SWITCH_STATUS_PAGES; page++) {
        t = (struct switch_status_text){.at = 0};
        switch_status_str(&t, "PAGE ");
        switch_status_dec(&t, page + 1u);
        switch_save_text_line(b, &t);
        for (unsigned int i = 0; i < SWITCH_STATUS_LINES; i++) {
            switch_save_text_line(b, &v->pages[page][i]);
        }
    }
    switch_save_compose_load(b, v);
    switch_save_line(b, "NAMES");
    for (unsigned int n = 0; n < v->tally->used_names; n++) {
        const struct switch_tally_name *name = &v->tally->names[n];

        t = (struct switch_status_text){.at = 0};
        switch_status_str(&t, name->name);
        switch_status_str(&t, " E");
        switch_status_dec(&t, name->exits);
        switch_status_str(&t, " C");
        switch_status_dec(&t, name->crashes);
        switch_status_str(&t, name->last_signal != 0 ? " S" : " X");
        switch_status_dec(&t, (uint64_t)(name->last_signal != 0 ? name->last_signal : name->last_code));
        switch_save_text_line(b, &t);
    }
    t = (struct switch_status_text){.at = 0};
    switch_status_str(&t, "UNLISTED EXIT ");
    switch_status_dec(&t, v->tally->other_exits);
    switch_status_str(&t, " CRASH ");
    switch_status_dec(&t, v->tally->other_crashes);
    switch_status_str(&t, " SIGNATURES ");
    switch_status_dec(&t, v->tally->other_signatures);
    switch_save_text_line(b, &t);
    switch_save_line(b, "SIGNATURES");
    for (unsigned int s = 0; s < v->tally->used_signatures; s++) {
        const struct switch_tally_signature *sig = &v->tally->signatures[s];

        t = (struct switch_status_text){.at = 0};
        switch_status_str(&t, "X");
        switch_status_dec(&t, sig->count);
        switch_status_str(&t, " NAMES ");
        switch_status_dec(&t, switch_tally_bits(sig->names));
        switch_status_str(&t, " FIRST ");
        switch_status_str(&t, sig->first_name);
        switch_save_text_line(b, &t);
        t = (struct switch_status_text){.at = 0};
        switch_status_str(&t, " ");
        switch_tally_put_fault(&t, &sig->fault);
        switch_save_text_line(b, &t);
    }
    switch_save_line(b, "STALL");
    for (unsigned int i = 0; i < v->stalls && i < SWITCH_SAVE_STALL_LINES; i++) {
        switch_save_line(b, v->stall[i]);
    }
}

#endif /* SWITCH_DIAG_SAVE_BODY_H */
