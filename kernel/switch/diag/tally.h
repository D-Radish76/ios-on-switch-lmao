// SPDX-License-Identifier: GPL-2.0-only
/*
 * SwitchTally's decisions (tally.c), as pure functions the host tests run: what a run's process exits and crashes add
 * up to, kept per process name and per fault, and the two strip pages that show it (status.h's lines are page 1).
 *
 * The counters in status.h say how many processes exited or crashed. This says which: the exits and crashes of each
 * name, the first crash, the fault most crashes share and how many names share it, the last crash, and the last exits of
 * backboardd and SpringBoard. Nothing here decides anything; it only keeps what the exit hook saw.
 */
#ifndef SWITCH_DIAG_TALLY_H
#define SWITCH_DIAG_TALLY_H

#include "status.h"

#define SWITCH_TALLY_NAMES      16u
#define SWITCH_TALLY_SIGNATURES 8u
#define SWITCH_TALLY_HISTORY    3u
#define SWITCH_TALLY_WATCHED    2u /* backboardd, SpringBoard: the two the GUI needs */
#define SWITCH_TALLY_ADDRESS    0x00007fffffffffffull /* pc and lr without pointer authentication bits */

/* What the crash hook read of the faulting thread; `regs` is false when its registers were not readable. */
struct switch_tally_fault {
    bool regs;
    int32_t signal, exception;
    int64_t code;
    uint64_t pc, lr, far;
    uint32_t esr;
    uint32_t slide; /* of the shared cache: pc and lr in it are this far above the addresses `ipsw dyld a2s` takes */
};

struct switch_tally_event {
    bool used, crash;
    uint32_t seq; /* the exit's number among all exits */
    uint64_t at_ms;
    char name[SWITCH_STATUS_COMM + 1];
    int32_t pid, signal, code;
    struct switch_tally_fault fault;
};

struct switch_tally_name {
    char name[SWITCH_STATUS_COMM + 1];
    uint32_t exits, crashes;
    int32_t last_signal, last_code;
};

struct switch_tally_signature {
    struct switch_tally_fault fault; /* of the first crash that had it */
    uint32_t count;
    uint32_t names; /* one bit per name slot: how many different processes crashed this way */
    char first_name[SWITCH_STATUS_COMM + 1];
};

struct switch_tally_watch {
    uint32_t exits, crashes;
    struct switch_tally_event latest[SWITCH_TALLY_HISTORY]; /* newest first */
};

struct switch_tally {
    uint32_t exits, crashes;
    uint32_t slide; /* of the last crash that had registers */
    uint32_t other_exits, other_crashes, other_signatures; /* what did not fit the tables */
    unsigned int used_names, used_signatures;
    struct switch_tally_name names[SWITCH_TALLY_NAMES];
    struct switch_tally_signature signatures[SWITCH_TALLY_SIGNATURES];
    struct switch_tally_event first, last; /* crashes */
    struct switch_tally_watch watch[SWITCH_TALLY_WATCHED];
};

/* tally.c (debug kernels): the process exit and crash hooks add to one tally under a spin lock; the strip copies it. */
void switch_tally_note_exit(const char *name, int pid, int signal, int code);
/* `regs` is pc, lr, far, esr and the shared cache's slide of the faulting thread, or NULL when its registers were not readable. */
void switch_tally_note_crash(const char *name, int pid, int signal, int exception, int64_t code, const uint64_t *regs);
void switch_tally_snapshot(struct switch_tally *out);

static inline void switch_tally_copy_name(char out[SWITCH_STATUS_COMM + 1], const char *name)
{
    size_t i = 0;

    for (; name[i] != 0 && i < SWITCH_STATUS_COMM; i++) {
        out[i] = name[i];
    }
    out[i] = 0;
}

