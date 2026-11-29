#include "guard.h"

void t4a_guard_init(t4a_guard *guard, const t4a_params *params, const t4a_io *inner, int rcm_enabled)
{
    *guard = (t4a_guard){.params = *params, .inner = *inner, .rcm_enabled = rcm_enabled};
}

static int read_allowed(const t4a_guard *guard, uint32_t address)
{
    return address == T4A_TMRUS || address == guard->params.ptv_address || address == guard->params.other_ptv_address ||
           address == T4A_CONFIG || address == T4A_STATUS || (guard->rcm_enabled && address == T4A_PMC_SCRATCH0);
}

static int write_allowed(const t4a_guard *guard, uint32_t address, uint64_t value)
{
    const t4a_params *p = &guard->params;

    if (address == p->ptv_address)
        return value == p->ptv_word || value == 0;
    if (address == T4A_CONFIG)
        return value == p->config_word && (p->reset_output || !(value & T4A_CFG_EXPIRY_ACTION_BITS));
    if (address == T4A_COMMAND)
        return value == T4A_START || value == T4A_DISABLE;
    if (address == T4A_UNLOCK)
        return value == T4A_UNLOCK_KEY;
    return guard->rcm_enabled && guard->pmc_before_known && address == T4A_PMC_SCRATCH0 &&
           (value == guard->pmc_before || value == (guard->pmc_before | T4A_RCM_REQUEST));
}

static int guard_read(void *context, uint32_t address, unsigned width, uint64_t *value)
{
    t4a_guard *guard = context;
    int status;

    if (width != 32 || !read_allowed(guard, address)) {
        guard->blocked_reads++;
        return T4A_FAULT;
    }
    status = guard->inner.read(guard->inner.context, address, width, value);
    if (status == T4A_OK && address == T4A_PMC_SCRATCH0 && !guard->pmc_before_known)
        guard->pmc_before_known = 1, guard->pmc_before = (uint32_t)*value;
    return status;
}

static int guard_write(void *context, uint32_t address, unsigned width, uint64_t value)
{
    t4a_guard *guard = context;

    if (width != 32 || !write_allowed(guard, address, value)) {
        guard->blocked_writes++;
        return T4A_FAULT;
    }
    guard->forwarded_writes++;
    return guard->inner.write(guard->inner.context, address, width, value);
}

t4a_io t4a_guard_io(t4a_guard *guard)
{
    return (t4a_io){.context = guard, .read = guard_read, .write = guard_write};
}
