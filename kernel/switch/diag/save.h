// SPDX-License-Identifier: GPL-2.0-only
/*
 * SwitchSave's decisions (save.c), as pure functions the host tests run: the 8 KiB record a status file holds, which of the
 * file's 128 slots a write takes, when a write is due, and what a failed write does to the ones after it. tools/package/
 * read_status_file.py reads the same layout on the Mac.
 *
 * A file is 128 slots. Slots 0 to 3 are written once each (the boot's first record, the first crash, the first exit of
 * backboardd or SpringBoard, System Boot Complete) and never overwritten; slots 4 to 127 are a ring, oldest first. A record
 * is whole in its slot, so a write cut short spoils that slot and no other.
 */
#ifndef SWITCH_DIAG_SAVE_H
#define SWITCH_DIAG_SAVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "status.h"
#include "tally.h"

#define SWITCH_SAVE_SLOT_BYTES   8192u
#define SWITCH_SAVE_SLOTS        128u
#define SWITCH_SAVE_FILE_BYTES   (SWITCH_SAVE_SLOT_BYTES * SWITCH_SAVE_SLOTS) /* 1 MiB */
#define SWITCH_SAVE_HEADER_BYTES 256u
#define SWITCH_SAVE_BODY_BYTES   (SWITCH_SAVE_SLOT_BYTES - SWITCH_SAVE_HEADER_BYTES)
#define SWITCH_SAVE_PINS         4u
#define SWITCH_SAVE_PLAN_MAX     (SWITCH_SAVE_PINS + 1u)
#define SWITCH_SAVE_UUID_BYTES   40u
#define SWITCH_SAVE_STALL_LINES  5u
#define SWITCH_SAVE_STALL_BYTES  600u

#define SWITCH_SAVE_MAGIC   "SWSTAT01"
#define SWITCH_SAVE_VERSION 1u

/* Why a record was written. The first four are pins; PERIODIC, CRASH and EXIT go to the ring. */
#define SWITCH_SAVE_FIRST         0x01u
#define SWITCH_SAVE_FIRST_CRASH   0x02u
#define SWITCH_SAVE_FIRST_EXIT    0x04u
#define SWITCH_SAVE_BOOT_COMPLETE 0x08u
#define SWITCH_SAVE_PERIODIC      0x10u
#define SWITCH_SAVE_CRASH         0x20u
#define SWITCH_SAVE_EXIT          0x40u
#define SWITCH_SAVE_PIN_REASONS   (SWITCH_SAVE_FIRST | SWITCH_SAVE_FIRST_CRASH | SWITCH_SAVE_FIRST_EXIT | SWITCH_SAVE_BOOT_COMPLETE)
#define SWITCH_SAVE_EVENT_REASONS (SWITCH_SAVE_CRASH | SWITCH_SAVE_EXIT)

#define SWITCH_SAVE_FLAG_CUT 0x1u /* the body did not fit and ends at a whole line */

/* Where an I/O step stood when it failed (switch_save_state.last_stage). */
#define SWITCH_SAVE_STAGE_NONE  0
#define SWITCH_SAVE_STAGE_READ  1
#define SWITCH_SAVE_STAGE_OPEN  2
#define SWITCH_SAVE_STAGE_WRITE 3
#define SWITCH_SAVE_STAGE_FSYNC 4
#define SWITCH_SAVE_STAGE_CLOSE 5

#define SWITCH_SAVE_PERIOD_MS      30000u
#define SWITCH_SAVE_LOOKS          (SWITCH_SAVE_PERIOD_MS * 1000000ull / SWITCH_STATUS_PERIOD_NS) /* looks per periodic record */
#define SWITCH_SAVE_EVENT_GAP_MS   5000u
#define SWITCH_SAVE_EVENT_MAX      64u
#define SWITCH_SAVE_WRITES_MAX     4096u
#define SWITCH_SAVE_RETRY_MS       10000u
#define SWITCH_SAVE_FAILS_MAX      5u

/*
 * The first 256 bytes of a slot, little endian. `crc` is the CRC-32 (zlib's) of the whole slot with the crc field zero, so
 * the header and the body are both covered. The counters are those of the writer when the record was built: they describe
 * the requests before this one, since a record cannot say how its own write went.
 */
struct switch_save_header {
    char magic[8];
    uint32_t version, header_bytes;
    uint32_t seq, slot, body_bytes, reason, boot_no, flags;
    uint64_t uptime_ms, publish_ms, boot_complete_ms;
    uint32_t crc, looks;
    uint32_t requests, ok, failed, shorts, event_writes, ring_wraps, dropped, consecutive_fails;
    int32_t last_errno, last_fsync, last_stage;
    uint32_t max_io_ms, last_io_ms, retry_ms;
    char boot_uuid[SWITCH_SAVE_UUID_BYTES];
    char kernel_uuid[SWITCH_SAVE_UUID_BYTES];
    uint8_t reserved[SWITCH_SAVE_HEADER_BYTES - 208u];
};
_Static_assert(sizeof(struct switch_save_header) == SWITCH_SAVE_HEADER_BYTES, "the header is 256 bytes");

