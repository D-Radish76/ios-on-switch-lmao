#include "ext_rig.h"

static void table(void)
{
    uint32_t address;
    t4a_params p;
    XCHECK(t4a_timer_ptv_address(5, &address) == 0 && address == 0x60005060u, "TMR5");
    XCHECK(t4a_timer_ptv_address(7, &address) == 0 && address == 0x60005070u, "TMR7");
    for (uint32_t id = 0; id < 16; id++)
        if (id != 5 && id != 7)
            XCHECK(t4a_timer_ptv_address(id, &address) != 0, "id %u is not offered", id);
    for (int kind = 0; kind < 2; kind++) {
        XCHECK(t4a_profile_make(&p, kind, 0, 60) != 0, "source 0 (0x60005088) refused by the profile builder");
        XCHECK(t4a_profile_make(&p, kind, 6, 60) != 0 && t4a_profile_make(&p, kind, 9, 60) != 0, "TMR6 and TMR9 refused");
        XCHECK(t4a_profile_make(&p, kind, 5, 60) == 0 && t4a_params_consistent(&p), "5 is consistent");
        XCHECK(p.other_ptv_address == 0x60005070u, "the other candidate of 5 is 7");
        XCHECK(t4a_profile_make(&p, kind, 7, 60) == 0 && t4a_params_consistent(&p) && p.other_ptv_address == 0x60005060u, "7");
    }
}

static void consistency(void)
{
    t4a_params base, p;
    t4a_profile_make(&base, T4A_PROFILE_MAINLINE, 5, 60);
    p = base;
    p.ptv_address = 0x60005070u;
    XCHECK(!t4a_params_consistent(&p), "id 5 with the TMR7 address");
    p = base;
    p.config_word = (p.config_word & ~0xfu) | 7;
    XCHECK(!t4a_params_consistent(&p), "id 7 with the TMR5 address");
    for (uint32_t id = 0; id < 16; id++) {
        p = base;
        p.config_word = (p.config_word & ~0xfu) | id;
        XCHECK(t4a_params_consistent(&p) == (id == 5), "id %u against the TMR5 address", id);
    }
    for (int bit = 0; bit < 32; bit++) {
        p = base;
        p.config_word ^= 1u << bit;
        int used = (T4A_CONFIG_USED_BITS >> bit) & 1;
        XCHECK(t4a_params_consistent(&p) == (used && bit >= 4), "config bit %d flipped", bit);
    }
}

static void check_profile(enum t4a_profile kind, uint32_t source, uint32_t timeout)
{
    t4a_params p;
    uint64_t total, wide = (uint64_t)timeout * 1000000u;
    XCHECK(t4a_profile_make(&p, kind, source, timeout) == 0, "make %d/%u/%u", kind, source, timeout);
    total = t4a_params_total_us(&p);
    XCHECK(total == wide, "profile %d timeout %u totals %llu us", kind, timeout, (unsigned long long)total);
    XCHECK(t4a_params_ptv_count(&p) >= 1 && t4a_params_ptv_count(&p) <= T4A_PTV_COUNT_MASK, "PTV fits 29 bits");
    XCHECK(t4a_params_period(&p) >= 1 && t4a_params_period(&p) <= 0xff, "period fits 8 bits");
    XCHECK((p.ptv_word & ~(0xc0000000u | T4A_PTV_COUNT_MASK)) == 0 && (p.ptv_word >> 30) == 3, "PTV word is EN, PERIODIC, count");
    XCHECK((p.config_word & ~T4A_CONFIG_USED_BITS) == 0 && (p.config_word & 0x8000u) && (p.config_word & 0xf) == source,
           "config word uses id, period and bit 15 only");
    if (kind == T4A_PROFILE_NVIDIA) {
        XCHECK(wide % T4A_EXPIRY_COUNT == 0, "timeout %u divides into four exact PTV counts", timeout);
        XCHECK(t4a_params_period(&p) == 1 && t4a_params_ptv_count(&p) == (uint32_t)(timeout * 1000000u / 4u),
               "NVIDIA: period 1, PTV timeout/4 s");
        XCHECK(wide <= 0xffffffffu, "NVIDIA: timeout*1e6 does not wrap 32 bits for %u", timeout);
        XCHECK(t4a_params_ptv_count(&p) < (1u << 26), "NVIDIA: PTV needs 26 bits at most");
    } else {
        XCHECK(t4a_params_ptv_count(&p) == 250000u && t4a_params_period(&p) == timeout, "mainline: PTV 250000 us, period timeout");
        XCHECK(t4a_params_ptv_count(&p) < (1u << 18), "mainline: PTV needs 18 bits");
    }
}

static void profiles(void)
{
    t4a_params p;
    for (uint32_t timeout = T4A_TIMEOUT_MIN; timeout <= T4A_TIMEOUT_MAX; timeout++)
        for (int kind = 0; kind < 2; kind++)
            for (uint32_t source = 5; source <= 7; source += 2)
                check_profile(kind, source, timeout);
    static const uint32_t bad[] = {0, 256, 257, 4294, 4295, 0x7fffffffu, 0xffffffffu};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++)
        for (int kind = 0; kind < 2; kind++)
            XCHECK(t4a_profile_make(&p, kind, 5, bad[i]) != 0, "timeout %u refused by profile %d", bad[i], kind);
    XCHECK((uint32_t)(4295u * 1000000u) < 4295u * 1000000ull, "a 32-bit product would wrap from 4295 s on");
    for (uint32_t timeout = 1; timeout <= 255; timeout++) {
        t4a_params a, b;
        t4a_profile_make(&a, T4A_PROFILE_NVIDIA, 5, timeout);
        t4a_profile_make(&b, T4A_PROFILE_MAINLINE, 5, timeout);
        XCHECK(t4a_params_total_us(&a) == t4a_params_total_us(&b), "both profiles agree on the total for %u s", timeout);
        XCHECK((a.ptv_word != b.ptv_word && a.config_word != b.config_word) == (timeout != 1), "profile words differ for %u s except at 1 s", timeout);
    }
}

void run_profile_tests(void)
{
    table();
    consistency();
    profiles();
}
