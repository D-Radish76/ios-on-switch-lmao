#ifndef SWITCH_DIAG_T3W_H
#define SWITCH_DIAG_T3W_H
#include <stdint.h>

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
