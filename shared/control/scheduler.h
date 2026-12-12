#ifndef IRR_SHARED_CONTROL_SCHEDULER_H
#define IRR_SHARED_CONTROL_SCHEDULER_H

/**
 * @file scheduler.h
 * @brief Recurrence scheduler (S13), shared C11 with explicit contexts.
 *
 * @req WC-F-003
 *
 * Recurrence rules (daily / weekday mask / every-N-days anchored to a start /
 * monthly day-of-month) are evaluated against UTC civil time. Occurrences are
 * claimed by their epoch in memory; persistence and restoration are the
 * caller's responsibility. A backwards clock change cannot re-claim; a forward
 * jump skips (and counts) missed occurrences rather than replaying them.
 *
 * Supported scheduler time domain: non-negative UTC epoch seconds (1970-01-01
 * onward). Negative epochs have no calendar contract here and are rejected by
 * the scheduler APIs; -1 is only an internal "not set" sentinel. The conversion
 * helpers below remain arithmetic conversions for non-negative epochs.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Recurrence rule kinds. */
typedef enum {
    IRR_RECUR_NONE = 0,    /**< No recurrence selected. */
    IRR_RECUR_DAILY = 1,   /**< Every day at the configured time. */
    IRR_RECUR_WEEKLY = 2,  /**< Selected weekdays at the configured time. */
    IRR_RECUR_N_DAYS = 3,  /**< Every N days anchored to a start day. */
    IRR_RECUR_MONTHLY = 4  /**< Monthly on a day-of-month. */
} irr_recur_kind_t;

/** @brief A recurrence rule. */
typedef struct {
    irr_recur_kind_t kind;   /**< Rule kind. */
    uint8_t weekday_mask;    /**< WEEKLY: bit0=Monday .. bit6=Sunday. */
    uint16_t n_days;         /**< N_DAYS: interval, >=1. */
    uint8_t day_of_month;    /**< MONTHLY: 1..31; clamped to month length. */
    int64_t anchor_epoch;    /**< N_DAYS: non-negative anchor day. */
    uint8_t hour;            /**< First occurrence time-of-day (UTC), 0..23. */
    uint8_t minute;          /**< First occurrence minute, 0..59. */
    uint16_t window_minutes; /**< Delivery window starting at hour:minute. */
    uint8_t start_count;     /**< Number of unique start times, 1..4 (hour:minute is the first). */
    uint8_t extra_hour[3];   /**< Additional start-time hours (UTC), 0..23. */
    uint8_t extra_minute[3]; /**< Additional start-time minutes, 0..59. */
} irr_recurrence_t;

/**
 * @brief Convert a UTC calendar to epoch seconds.
 *
 * Only non-negative epoch seconds have a scheduler contract; years before 1970
 * produce negative epochs outside it.
 *
 * @param c  Calendar (UTC).
 * @return   Epoch seconds.
 */
int64_t irr_calendar_to_epoch(const irr_calendar_t *c);

/**
 * @brief Convert epoch seconds to a UTC calendar.
 * @param epoch  Epoch seconds.
 * @param c      Receives the calendar.
 */
void irr_epoch_to_calendar(int64_t epoch, irr_calendar_t *c);

/**
 * @brief Weekday index for a UTC epoch.
 * @param epoch  Epoch seconds.
 * @return       0=Monday .. 6=Sunday.
 */
int irr_epoch_weekday(int64_t epoch);

/**
 * @brief Number of days in a proleptic-Gregorian month.
 * @param year   Year.
 * @param month  Month (1..12).
 * @return       Day count.
 */
int irr_days_in_month(int year, int month);

/**
 * @brief Test whether the recurrence fires on the day containing @p epoch.
 * @param r      Recurrence rule.
 * @param epoch  Epoch seconds.
 * @return       true when the rule fires that day.
 */
bool irr_recur_matches_day(const irr_recurrence_t *r, int64_t epoch);

/**
 * @brief Validate a selected recurrence.
 *
 * Selected recurrence must have explicit valid time/window and basis fields.
 * N-day anchors are nonnegative civil-day anchors; no occurrence predates that
 * day. Unused basis fields do not affect validity. NONE is not a selected rule.
 *
 * @param r  Recurrence rule.
 * @return   true when selected and every used field is valid.
 */
