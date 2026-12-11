#ifndef NATIVE_SWITCH_BLOCK_H
#define NATIVE_SWITCH_BLOCK_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Unique exact-UUID APFS volume under this boot's persistent Data child only.
 * Returns boolean success, observed device/path and immutable logical capacity.
 * Mutable Data has no fixed digest and cannot authorize an OS root. */
int switch_data_volume_path(const char *, dev_t *, char *, size_t, uint64_t *);
/* Same snapshot, returning switch_block_status: NOT_READY is absent owned media
 * or pending BSD properties; CORRUPT is invalid/duplicate identity, IO offline. */
int switch_data_volume_status(const char *, dev_t *, char *, size_t, uint64_t *);
/* Raw profile only: exact caller-supplied OS/Data/Preboot UUID under the one
 * qualified container child. Same snapshot/status contract as Data above.
 * bytes reports physical-store capacity, not a volume quota. Identity only;
 * this query cannot authorize OS root or image-backed media outside the child. */
int switch_raw_volume_status(const char *, dev_t *, char *, size_t, uint64_t *);
/* Failure-only raw root registry/counter snapshot; never submits storage I/O. */
void switch_raw_root_wait_diagnostic(void);
/* Erase-based trim since boot (cards without discard): erases, sectors freed and the card's busy time for them, for the
 * debug power line; false while there is no SD service. Any context. */
bool switch_sd_trim_stats(uint64_t *erases, uint64_t *sectors, uint64_t *busy_ns);
#if DEVELOPMENT || DEBUG
/* The card's request count, bytes, worker busy time, wall time since the first request, longest request and errors, for the
 * status file (kernel/switch/diag/status.c, weak there); false while there is no SD service. Any context, no lock. */
bool switch_sd_status(uint64_t *requests, uint64_t *bytes, uint64_t *busy_ns, uint64_t *wall_ns, uint64_t *max_latency_ns,
                      uint64_t *errors);
#endif
#ifdef __cplusplus
}
#endif
#endif
