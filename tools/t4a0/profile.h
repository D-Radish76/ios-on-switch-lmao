#ifndef T4A0_PROFILE_H
#define T4A0_PROFILE_H

#include "gate.h"

#define T4A_EXPIRY_COUNT 4u
#define T4A_TIMEOUT_MIN 1u
#define T4A_TIMEOUT_MAX 255u
#define T4A_PTV_COUNT_MASK 0x1fffffffu
#define T4A_CONFIG_USED_BITS 0x8fffu

enum t4a_profile { T4A_PROFILE_NVIDIA, T4A_PROFILE_MAINLINE };

/* Timer id to PTV address, read from the two driver texts and heartbeat.h: 5 is 0x60005060 and 7 is 0x60005070. The
 * mapping is an assumption until a TRM table confirms it. Id 0 (0x60005088) is not offered. */
int t4a_timer_ptv_address(uint32_t id, uint32_t *address);

/* Both profiles total timeout_s seconds over T4A_EXPIRY_COUNT expiries. NVIDIA: PTV timeout/4 s, period field 1.
 * Mainline: PTV 0.25 s, period field timeout. */
int t4a_profile_make(t4a_params *params, enum t4a_profile profile, uint32_t source, uint32_t timeout_s);

/* The same words with CFG bits 12 to 15 clear: the counter runs and STS reports, no expiry action is enabled. Whether
 * that guarantees no reset is not known (see ERISTA_T4A1_DESIGN.md). */
int t4a_profile_make_counter_only(t4a_params *params, enum t4a_profile profile, uint32_t source, uint32_t timeout_s);

/* Rebuilds the params from the profile and the timeout they imply and needs every field to match: source, both PTV
 * addresses, profile, period, PTV count and the used config bits. Anything else is a corrupted or hand-made set. */
int t4a_params_consistent(const t4a_params *params);

uint32_t t4a_params_period(const t4a_params *params);
uint32_t t4a_params_ptv_count(const t4a_params *params);
uint64_t t4a_params_total_us(const t4a_params *params);

#endif
