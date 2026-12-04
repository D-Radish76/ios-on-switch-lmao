#ifndef SWITCH_DIAG_T4A1_H
#define SWITCH_DIAG_T4A1_H
#include <stdint.h>

/* The device image is ELF and has no .bss, so state that must exist in the raw image goes to .data. A Mach-O host names a
 * section as segment,section. */
#ifdef __ELF__
#define SWITCH_T4A1_IMAGE_DATA __attribute__((section(".data")))
#elif defined(__MACH__)
#define SWITCH_T4A1_IMAGE_DATA __attribute__((section("__DATA,__data")))
#else
#define SWITCH_T4A1_IMAGE_DATA
#endif

/* T4-A1 arms timer 5 and WDT0 with no expiry action enabled (WDT_CFG bits 12 to 15 clear), reads STS across a measured
 * interval, then stops it. Five 32 bit reads and six exact writes, listed in t4a1_regs.c; nothing else is reachable. Whether
 * clearing bits 12 to 15 prevents every reset is not known (ERISTA_T4A1_DESIGN.md). A reset enabled word is not in this image. */
enum switch_t4a1_reg {
    T4A1_TMRUS,
    T4A1_TMR5_PTV,
    T4A1_TMR7_PTV,
    T4A1_WDT0_CONFIG,
    T4A1_WDT0_STATUS,
    T4A1_WDT0_COMMAND, /* write only: never read */
    T4A1_WDT0_UNLOCK,  /* write only: never read */
    T4A1_REG_COUNT
};
#define T4A1_READABLE_COUNT 5u
#define T4A1_WIDTH          32u

/* PTV: enable, periodic, 250000 us (hekate and mainline Linux write the same unit). CONFIG: timer 5, period field 120, and
 * bits 12 to 15 (IRQ, FIQ, SYSRESET, PMCRESET) clear. The period times the 0.25 s tick is 30 s per expiry. */
#define SWITCH_T4A1_PTV_WORD     0xc003d090u
#ifdef SWITCH_DIAG_T4A3
/* C2: period 40 (10 s an expiry) and the PMC reset action, bit 15. The fourth expiry is expected to reset the console at 40 s. */
#define SWITCH_T4A1_CONFIG_WORD  0x00008285u
#else
#define SWITCH_T4A1_CONFIG_WORD  0x00000785u
#endif
#define SWITCH_T4A1_START_WORD   0x00000001u
#define SWITCH_T4A1_UNLOCK_WORD  0x0000c45au
#define SWITCH_T4A1_DISABLE_WORD 0x00000002u
#define SWITCH_T4A1_ZERO_WORD    0x00000000u
#define SWITCH_T4A1_ACTION_BITS  0x0000f000u
#ifdef SWITCH_DIAG_T4A3
#define SWITCH_T4A1_PERIOD       40u
#else
#define SWITCH_T4A1_PERIOD       120u
#endif
#define SWITCH_T4A1_TICK_US      250000u

enum switch_t4a1_write {
    T4A1_W_PTV,
    T4A1_W_CONFIG,
    T4A1_W_START,
    T4A1_O_UNLOCK,
    T4A1_O_DISABLE,
    T4A1_O_PTV_ZERO,
    T4A1_WRITE_COUNT
};

#define SWITCH_T4A1_STS_ACTIVE      (1u << 0)
#define SWITCH_T4A1_STS_COUNT(s)    (((s) >> 4) & 0xffu)
#define SWITCH_T4A1_STS_EXPIRY(s)   (((s) >> 12) & 0x3u)
#define SWITCH_T4A1_ALL_ONES        0xffffffffu
/* While the timer runs only ACTIVE, the count and the expiry field may be set. After the stop only ACTIVE is judged: the
 * count and expiry fields may keep their last value, and they are shown, not required to be zero. */
#define SWITCH_T4A1_STS_KNOWN       (SWITCH_T4A1_STS_ACTIVE | 0xffu << 4 | 0x3u << 12)
#define SWITCH_T4A1_STOP_ATTEMPTS   3u

