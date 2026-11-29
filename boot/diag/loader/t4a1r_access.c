#include <stdint.h>
#include "t4a1r.h"

/* The only code that uses a device address for T4-A1-R. It loads and returns; there is no store counterpart. */
__attribute__((noinline)) uint32_t switch_t4a1r_read32(uint32_t address)
{
    return *(const volatile uint32_t *)(uintptr_t)address;
}

static uint32_t io_read(void *context, unsigned reg)
{
    (void)context;
    return switch_t4a1r_access(reg);
}

static uint64_t io_ticks(void *context)
{
    (void)context;
    return switch_t4a1r_counter();
}

static uint64_t io_frequency(void *context)
{
    (void)context;
    return switch_t4a1r_frequency();
}

void switch_t4a1r_run_on_hardware(struct switch_t4a1r_result *result, switch_t4a1r_show_fn show)
{
    const struct switch_t4a1r_io io = {0, io_read, show, io_ticks, io_frequency};
    switch_t4a1r_run(&io, result);
}