/* The slot of a name, SWITCH_TALLY_NAMES when it has none and the table is full. */
static inline unsigned int switch_tally_slot(struct switch_tally *l, const char *name, bool add)
{
    char key[SWITCH_STATUS_COMM + 1];

    switch_tally_copy_name(key, name);
    for (unsigned int s = 0; s < l->used_names; s++) {
        if (strcmp(l->names[s].name, key) == 0) {
            return s;
        }
    }
    if (!add || l->used_names == SWITCH_TALLY_NAMES) {
        return SWITCH_TALLY_NAMES;
    }
    switch_tally_copy_name(l->names[l->used_names].name, key);
    return l->used_names++;
}

/* 0 backboardd, 1 SpringBoard, SWITCH_TALLY_WATCHED for the rest. */
static inline unsigned int switch_tally_watched(const char *name)
{
    const unsigned int slot = switch_status_slot(name);

    return slot == SWITCH_STATUS_BACKBOARDD ? 0u : slot == SWITCH_STATUS_SPRINGBOARD ? 1u : SWITCH_TALLY_WATCHED;
}

static inline void switch_tally_exit(struct switch_tally *l, const char *name, int32_t pid, int32_t signal,
                                      int32_t code, uint64_t at_ms)
{
    const unsigned int slot = switch_tally_slot(l, name, true);
    const unsigned int watched = switch_tally_watched(name);

    l->exits++;
    if (slot == SWITCH_TALLY_NAMES) {
        l->other_exits++;
    } else {
        l->names[slot].exits++;
        l->names[slot].last_signal = signal;
        l->names[slot].last_code = code;
    }
    if (watched != SWITCH_TALLY_WATCHED) {
        struct switch_tally_watch *w = &l->watch[watched];
        struct switch_tally_event event = {.used = true, .seq = l->exits, .at_ms = at_ms, .pid = pid,
                                            .signal = signal, .code = code};

        switch_tally_copy_name(event.name, name);
        for (unsigned int i = SWITCH_TALLY_HISTORY - 1; i != 0; i--) {
            w->latest[i] = w->latest[i - 1];
        }
        w->latest[0] = event;
        w->exits++;
    }
}

static inline bool switch_tally_same_fault(const struct switch_tally_fault *a, const struct switch_tally_fault *b)
{
    return a->regs == b->regs && a->signal == b->signal && a->exception == b->exception && a->pc == b->pc;
}

/* The exit hook ran first for this process, so its exit is already counted; this adds what the fault was. */
static inline void switch_tally_crash(struct switch_tally *l, const char *name, int32_t pid,
                                       const struct switch_tally_fault *fault, uint64_t at_ms)
{
    const unsigned int slot = switch_tally_slot(l, name, true);
    const unsigned int watched = switch_tally_watched(name);
    struct switch_tally_event event = {.used = true, .crash = true, .seq = l->exits, .at_ms = at_ms, .pid = pid,
                                        .signal = fault->signal, .fault = *fault};
    struct switch_tally_signature *sig = NULL;

    switch_tally_copy_name(event.name, name);
    l->crashes++;
    if (fault->regs) {
        l->slide = fault->slide;
    }
    if (slot == SWITCH_TALLY_NAMES) {
        l->other_crashes++;
    } else {
        l->names[slot].crashes++;
    }
    for (unsigned int i = 0; i < l->used_signatures && sig == NULL; i++) {
        if (switch_tally_same_fault(&l->signatures[i].fault, fault)) {
            sig = &l->signatures[i];
        }
    }
    if (sig == NULL && l->used_signatures < SWITCH_TALLY_SIGNATURES) {
        sig = &l->signatures[l->used_signatures++];
        sig->fault = *fault;
        switch_tally_copy_name(sig->first_name, name);
    }
    if (sig == NULL) {
        l->other_signatures++;
    } else {
        sig->count++;
        if (slot != SWITCH_TALLY_NAMES) {
            sig->names |= 1u << slot;
        }
    }
    if (!l->first.used) {
        l->first = event;
    }
    l->last = event;
    if (watched != SWITCH_TALLY_WATCHED) {
        struct switch_tally_watch *w = &l->watch[watched];

        w->crashes++;
        if (w->latest[0].used && w->latest[0].pid == pid) {
            w->latest[0].crash = true;
            w->latest[0].fault = *fault;
        }
    }
}