/* The writer's state, which only the writer touches. */
struct switch_save_state {
    bool mounted, disabled;
    uint32_t pins_taken;     /* one bit per pin slot written */
    uint32_t ring_writes;    /* ring records written so far */
    uint32_t seq;            /* records built */
    uint32_t pending;        /* reasons asked for and not yet written */
    uint32_t requests, ok, failed, shorts, event_writes, writes, dropped, consecutive_fails;
    int32_t last_errno, last_fsync, last_stage;
    uint32_t max_io_ms, last_io_ms;
    uint64_t retry_at_ms, last_event_ms;
};

struct switch_save_plan {
    unsigned int n;
    uint32_t slot[SWITCH_SAVE_PLAN_MAX];
    uint32_t reason[SWITCH_SAVE_PLAN_MAX];
};

static inline uint32_t switch_save_crc32(uint32_t crc, const void *data, size_t bytes)
{
    const uint8_t *p = (const uint8_t *)data;

    crc = ~crc;
    for (size_t i = 0; i < bytes; i++) {
        crc ^= p[i];
        for (unsigned int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

/* The board gate: only the row named "erista" (the unknown board and the OLED are not). */
static inline bool switch_save_board_allows(const char *board_name)
{
    return board_name != NULL && strcmp(board_name, "erista") == 0;
}

/* Which slot a pin reason owns; SWITCH_SAVE_SLOTS when the bit is not a pin. */
static inline uint32_t switch_save_pin_slot(uint32_t reason)
{
    switch (reason) {
    case SWITCH_SAVE_FIRST:
        return 0;
    case SWITCH_SAVE_FIRST_CRASH:
        return 1;
    case SWITCH_SAVE_FIRST_EXIT:
        return 2;
    case SWITCH_SAVE_BOOT_COMPLETE:
        return 3;
    default:
        return SWITCH_SAVE_SLOTS;
    }
}

static inline uint32_t switch_save_ring_slot(uint32_t ring_writes)
{
    return SWITCH_SAVE_PINS + ring_writes % (SWITCH_SAVE_SLOTS - SWITCH_SAVE_PINS);
}

/* The file a boot takes: the one whose first record has the lower boot number (a file without one counts 0), file 0 on a tie. */
static inline void switch_save_pick_file(uint32_t boot_no0, uint32_t boot_no1, uint32_t *file, uint32_t *boot_no)
{
    *file = boot_no1 < boot_no0 ? 1u : 0u;
    *boot_no = (boot_no0 > boot_no1 ? boot_no0 : boot_no1) + 1u;
}

static inline void switch_save_state_init(struct switch_save_state *s)
{
    memset(s, 0, sizeof(*s));
}

/*
 * The reasons a write is due for now, or 0. Pins go as soon as they are asked for and are not counted against the event
 * limit. A crash or exit event waits SWITCH_SAVE_EVENT_GAP_MS after the last one and is dropped (counted) once
 * SWITCH_SAVE_EVENT_MAX are written: the next periodic record carries the same state. Nothing is due before the Data volume is
 * mounted, after SWITCH_SAVE_FAILS_MAX failures in a row, once SWITCH_SAVE_WRITES_MAX records are written, or before a failure's
 * retry time. The reasons returned leave `pending`; switch_save_result puts them back on a failure.
 */
static inline uint32_t switch_save_take(struct switch_save_state *s, uint64_t now_ms, uint32_t asked)
{
    uint32_t due;

    s->pending |= asked;
    if (!s->mounted || s->disabled || s->pending == 0 || now_ms < s->retry_at_ms) {
        return 0;
    }
    if (s->writes >= SWITCH_SAVE_WRITES_MAX) {
        s->disabled = true;
        return 0;
    }
    due = s->pending & (SWITCH_SAVE_PIN_REASONS | SWITCH_SAVE_PERIODIC);
    if ((s->pending & SWITCH_SAVE_EVENT_REASONS) != 0) {
        if (s->event_writes >= SWITCH_SAVE_EVENT_MAX) {
            s->dropped++;
            s->pending &= ~SWITCH_SAVE_EVENT_REASONS;
        } else if (s->last_event_ms == 0 || now_ms >= s->last_event_ms + SWITCH_SAVE_EVENT_GAP_MS) {
            due |= s->pending & SWITCH_SAVE_EVENT_REASONS;
        }
    }
    if (due == 0) {
        return 0;
    }
    s->pending &= ~due;
    s->requests++;
    return due;
}

/*
 * The slots to write for `reasons`: each pin reason not yet taken writes its pin slot (the very first write always counts as
 * SWITCH_SAVE_FIRST), and the rest, or a periodic record, writes the next ring slot. A pin reason already taken is a ring
 * record.
 */
static inline struct switch_save_plan switch_save_plan_for(const struct switch_save_state *s, uint32_t reasons)
{
    struct switch_save_plan plan = {0};
    uint32_t ring = reasons & ~SWITCH_SAVE_PIN_REASONS;

    if (s->pins_taken == 0) {
        reasons |= SWITCH_SAVE_FIRST;
    }
    for (uint32_t bit = 1; bit <= SWITCH_SAVE_BOOT_COMPLETE; bit <<= 1) {
        const uint32_t pin = switch_save_pin_slot(bit);

        if ((reasons & bit) == 0) {
            continue;
        }
        if ((s->pins_taken & (1u << pin)) == 0) {
            plan.slot[plan.n] = pin;
            plan.reason[plan.n++] = bit;
        } else {
            ring |= bit;
        }
    }
    if (ring != 0) {
        plan.slot[plan.n] = switch_save_ring_slot(s->ring_writes);
        plan.reason[plan.n++] = ring;
    }
    return plan;
}

/*
 * What a request's I/O came to. `error` is the first errno (0 for none), `stage` where it was, `fsync_rc` the fsync's result,
 * `short_write` whether a write returned with bytes left over. A request that wrote every slot counts its pins and ring
 * records; one that did not counts one failure, puts the reasons of the slots it did not write back (all of them when
 * only the fsync failed), and waits SWITCH_SAVE_RETRY_MS. SWITCH_SAVE_FAILS_MAX
 * in a row end the writes for the boot.
 */
static inline void switch_save_result(struct switch_save_state *s, uint64_t now_ms, uint32_t reasons,
                                      const struct switch_save_plan *plan, unsigned int written, int32_t error,
                                      int32_t stage, int32_t fsync_rc, bool short_write, uint32_t io_ms)
{
    s->last_io_ms = io_ms;
    if (io_ms > s->max_io_ms) {
        s->max_io_ms = io_ms;
    }
    s->last_fsync = fsync_rc;
    if (short_write) {
        s->shorts++;
    }
    for (unsigned int i = 0; i < written && i < plan->n; i++) {
        const uint32_t pin = switch_save_pin_slot(plan->reason[i]);

        s->writes++;
        if (pin != SWITCH_SAVE_SLOTS) {
            s->pins_taken |= 1u << pin;
        } else {
            s->ring_writes++;
        }
    }
    if (error == 0 && written == plan->n) {
        s->ok++;
        s->consecutive_fails = 0;
        s->retry_at_ms = 0;
        if ((reasons & SWITCH_SAVE_EVENT_REASONS) != 0) {
            s->event_writes++;
            s->last_event_ms = now_ms;
        }
        return;
    }
    s->failed++;
    s->consecutive_fails++;
    s->last_errno = error;
    s->last_stage = stage;
    for (unsigned int i = written < plan->n ? written : 0u; i < plan->n; i++) {
        s->pending |= plan->reason[i];
    }
    s->retry_at_ms = now_ms + SWITCH_SAVE_RETRY_MS;
    if (s->consecutive_fails >= SWITCH_SAVE_FAILS_MAX) {
        s->disabled = true;
    }
}

/*
 * The stall ring: `ring` holds up to SWITCH_SAVE_STALL_LINES lines of SWITCH_SAVE_STALL_BYTES, oldest first. A full ring drops
 * its oldest line; a line longer than a row is cut. Each copy is one row into one row, so no copy leaves the row it writes.
 */
static inline void switch_save_stall_push(char ring[SWITCH_SAVE_STALL_LINES][SWITCH_SAVE_STALL_BYTES], unsigned int *count,
                                          const char *text)
{
    size_t n = strlen(text);

    if (*count >= SWITCH_SAVE_STALL_LINES) {
        for (unsigned int i = 1; i < SWITCH_SAVE_STALL_LINES; i++) {
            memcpy(ring[i - 1u], ring[i], SWITCH_SAVE_STALL_BYTES);
        }
        *count = SWITCH_SAVE_STALL_LINES - 1u;
    }
    if (n > SWITCH_SAVE_STALL_BYTES - 1u) {
        n = SWITCH_SAVE_STALL_BYTES - 1u;
    }
    memcpy(ring[*count], text, n);
    ring[*count][n] = '\0';
    (*count)++;
}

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
};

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

/* What the writer knows when it builds a record. */
struct switch_save_stamp {
    uint32_t reason, slot, boot_no;
    uint64_t uptime_ms, publish_ms, boot_complete_ms;
    uint32_t looks;
    const char *boot_uuid, *kernel_uuid;
};

/*
 * `slot_buf` is one whole slot (SWITCH_SAVE_SLOT_BYTES): header, body, zeros. The sequence number and the counters come from
 * `s`, which is advanced by one record.
 */
static inline void switch_save_build(uint8_t *slot_buf, struct switch_save_state *s, const struct switch_save_stamp *st,
                                     const struct switch_save_body *body)
{
    struct switch_save_header h;

    memset(&h, 0, sizeof(h));
    memcpy(h.magic, SWITCH_SAVE_MAGIC, sizeof(h.magic));
    h.version = SWITCH_SAVE_VERSION;
    h.header_bytes = SWITCH_SAVE_HEADER_BYTES;
    h.seq = ++s->seq;
    h.slot = st->slot;
    h.body_bytes = body->at;
    h.reason = st->reason;
    h.boot_no = st->boot_no;
    h.flags = body->cut ? SWITCH_SAVE_FLAG_CUT : 0u;
    h.uptime_ms = st->uptime_ms;
    h.publish_ms = st->publish_ms;
    h.boot_complete_ms = st->boot_complete_ms;
    h.looks = st->looks;
    h.requests = s->requests;
    h.ok = s->ok;
    h.failed = s->failed;
    h.shorts = s->shorts;
    h.event_writes = s->event_writes;
    h.ring_wraps = s->ring_writes / (SWITCH_SAVE_SLOTS - SWITCH_SAVE_PINS);
    h.dropped = s->dropped;
    h.consecutive_fails = s->consecutive_fails;
    h.last_errno = s->last_errno;
    h.last_fsync = s->last_fsync;
    h.last_stage = s->last_stage;
    h.max_io_ms = s->max_io_ms;
    h.last_io_ms = s->last_io_ms;
    h.retry_ms = s->retry_at_ms > st->uptime_ms ? (uint32_t)(s->retry_at_ms - st->uptime_ms) : 0u;
    if (st->boot_uuid != NULL) {
        strncpy(h.boot_uuid, st->boot_uuid, SWITCH_SAVE_UUID_BYTES - 1u);
    }
    if (st->kernel_uuid != NULL) {
        strncpy(h.kernel_uuid, st->kernel_uuid, SWITCH_SAVE_UUID_BYTES - 1u);
    }
    memset(slot_buf, 0, SWITCH_SAVE_SLOT_BYTES);
    memcpy(slot_buf, &h, sizeof(h));
    memcpy(slot_buf + SWITCH_SAVE_HEADER_BYTES, body->text, body->at);
    h.crc = switch_save_crc32(0, slot_buf, SWITCH_SAVE_SLOT_BYTES);
    memcpy(slot_buf + offsetof(struct switch_save_header, crc), &h.crc, sizeof(h.crc));
}

enum switch_save_check {
    SWITCH_SAVE_EMPTY,     /* all zeros: never written */
    SWITCH_SAVE_VALID,
    SWITCH_SAVE_BAD_MAGIC, /* not a record */
    SWITCH_SAVE_BAD_LENGTH,
    SWITCH_SAVE_BAD_CRC,   /* a write cut short, or flipped bits */
};

static inline enum switch_save_check switch_save_check_slot(const uint8_t *slot_buf)
{
    struct switch_save_header h;
    uint8_t copy[SWITCH_SAVE_SLOT_BYTES];
    bool zero = true;

    for (size_t i = 0; i < SWITCH_SAVE_SLOT_BYTES && zero; i++) {
        zero = slot_buf[i] == 0;
    }
    if (zero) {
        return SWITCH_SAVE_EMPTY;
    }
    memcpy(&h, slot_buf, sizeof(h));
    if (memcmp(h.magic, SWITCH_SAVE_MAGIC, sizeof(h.magic)) != 0 || h.version != SWITCH_SAVE_VERSION) {
        return SWITCH_SAVE_BAD_MAGIC;
    }
    if (h.header_bytes != SWITCH_SAVE_HEADER_BYTES || h.body_bytes > SWITCH_SAVE_BODY_BYTES) {
        return SWITCH_SAVE_BAD_LENGTH;
    }
    memcpy(copy, slot_buf, sizeof(copy));
    memset(copy + offsetof(struct switch_save_header, crc), 0, sizeof(h.crc));
    return switch_save_crc32(0, copy, sizeof(copy)) == h.crc ? SWITCH_SAVE_VALID : SWITCH_SAVE_BAD_CRC;
}

/* save.c (debug kernels): the one call the strip's look makes. The other hooks are declared in <switch/diag.h>. */
void switch_save_look(struct switch_status_text pages[SWITCH_STATUS_PAGES][SWITCH_STATUS_LINES],
                      const struct switch_tally *tally, uint64_t now_ms, uint64_t boot_complete_ms, uint32_t looks,
                      bool periodic);

#endif /* SWITCH_DIAG_SAVE_H */
