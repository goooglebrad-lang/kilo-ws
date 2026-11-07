#ifndef IRR_SHARED_CONTROL_SCHEDULER_H
#define IRR_SHARED_CONTROL_SCHEDULER_H

/*
 * Recurrence scheduler (S13), shared C11 with explicit contexts.
 *
 * Recurrence rules (daily / weekday mask / every-N-days anchored to a start /
 * monthly day-of-month) are evaluated against UTC civil time. Occurrences are claimed by their epoch
 * in memory; persistence and restoration are the caller's responsibility.
 * A backwards clock change cannot re-claim; a forwards jump skips (and counts)
 * missed occurrences rather than replaying them.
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

typedef enum {
    IRR_RECUR_NONE = 0,
    IRR_RECUR_DAILY = 1,
    IRR_RECUR_WEEKLY = 2,
    IRR_RECUR_N_DAYS = 3,
    IRR_RECUR_MONTHLY = 4
} irr_recur_kind_t;

typedef struct {
    irr_recur_kind_t kind;
    uint8_t weekday_mask;    /* WEEKLY: bit0=Monday .. bit6=Sunday */
    uint16_t n_days;         /* N_DAYS: interval, >=1 */
    uint8_t day_of_month;    /* MONTHLY: 1..31; > month length clamps to last day */
    int64_t anchor_epoch;    /* N_DAYS: non-negative anchor day, no earlier fires */
    uint8_t hour;            /* occurrence time-of-day (UTC), 0..23 */
    uint8_t minute;          /* 0..59 */
    uint16_t window_minutes; /* delivery window starting at hour:minute */
} irr_recurrence_t;

/* Civil <-> epoch (UTC) arithmetic. Only non-negative epoch seconds have a
 * scheduler contract; years before 1970 produce negative epochs outside it. */
int64_t irr_calendar_to_epoch(const irr_calendar_t *c);
void irr_epoch_to_calendar(int64_t epoch, irr_calendar_t *c);

/* Weekday index for a UTC epoch: 0=Monday .. 6=Sunday. */
int irr_epoch_weekday(int64_t epoch);

/* Number of days in a proleptic-Gregorian month (month 1..12). */
int irr_days_in_month(int year, int month);

/* True when the recurrence fires on the day containing epoch. */
bool irr_recur_matches_day(const irr_recurrence_t *r, int64_t epoch);

/* Selected recurrence must have explicit valid time/window and basis fields.
 * N-day anchors are nonnegative civil-day anchors; no occurrence predates that
 * day. Unused basis fields do not affect validity. NONE is not a selected rule. */
bool irr_recurrence_valid(const irr_recurrence_t *r);

/* Occurrence epoch (day at hour:minute UTC) for a matching day, or -1. */
int64_t irr_recur_occurrence_epoch(const irr_recurrence_t *r, int64_t epoch);

/* Day slots evaluated by one advance call (values below 3 are raised to 3 so
 * resumable progress is always possible). Large forward jumps resume from
 * scanned_through_epoch on later control ticks instead of being clamped. */
#ifndef IRR_SCHEDULER_SCAN_DAYS_PER_ADVANCE
#define IRR_SCHEDULER_SCAN_DAYS_PER_ADVANCE 64
#endif

typedef struct {
    irr_recurrence_t rule;
    int64_t last_claimed_epoch;   /* -1 = nothing claimed yet */
    int64_t scanned_through_epoch; /* -1 = nothing scanned yet (incremental watermark) */
    int64_t pending_claim_epoch;  /* -1 = none; restored claim ahead of the scan */
    uint32_t missed_count;
    bool scan_incomplete;          /* a bounded advance still has work pending */
} irr_scheduler_t;

void irr_scheduler_init(irr_scheduler_t *s, const irr_recurrence_t *rule);

/* Restore a persisted claim (e.g. after reboot). Watermarks only move forward;
 * repeated or stale restores never rewind counters. */
void irr_scheduler_restore(irr_scheduler_t *s, int64_t last_claimed_epoch);

/* Advance to now, counting occurrences whose window closed unclaimed. */
void irr_scheduler_advance(irr_scheduler_t *s, int64_t now_epoch);

/* Earliest open or future eligible window. Read-only, bounded work. False for
 * NULL scheduler, negative time, invalid rule, no representable result/close,
 * or a partial scan queried ahead of its frontier. Outputs (which may be
 * NULL) are unchanged on false. Windows closed at the scan frontier are
 * already missed; a deferred claim excludes only its exact occurrence. */
bool irr_scheduler_next(const irr_scheduler_t *s, int64_t from_epoch,
                        int64_t *occurrence_epoch, int64_t *window_close);

/* Is an unclaimed occurrence due now? Uses the same eligibility as next. */
bool irr_scheduler_due(const irr_scheduler_t *s, int64_t now_epoch,
                       int64_t *occurrence_epoch, int64_t *window_close);

/* Claim an occurrence. Returns false when the epoch is stale/duplicate. */
bool irr_scheduler_claim(irr_scheduler_t *s, int64_t occurrence_epoch);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_SCHEDULER_H */
