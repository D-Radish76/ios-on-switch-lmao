// SPDX-License-Identifier: GPL-2.0-only
/*
 * SwitchStatus's decisions (status.c), as pure functions the host tests run: which processes the panel follows, how a
 * process's threads add up, and the seven lines of text the panel holds. The panel is what a real device shows when
 * nothing can read the unified log (diagnostics/switch/SwitchBootTrace.c draws it).
 *
 * The characters are the ones the diagnostic font has (SwitchDiagDisplay.h): no plus, comma or percent sign.
 */
#ifndef SWITCH_DIAG_STATUS_H
#define SWITCH_DIAG_STATUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SWITCH_STATUS_PROCS          7u
#define SWITCH_STATUS_LINES          7u
#define SWITCH_STATUS_PAGES          3u /* the strip shows one page for SWITCH_STATUS_PAGE_LOOKS looks, then the next */
#define SWITCH_STATUS_PAGE_LOOKS     3u
#define SWITCH_STATUS_PROC_LINES     3u /* lines 1 to 3 */
#define SWITCH_STATUS_LINE_DISPLAY   4u
#define SWITCH_STATUS_LINE_OTHER     5u
#define SWITCH_STATUS_LINE_EVENT     6u
#define SWITCH_STATUS_COLUMNS        100u /* the font's 104 columns, less a margin */
#define SWITCH_STATUS_PERIOD_NS      2000000000ull
#define SWITCH_STATUS_THREADS        96u
#define SWITCH_STATUS_STALE_MS       3000u /* the fan service's own stale window */
#define SWITCH_STATUS_AFTER_BOOT_NS  20000000000ull /* the strip over the GUI goes this long after System Boot Complete */
#define SWITCH_STATUS_COMM           16u            /* MAXCOMLEN: the name a process that set none has */

#define SWITCH_STATUS_BACKBOARDD  1u
#define SWITCH_STATUS_SPRINGBOARD 2u

struct switch_status_name {
    const char *alias;
    unsigned int slot;
};

static const char *const switch_status_labels[SWITCH_STATUS_PROCS] = {
    "LAUNCHD", "BACKBOARDD", "SPRINGBOARD", "DATAMIGRATOR", "MIGRATIONPLUGIN", "LOCATIOND", "LSD",
};

static const struct switch_status_name switch_status_aliases[] = {
    {"launchd", 0},
    {"backboardd", 1},
    {"SpringBoard", 2},
    {"datamigrator", 3},
    {"com.apple.datamigrator", 3},
    {"migrationpluginwrapper", 4},
    {"com.apple.migrationpluginwrapper", 4},
    {"locationd", 5},
    {"lsd", 6},
};

/*
 * The slot of a process name, SWITCH_STATUS_PROCS when it is not one. A process that set no name has its file name cut to
 * SWITCH_STATUS_COMM characters, so a name that long matches an alias that starts with it; a shorter one is the whole alias.
 */
static inline unsigned int switch_status_slot(const char *name)
{
    const size_t len = strlen(name);

    for (size_t i = 0; i < sizeof(switch_status_aliases) / sizeof(switch_status_aliases[0]); i++) {
        const char *alias = switch_status_aliases[i].alias;

        if (strcmp(name, alias) == 0 ||
            (len == SWITCH_STATUS_COMM && strlen(alias) > SWITCH_STATUS_COMM && strncmp(name, alias, len) == 0)) {
            return switch_status_aliases[i].slot;
        }
    }
    return SWITCH_STATUS_PROCS;
}

/* One watched process as the last look found it; pid 0 is not running. */
struct switch_status_proc {
    int pid;
    uint32_t threads, running, blocked; /* running counts runnable threads too; the rest idle in a run loop or park */
    uint64_t cpu_ns;                    /* every thread, since the process started */
    uint64_t delta_ns;                  /* since the look before, 0 at the first */
    bool seen;                          /* looked at before */
};

