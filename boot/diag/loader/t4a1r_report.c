#include "t4a1r_report.h"

static void pad(struct switch_t4a1r_line *out)
{
    while (out->text.length < SWITCH_DIAG_LINE_MAX)
        switch_diag_line_add(&out->text, " ");
}

static void add(struct switch_t4a1r_line *out, const char *text)
{
    switch_diag_line_add(&out->text, text);
}

static void hex(struct switch_t4a1r_line *out, uint32_t value)
{
    switch_diag_line_hex(&out->text, value, 8);
}

static void dec(struct switch_t4a1r_line *out, uint32_t value)
{
    switch_diag_line_decimal(&out->text, value);
}

static void add_words(struct switch_t4a1r_line *out, unsigned mask)
{
    static const char *const name[T4A1R_WORDS] = {"TMR7 ", "TMR5 ", "CONFIG ", "STATUS "};
    if (!mask)
        add(out, "NONE");
    for (unsigned i = 0; i < T4A1R_WORDS; ++i)
        if (mask >> i & 1u)
            add(out, name[i]);
}

static void clocks_line(struct switch_t4a1r_line *out, const struct switch_t4a1r_result *r, int finished)
{
    add(out, "1 CLOCKS. ");
    if (!finished) {
        add(out, "CNTFRQ MUST BE 19200000. NO DEVICE ACCESS");
        return;
    }
    add(out, "CNTFRQ ");
    dec(out, r->cntfrq);
    add(out, " HZ");
    out->bad = r->cntfrq != SWITCH_T4A1R_CNTFRQ;
}

static void calibrate_line(struct switch_t4a1r_line *out, const struct switch_t4a1r_result *r, int finished)
{
    static const char *const label[SWITCH_T4A1R_WINDOWS] = {"10 MS DEV ", ". 50 MS DEV ", ". 200 MS DEV "};
    add(out, "2 CLOCK. ");
    if (!finished) {
        add(out, "TMRUS AGAINST CNTPCT OVER 10. 50 AND 200 MS. READS ONLY. NO WRITE EXISTS IN THIS IMAGE");
        return;
    }
    if (!r->windows_done) {
        add(out, "NOT RUN");
        out->bad = 1;
        return;
    }
    for (unsigned w = 0; w < r->windows_done; ++w) {
        add(out, label[w]);
        dec(out, r->window[w].deviation_permille);
    }
    add(out, " PM. LIMIT ");
    dec(out, SWITCH_T4A1R_AGREE_PERMILLE);
    add(out, ". READS ");
    dec(out, r->window[r->windows_done - 1].reads);
    out->bad = r->windows_done < SWITCH_T4A1R_WINDOWS || switch_t4a1r_worst_deviation(r) > SWITCH_T4A1R_AGREE_PERMILLE;
}

static void latency_line(struct switch_t4a1r_line *out, const struct switch_t4a1r_result *r, int finished)
{
    add(out, "3 LATENCY. ");
    if (!finished) {
        add(out, "NEXT: SHOW WHAT ONE READ COST. NO READ IS MADE");
        return;
    }
    if (!r->latency_count) {
        add(out, "NO READ WAS TIMED");
        out->bad = 1;
        return;
    }
    add(out, "READ AVG ");
    dec(out, switch_t4a1r_latency_avg_ns(r));
    add(out, " NS. MIN ");
    dec(out, (uint32_t)switch_t4a1r_ticks_ns(r->latency_min, r->cntfrq));
    add(out, " NS. MAX ");
    dec(out, switch_t4a1r_latency_max_ns(r));
    add(out, " NS. COUNT ");
    dec(out, r->latency_count);
    out->bad = switch_t4a1r_not_ready(r) & T4A1R_NOT_READY_SLOW;
}

static void words_line(struct switch_t4a1r_line *out, const struct switch_t4a1r_result *r, int finished)
{
    static const char *const label[T4A1R_WORDS] = {"TMR7 ", " TMR5 ", " CONFIG ", " STATUS "};
    add(out, "4 WORDS. ");
    if (!finished) {
        add(out, "READ TMR7 PTV. TMR5 PTV. CONFIG. STATUS. T4A1 NEEDS ALL FOUR ZERO");
        return;
    }
    if (!r->rounds_done) {
        add(out, "NOT READ");
        out->bad = 1;
        return;
    }
    for (unsigned i = 0; i < T4A1R_WORDS; ++i) {
        add(out, label[i]);
        hex(out, r->words[0][i]);
        out->bad |= r->words[0][i] != 0;
    }
}

static void repeat_line(struct switch_t4a1r_line *out, const struct switch_t4a1r_result *r, int finished)
{
    add(out, "5 REPEAT. ");
    if (!finished) {
        add(out, "READ THE FOUR WORDS 7 MORE TIMES. 250 MS APART. NOTHING IS WRITTEN");
        return;
    }
    add(out, "ROUNDS ");
    dec(out, r->rounds_done);
    add(out, ". CHANGED ");
    add_words(out, r->changed_mask);
    add(out, ". NOT ZERO ");
    add_words(out, r->nonzero_mask);
    add(out, ". ALL ONES ");
    dec(out, r->all_ones_reads);
    out->bad = r->rounds_done < SWITCH_T4A1R_ROUNDS || r->changed_mask || r->nonzero_mask || r->all_ones_reads;
}

static void complete_line(struct switch_t4a1r_line *out, const struct switch_t4a1r_result *r)
{
    const unsigned bits = switch_t4a1r_not_ready(r);
    out->row = 7;
    add(out, bits ? "T4A1 NOT READY. BITS " : "T4A1 CHECKS HELD HERE. NOT A SAFETY GUARANTEE. BITS ");
    switch_diag_line_hex(&out->text, bits, 2);
    add(out, ". STOP ");
    switch_diag_line_hex(&out->text, (uint32_t)r->stop, 4);
    add(out, ". READS ");
    dec(out, r->reads);
    out->bad = bits != 0;
}

void switch_t4a1r_screen_line(unsigned step, const struct switch_t4a1r_result *r, struct switch_t4a1r_line *out)
{
    out->bad = 0;
    out->row = 0;
    switch_diag_line_start(&out->text, "");
    if (step == SWITCH_T4A1R_STEP_START) {
        add(out, "T4A1R START. READS ONLY. FIVE T4A1 REGISTERS. NO WRITE. NO WATCHDOG. NO USEC_CFG");
    } else if (step == SWITCH_T4A1R_STEP_COMPLETE) {
        complete_line(out, r);
    } else {
        const unsigned phase = (step - 1) / 2;
        const int finished = step % 2 == 0;
        out->row = 1 + phase;
        switch (phase) {
        case T4A1R_PHASE_CLOCKS: clocks_line(out, r, finished); break;
        case T4A1R_PHASE_CALIBRATE: calibrate_line(out, r, finished); break;
        case T4A1R_PHASE_LATENCY: latency_line(out, r, finished); break;
        case T4A1R_PHASE_WORDS: words_line(out, r, finished); break;
        default: repeat_line(out, r, finished); break;
        }
    }
    pad(out);
}
