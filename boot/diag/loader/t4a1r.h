#ifndef SWITCH_DIAG_T4A1R_H
#define SWITCH_DIAG_T4A1R_H
#include <stdint.h>

/* The five registers T4-A1 reads and nothing else. This stage has no store to a device address and no write allowlist: it
 * cannot arm the watchdog, stop it, set USEC_CFG or touch the PMIC. It measures what T4-A1's checks depend on. */
enum switch_t4a1r_reg {
    T4A1R_TMRUS,
    T4A1R_TMR5_PTV,
    T4A1R_TMR7_PTV,
    T4A1R_WDT0_CONFIG,
    T4A1R_WDT0_STATUS,
    T4A1R_REG_COUNT
};
#define T4A1R_WIDTH 32u
#define T4A1R_WORDS 4u /* the registers read as words: TMR7 PTV, TMR5 PTV, CONFIG, STATUS */

#define SWITCH_T4A1R_CNTFRQ        19200000u
#define SWITCH_T4A1R_ALL_ONES      0xffffffffu
#define SWITCH_T4A1R_WINDOWS       3u
#define SWITCH_T4A1R_ROUNDS        8u
#define SWITCH_T4A1R_ROUND_MS      250u
#define SWITCH_T4A1R_WINDOW_READS  5000000u
#define SWITCH_T4A1R_TIME_LIMIT_MS 10000u
/* T4-A1 refuses unless TMRUS and CNTPCT agree within this share of the CNTPCT interval. Provisional. */
#define SWITCH_T4A1R_AGREE_PERMILLE 250u
/* A single read slower than this is flagged. Provisional: T4-A1's wait cap assumes reads are far faster. */
#define SWITCH_T4A1R_SLOW_READ_US   1000u
#define SWITCH_T4A1R_SETTLE_MS      100u

enum {
    SWITCH_T4A1R_DENIED = 0xc01,    /* the allowlist refused a read: a loader bug */
    SWITCH_T4A1R_NOT_SHOWN = 0xc02, /* a screen line was not drawn and settled, so the next step was not taken */
    SWITCH_T4A1R_CLOCK = 0xc03,     /* CNTFRQ is not 19.2 MHz: no time can be told */
    SWITCH_T4A1R_WINDOW = 0xc04,    /* a window hit its read count before its time passed: the counter did not advance */
    SWITCH_T4A1R_TIME_LIMIT = 0xc05 /* the whole run took longer than its limit */
};

/* Why T4-A1 would not be ready to run, as bits. Zero means every checked condition held. Nothing here is a safety guarantee. */
enum {
    T4A1R_NOT_READY_STOPPED = 1u << 0,   /* a stop code ended the run early: the measurements are incomplete */
    T4A1R_NOT_READY_CLOCK = 1u << 1,     /* a window's TMRUS and CNTPCT differ by more than the limit, or TMRUS did not move */
    T4A1R_NOT_READY_BUSY = 1u << 2,      /* a TMR7, TMR5, CONFIG or STATUS word was not zero */
    T4A1R_NOT_READY_ALL_ONES = 1u << 3,  /* a word read as all ones */
    T4A1R_NOT_READY_CHANGED = 1u << 4,   /* a word was not the same in every round */
    T4A1R_NOT_READY_SLOW = 1u << 5,      /* a read took longer than the slow read limit */
};

/* Phase p is announced by step 1 + 2 p and reported by 2 + 2 p. */
enum switch_t4a1r_phase {
    T4A1R_PHASE_CLOCKS,
    T4A1R_PHASE_CALIBRATE,
    T4A1R_PHASE_LATENCY, /* shows the cost of the reads already made: it reads nothing */
    T4A1R_PHASE_WORDS,
    T4A1R_PHASE_REPEAT,
    T4A1R_PHASE_COUNT
};
#define SWITCH_T4A1R_STEP_START    0u
#define SWITCH_T4A1R_STEP_BEGIN(p) (1u + 2u * (p))
#define SWITCH_T4A1R_STEP_DONE(p)  (2u + 2u * (p))
#define SWITCH_T4A1R_STEP_COMPLETE (1u + 2u * T4A1R_PHASE_COUNT)

