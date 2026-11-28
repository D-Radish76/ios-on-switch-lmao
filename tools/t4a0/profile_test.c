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
    for (int kind = 0; kind < 2; kind++)
        for (uint32_t source = 5; source <= 7; source += 2)
            for (uint32_t timeout = 1; timeout <= 255; timeout += 7) {
                t4a_profile_make(&base, kind, source, timeout);
                XCHECK(t4a_params_consistent(&base), "made params are consistent");
                for (int field = 0; field < 4; field++)
                    for (int bit = 0; bit < 32; bit++) {
                        p = base;
                        (field == 0 ? &p.ptv_word : field == 1 ? &p.config_word : field == 2 ? &p.ptv_address : &p.other_ptv_address)[0] ^= 1u << bit;
                        XCHECK(!t4a_params_consistent(&p), "kind %d source %u timeout %u field %d bit %d flipped", kind, source, timeout, field, bit);
                    }
                for (int bit = 0; bit < 32; bit++) {
                    p = base;
                    p.profile ^= 1u << bit;
                    XCHECK(!t4a_params_consistent(&p) || (bit == 0 && timeout == 1), "profile field bit %d flipped", bit);
                    p = base;
                    p.timeout_s ^= 1u << bit;
                    XCHECK(!t4a_params_consistent(&p), "timeout field bit %d flipped", bit);
                }
                p = base;
                p.profile = kind ? T4A_PROFILE_NVIDIA : T4A_PROFILE_MAINLINE;
                XCHECK(!t4a_params_consistent(&p) || timeout == 1, "profile swapped (%d, %u s)", kind, timeout);
                p = base;
                p.other_ptv_address = p.ptv_address;
                XCHECK(!t4a_params_consistent(&p), "other PTV equal to own");
                p = base;
                p.profile = T4A_PROFILE_UNSET;
                XCHECK(!t4a_params_consistent(&p), "unset profile");
            }
    t4a_params_make(&p, 5, 4, 250000);
    XCHECK(!t4a_params_consistent(&p), "params from the raw builder carry no profile");
}

static void bad_profile_values(void)
{
    t4a_params p;
    static const int kinds[] = {-1, 2, 3, 0xff, 0x100, 0x7fffffff};
    for (unsigned i = 0; i < sizeof kinds / sizeof kinds[0]; i++)
        XCHECK(t4a_profile_make(&p, (enum t4a_profile)kinds[i], 5, 60) != 0, "profile value %d refused", kinds[i]);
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
    bad_profile_values();
    profiles();
}
