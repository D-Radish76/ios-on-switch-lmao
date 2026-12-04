#include "t4a1.h"

static const uint32_t table[T4A1_REG_COUNT] = {
    [T4A1_TMRUS] = 0x60005010u,
    [T4A1_TMR5_PTV] = 0x60005060u,
    [T4A1_TMR7_PTV] = 0x60005070u,
    [T4A1_WDT0_CONFIG] = 0x60005100u,
    [T4A1_WDT0_STATUS] = 0x60005104u,
    [T4A1_WDT0_COMMAND] = 0x60005108u,
    [T4A1_WDT0_UNLOCK] = 0x6000510cu,
};

static const struct {
    uint8_t reg;
    uint32_t value;
} writes[T4A1_WRITE_COUNT] = {
    [T4A1_W_PTV] = {T4A1_TMR5_PTV, SWITCH_T4A1_PTV_WORD},
    [T4A1_W_CONFIG] = {T4A1_WDT0_CONFIG, SWITCH_T4A1_CONFIG_WORD},
    [T4A1_W_START] = {T4A1_WDT0_COMMAND, SWITCH_T4A1_START_WORD},
    [T4A1_O_UNLOCK] = {T4A1_WDT0_UNLOCK, SWITCH_T4A1_UNLOCK_WORD},
    [T4A1_O_DISABLE] = {T4A1_WDT0_COMMAND, SWITCH_T4A1_DISABLE_WORD},
    [T4A1_O_PTV_ZERO] = {T4A1_TMR5_PTV, SWITCH_T4A1_ZERO_WORD},
};

#ifdef SWITCH_DIAG_T4A3
_Static_assert((SWITCH_T4A1_CONFIG_WORD & SWITCH_T4A1_ACTION_BITS) == 0x00008000u, "only the PMC reset action bit is set");
#else
_Static_assert(!(SWITCH_T4A1_CONFIG_WORD & SWITCH_T4A1_ACTION_BITS), "no expiry action bit in the CONFIG word");
#endif
_Static_assert((SWITCH_T4A1_CONFIG_WORD & 0xfu) == 5u, "CONFIG names timer 5");
_Static_assert(((SWITCH_T4A1_CONFIG_WORD >> 4) & 0xffu) == SWITCH_T4A1_PERIOD, "CONFIG carries the period");
_Static_assert((SWITCH_T4A1_PTV_WORD & 0x1fffffffu) == SWITCH_T4A1_TICK_US, "PTV carries 250000 us");
_Static_assert((SWITCH_T4A1_PTV_WORD >> 30) == 3u, "PTV enable and periodic");

uint32_t switch_t4a1_address(unsigned reg)
{
    return reg < T4A1_REG_COUNT ? table[reg] : 0;
}

int switch_t4a1_may_read(unsigned reg, unsigned width)
{
    return reg < T4A1_READABLE_COUNT && width == T4A1_WIDTH;
}

int switch_t4a1_may_write(unsigned reg, uint32_t value)
{
    for (unsigned w = 0; w < T4A1_WRITE_COUNT; ++w)
        if (writes[w].reg == reg && writes[w].value == value)
            return 1;
    return 0;
}

unsigned switch_t4a1_write_reg(unsigned write)
{
    return write < T4A1_WRITE_COUNT ? writes[write].reg : T4A1_REG_COUNT;
}

uint32_t switch_t4a1_write_value(unsigned write)
{
    return write < T4A1_WRITE_COUNT ? writes[write].value : 0;
}
