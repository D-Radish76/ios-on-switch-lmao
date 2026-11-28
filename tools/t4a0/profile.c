#include "profile.h"

#define MAINLINE_PTV_US 250000u

int t4a_timer_ptv_address(uint32_t id, uint32_t *address)
{
    if (id == 5)
        *address = 0x60005060u;
    else if (id == 7)
        *address = 0x60005070u;
    else
        return -1;
    return 0;
}

int t4a_profile_make(t4a_params *params, enum t4a_profile profile, uint32_t source, uint32_t timeout_s)
{
    uint64_t ptv, period;
    uint32_t address;

    if (timeout_s < T4A_TIMEOUT_MIN || timeout_s > T4A_TIMEOUT_MAX || t4a_timer_ptv_address(source, &address))
        return -1;
    if (profile == T4A_PROFILE_NVIDIA)
        ptv = (uint64_t)timeout_s * 1000000u / T4A_EXPIRY_COUNT, period = 1;
    else
        ptv = MAINLINE_PTV_US, period = timeout_s;
    if (ptv > T4A_PTV_COUNT_MASK || period > 0xff)
        return -1;
    return t4a_params_make(params, source, (uint32_t)period, (uint32_t)ptv);
}

int t4a_params_consistent(const t4a_params *params)
{
    uint32_t address;

    return t4a_timer_ptv_address(params->config_word & 0xf, &address) == 0 && address == params->ptv_address &&
           (params->config_word & ~T4A_CONFIG_USED_BITS) == 0;
}

uint32_t t4a_params_period(const t4a_params *params)
{
    return (params->config_word >> 4) & 0xff;
}

uint32_t t4a_params_ptv_count(const t4a_params *params)
{
    return params->ptv_word & T4A_PTV_COUNT_MASK;
}

uint64_t t4a_params_total_us(const t4a_params *params)
{
    return (uint64_t)T4A_EXPIRY_COUNT * t4a_params_ptv_count(params) * t4a_params_period(params);
}
