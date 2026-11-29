#ifndef SWITCH_DIAG_T4A1R_REPORT_H
#define SWITCH_DIAG_T4A1R_REPORT_H
#include "report.h"
#include "t4a1r.h"

#define SWITCH_T4A1R_LINE_ROWS 8u

struct switch_t4a1r_line {
    struct switch_diag_line text;
    int bad;
    unsigned row;
};

/* The screen line of one step, from what the result holds when the step is shown. Every line is padded to the full width so
 * that a report line covers the announcement it replaces. */
void switch_t4a1r_screen_line(unsigned step, const struct switch_t4a1r_result *result, struct switch_t4a1r_line *out);
#endif
