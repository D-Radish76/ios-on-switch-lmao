#include "t4a1_report.h"

static void pad(struct switch_t4a1_line *out)
{
    while (out->text.length < SWITCH_DIAG_LINE_MAX)
        switch_diag_line_add(&out->text, " ");
}

static void add(struct switch_t4a1_line *out, const char *text)
{
    switch_diag_line_add(&out->text, text);
}

static void hex(struct switch_t4a1_line *out, uint32_t value)
{
    switch_diag_line_hex(&out->text, value, 8);
}

static void dec(struct switch_t4a1_line *out, uint32_t value)
{
    switch_diag_line_decimal(&out->text, value);
}

static void write_text(struct switch_t4a1_line *out, const struct switch_t4a1_result *r, unsigned write, const char *label)
{
    add(out, label);
    add(out, " ");
    if (!(r->issued & 1u << write)) {
        add(out, "NOT SENT");
        out->bad = 1;
        return;
    }
    add(out, "SENT. READBACK ");
    hex(out, r->readback[write]);
    add(out, r->mismatched & 1u << write ? " DIFFERS" : " OK");
    out->bad |= (r->mismatched >> write & 1u) != 0;
}

static void calibrate_line(struct switch_t4a1_line *out, const struct switch_t4a1_result *r, int finished)
{
    add(out, "1 CLOCKS. ");
    if (!finished) {
        add(out, "TMRUS AGAINST CNTPCT FOR 10 MS. READS ONLY. NO WRITE YET");
        return;
    }
    dec(out, r->calibrate_reads);
    add(out, " READS. TMRUS ");
    dec(out, r->calibrate_tmrus_us);
    add(out, " US. CNTPCT ");
    dec(out, r->calibrate_cnt_us);
    add(out, " US. WAIT CAP ");
    dec(out, r->read_cap);
    out->bad = r->stop != 0;
    if (out->bad)
        add(out, ". NO WRITE WAS MADE");
}

static void precheck_line(struct switch_t4a1_line *out, const struct switch_t4a1_result *r, int finished)
{
    add(out, "2 BEFORE. ");
    if (!finished) {
        add(out, "READ TMR7 PTV. TMR5 PTV. CONFIG. STATUS. ALL MUST BE ZERO. NO WRITE YET");
        return;
    }
    static const char *const label[4] = {"TMR7 ", " TMR5 ", " CONFIG ", " STATUS "};
    for (unsigned i = 0; i < 4; ++i) {
        add(out, label[i]);
        hex(out, r->before[i]);
        out->bad |= r->before[i] != 0;
    }
    if (out->bad || r->stop)
        add(out, ". NO WRITE WAS MADE");
    out->bad |= r->stop != 0 && !r->issued;
}

#ifdef SWITCH_DIAG_T4A3
static void wait_line(struct switch_t4a1_line *out, const struct switch_t4a1_result *r, int finished)
{
    add(out, "6 WAIT. ");
    if (!finished) {
        add(out, "NEXT: WAIT UP TO 55 S. CPU PARKED. STATUS READ EACH SECOND. A RESET AT ABOUT 40 S IS EXPECTED");
        return;
    }
    if (!r->wait_samples && !r->wait_elapsed_us) {
        add(out, "NOT RUN");
        out->bad = r->issued != 0;
        return;
    }
    add(out, r->stop == SWITCH_T4A1_NO_RESET ? "NO RESET. " : "ENDED. ");
    add(out, "ELAPSED ");
    dec(out, r->wait_elapsed_us / 1000);
    add(out, " MS. SAMPLES ");
    dec(out, r->wait_samples);
    add(out, ". LAST STATUS ");
    hex(out, r->wait_status_last);
    add(out, ". EXPIRY MAX ");
    dec(out, r->expiry_max);
    out->bad = 1;
}
#else
static void confirm_line(struct switch_t4a1_line *out, const struct switch_t4a1_result *r, int finished)
{
    add(out, "6 CONFIRM. ");
    if (!finished) {
        add(out, "STATUS. WAIT 0.5 S ON TMRUS (CNTPCT DEADLINE 2 S). STATUS");
        return;
    }
    if (!r->status0 && !r->status1 && !r->tmrus1) {
        add(out, "NOT RUN");
        out->bad = r->issued != 0;
        return;
    }
    add(out, "STATUS ");
    hex(out, r->status0);
    add(out, " TO ");
    hex(out, r->status1);
    add(out, ". COUNT ");
    dec(out, SWITCH_T4A1_STS_COUNT(r->status0));
    add(out, " TO ");
    dec(out, SWITCH_T4A1_STS_COUNT(r->status1));
    add(out, ". TMRUS ");
    dec(out, r->interval_tmrus_us);
    add(out, " US. CNTPCT ");
    dec(out, r->interval_cnt_us);
    add(out, " US. READS ");
    dec(out, r->wait_reads);
    out->bad = r->evidence != T4A1_EVIDENCE_COUNT_DECREASED;
}

#endif

