#ifndef T4A0_EXT_H
#define T4A0_EXT_H

#include "gate.h"

enum t4a_evidence { T4A_EVIDENCE_NONE, T4A_EVIDENCE_ACTIVE_ONLY, T4A_EVIDENCE_COUNT_DECREASED };

typedef struct t4a_ext {
    enum t4a_evidence evidence;
    uint32_t interval_us;
} t4a_ext;

/* Checks the params, refuses a busy second candidate timer, runs the arm order, then reads STS across a TMRUS interval.
 * Period field 1 shows no count decrease before its first expiry, so it ends with ACTIVE_ONLY evidence. Any failed
 * check stops the model through the gate. */
int t4a_ext_arm(t4a_ext *ext, t4a_gate *gate, const t4a_io *io);

#endif
