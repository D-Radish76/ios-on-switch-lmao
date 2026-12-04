#ifndef SWITCH_DIAG_T2L_REPORT_H
#define SWITCH_DIAG_T2L_REPORT_H
#include "report.h"
#include "t2l.h"

#define SWITCH_T2L_LINES 10u

struct switch_t2l_line {
    struct switch_diag_line text;
    int bad;
};

/* A temperature is printed only from a pass the control took as a reading, and is marked as a decision shown, not made. */
void switch_t2l_lines(const struct switch_t2l_result *result, struct switch_t2l_line lines[SWITCH_T2L_LINES]);
#endif
