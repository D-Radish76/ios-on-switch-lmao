#include "sim.h"

void t4a_sim_init(t4a_sim *sim, uint32_t ptv_address)
{
    *sim = (t4a_sim){.ptv_address = ptv_address};
}

void t4a_sim_inject(t4a_sim *sim, unsigned access_index, enum t4a_fault_kind kind)
{
    if (sim->injected < 2) {
        sim->fault_index[sim->injected] = access_index;
        sim->fault_kind[sim->injected++] = kind;
    }
}

int t4a_sim_counting(const t4a_sim *sim)
{
    return sim->started && !sim->disabled && sim->ptv != 0;
}

uint32_t t4a_sim_status(const t4a_sim *sim)
{
    uint32_t tick = sim->ptv & 0x1fffffffu, period = (sim->config >> 4) & 0xffu;
    uint64_t ticks, expiries;

    if (!sim->started || sim->disabled || sim->sts_fault == T4A_STS_NEVER_ACTIVE || !period)
        return sim->status;
    ticks = tick && sim->sts_fault != T4A_STS_STATIC_COUNT ? sim->elapsed_us / tick : 0;
    expiries = sim->sts_fault == T4A_STS_EARLY_EXPIRY ? 1 : ticks / period;
    return 1u | (uint32_t)(period - ticks % period) << 4 | (uint32_t)(expiries > 3 ? 3 : expiries) << 12;
}

void t4a_sim_advance(t4a_sim *sim, uint64_t microseconds)
{
    uint32_t tick = sim->ptv & 0x1fffffffu, period = (sim->config >> 4) & 0xffu;

    if (!sim->started || sim->disabled || sim->reset_taken)
        return;
    sim->elapsed_us += microseconds;
    if (tick && period && sim->elapsed_us / tick / period >= 4) {
        if (!(sim->config & 0xc000u)) {
            sim->expired_without_reset = 1;
            return;
        }
        sim->reset_taken = 1;
        sim->landing_rcm = (sim->pmc_scratch0 & T4A_RCM_REQUEST) != 0;
        sim->started = 0;
    }
}

static enum t4a_fault_kind next_fault(t4a_sim *sim)
{
    unsigned index = sim->accesses++;
    t4a_sim_advance(sim, sim->us_per_access);
    for (unsigned i = 0; i < sim->injected; i++)
        if (index == sim->fault_index[i])
            return sim->fault_kind[i];
    return T4A_FAULT_NONE;
}

static void record(t4a_sim *sim, int is_write, uint32_t address, unsigned width, uint64_t value, int status)
{
    if (sim->logged < T4A_LOG_MAX)
        sim->log[sim->logged++] = (t4a_access){is_write, address, width, value, status};
}

static int sim_read(void *context, uint32_t address, unsigned width, uint64_t *value)
{
    t4a_sim *sim = context;
    enum t4a_fault_kind fault = next_fault(sim);
    uint64_t seen = 0;
    int status = T4A_OK;

    if (sim->hung)
        status = T4A_HANG;
    else if (fault == T4A_FAULT_HANG)
        sim->hung = 1, status = T4A_HANG;
    else if (fault == T4A_FAULT_BUS)
        status = T4A_FAULT;
    else {
        if (address == sim->ptv_address)
            seen = sim->ptv;
        else if (address == T4A_CONFIG)
            seen = sim->config;
        else if (address == sim->other_ptv_address)
            seen = sim->other_ptv;
        else if (address == T4A_STATUS)
            seen = ++sim->status_reads == 2 && sim->sts_fault == T4A_STS_IDLE_ON_SECOND_READ ? t4a_sim_status(sim) & ~1u : t4a_sim_status(sim);
        else if (address == T4A_PMC_SCRATCH0)
            seen = sim->pmc_scratch0;
        else if (address == T4A_TMRUS)
            seen = (uint32_t)(0x1000u + 100u * sim->accesses + sim->elapsed_us);
        if (address == T4A_TMRUS && sim->tmrus_frozen)
            seen = 0x1000u;
        if (address == T4A_TMRUS && sim->tmrus_backwards)
            seen = 0x1000000u - 100u * sim->accesses;
        if (fault == T4A_FAULT_CORRUPT)
            seen ^= 1;
        *value = seen;
    }
    record(sim, 0, address, width, seen, status);
    return status;
}

static void apply(t4a_sim *sim, uint32_t address, uint64_t value)
{
    if (address == sim->ptv_address)
        sim->ptv = (uint32_t)value;
    else if (address == T4A_CONFIG)
        sim->config = (uint32_t)value;
    else if (address == T4A_PMC_SCRATCH0)
        sim->pmc_scratch0 = (uint32_t)value;
    else if (address == T4A_UNLOCK)
        sim->unlocked = value == T4A_UNLOCK_KEY;
    else if (address == T4A_COMMAND && value == T4A_START) {
        sim->started = 1;
        sim->disabled = 0;
        sim->elapsed_us = 0;
        sim->starts++;
    } else if (address == T4A_COMMAND && value == T4A_DISABLE && sim->unlocked)
        sim->disabled = 1;
    else
        sim->stray_writes++;
}

static int sim_write(void *context, uint32_t address, unsigned width, uint64_t value)
{
    t4a_sim *sim = context;
    enum t4a_fault_kind fault = next_fault(sim);
    int status = T4A_OK;

    if (sim->hung)
        status = T4A_HANG;
    else if (fault == T4A_FAULT_HANG)
        sim->hung = 1, status = T4A_HANG;
    else if (fault == T4A_FAULT_BUS)
        status = T4A_FAULT;
    else if (fault != T4A_FAULT_DROP)
        apply(sim, address, fault == T4A_FAULT_CORRUPT ? value ^ 1 : value);
    record(sim, 1, address, width, value, status);
    return status;
}

t4a_io t4a_sim_io(t4a_sim *sim)
{
    return (t4a_io){.context = sim, .read = sim_read, .write = sim_write};
}