/* The signature most crashes share (the first one on a tie), or NULL before a crash. */
static inline const struct switch_tally_signature *switch_tally_top(const struct switch_tally *l)
{
    const struct switch_tally_signature *top = NULL;

    for (unsigned int i = 0; i < l->used_signatures; i++) {
        if (top == NULL || l->signatures[i].count > top->count) {
            top = &l->signatures[i];
        }
    }
    return top;
}

static inline unsigned int switch_tally_bits(uint32_t v)
{
    unsigned int n = 0;

    for (; v != 0; v &= v - 1) {
        n++;
    }
    return n;
}

static inline void switch_tally_put_fault(struct switch_status_text *t, const struct switch_tally_fault *f)
{
    switch_status_str(t, " S");
    switch_status_dec(t, (uint64_t)f->signal);
    switch_status_str(t, " E");
    switch_status_dec(t, (uint64_t)f->exception);
    switch_status_str(t, " C");
    switch_status_hexc(t, (uint64_t)f->code);
    if (!f->regs) {
        switch_status_str(t, " NO REGISTERS");
        return;
    }
    switch_status_str(t, " PC ");
    switch_status_hexc(t, f->pc & SWITCH_TALLY_ADDRESS);
    switch_status_str(t, " LR ");
    switch_status_hexc(t, f->lr & SWITCH_TALLY_ADDRESS);
    switch_status_str(t, " ESR ");
    switch_status_hexc(t, f->esr);
    switch_status_str(t, " FAR ");
    switch_status_hexc(t, f->far);
}

static inline void switch_tally_put_event(struct switch_status_text *t, const char *label,
                                           const struct switch_tally_event *e)
{
    switch_status_str(t, label);
    if (!e->used) {
        switch_status_str(t, " NONE");
        return;
    }
    switch_status_str(t, " ");
    switch_status_dec(t, e->at_ms / 1000u);
    switch_status_str(t, "S ");
    switch_status_str(t, e->name);
    switch_status_str(t, " ");
    switch_status_dec(t, (uint64_t)e->pid);
    if (e->crash) {
        switch_tally_put_fault(t, &e->fault);
    } else if (e->signal != 0) {
        switch_status_str(t, " S");
        switch_status_dec(t, (uint64_t)e->signal);
    } else {
        switch_status_str(t, " X");
        switch_status_dec(t, (uint64_t)e->code);
    }
}

/* Name cells ordered by crashes, then exits, packed two spaces apart over lines 1 to 3 of page 2. */
static inline void switch_tally_put_names(struct switch_status_text lines[SWITCH_STATUS_LINES],
                                           const struct switch_tally *l)
{
    bool taken[SWITCH_TALLY_NAMES] = {false};
    unsigned int line = 1;

    for (unsigned int n = 0; n < l->used_names; n++) {
        unsigned int best = SWITCH_TALLY_NAMES;
        struct switch_status_text cell = {.at = 0};

        for (unsigned int s = 0; s < l->used_names; s++) {
            if (!taken[s] && (best == SWITCH_TALLY_NAMES || l->names[s].crashes > l->names[best].crashes ||
                              (l->names[s].crashes == l->names[best].crashes &&
                               l->names[s].exits > l->names[best].exits))) {
                best = s;
            }
        }
        taken[best] = true;
        switch_status_str(&cell, l->names[best].name);
        switch_status_str(&cell, " E");
        switch_status_dec(&cell, l->names[best].exits);
        switch_status_str(&cell, " C");
        switch_status_dec(&cell, l->names[best].crashes);
        switch_status_str(&cell, l->names[best].last_signal != 0 ? " S" : " X");
        switch_status_dec(&cell, (uint64_t)(l->names[best].last_signal != 0 ? l->names[best].last_signal
                                                                              : l->names[best].last_code));
        if (lines[line].at != 0 && lines[line].at + 2 + cell.at > SWITCH_STATUS_COLUMNS) {
            if (line == SWITCH_STATUS_PROC_LINES) {
                break;
            }
            line++;
        }
        if (lines[line].at != 0) {
            switch_status_str(&lines[line], "  ");
        }
        if (lines[line].at + cell.at <= SWITCH_STATUS_COLUMNS) {
            switch_status_str(&lines[line], cell.text);
        }
    }
}

