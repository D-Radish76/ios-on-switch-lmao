#include "t4a1r.h"

static const uint32_t table[T4A1R_REG_COUNT] = {
    [T4A1R_TMRUS] = 0x60005010u,
    [T4A1R_TMR5_PTV] = 0x60005060u,
    [T4A1R_TMR7_PTV] = 0x60005070u,
    [T4A1R_WDT0_CONFIG] = 0x60005100u,
    [T4A1R_WDT0_STATUS] = 0x60005104u,
};

uint32_t switch_t4a1r_address(unsigned reg)
{
    return reg < T4A1R_REG_COUNT ? table[reg] : 0;
}

int switch_t4a1r_may_read(unsigned reg, unsigned width)
{
    return reg < T4A1R_REG_COUNT && width == T4A1R_WIDTH;
}
