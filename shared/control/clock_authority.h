#ifndef IRR_SHARED_CONTROL_CLOCK_AUTHORITY_H
#define IRR_SHARED_CONTROL_CLOCK_AUTHORITY_H

/*
 * Clock authority (GP-06): the single owner of "what time is it now".
 *
 * The irrigation system needs two distinct notions of time and a single place
 * that reconciles them:
 *   - Monotonic uptime (irr_time_us): never jumps, drives leases/deadlines.
 *   - Calendar wall-clock (irr_calendar_t): UTC + a configured fixed offset,
 *     drives schedules only. There is no automatic DST; the offset is fixed and
 *     labelled in the UI. A wall-clock value is only valid when a sync source
 *     (NTP, RTC holdover, or an explicit operator set) is present and the
 *     holdover/error bound has not been exceeded.
 *
 * The authority also carries boot context (boot ID, reset reason, restart
 * count) so consumers can bound the age of persisted timestamps.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IRR_CLOCK_SRC_UNSYNCED = 0, /* no time source */
    IRR_CLOCK_SRC_RTC = 1,      /* RTC holdover */
    IRR_CLOCK_SRC_NTP = 2,      /* network sync */
    IRR_CLOCK_SRC_MANUAL = 3    /* explicit operator-set */
} irr_clock_source_t;

typedef enum {
    IRR_CLOCK_RST_UNKNOWN = 0,
    IRR_CLOCK_RST_POWER_ON = 1,
    IRR_CLOCK_RST_BROWNOUT = 2,
    IRR_CLOCK_RST_WATCHDOG = 3,
    IRR_CLOCK_RST_SOFTWARE = 4
} irr_clock_reset_reason_t;

typedef struct {
    irr_clock_source_t source;
    irr_calendar_t utc;         /* UTC wall-clock at the last sync instant */
    int16_t fixed_offset_min;   /* configured fixed UTC offset (no DST) */
    irr_time_us synced_at_us;   /* monotonic instant of the last sync */
    uint64_t error_bound_us;    /* error bound at sync */
    uint64_t error_slew_ppm;    /* holdover drift, parts per million */
    uint32_t boot_id;           /* monotonic boot/session identifier */
    irr_clock_reset_reason_t reset_reason;
    uint32_t restart_count;     /* resets since commissioning */
    bool limits_configured;     /* explicit holdover/error policy present */
    irr_time_us max_holdover_us; /* max usable holdover, finite and >= 0 */
    uint64_t max_error_us;      /* max usable error bound, < UINT64_MAX */
    uint64_t generation;        /* changes only on accepted edits/samples/resets */
} irr_clock_authority_t;

/* Owner-thread copy, not a packed wire/storage struct. UTC/local are derived at
 * monotonic_us; invalid calendars are zeroed, never last-known samples. Changes
 * in generation identify civil corrections/configuration/reset, while holdover
 * expiry is visible through valid/error/holdover without mutating the authority.
 * UINT64_MAX is an exhausted generation and cannot authorize scheduling. */
typedef struct {
    irr_time_us monotonic_us;
    irr_calendar_t utc;
    irr_calendar_t local;
    irr_clock_source_t source;
    int16_t fixed_offset_min;
    irr_time_us holdover_us;
    uint64_t error_bound_us;
    uint64_t generation;
    uint32_t boot_id;
    irr_clock_reset_reason_t reset_reason;
    uint32_t restart_count;
    bool limits_configured;
    bool valid;
} irr_clock_snapshot_t;

/* Reset to the safe unsynced state (no limits, no valid wall-clock). */
void irr_clock_init(irr_clock_authority_t *c);

/* Record a boot/reset: bumps the restart count (saturating at UINT32_MAX) and
 * stores the boot context. Unknown reason values are normalized to UNKNOWN.
 * A reset always invalidates any in-flight wall-clock, including on generation
 * exhaustion. Boot IDs are supplied by the platform, not allocated here. */
void irr_clock_note_reset(irr_clock_authority_t *c, uint32_t boot_id,
                          irr_clock_reset_reason_t reason);

/* Configure the usable holdover/error policy. Rejects a negative or
 * IRR_TIME_NEVER holdover and an UINT64_MAX (unbounded) error; on rejection the
 * previous limits (if any) are preserved. A real edit advances generation and
 * is rejected on exhaustion; identical limits are idempotent. Until configured the
 * wall-clock can never become valid. */
bool irr_clock_set_limits(irr_clock_authority_t *c, irr_time_us max_holdover_us,
                          uint64_t max_error_us);

/* Set the configured fixed UTC offset (minutes; negative = west). Returns false
 * and preserves the previous offset when outside -1439..1439 or the generation
 * cannot advance. An unchanged offset is idempotent. */
bool irr_clock_set_fixed_offset(irr_clock_authority_t *c, int16_t offset_min);

/* Apply a UTC wall-clock sample from a source. Returns false when the source
 * is not RTC/NTP/MANUAL, limits are not configured, the sample is not a full
 * valid Gregorian UTC calendar (years 1..9999, offset 0), the monotonic instant
 * is invalid (negative or IRR_TIME_NEVER), or the initial error exceeds the
 * configured maximum. Samples older than the current monotonic sync instant
 * (within one boot), and generation exhaustion, are also rejected. Civil UTC
 * may move in either direction. Each accepted sample advances generation.
 * A rejected sample leaves the previous state intact. */
bool irr_clock_set_utc(irr_clock_authority_t *c, irr_clock_source_t source,
                       const irr_calendar_t *utc, irr_time_us now_us,
                       uint64_t error_bound_us, uint64_t error_slew_ppm);

/* Elapsed holdover since the last sync (saturating). */
irr_time_us irr_clock_holdover_us(const irr_clock_authority_t *c,
                                  irr_time_us now_us);

/* Estimated error bound at `now_us`, grown by slew over the holdover. */
uint64_t irr_clock_error_bound_us(const irr_clock_authority_t *c,
                                  irr_time_us now_us);

/* True when the wall-clock is currently usable for scheduling. */
bool irr_clock_valid(const irr_clock_authority_t *c, irr_time_us now_us);

/* Derive the local wall-clock (UTC + fixed offset) at `now_us`. Returns false
 * and leaves `out->valid == false` when the clock is not valid. */
bool irr_clock_local_now(const irr_clock_authority_t *c, irr_time_us now_us,
                         irr_calendar_t *out);

/* Read-only clock evidence at one local monotonic instant. Returns true even
 * for an unavailable/expired calendar (out->valid is false). Invalid pointers
 * or monotonic instants return false without changing *out. */
bool irr_clock_snapshot(const irr_clock_authority_t *c, irr_time_us now_us,
                         irr_clock_snapshot_t *out);

/* Target self-check. */
int irr_clock_selfcheck(void);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_CLOCK_AUTHORITY_H */