struct switch_t4a1r_result;
typedef int (*switch_t4a1r_show_fn)(void *context, unsigned step, const struct switch_t4a1r_result *result);

struct switch_t4a1r_io {
    void *context;
    uint32_t (*read)(void *context, unsigned reg);
    switch_t4a1r_show_fn show;            /* null: no screen, every step counts as shown */
    uint64_t (*ticks)(void *context);     /* CNTPCT */
    uint64_t (*frequency)(void *context); /* CNTFRQ */
};

struct switch_t4a1r_window {
    uint32_t reads, tmrus_us, cnt_us;
    uint32_t deviation_permille; /* |TMRUS - CNTPCT| over CNTPCT, in thousandths */
};

struct switch_t4a1r_result {
    int stop;
    unsigned reads;
    uint32_t cntfrq;
    struct switch_t4a1r_window window[SWITCH_T4A1R_WINDOWS];
    unsigned windows_done;
    /* One read, in CNTPCT ticks around the read, so it includes the two counter reads. */
    uint32_t latency_min, latency_max;
    uint64_t latency_sum;
    uint32_t latency_count;
    uint32_t latency_max_reg[T4A1R_REG_COUNT];
    uint32_t words[SWITCH_T4A1R_ROUNDS][T4A1R_WORDS]; /* TMR7 PTV, TMR5 PTV, CONFIG, STATUS per round */
    unsigned rounds_done;
    uint32_t all_ones_reads;
    unsigned changed_mask;  /* bit i: word i differed from round 0 in some round */
    unsigned nonzero_mask;  /* bit i: word i was not zero in some round */
    uint64_t start_ticks;   /* CNTPCT at the start of the run */
    uint32_t spent_us;      /* CNTPCT time for the whole run at the last shown step */
};

uint32_t switch_t4a1r_address(unsigned reg);
/* Nonzero only for a listed register at the one listed width, 32 bit. */
int switch_t4a1r_may_read(unsigned reg, unsigned width);

/* Time, as pure functions of counter values. Zero when the counter is not the 19.2 MHz one. */
uint64_t switch_t4a1r_ticks_us(uint64_t ticks, uint64_t cntfrq);
uint64_t switch_t4a1r_ms_ticks(uint64_t cntfrq, unsigned milliseconds);
uint64_t switch_t4a1r_ticks_ns(uint64_t ticks, uint64_t cntfrq);
uint32_t switch_t4a1r_deviation_permille(uint64_t tmrus_us, uint64_t cnt_us);
uint32_t switch_t4a1r_worst_deviation(const struct switch_t4a1r_result *result);
uint32_t switch_t4a1r_latency_avg_ns(const struct switch_t4a1r_result *result);
uint32_t switch_t4a1r_latency_max_ns(const struct switch_t4a1r_result *result);

/* The NOT_READY bits for T4-A1, a pure function of the result. */
unsigned switch_t4a1r_not_ready(const struct switch_t4a1r_result *result);

/* Checks CNTFRQ, measures TMRUS against CNTPCT over three windows, reads the four words and reads them again in eight rounds
 * 250 ms apart. Every read is bracketed by shown steps. A read that hangs the bus is not left by this code, and no software
 * limit can leave it: the person holds POWER. */
void switch_t4a1r_run(const struct switch_t4a1r_io *io, struct switch_t4a1r_result *result);

/* t4a1r_settle.c */
uint64_t switch_t4a1r_counter(void);
uint64_t switch_t4a1r_frequency(void);
int switch_t4a1r_settle(void);

/* The one gate to the device: the allowlist decides, then the raw 32 bit read runs. A refused read is not made and returns 0. */
uint32_t switch_t4a1r_access(unsigned reg);

/* t4a1r_access.c, the only place a T4-A1-R device address is used. */
void switch_t4a1r_run_on_hardware(struct switch_t4a1r_result *result, switch_t4a1r_show_fn show);
#endif