static inline void switch_status_note(struct switch_status_proc *p, int pid, uint32_t threads, uint32_t running,
                                      uint32_t blocked, uint64_t cpu_ns)
{
    if (pid == 0) {
        *p = (struct switch_status_proc){0};
        return;
    }
    p->delta_ns = (p->seen && p->pid == pid && cpu_ns >= p->cpu_ns) ? cpu_ns - p->cpu_ns : 0;
    p->pid = pid;
    p->threads = threads;
    p->running = running;
    p->blocked = blocked;
    p->cpu_ns = cpu_ns;
    p->seen = true;
}

static inline bool switch_status_due(uint64_t now_ns, uint64_t last_ns)
{
    return last_ns == 0 || now_ns - last_ns >= SWITCH_STATUS_PERIOD_NS;
}

static inline bool switch_status_strip_on(uint64_t now_ns, uint64_t boot_ns)
{
    return boot_ns == 0 || now_ns < boot_ns || now_ns - boot_ns < SWITCH_STATUS_AFTER_BOOT_NS;
}

struct switch_status_text {
    char text[SWITCH_STATUS_COLUMNS + 1];
    unsigned int at;
};

static inline void switch_status_str(struct switch_status_text *t, const char *s)
{
    while (*s != 0 && t->at < SWITCH_STATUS_COLUMNS) {
        t->text[t->at++] = *s++;
    }
    t->text[t->at] = 0;
}

