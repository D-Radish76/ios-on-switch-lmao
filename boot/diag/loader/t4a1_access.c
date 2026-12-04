#include <stdint.h>
#include "t4a1.h"

/* The only code that uses a device address for T4-A1. One load and one store, each returning at once. */
__attribute__((noinline)) uint32_t switch_t4a1_read32(uint32_t address)
{
    return *(const volatile uint32_t *)(uintptr_t)address;
}

__attribute__((noinline)) void switch_t4a1_write32(uint32_t address, uint32_t value)
{
    *(volatile uint32_t *)(uintptr_t)address = value;
}

static uint32_t io_read(void *context, unsigned reg)
{
    (void)context;
    return switch_t4a1_access(reg, 0, 0);
}

static void io_write(void *context, unsigned reg, uint32_t value)
{
    (void)context;
    switch_t4a1_access(reg, 1, value);
}

static uint64_t io_ticks(void *context)
{
    (void)context;
    return switch_t4a1_counter();
}

static uint64_t io_frequency(void *context)
{
    (void)context;
    return switch_t4a1_frequency();
}

#ifdef SWITCH_DIAG_T4A3
/* An event every 2^16 counts (3.4 ms) wakes wfe, so the wait sleeps instead of reading. A missed event stream leaves the core
 * asleep: the armed timer is then the only way out, or the person holds POWER. */
static void io_park(void *context)
{
    (void)context;
    __asm__ volatile("wfe" ::: "memory");
}

static void enable_event_stream(void)
{
    __asm__ volatile("msr cntkctl_el1, %0; isb" ::"r"((uint64_t)0xf4) : "memory");
}
#endif

void switch_t4a1_run_on_hardware(struct switch_t4a1_result *result, switch_t4a1_show_fn show)
{
#ifdef SWITCH_DIAG_T4A3
    enable_event_stream();
    const struct switch_t4a1_io io = {0, io_read, io_write, show, io_ticks, io_frequency, io_park};
#else
    const struct switch_t4a1_io io = {0, io_read, io_write, show, io_ticks, io_frequency};
#endif
    switch_t4a1_run(&io, result);
}
