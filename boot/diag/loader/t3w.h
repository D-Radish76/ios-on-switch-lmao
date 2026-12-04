#ifndef SWITCH_DIAG_T3W_H
#define SWITCH_DIAG_T3W_H
#include <stdint.h>
#include "t3.h"

/* T3-W's watchdog plan: how long the reset timer must run around T3's rail-on window, and what to do about it once the rail is
 * read. Pure functions with no register access; no image links them yet. Whether a WDT0 reset happens, and where the console
 * lands, is what C2 measures, so the one fact it feeds in is `reset_seen`. */

/* Stop codes of T3 with the watchdog hooks (SWITCH_DIAG_T3W), beside T3's own 0xa01 to 0xa0b. */
#define SWITCH_T3_WDT_ARM  0xa0c /* the timer could not be armed, so the rail was not switched on */
#define SWITCH_T3_WDT_STOP 0xa0d /* the rail is off and the timer could not be stopped */

/* With the reset bit set the console resets at the fourth expiry: period * 4 * 0.25 s, which is the period in seconds. That is
 * derived from T4-A1's one measured rate, not observed (C2 measures it). */
#define SWITCH_T3W_PERIOD_MAX      255u
#define SWITCH_T3W_MARGIN_S        10u

/* The time from the arming write to the confirmed rail off is at most the rail limit plus the screen steps and the off sequence. 30 s
 * covers it with the rail limit's 15 s doubled, so the period is 40: the one C2 ran (CONFIG 00008285, dark at about 40 s). */
#define SWITCH_T3W_WINDOW_S  30u
#define SWITCH_T3W_PERIOD    (SWITCH_T3W_WINDOW_S + SWITCH_T3W_MARGIN_S)

/* Whether the loader may rely on a WDT0 reset to end an unconfirmed rail. C2 showed the screen going dark at about 40 s and nothing
 * else: the reset cause was not read and nothing shows a reset turns GPIO A5 off, so this stays 0 and an unconfirmed rail means
 * the person holds POWER (HOLD_POWER). */
#define SWITCH_T3W_RESET_SEEN 0

/* Same words as T4-A1's C2 (PTV 250000 us enable and periodic; CONFIG timer 5, PMC reset bit 15), whose stop sequence C1 ran. */
#define SWITCH_T3W_PTV_WORD     0xc003d090u
#define SWITCH_T3W_CONFIG_WORD  (0x00008005u | (SWITCH_T3W_PERIOD << 4))
#define SWITCH_T3W_START_WORD   0x00000001u
#define SWITCH_T3W_UNLOCK_WORD  0x0000c45au
#define SWITCH_T3W_DISABLE_WORD 0x00000002u
#define SWITCH_T3W_ZERO_WORD    0x00000000u
#define SWITCH_T3W_STOP_ATTEMPTS 3u
#define SWITCH_T3W_STS_ACTIVE   1u
#define SWITCH_T3W_STS_KNOWN    (1u | 0xffu << 4 | 0x3u << 12)
#define SWITCH_T3W_ALL_ONES     0xffffffffu

/* Registers after T3's own, so T3's state reads (every register below T3_REG_COUNT) never touch them. COMMAND and UNLOCK are
 * write only: the gate refuses a read of them. */
enum switch_t3w_reg {
    T3W_TMR5_PTV = T3_REG_COUNT,
    T3W_TMR7_PTV,
    T3W_WDT_CONFIG,
    T3W_WDT_STATUS,
    T3W_WDT_COMMAND,
    T3W_WDT_UNLOCK,
    T3W_REG_END
};
#define T3W_READABLE_END T3W_WDT_COMMAND

/* The step that shows the timer line, after the off sequence and the timer decision. */
#define SWITCH_T3W_STEP_TIMER (SWITCH_T3_STEP_COMPLETE + 1u)

/* The timer through T3's own gate: the register read and write functions of the io, nothing else touches a device. */
struct switch_t3w_bus {
    void *context;
    uint32_t (*read)(void *context, unsigned reg);
    void (*write)(void *context, unsigned reg, uint32_t value);
};
/* Nonzero once the timer reads as armed. TMR5, TMR7, CONFIG and STATUS must all read zero first, or nothing is written. A run
 * that wrote and did not end armed runs the stop sequence before it returns zero. */
int switch_t3w_wdt_arm(const struct switch_t3w_bus *bus);
/* Nonzero once PTV and STATUS read idle after unlock, disable and PTV zero (up to three attempts). */
int switch_t3w_wdt_stop(const struct switch_t3w_bus *bus);

/* The period for a window that may take `window_s` seconds from the arming write to the confirmed rail off, or 0 if none fits. It
 * is the window plus a margin, so the timer cannot expire inside a normal run, and it must fit the 8 bit period field. */
uint32_t switch_t3w_period(uint32_t window_s);

enum switch_t3w_action {
    T3W_STOP_TIMER,        /* the rail is read off: stop the timer, end normally */
    T3W_LEAVE_ARMED,       /* the rail is not read off and a reset is known to happen: let it, and say so on the screen */
    T3W_HOLD_POWER,        /* the rail is not read off and a reset is not known to happen: no timer write, the person holds POWER */
};

/* `rail_off` is T3's own confirmation (a read of the output latch). A rail that is not confirmed off never lets the loader stop
 * a timer that may be its only way out, and never makes it rely on a reset that has not been seen. */
unsigned switch_t3w_after_rail(int rail_off, int reset_seen);
#endif