enum {
    SWITCH_T4A1_DENIED = 0xb01,       /* the allowlist refused an access: a loader bug */
    SWITCH_T4A1_NOT_SHOWN = 0xb02,    /* a screen line was not drawn and settled, so the next step was not taken */
    SWITCH_T4A1_CLOCK = 0xb03,        /* the counters were not usable before any write: nothing was written */
    SWITCH_T4A1_STOP_ALL_ONES = 0xb04,     /* a word read as all ones: a bus answer, not register state */
    SWITCH_T4A1_BUSY = 0xb05,         /* timer 5, timer 7, CONFIG or STATUS was not zero before the first write */
    SWITCH_T4A1_READBACK = 0xb06,     /* a word did not read back as written */
    SWITCH_T4A1_NOT_COUNTING = 0xb07, /* STS was not active, or its count did not decrease across the interval */
    SWITCH_T4A1_EARLY_EXPIRY = 0xb08, /* the expiry field was not 0 */
    SWITCH_T4A1_WAIT = 0xb09,         /* the interval did not pass before the deadline or the read cap */
    SWITCH_T4A1_TIME_MISMATCH = 0xb0a, /* TMRUS and CNTPCT disagree over the interval */
    SWITCH_T4A1_STOP_FAILED = 0xb0b,  /* PTV or STS did not read idle after the stop writes: not a normal end, no reset follows */
    SWITCH_T4A1_ARMED_TIME = 0xb0c,   /* the armed limit passed */
    SWITCH_T4A1_RESEND = 0xb0d,       /* a write that arms was asked for twice, or while the timer was being stopped */
    SWITCH_T4A1_STATUS_BITS = 0xb0e,  /* STS held a bit outside ACTIVE, count and expiry while the timer ran */
    SWITCH_T4A1_NO_RESET = 0xb0f,     /* C2 only: the wait cap passed and the console had not reset; the stop sequence follows */
};

/* Phase p is announced by step 1 + 2 p and reported by 2 + 2 p. */
enum switch_t4a1_phase {
    T4A1_PHASE_CALIBRATE,
    T4A1_PHASE_PRECHECK,
    T4A1_PHASE_PTV,
    T4A1_PHASE_CONFIG,
    T4A1_PHASE_START,
    T4A1_PHASE_CONFIRM,
    T4A1_PHASE_STOP,
    T4A1_PHASE_COUNT
};
#define SWITCH_T4A1_STEP_START    0u
#define SWITCH_T4A1_STEP_BEGIN(p) (1u + 2u * (p))
#define SWITCH_T4A1_STEP_DONE(p)  (2u + 2u * (p))
#define SWITCH_T4A1_STEP_COMPLETE (1u + 2u * T4A1_PHASE_COUNT)

/* What is known about the timer. Only a PTV of zero and an inactive STS after the stop writes confirm it stopped. */
enum switch_t4a1_timer {
    T4A1_TIMER_UNTOUCHED = 0,   /* START was never sent */
    T4A1_TIMER_MAYBE_COUNTING,  /* START was sent and no idle read has followed the stop writes */
    T4A1_TIMER_STOPPED,         /* PTV read 0 and STS read inactive after the stop writes */
};

enum switch_t4a1_evidence {
    T4A1_EVIDENCE_NONE = 0,
    T4A1_EVIDENCE_COUNT_DECREASED,
};

/* Both clocks run on the 19.2 MHz counter. The interval is two PTV ticks, so the count must fall by at least one. */
#define SWITCH_T4A1_CNTFRQ             19200000u
#define SWITCH_T4A1_TARGET_US          500000u
#define SWITCH_T4A1_DEADLINE_MS        2000u
#ifdef SWITCH_DIAG_T4A3
/* The wait cap, the sampling step and the armed limit, which must exceed the cap by the time the stop sequence needs. */
#define SWITCH_T4A3_WAIT_CAP_MS        55000u
#define SWITCH_T4A3_SAMPLE_MS          1000u
#define SWITCH_T4A1_ARMED_LIMIT_MS     65000u
#else
#define SWITCH_T4A1_ARMED_LIMIT_MS     5000u
#endif
#define SWITCH_T4A1_CALIBRATE_MS       10u
#define SWITCH_T4A1_CALIBRATE_READS    200000u
#define SWITCH_T4A1_CAP_MIN            100u
#define SWITCH_T4A1_CAP_MAX            50000000u
#define SWITCH_T4A1_SETTLE_MS          100u
/* The two clocks may differ by 50 permille of the CNTPCT interval over the same reads. T4-A1-R measured under 1 permille once. Both
 * clocks come from the one 19.2 MHz source, so this does not detect a fault common to them. The read caps end a wait by count, not
 * by time: their times are estimates from T4-A1-R's rate of about 7 us a read, and a hung read is not helped by either. */
#define SWITCH_T4A1_AGREE_PERMILLE     50u

struct switch_t4a1_result;
typedef int (*switch_t4a1_show_fn)(void *context, unsigned step, const struct switch_t4a1_result *result);

struct switch_t4a1_io {
    void *context;
    uint32_t (*read)(void *context, unsigned reg);
    void (*write)(void *context, unsigned reg, uint32_t value);
    switch_t4a1_show_fn show; /* null: no screen, every step counts as shown */
    uint64_t (*ticks)(void *context);     /* CNTPCT */
    uint64_t (*frequency)(void *context); /* CNTFRQ */
#ifdef SWITCH_DIAG_T4A3
    void (*park)(void *context); /* returns at the next event of the event stream (wfe); the C2 wait calls it between samples */
#endif
};

