#include "t3w.h"

_Static_assert(SWITCH_T3_RAIL_LIMIT_MS / 1000u * 2u <= SWITCH_T3W_WINDOW_S, "the window covers twice the rail limit");
_Static_assert(SWITCH_T3W_PERIOD <= SWITCH_T3W_PERIOD_MAX, "the period fits the 8 bit field");

static int idle_before(const struct switch_t3w_bus *bus)
{
    for (unsigned reg = T3W_TMR5_PTV; reg < T3W_READABLE_END; ++reg)
        if (bus->read(bus->context, reg))
            return 0;
    return 1;
}

int switch_t3w_wdt_stop(const struct switch_t3w_bus *bus)
{
    for (unsigned attempt = 0; attempt < SWITCH_T3W_STOP_ATTEMPTS; ++attempt) {
        bus->write(bus->context, T3W_WDT_UNLOCK, SWITCH_T3W_UNLOCK_WORD);
        bus->write(bus->context, T3W_WDT_COMMAND, SWITCH_T3W_DISABLE_WORD);
        bus->write(bus->context, T3W_TMR5_PTV, SWITCH_T3W_ZERO_WORD);
        const uint32_t ptv = bus->read(bus->context, T3W_TMR5_PTV);
        const uint32_t status = bus->read(bus->context, T3W_WDT_STATUS);
        if (ptv == SWITCH_T3W_ZERO_WORD && status != SWITCH_T3W_ALL_ONES && !(status & SWITCH_T3W_STS_ACTIVE))
            return 1;
    }
    return 0;
}

int switch_t3w_wdt_arm(const struct switch_t3w_bus *bus)
{
    if (!idle_before(bus))
        return 0;
    bus->write(bus->context, T3W_TMR5_PTV, SWITCH_T3W_PTV_WORD);
    bus->write(bus->context, T3W_WDT_CONFIG, SWITCH_T3W_CONFIG_WORD);
    if (bus->read(bus->context, T3W_TMR5_PTV) == SWITCH_T3W_PTV_WORD && bus->read(bus->context, T3W_WDT_CONFIG) == SWITCH_T3W_CONFIG_WORD) {
        bus->write(bus->context, T3W_WDT_COMMAND, SWITCH_T3W_START_WORD);
        const uint32_t status = bus->read(bus->context, T3W_WDT_STATUS);
        if (status != SWITCH_T3W_ALL_ONES && (status & SWITCH_T3W_STS_ACTIVE) && !(status & ~SWITCH_T3W_STS_KNOWN))
            return 1;
    }
    switch_t3w_wdt_stop(bus);
    return 0;
}