/*
 * Pages 2 and 3 of the strip (`page` is 1 or 2). Page 2: the totals, each name's exits and crashes with how its last exit
 * ended, then the first crash, the fault most crashes share and the last crash. Page 3: backboardd's and SpringBoard's
 * exits and their last two ends, with the fault when it was a crash.
 */
static inline void switch_tally_page(struct switch_status_text lines[SWITCH_STATUS_LINES], unsigned int page,
                                      const struct switch_tally *l, const int32_t watched_pid[SWITCH_TALLY_WATCHED])
{
    static const char *const watched_names[SWITCH_TALLY_WATCHED] = {"BACKBOARDD", "SPRINGBOARD"};

    for (unsigned int i = 0; i < SWITCH_STATUS_LINES; i++) {
        lines[i] = (struct switch_status_text){.at = 0};
    }
    if (page == 1) {
        const struct switch_tally_signature *top = switch_tally_top(l);

        switch_status_str(&lines[0], "CRASH ");
        switch_status_dec(&lines[0], l->crashes);
        switch_status_str(&lines[0], " EXIT ");
        switch_status_dec(&lines[0], l->exits);
        switch_status_str(&lines[0], " NAMES ");
        switch_status_dec(&lines[0], l->used_names);
        if (l->slide != 0) {
            switch_status_str(&lines[0], " SLIDE ");
            switch_status_hexc(&lines[0], l->slide);
        }
        if (l->other_exits != 0) {
            switch_status_str(&lines[0], " UNLISTED E");
            switch_status_dec(&lines[0], l->other_exits);
            switch_status_str(&lines[0], " C");
            switch_status_dec(&lines[0], l->other_crashes);
        }
        switch_status_str(&lines[0], " P2/3");
        switch_tally_put_names(lines, l);
        switch_tally_put_event(&lines[4], "FIRST", &l->first);
        if (top == NULL) {
            switch_status_str(&lines[5], "TOP NONE");
        } else {
            switch_status_str(&lines[5], "TOP X");
            switch_status_dec(&lines[5], top->count);
            switch_status_str(&lines[5], " NAMES ");
            switch_status_dec(&lines[5], switch_tally_bits(top->names));
            switch_status_str(&lines[5], " ");
            switch_status_str(&lines[5], top->first_name);
            switch_tally_put_fault(&lines[5], &top->fault);
            if (l->other_signatures != 0) {
                switch_status_str(&lines[5], " MORE ");
                switch_status_dec(&lines[5], l->other_signatures);
            }
        }
        switch_tally_put_event(&lines[6], "LAST", &l->last);
        return;
    }
    switch_status_str(&lines[0], "BACKBOARDD AND SPRINGBOARD EXITS P3/3");
    for (unsigned int w = 0; w < SWITCH_TALLY_WATCHED; w++) {
        const struct switch_tally_watch *watch = &l->watch[w];
        struct switch_status_text *head = &lines[1 + 3 * w];

        switch_status_str(head, watched_names[w]);
        if (watched_pid[w] != 0) {
            switch_status_str(head, " PID ");
            switch_status_dec(head, (uint64_t)watched_pid[w]);
        } else {
            switch_status_str(head, " NOT RUNNING");
        }
        switch_status_str(head, " EXITS ");
        switch_status_dec(head, watch->exits);
        switch_status_str(head, " CRASHES ");
        switch_status_dec(head, watch->crashes);
        for (unsigned int i = 0; i < 2; i++) {
            switch_tally_put_event(&lines[2 + 3 * w + i], i == 0 ? "NEWEST" : "BEFORE", &watch->latest[i]);
        }
    }
}

#endif /* SWITCH_DIAG_TALLY_H */