static inline void switch_status_dec(struct switch_status_text *t, uint64_t v)
{
    char digits[20];
    unsigned int n = 0;

    do {
        digits[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v != 0 && n < sizeof(digits));
    while (n != 0 && t->at < SWITCH_STATUS_COLUMNS) {
        t->text[t->at++] = digits[--n];
    }
    t->text[t->at] = 0;
}

static inline void switch_status_hex(struct switch_status_text *t, uint32_t v)
{
    for (int shift = 28; shift >= 0 && t->at < SWITCH_STATUS_COLUMNS; shift -= 4) {
        t->text[t->at++] = "0123456789ABCDEF"[(v >> shift) & 15u];
    }
    t->text[t->at] = 0;
}

/* Hexadecimal without leading zeros: 0 is "0". */
static inline void switch_status_hexc(struct switch_status_text *t, uint64_t v)
{
    unsigned int digits = 1;

    while (digits < 16 && (v >> (4 * digits)) != 0) {
        digits++;
    }
    for (unsigned int i = digits; i != 0 && t->at < SWITCH_STATUS_COLUMNS; i--) {
        t->text[t->at++] = "0123456789ABCDEF"[(v >> (4 * (i - 1))) & 15u];
    }
    t->text[t->at] = 0;
}

/* Millidegrees as 41.2 (a tenth, rounded down); a reading under zero is shown as 0.0. */
static inline void switch_status_temp(struct switch_status_text *t, int32_t millicelsius)
{
    const uint32_t m = millicelsius > 0 ? (uint32_t)millicelsius : 0;

    switch_status_dec(t, m / 1000u);
    switch_status_str(t, ".");
    switch_status_dec(t, m / 100u % 10u);
}

/* What the display driver counted since boot (SwitchBootMark.h's switch_boot_display, as the driver reports it). */
struct switch_status_display {
    bool known;
    uint64_t frame_ends;
    uint32_t swizzled, swaps, presents, direct, gpu, bytes, underflows, rejected, refused;
    bool hw_rotate, rotated, double_buffered, direct_on;
    uint32_t frame_end_why; /* SwitchBootMark.h's bits: why the frame end interrupt is wanted (not on the strip; the saved record has it) */
};

/* What line 0 and lines 4 to 6 say. `fan` is false before the fan service has a reading to show. */
struct switch_status_view {
    uint64_t uptime_ns;
    uint32_t ticks;       /* scheduler maintenance ticks seen: the kernel is alive while it grows */
    bool fan;             /* the fan service started */
    bool read_ever;       /* a TMP451 reading was accepted */
    int32_t soc_mc, max_mc;
    uint32_t pwm;
    uint64_t read_age_ms; /* since the last accepted reading */
    bool boot_complete;
    uint32_t crashes;
    const char *crashed;  /* the last process that crashed, or "" */
    uint32_t exits;       /* processes that exited, of any kind */
    const char *exited;   /* the last one, or "" */
    int exited_pid;
    int exited_signal, exited_code;
    bool display_owned;   /* the display driver scans its own buffer: the loader's framebuffer is not on screen */
    uint32_t frames;      /* frames the display driver laid the strip over */
    struct switch_status_display display;
    const char *others;   /* the line of processes the table does not follow, already composed */
    bool previous;        /* the last boot left a durable mark */
    uint32_t previous_code, previous_count;
    const char *event;    /* the last boot event the kernel named, or "" */
};

static inline void switch_status_summary(struct switch_status_text *t, const struct switch_status_view *v)
{
    switch_status_str(t, "UP ");
    switch_status_dec(t, v->uptime_ns / 1000000000ull);
    switch_status_str(t, "S TICK ");
    switch_status_hex(t, v->ticks);
    if (!v->fan) {
        switch_status_str(t, " FAN NOT STARTED");
    } else if (!v->read_ever) {
        switch_status_str(t, " SOC NO READING PWM ");
        switch_status_dec(t, v->pwm);
    } else {
        switch_status_str(t, " SOC ");
        switch_status_temp(t, v->soc_mc);
        switch_status_str(t, "C MAX ");
        switch_status_temp(t, v->max_mc);
        switch_status_str(t, "C PWM ");
        switch_status_dec(t, v->pwm);
        switch_status_str(t, " READ ");
        switch_status_dec(t, v->read_age_ms / 1000u);
        switch_status_str(t, v->read_age_ms > SWITCH_STATUS_STALE_MS ? "S AGO STALE" : "S AGO");
    }
    switch_status_str(t, v->boot_complete ? " BOOT COMPLETE" : " BOOT NOT COMPLETE");
    switch_status_str(t, " P1/3");
}

/* NAME PID Tn Rn Wn Cn: threads, running or runnable, blocked, and CPU milliseconds since the look before. */
static inline void switch_status_cell(struct switch_status_text *t, unsigned int slot, const struct switch_status_proc *p)
{
    switch_status_str(t, switch_status_labels[slot]);
    if (p->pid == 0) {
        switch_status_str(t, " NONE");
        return;
    }
    switch_status_str(t, " ");
    switch_status_dec(t, (uint64_t)p->pid);
    switch_status_str(t, " T");
    switch_status_dec(t, p->threads);
    switch_status_str(t, " R");
    switch_status_dec(t, p->running);
    switch_status_str(t, " W");
    switch_status_dec(t, p->blocked);
    switch_status_str(t, " C");
    switch_status_dec(t, p->delta_ns / 1000000ull);
}

#define SWITCH_STATUS_OTHER_NAME 12u

/* "OTHER" then pid and name of each process the table does not follow; false for one that does not fit the columns. */
static inline bool switch_status_other_add(struct switch_status_text *t, int pid, const char *name)
{
    struct switch_status_text item = {.at = 0};

    switch_status_dec(&item, (uint64_t)pid);
    switch_status_str(&item, " ");
    for (unsigned int i = 0; name[i] != 0 && i < SWITCH_STATUS_OTHER_NAME; i++) {
        item.text[item.at++] = name[i];
    }
    item.text[item.at] = 0;
    if (t->at == 0) {
        switch_status_str(t, "OTHER");
    }
    if (t->at + 1 + item.at > SWITCH_STATUS_COLUMNS) {
        return false;
    }
    switch_status_str(t, " ");
    switch_status_str(t, item.text);
    return true;
}

static inline void switch_status_display_line(struct switch_status_text *t, const struct switch_status_view *v)
{
    const struct switch_status_display *d = &v->display;

    switch_status_str(t, v->display_owned ? "DISP DRIVER OVL " : "DISP LOADER FB OVL ");
    switch_status_dec(t, v->frames);
    if (!d->known) {
        switch_status_str(t, " NO DRIVER REPORT");
        return;
    }
    switch_status_str(t, " SWZ ");
    switch_status_dec(t, d->swizzled);
    switch_status_str(t, " SW ");
    switch_status_dec(t, d->swaps);
    switch_status_str(t, " PR ");
    switch_status_dec(t, d->presents);
    switch_status_str(t, " DI ");
    switch_status_dec(t, d->direct);
    switch_status_str(t, " GC ");
    switch_status_dec(t, d->gpu);
    switch_status_str(t, " BY ");
    switch_status_dec(t, d->bytes);
    switch_status_str(t, " UF ");
    switch_status_dec(t, d->underflows);
    switch_status_str(t, " RJ ");
    switch_status_dec(t, d->rejected);
    switch_status_str(t, " RF ");
    switch_status_dec(t, d->refused);
    switch_status_str(t, " FE ");
    switch_status_dec(t, d->frame_ends);
    switch_status_str(t, d->hw_rotate ? " HW" : "");
    switch_status_str(t, d->rotated ? " ROT" : "");
    switch_status_str(t, d->double_buffered ? " DBL" : "");
    switch_status_str(t, d->direct_on ? " DIR" : "");
}

static inline void switch_status_event(struct switch_status_text *t, const struct switch_status_view *v)
{
    switch_status_str(t, "CRASH ");
    switch_status_dec(t, v->crashes);
    if (v->crashes != 0 && v->crashed[0] != 0) {
        switch_status_str(t, " LAST ");
        switch_status_str(t, v->crashed);
    }
    switch_status_str(t, " EXIT ");
    switch_status_dec(t, v->exits);
    if (v->exits != 0 && v->exited[0] != 0) {
        switch_status_str(t, " LAST ");
        switch_status_str(t, v->exited);
        switch_status_str(t, " ");
        switch_status_dec(t, (uint64_t)v->exited_pid);
        if (v->exited_signal != 0) {
            switch_status_str(t, " S");
            switch_status_dec(t, (uint64_t)v->exited_signal);
        } else {
            switch_status_str(t, " X");
            switch_status_dec(t, (uint64_t)v->exited_code);
        }
    }
    if (v->previous) {
        switch_status_str(t, " PREV ");
        switch_status_hex(t, v->previous_code);
        switch_status_str(t, " N");
        switch_status_dec(t, v->previous_count);
    }
    switch_status_str(t, " EVENT ");
    switch_status_str(t, v->event);
}

/*
 * The seven lines: the summary, the processes in table order packed two spaces apart on lines 1 to 3 (a cell that does
 * not fit goes to the next line, and what does not fit line 3 is dropped), the display, the processes the table does not
 * follow, and the crashes, exits, last boot's mark and last event.
 */
static inline void switch_status_lines(struct switch_status_text lines[SWITCH_STATUS_LINES],
                                       const struct switch_status_view *v,
                                       const struct switch_status_proc procs[SWITCH_STATUS_PROCS])
{
    unsigned int line = 1;

    for (unsigned int i = 0; i < SWITCH_STATUS_LINES; i++) {
        lines[i] = (struct switch_status_text){.at = 0};
    }
    switch_status_summary(&lines[0], v);
    for (unsigned int slot = 0; slot < SWITCH_STATUS_PROCS; slot++) {
        struct switch_status_text cell = {.at = 0};

        switch_status_cell(&cell, slot, &procs[slot]);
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
    switch_status_display_line(&lines[SWITCH_STATUS_LINE_DISPLAY], v);
    switch_status_str(&lines[SWITCH_STATUS_LINE_OTHER], v->others);
    switch_status_event(&lines[SWITCH_STATUS_LINE_EVENT], v);
}

#endif /* SWITCH_DIAG_STATUS_H */