bool irr_recurrence_valid(const irr_recurrence_t *r);

/**
 * @brief Occurrence epoch (day at hour:minute UTC) for a matching day.
 * @param r      Recurrence rule.
 * @param epoch  Any epoch within the matching day.
 * @return       Occurrence epoch, or -1 when the day does not match.
 */
int64_t irr_recur_occurrence_epoch(const irr_recurrence_t *r, int64_t epoch);

/**
 * @brief Day slots evaluated by one advance call.
 *
 * Values below 3 are raised to 3 so resumable progress is always possible.
 * Large forward jumps resume from scanned_through_epoch on later control ticks
 * instead of being clamped.
 */
#ifndef IRR_SCHEDULER_SCAN_DAYS_PER_ADVANCE
#define IRR_SCHEDULER_SCAN_DAYS_PER_ADVANCE 64
#endif

/** @brief Scheduler state for one recurrence rule. */
typedef struct {
    irr_recurrence_t rule;         /**< Active rule. */
    int64_t last_claimed_epoch;    /**< -1 = nothing claimed yet. */
    int64_t scanned_through_epoch; /**< -1 = nothing scanned yet. */
    int64_t pending_claim_epoch;   /**< -1 = none; restored claim ahead of scan. */
    uint32_t missed_count;         /**< Occurrences missed unclaimed. */
    bool scan_incomplete;          /**< A bounded advance still has work pending. */
} irr_scheduler_t;

/**
 * @brief Initialise a scheduler for a rule.
 * @param s     Scheduler.
 * @param rule  Recurrence rule.
 */
void irr_scheduler_init(irr_scheduler_t *s, const irr_recurrence_t *rule);

/**
 * @brief Restore a persisted claim (e.g. after reboot).
 *
 * Watermarks only move forward; repeated or stale restores never rewind
 * counters.
 *
 * @param s                   Scheduler.
 * @param last_claimed_epoch  Last claimed occurrence, or -1 for none.
 */
void irr_scheduler_restore(irr_scheduler_t *s, int64_t last_claimed_epoch);

/**
 * @brief Advance to now, counting occurrences whose window closed unclaimed.
 * @param s          Scheduler.
 * @param now_epoch  Current epoch seconds.
 */
void irr_scheduler_advance(irr_scheduler_t *s, int64_t now_epoch);

/**
 * @brief Earliest open or future eligible window.
 *
 * Read-only, bounded work. False for a NULL scheduler, negative time, invalid
 * rule, no representable result/close, or a partial scan queried ahead of its
 * frontier. Outputs (which may be NULL) are unchanged on false. Windows closed
 * at the scan frontier are already missed; a deferred claim excludes only its
 * exact occurrence.
 *
 * @param s                Scheduler.
 * @param from_epoch       Earliest epoch to consider.
 * @param occurrence_epoch Receives the occurrence epoch.
 * @param window_close     Receives the window close epoch.
 * @return                 true when an eligible window exists.
 */
bool irr_scheduler_next(const irr_scheduler_t *s, int64_t from_epoch,
                        int64_t *occurrence_epoch, int64_t *window_close);

/**
 * @brief Test whether an unclaimed occurrence is due now.
 *
 * Uses the same eligibility as @ref irr_scheduler_next.
 *
 * @param s                Scheduler.
 * @param now_epoch        Current epoch seconds.
 * @param occurrence_epoch Receives the occurrence epoch.
 * @param window_close     Receives the window close epoch.
 * @return                 true when an occurrence is due and unclaimed.
 */
bool irr_scheduler_due(const irr_scheduler_t *s, int64_t now_epoch,
                       int64_t *occurrence_epoch, int64_t *window_close);

/**
 * @brief Claim an occurrence.
 * @param s                Scheduler.
 * @param occurrence_epoch Occurrence epoch to claim.
 * @return                 false when the epoch is stale or already claimed.
 */
bool irr_scheduler_claim(irr_scheduler_t *s, int64_t occurrence_epoch);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_SCHEDULER_H */