static void stop_line(struct switch_t4a1_line *out, const struct switch_t4a1_result *r, int finished)
{
    add(out, "7 STOP. ");
    if (!finished) {
        add(out, "NEXT: UNLOCK. DISABLE. PTV 0. THEN PTV AND STATUS ARE READ");
        return;
    }
    if (!r->stop_ran) {
        add(out, "NOT NEEDED. NOTHING WAS WRITTEN");
        return;
    }
    add(out, "PTV ");
    hex(out, r->stop_ptv);
    add(out, " STATUS ");
    hex(out, r->stop_status);
    if (r->stop == SWITCH_T4A1_STOP_FAILED) {
        add(out, ". NOT IDLE. THE TIMER MAY STILL BE COUNTING. NO RESET. HOLD POWER");
        out->bad = 1;
    } else {
        add(out, r->timer == T4A1_TIMER_STOPPED ? ". STOPPED AND CONFIRMED BY READ" : ". STOPPED. TIMER WAS NOT STARTED");
    }
}

static void complete_line(struct switch_t4a1_line *out, const struct switch_t4a1_result *r)
{
    out->row = 8;
    add(out, "RESULT ");
#ifdef SWITCH_DIAG_T4A3
    add(out, "RETURNED. A RESET WAS EXPECTED AND DID NOT HAPPEN. ");
#else
    add(out, switch_t4a1_passed(r) ? "PASS: STATUS COUNT FELL ACROSS THE INTERVAL. " : "NO PASS. ");
#endif
    add(out, "STOP ");
    switch_diag_line_hex(&out->text, (uint32_t)r->stop, 4);
    add(out, ". WRITES ");
    dec(out, r->writes);
    add(out, ". READS ");
    dec(out, r->reads);
    out->bad = !switch_t4a1_passed(r);
}

void switch_t4a1_screen_line(unsigned step, const struct switch_t4a1_result *r, struct switch_t4a1_line *out)
{
    out->bad = 0;
    out->row = 0;
    switch_diag_line_start(&out->text, "");
    if (step == SWITCH_T4A1_STEP_START) {
#ifdef SWITCH_DIAG_T4A3
        add(out, "T4A3 START. TIMER 5 AND WDT0. RESET BIT SET. EXPECT A RESET AT ABOUT 40 S. STOPPED AT 55 S IF NONE");
#else
        add(out, "T4A1 START. TIMER 5 AND WDT0. COUNTER ONLY. NO EXPIRY ACTION BIT");
#endif
    } else if (step == SWITCH_T4A1_STEP_COMPLETE) {
        complete_line(out, r);
    } else {
        const unsigned phase = (step - 1) / 2;
        const int finished = step % 2 == 0;
        out->row = 1 + phase;
        switch (phase) {
        case T4A1_PHASE_CALIBRATE: calibrate_line(out, r, finished); break;
        case T4A1_PHASE_PRECHECK: precheck_line(out, r, finished); break;
        case T4A1_PHASE_PTV:
            add(out, "3 PTV. ");
            if (finished)
                write_text(out, r, T4A1_W_PTV, "TMR5 PTV");
            else
                add(out, "NEXT: TMR5 PTV TO C003D090. 250000 US. ENABLE. PERIODIC. NOT COUNTING YET");
            break;
        case T4A1_PHASE_CONFIG:
            add(out, "4 CONFIG. ");
            if (finished)
                write_text(out, r, T4A1_W_CONFIG, "WDT0 CONFIG");
            else
#ifdef SWITCH_DIAG_T4A3
                add(out, "NEXT: WDT0 CONFIG TO 00008285. TIMER 5. PERIOD 40. BIT 15 SET. BITS 12 TO 14 CLEAR");
#else
                add(out, "NEXT: WDT0 CONFIG TO 00000785. TIMER 5. PERIOD 120. BITS 12 TO 15 CLEAR");
#endif
            break;
        case T4A1_PHASE_START:
            add(out, "5 START. ");
            if (finished) {
                add(out, r->issued & 1u << T4A1_W_START ? "SENT. THE COUNTER RUNS. " : "NOT SENT. ");
                add(out, r->stop == SWITCH_T4A1_READBACK ? "PTV OR CONFIG DID NOT READ BACK" : "PTV AND CONFIG READ BACK AS WRITTEN");
                out->bad = r->stop == SWITCH_T4A1_READBACK || !(r->issued & 1u << T4A1_W_START);
            } else {
#ifdef SWITCH_DIAG_T4A3
                add(out, "NEXT: WDT0 COMMAND TO 1. THE COUNTER STARTS AND THE CONSOLE MAY RESET. SAVE NOTHING");
#else
                add(out, "NEXT: WDT0 COMMAND TO 1. THE COUNTER STARTS. NO RESET IS ENABLED. NONE IS PROMISED");
#endif
            }
            break;
#ifdef SWITCH_DIAG_T4A3
        case T4A1_PHASE_CONFIRM: wait_line(out, r, finished); break;
#else
        case T4A1_PHASE_CONFIRM: confirm_line(out, r, finished); break;
#endif
        default: stop_line(out, r, finished); break;
        }
    }
    pad(out);
}
