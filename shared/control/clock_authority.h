#ifndef IRR_SHARED_CONTROL_CLOCK_AUTHORITY_H
#define IRR_SHARED_CONTROL_CLOCK_AUTHORITY_H

/**
 * @file clock_authority.h
 * @brief Clock authority (GP-06): the single owner of "what time is it now".
 *
 * @req SYS-T-004
 *
 * The irrigation system needs two distinct notions of time and a single place
 * that reconciles them:
 *
 * - Monotonic uptime (@ref irr_time_us): never jumps, drives leases/deadlines.
 * - Calendar wall-clock (@ref irr_calendar_t): UTC + a configured fixed offset,
 *   drives schedules only. There is no automatic DST; the offset is fixed and
 *   labelled in the UI. A wall-clock value is only valid when a sync source
 *   (NTP, RTC holdover, or an explicit operator set) is present and the
 *   holdover/error bound has not been exceeded.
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

/** @brief Time source that last supplied the wall-clock. */
typedef enum {
    IRR_CLOCK_SRC_UNSYNCED = 0, /**< No time source. */
    IRR_CLOCK_SRC_RTC = 1,      /**< RTC holdover. */
    IRR_CLOCK_SRC_NTP = 2,      /**< Network sync. */
    IRR_CLOCK_SRC_MANUAL = 3    /**< Explicit operator-set. */
} irr_clock_source_t;

/** @brief Boot/reset cause reported by the platform. */
typedef enum {
    IRR_CLOCK_RST_UNKNOWN = 0,  /**< Cause could not be determined. */
    IRR_CLOCK_RST_POWER_ON = 1, /**< Cold power-on reset. */
    IRR_CLOCK_RST_BROWNOUT = 2, /**< Supply brownout reset. */
    IRR_CLOCK_RST_WATCHDOG = 3, /**< Watchdog reset. */
    IRR_CLOCK_RST_SOFTWARE = 4  /**< Software-requested reset. */
} irr_clock_reset_reason_t;

/** @brief Clock authority: sync state, holdover policy and boot context. */
typedef struct {
    irr_clock_source_t source;   /**< Source of the last sync. */
    irr_calendar_t utc;          /**< UTC wall-clock at the last sync instant. */
    int16_t fixed_offset_min;    /**< Configured fixed UTC offset (no DST). */
    irr_time_us synced_at_us;    /**< Monotonic instant of the last sync. */
    uint64_t error_bound_us;     /**< Error bound at sync. */
    uint64_t error_slew_ppm;     /**< Holdover drift, parts per million. */
    uint32_t boot_id;            /**< Monotonic boot/session identifier. */
    irr_clock_reset_reason_t reset_reason; /**< Cause of the current boot. */
    uint32_t restart_count;      /**< Resets since commissioning. */
    bool limits_configured;      /**< Explicit holdover/error policy present. */
    irr_time_us max_holdover_us; /**< Max usable holdover, finite and >= 0. */
    uint64_t max_error_us;       /**< Max usable error bound, < UINT64_MAX. */
    uint64_t generation;         /**< Changes only on accepted edits/samples/resets. */
} irr_clock_authority_t;

/**
 * @brief Read-only clock evidence at one monotonic instant.
 *
 * Owner-thread copy, not a packed wire/storage struct. UTC/local are derived at
 * @ref irr_clock_snapshot_t::monotonic_us; invalid calendars are zeroed, never
 * last-known samples. Changes in generation identify civil
 * corrections/configuration/reset, while holdover expiry is visible through
 * valid/error/holdover without mutating the authority. UINT64_MAX is an
 * exhausted generation and cannot authorize scheduling.
 */
typedef struct {
    irr_time_us monotonic_us;    /**< Instant the snapshot was taken. */
    irr_calendar_t utc;          /**< Derived UTC calendar (zeroed if invalid). */
    irr_calendar_t local;        /**< Derived local calendar (zeroed if invalid). */
    irr_clock_source_t source;   /**< Source of the last sync. */
    int16_t fixed_offset_min;    /**< Configured fixed UTC offset. */
    irr_time_us holdover_us;     /**< Elapsed holdover since the last sync. */
    uint64_t error_bound_us;     /**< Estimated error bound at the instant. */
    uint64_t generation;         /**< Authority generation. */
    uint32_t boot_id;            /**< Boot/session identifier. */
    irr_clock_reset_reason_t reset_reason; /**< Cause of the current boot. */
    uint32_t restart_count;      /**< Resets since commissioning. */
    bool limits_configured;      /**< Explicit holdover/error policy present. */
    bool valid;                  /**< Wall-clock is usable for scheduling. */
} irr_clock_snapshot_t;

/**
 * @brief Reset to the safe unsynced state (no limits, no valid wall-clock).
 * @param c  Clock authority.
 */
void irr_clock_init(irr_clock_authority_t *c);