struct switch_t4a1_result {
    int stop;
    unsigned reads;
    unsigned writes;
    uint32_t issued;     /* bit w set once write w was sent to the gate */
    uint32_t mismatched; /* bit w set when write w did not read back as written */
    uint32_t readback[T4A1_WRITE_COUNT];
    uint32_t before[4]; /* TMR7 PTV, TMR5 PTV, CONFIG, STATUS before the first write */
    unsigned timer;     /* switch_t4a1_timer */
    unsigned evidence;
    uint32_t calibrate_reads, calibrate_cnt_us, calibrate_tmrus_us, read_cap;
    uint32_t wait_reads, interval_tmrus_us, interval_cnt_us;
    uint32_t tmrus0, tmrus1, status0, status1;
    uint32_t stop_ptv, stop_status;
    uint64_t armed_at;
    unsigned stop_ran;
    unsigned stop_attempts;
    unsigned stop_confirmed; /* PTV read 0 and STS inactive after a stop attempt */
    unsigned stopping;       /* the stop sequence is under way: nothing that arms may be sent */
#ifdef SWITCH_DIAG_T4A3
    uint32_t wait_samples, wait_elapsed_us, expiry_max, wait_status_last;
#endif
};

uint32_t switch_t4a1_address(unsigned reg);
int switch_t4a1_may_read(unsigned reg, unsigned width);
/* Nonzero only for one of the six listed words at the register it is listed for. */
int switch_t4a1_may_write(unsigned reg, uint32_t value);
unsigned switch_t4a1_write_reg(unsigned write);
uint32_t switch_t4a1_write_value(unsigned write);

/* Time, as pure functions of counter values. Zero or a refusal when the counter is not the 19.2 MHz one. */
uint64_t switch_t4a1_ticks_us(uint64_t ticks, uint64_t cntfrq);
uint64_t switch_t4a1_ms_ticks(uint64_t cntfrq, unsigned milliseconds);
/* TMRUS reads that fit twice into the deadline, doubled, from a read-only calibration; zero when it cannot be sized. */
uint32_t switch_t4a1_read_cap(uint32_t reads, uint64_t ticks, uint64_t cntfrq);
int switch_t4a1_clocks_agree(uint64_t tmrus_us, uint64_t cnt_us);

/* Calibrates the clocks with reads only, checks the idle state, writes PTV, CONFIG and START, reads STS across the
 * interval and stops the timer. The stop sequence runs whenever any word was written, whatever ended the run. A hang of the
 * bus is not left by this code, and no software limit can leave it: the person holds POWER. */
void switch_t4a1_run(const struct switch_t4a1_io *io, struct switch_t4a1_result *result);

/* Nonzero when the run is a pass: the count fell, nothing stopped the run, the timer is confirmed stopped. A final line that
 * was not drawn sets a stop code, so it is not a pass. */
int switch_t4a1_passed(const struct switch_t4a1_result *result);

/* The stop code that refuses to send an arming write (PTV, CONFIG, START), or 0. An arming write is refused when it was
 * sent before, when the stop sequence has started and after any stop code. */
int switch_t4a1_arm_refused(const struct switch_t4a1_result *result, unsigned write);

/* What the exception handler must do after switch_t4a1_exception_stop. */
enum {
    T4A1_EXC_NOTHING = 0,       /* nothing was written: go on as for any exception */
    T4A1_EXC_STOPPED,           /* the stop is confirmed: go on as for any exception */
    T4A1_EXC_HALT,              /* the stop is not confirmed, or it ran inside another stop: draw, then halt, no reset */
    T4A1_EXC_HALT_NO_DRAW       /* an exception inside the exception stop: halt at once, draw nothing */
};

/* Called first by the exception handler, before it draws anything. Runs the stop sequence if the run wrote anything and has
 * not confirmed the stop, with up to three attempts and no screen. It does not make a hung bus access return. */
unsigned switch_t4a1_exception_stop(void);

/* t4a1_settle.c */
uint64_t switch_t4a1_counter(void);
uint64_t switch_t4a1_frequency(void);
int switch_t4a1_settle(void);

/* The one gate to the device: the allowlist decides, then the raw 32 bit access runs. A refused access is not made. */
uint32_t switch_t4a1_access(unsigned reg, int write, uint32_t value);

/* t4a1_access.c, the only place a T4-A1 device address is used. */
void switch_t4a1_run_on_hardware(struct switch_t4a1_result *result, switch_t4a1_show_fn show);
#endif
