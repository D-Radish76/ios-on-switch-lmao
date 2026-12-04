/* Runs the real T4-A1 loader logic against a model console and prints the lines the screen holds at the end (the START line,
 * rows 1 to 8). A model, not hardware: TMRUS and CNTPCT advance with every access, timer 5 counts down 0.25 s ticks, WDT0
 * has no expiry action. argv[1] picks a fault: none, flat (the count never falls), stuck (the disable is ignored). */
#include <stdio.h>
#include <string.h>

#include "t4a1.h"
#include "t4a1_report.h"

static uint64_t now;
static uint32_t ptv, config;
static int armed, unlocked, flat, stuck;
static uint64_t armed_at, armed_us_max;
static int reset_fired;
static char rows[10][SWITCH_DIAG_LINE_MAX + 2];

/* The model's reset: four expiries of 120 ticks of 0.25 s, with the PMC reset action bit set. Checked on every access. */
static void watch(void)
{
    if (!armed)
        return;
    const uint64_t armed_us = (now - armed_at) * 5 / 96;
    if (armed_us > armed_us_max)
        armed_us_max = armed_us;
    if ((config & 0x8000u) && armed_us >= 4u * SWITCH_T4A1_PERIOD * SWITCH_T4A1_TICK_US)
        reset_fired = 1;
}

static uint32_t tmrus(void) { return (uint32_t)(now * 5 / 96); }

static uint32_t status(void)
{
    if (!armed)
        return 0;
    const uint64_t done = flat ? 0 : (now - armed_at) * 5 / 96 / SWITCH_T4A1_TICK_US;
    return 1u | (uint32_t)(done >= SWITCH_T4A1_PERIOD ? 0 : SWITCH_T4A1_PERIOD - done) << 4;
}

static uint32_t io_read(void *c, unsigned reg)
{
    (void)c;
    now += 100;
    watch();
    switch (reg) {
    case T4A1_TMRUS: return tmrus();
    case T4A1_TMR5_PTV: return ptv;
    case T4A1_TMR7_PTV: return 0;
    case T4A1_WDT0_CONFIG: return config;
    case T4A1_WDT0_STATUS: return status();
    default: return 0;
    }
}

static void io_write(void *c, unsigned reg, uint32_t value)
{
    (void)c;
    now += 100;
    watch();
    if (reg == T4A1_TMR5_PTV)
        ptv = value;
    else if (reg == T4A1_WDT0_CONFIG)
        config = value;
    else if (reg == T4A1_WDT0_UNLOCK)
        unlocked = value == SWITCH_T4A1_UNLOCK_WORD;
    else if (reg == T4A1_WDT0_COMMAND) {
        if (value == SWITCH_T4A1_START_WORD && ptv && config)
            armed = 1, armed_at = now;
        else if (value == SWITCH_T4A1_DISABLE_WORD && unlocked && !stuck)
            armed = 0;
    }
}

static int io_show(void *c, unsigned step, const struct switch_t4a1_result *r)
{
    (void)c;
    struct switch_t4a1_line line;
    switch_t4a1_screen_line(step, r, &line);
    const unsigned row = step == SWITCH_T4A1_STEP_START ? 0 : line.row;
    unsigned n = line.text.length;
    while (n && line.text.text[n - 1] == ' ')
        --n;
    snprintf(rows[row], sizeof(rows[row]), "%.*s", (int)n, line.text.text);
    now += 1920000;
    return 1;
}

static uint64_t io_ticks(void *c) { (void)c; return now; }
static uint64_t io_freq(void *c) { (void)c; return 19200000u; }

int main(int argc, char **argv)
{
    flat = argc > 1 && !strcmp(argv[1], "flat");
    stuck = argc > 1 && !strcmp(argv[1], "stuck");
    const struct switch_t4a1_io io = {0, io_read, io_write, io_show, io_ticks, io_freq};
    struct switch_t4a1_result result;
    switch_t4a1_run(&io, &result);
    watch();
    for (unsigned row = 0; row <= 8; ++row)
        puts(rows[row]);
    if (argc > 2 && !strcmp(argv[2], "meta"))
        printf("META armed=%d armed_us_max=%llu reset_fired=%d\n", armed, (unsigned long long)armed_us_max, reset_fired);
    return 0;
}