/**
 * @brief Record a boot/reset and its context.
 *
 * Bumps the restart count (saturating at UINT32_MAX) and stores the boot
 * context. Unknown reason values are normalized to UNKNOWN. A reset always
 * invalidates any in-flight wall-clock, including on generation exhaustion.
 * Boot IDs are supplied by the platform, not allocated here.
 *
 * @param c       Clock authority.
 * @param boot_id Platform-supplied boot/session identifier.
 * @param reason  Reset cause.
 */
void irr_clock_note_reset(irr_clock_authority_t *c, uint32_t boot_id,
                          irr_clock_reset_reason_t reason);

/**
 * @brief Configure the usable holdover/error policy.
 *
 * Rejects a negative or IRR_TIME_NEVER holdover and a UINT64_MAX (unbounded)
 * error; on rejection the previous limits (if any) are preserved. A real edit
 * advances generation and is rejected on exhaustion; identical limits are
 * idempotent. Until configured, the wall-clock can never become valid.
 *
 * @param c               Clock authority.
 * @param max_holdover_us Maximum usable holdover duration.
 * @param max_error_us    Maximum usable error bound.
 * @return                true when the policy was accepted or unchanged.
 */
bool irr_clock_set_limits(irr_clock_authority_t *c, irr_time_us max_holdover_us,
                          uint64_t max_error_us);

/**
 * @brief Set the configured fixed UTC offset.
 *
 * @param c          Clock authority.
 * @param offset_min Offset in minutes (negative = west).
 * @return           false when outside -1439..1439 or generation cannot
 *                   advance; the previous offset is preserved. An unchanged
 *                   offset is idempotent.
 */
bool irr_clock_set_fixed_offset(irr_clock_authority_t *c, int16_t offset_min);

/**
 * @brief Apply a UTC wall-clock sample from a source.
 *
 * Returns false when the source is not RTC/NTP/MANUAL, limits are not
 * configured, the sample is not a full valid Gregorian UTC calendar (years
 * 1..9999, offset 0), the monotonic instant is invalid (negative or
 * IRR_TIME_NEVER), or the initial error exceeds the configured maximum.
 * Samples older than the current monotonic sync instant (within one boot), and
 * generation exhaustion, are also rejected. Civil UTC may move in either
 * direction. Each accepted sample advances generation. A rejected sample
 * leaves the previous state intact.
 *
 * @param c             Clock authority.
 * @param source        Sync source.
 * @param utc           UTC calendar sample.
 * @param now_us        Monotonic instant of the sample.
 * @param error_bound_us Error bound at the sample.
 * @param error_slew_ppm Holdover drift estimate, parts per million.
 * @return              true when the sample was accepted.
 */
bool irr_clock_set_utc(irr_clock_authority_t *c, irr_clock_source_t source,
                       const irr_calendar_t *utc, irr_time_us now_us,
                       uint64_t error_bound_us, uint64_t error_slew_ppm);

/**
 * @brief Elapsed holdover since the last sync (saturating).
 * @param c      Clock authority.
 * @param now_us Current monotonic instant.
 * @return       Holdover duration in microseconds.
 */
irr_time_us irr_clock_holdover_us(const irr_clock_authority_t *c,
                                  irr_time_us now_us);

/**
 * @brief Estimated error bound at @p now_us, grown by slew over the holdover.
 * @param c      Clock authority.
 * @param now_us Current monotonic instant.
 * @return       Error bound in microseconds.
 */
uint64_t irr_clock_error_bound_us(const irr_clock_authority_t *c,
                                  irr_time_us now_us);

/**
 * @brief Test whether the wall-clock is usable for scheduling.
 * @param c      Clock authority.
 * @param now_us Current monotonic instant.
 * @return       true when the wall-clock is currently valid.
 */
bool irr_clock_valid(const irr_clock_authority_t *c, irr_time_us now_us);

/**
 * @brief Derive the local wall-clock (UTC + fixed offset) at @p now_us.
 * @param c      Clock authority.
 * @param now_us Current monotonic instant.
 * @param out    Receives the local calendar.
 * @return       false (with @p out->valid false) when the clock is not valid.
 */
bool irr_clock_local_now(const irr_clock_authority_t *c, irr_time_us now_us,
                         irr_calendar_t *out);

/**
 * @brief Capture read-only clock evidence at one monotonic instant.
 *
 * Returns true even for an unavailable/expired calendar (@p out->valid is
 * false). Invalid pointers or monotonic instants return false without changing
 * @p out.
 *
 * @param c      Clock authority.
 * @param now_us Current monotonic instant.
 * @param out    Receives the snapshot.
 * @return       false on invalid arguments.
 */
bool irr_clock_snapshot(const irr_clock_authority_t *c, irr_time_us now_us,
                         irr_clock_snapshot_t *out);

/**
 * @brief Target self-check for the clock authority.
 * @return 0 on success, nonzero on failure.
 */
int irr_clock_selfcheck(void);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_CLOCK_AUTHORITY_H */
