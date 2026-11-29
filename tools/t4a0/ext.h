#ifndef T4A0_EXT_H
#define T4A0_EXT_H

#include "gate.h"

enum t4a_evidence { T4A_EVIDENCE_NONE, T4A_EVIDENCE_ACTIVE_ONLY, T4A_EVIDENCE_COUNT_DECREASED };

typedef struct t4a_ext {
    enum t4a_evidence evidence;
    uint32_t interval_us;
    unsigned wait_reads;
    /* Off by default: params with an expiry action (bits 12 to 15 of CFG) are refused unless the caller sets it. */
    int allow_reset_output;
} t4a_ext;

#define T4A_WAIT_READS_MAX 64u
#define T4A_ACTIVE_ONLY_WAIT_US 100000u

/* Checks the params, refuses a busy second candidate timer, runs the arm order, then reads STS across a TMRUS interval.
 * Period field 1 shows no count decrease before its first expiry, so it ends with ACTIVE_ONLY evidence. Any failed
 * check stops the model through the gate. */
int t4a_ext_arm(t4a_ext *ext, t4a_gate *gate, const t4a_io *io);

#endif
