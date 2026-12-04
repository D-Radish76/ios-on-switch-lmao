#include "t2l_report.h"
#include "t2_report.h"

static void word(struct switch_diag_line *line, const char *label, uint32_t value)
{
    switch_diag_line_add(line, label);
    switch_diag_line_hex(line, value, 8);
}

static void celsius(struct switch_diag_line *line, int32_t millicelsius)
{
    if (millicelsius < 0) {
        switch_diag_line_add(line, "-");
        millicelsius = -millicelsius;
    }
    switch_diag_line_decimal(line, (uint32_t)millicelsius / 1000u);
    const uint32_t milli = (uint32_t)millicelsius % 1000u;
    const char text[5] = {'.', (char)('0' + milli / 100), (char)('0' + milli / 10 % 10), (char)('0' + milli % 10), 0};
    switch_diag_line_add(line, text);
}

static const char *stop_name(int stop)
{
    switch (stop) {
    case T2L_STOP_REQUESTED:
        return "THE CONTROL ASKED FOR THE STOP PATH. RUN ENDED EARLY";
    case T2L_STOP_NO_READING:
        return "NO PASS GAVE A READING";
    case T2L_STOP_TIME_CAP:
        return "THE TIME CAP CAME BEFORE THE LAST PASS";
    default:
        return switch_t2_stop_name(stop);
    }
}

void switch_t2l_lines(const struct switch_t2l_result *r, struct switch_t2l_line lines[SWITCH_T2L_LINES])
{
    for (unsigned i = 0; i < SWITCH_T2L_LINES; ++i) {
        switch_diag_line_start(&lines[i].text, "");
        lines[i].bad = 0;
    }
    const struct switch_t2_probe *p = &r->probe;
    word(&lines[0].text, "CAR RST_L ", p->rst_devices_l);
    word(&lines[0].text, " ENB_L ", p->clk_out_enb_l);
    word(&lines[0].text, " SRC_I2C1 ", p->source_i2c1);
    word(&lines[0].text, " PLLP_BASE ", p->pllp_base);
    word(&lines[1].text, "BEFORE CNFG ", p->cnfg);
    word(&lines[1].text, " STATUS ", p->status);
    word(&lines[1].text, " DIV ", p->divisor);
    word(&lines[1].text, " AFTER DIV ", p->divisor_after);
    switch_diag_line_add(&lines[2].text, "LIMITS STOP AT ");
    celsius(&lines[2].text, r->limits.fan.stop_millicelsius);
    switch_diag_line_add(&lines[2].text, " C. STALE MS ");
    switch_diag_line_decimal(&lines[2].text, r->limits.fan.stale_after_ms);
    switch_diag_line_add(&lines[2].text, ". MAX DROP ");
    celsius(&lines[2].text, r->limits.max_drop_millicelsius);
    switch_diag_line_add(&lines[2].text, " C. MAX BAD READS ");
    switch_diag_line_decimal(&lines[2].text, r->limits.max_bad_reads);
    switch_diag_line_add(&lines[3].text, "PLAN PASSES ");
    switch_diag_line_decimal(&lines[3].text, r->planned_passes);
    switch_diag_line_add(&lines[3].text, ". PERIOD US ");
    switch_diag_line_decimal(&lines[3].text, r->period_us);
    switch_diag_line_add(&lines[3].text, ". TIME CAP US ");
    switch_diag_line_decimal(&lines[3].text, r->max_runtime_us);
    switch_diag_line_add(&lines[4].text, "PASSES ");
    switch_diag_line_decimal(&lines[4].text, r->passes);
    switch_diag_line_add(&lines[4].text, ". READINGS TAKEN ");
    switch_diag_line_decimal(&lines[4].text, r->taken);
    switch_diag_line_add(&lines[4].text, ". REFUSED OR FAILED ");
    switch_diag_line_decimal(&lines[4].text, r->refused_or_failed);
    lines[4].bad = r->refused_or_failed != 0;
    if (r->taken) {
        switch_diag_line_add(&lines[5].text, "REMOTE FIRST ");
        celsius(&lines[5].text, r->first_millicelsius);
        switch_diag_line_add(&lines[5].text, " C. LAST ");
        celsius(&lines[5].text, r->last_millicelsius);
        switch_diag_line_add(&lines[5].text, " C. HIGHEST ");
        celsius(&lines[5].text, r->highest_millicelsius);
        switch_diag_line_add(&lines[5].text, " C");
        switch_diag_line_add(&lines[6].text, "HIGHEST DUTY THE CURVE WOULD ASK ");
        switch_diag_line_decimal(&lines[6].text, r->highest_duty);
        switch_diag_line_add(&lines[6].text, " OF 102. SHOWN, NOT WRITTEN. NOT A LIMIT");
    }
    switch_diag_line_add(&lines[7].text, "ELAPSED US ");
    switch_diag_line_decimal(&lines[7].text, r->elapsed_us);
    switch_diag_line_add(&lines[7].text, ". LONGEST PASS US ");
    switch_diag_line_decimal(&lines[7].text, r->longest_pass_us);
    if (r->passes) {
        switch_diag_line_add(&lines[8].text, "LAST PASS SENSOR CODE ");
        switch_diag_line_hex(&lines[8].text, (uint64_t)r->last.sensor.stop, 4);
        switch_diag_line_add(&lines[8].text, ". ");
        switch_diag_line_add(&lines[8].text, switch_t2_stop_name(r->last.sensor.stop));
    }
    switch_diag_line_add(&lines[9].text, r->stop ? "T2L STOPPED CODE " : "T2L COMPLETE CODE ");
    switch_diag_line_hex(&lines[9].text, (uint64_t)r->stop, 4);
    switch_diag_line_add(&lines[9].text, ". ");
    switch_diag_line_add(&lines[9].text, stop_name(r->stop));
    lines[9].bad = r->stop != 0;
}
