#ifndef SWITCH_DIAG_T4A1_REPORT_H
#define SWITCH_DIAG_T4A1_REPORT_H
#include "report.h"
#include "t4a1.h"

#define SWITCH_T4A1_LINE_ROWS 10u

struct switch_t4a1_line {
    struct switch_diag_line text;
    int bad;
    unsigned row;
};

/* The screen line of one step, from what the result holds when the step is shown. Every line is padded to the full width so
 * that a report line covers the announcement it replaces. */
void switch_t4a1_screen_line(unsigned step, const struct switch_t4a1_result *result, struct switch_t4a1_line *out);
#endif
