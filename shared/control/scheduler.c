/**
 * @file scheduler.c
 * @brief Implementation of recurrence rules over UTC civil time (see scheduler.h).
 *
 * @req WC-F-003
 */

#include "shared/control/scheduler.h"

#include <stddef.h>

/** @brief Seconds per day. */
#define IRR_SECONDS_PER_DAY 86400

/**
 * @brief Days since 1970-01-01 for a civil date.
 *
 * Howard Hinnant's civil -> days algorithm.
 *
 * @param y  Year.
 * @param m  Month (1..12).
 * @param d  Day.
 * @return   Day index.
 */
static int64_t days_from_civil(int64_t y, unsigned m, unsigned d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153u * (m + (m > 2 ? (unsigned)-3 : 9u)) + 2u) / 5u + d - 1u;
    unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

/**
 * @brief Civil date for a days-since-1970-01-01 index.
 *
 * Howard Hinnant's days -> civil algorithm.
 *
 * @param z  Day index.
 * @param y  Receives the year.
 * @param m  Receives the month (1..12).
 * @param d  Receives the day.
 */
static void civil_from_days(int64_t z, int64_t *y, unsigned *m, unsigned *d)
{
    z += 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int64_t yy = (int64_t)yoe + era * 400;
    unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    unsigned mp = (5u * doy + 2u) / 153u;
    unsigned dd = doy - (153u * mp + 2u) / 5u + 1u;
    unsigned mm = mp + (mp < 10 ? 3u : (unsigned)-9);
    *y = yy + (mm <= 2);
    *m = mm;
    *d = dd;
}

/**
 * @brief Floor division (rounds towards negative infinity).
 * @param a  Dividend.
 * @param b  Divisor.
 * @return   Floor quotient.
 */
static int64_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    int64_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) {
        q -= 1;
    }
    return q;
}

/**
 * @brief Saturating signed 64-bit addition.
 * @param a  First operand.
 * @param b  Second operand.
 * @return   Sum, clamped to the int64 range.
 */
static int64_t add_sat(int64_t a, int64_t b)
{
    if (b > 0 && a > INT64_MAX - b) {
        return INT64_MAX;
    }
    if (b < 0 && a < INT64_MIN - b) {
        return INT64_MIN;
    }
    return a + b;
}

/**
 * @brief Saturating signed 64-bit multiplication.
 * @param a  First operand.
 * @param b  Second operand.
 * @return   Product, clamped to the int64 range.
 */
static int64_t mul_sat(int64_t a, int64_t b)
{
    if (a == 0 || b == 0) {
        return 0;
    }
    if (a > 0) {
        if (b > 0) {
            return a > INT64_MAX / b ? INT64_MAX : a * b;
        }
        return b < INT64_MIN / a ? INT64_MIN : a * b;
    }
    if (b > 0) {
        return a < INT64_MIN / b ? INT64_MIN : a * b;
    }
    return b < INT64_MAX / a ? INT64_MAX : a * b;
}

/**
 * @brief Occurrence epoch for a day index, or -1 when the rule does not fire.
 * @param r    Recurrence rule.
 * @param day  Day index.
 * @return     Occurrence epoch, or -1.
 */
static int64_t occurrence_for_day(const irr_recurrence_t *r, int64_t day)
{
    if (day < 0) {
        return -1; /* negative epochs are outside the supported domain */
    }
    int64_t epoch = mul_sat(day, IRR_SECONDS_PER_DAY);
    if (!irr_recur_matches_day(r, epoch)) {
        return -1;
    }
    int64_t occ = mul_sat(day, IRR_SECONDS_PER_DAY);
    occ = add_sat(occ, (int64_t)r->hour * 3600);
    return add_sat(occ, (int64_t)r->minute * 60);
}

/** @brief Convert a UTC calendar to epoch seconds. */
int64_t irr_calendar_to_epoch(const irr_calendar_t *c)
{
    int64_t days = days_from_civil((int64_t)c->year, c->month, c->day);
    int64_t secs = (int64_t)c->hour * 3600 + (int64_t)c->minute * 60 +
                   (int64_t)c->second;
    return days * IRR_SECONDS_PER_DAY + secs;
}

/** @brief Convert epoch seconds to a UTC calendar (negative epochs invalid). */
void irr_epoch_to_calendar(int64_t epoch, irr_calendar_t *c)
{
    if (epoch < 0) {
        *c = (irr_calendar_t){0};
        c->valid = false; /* negative epochs are outside the supported domain */
        return;
    }
    int64_t days = floor_div(epoch, IRR_SECONDS_PER_DAY);
    int64_t secs = epoch % IRR_SECONDS_PER_DAY;
    if (secs < 0) {
        secs += IRR_SECONDS_PER_DAY;
    }

    int64_t y;
    unsigned m, d;
    civil_from_days(days, &y, &m, &d);

    c->year = (uint16_t)y;
    c->month = (uint8_t)m;
    c->day = (uint8_t)d;
    c->hour = (uint8_t)(secs / 3600);
    c->minute = (uint8_t)((secs / 60) % 60);
    c->second = (uint8_t)(secs % 60);
    c->millis = 0;
    c->valid = true;
    c->utc_offset_min = 0;
}

/** @brief Weekday index for a UTC epoch (0=Monday .. 6=Sunday). */
int irr_epoch_weekday(int64_t epoch)
{
    int64_t days = floor_div(epoch, IRR_SECONDS_PER_DAY);
    int64_t w = (days + 3) % 7; /* 1970-01-01 (day 0) was a Thursday -> 3 */
    if (w < 0) {
        w += 7;
    }
    return (int)w;
}

/**
 * @brief Day index for a UTC epoch.
 * @param epoch  Epoch seconds.
 * @return       Days since 1970-01-01 (floor).
 */
static int64_t day_index(int64_t epoch)
{
    return floor_div(epoch, IRR_SECONDS_PER_DAY);
}

/**
 * @brief Days in a month for a wide year value.
 * @param year   Year.
 * @param month  Month (1..12).
 * @return       Day count, or 0 for an invalid month.
 */
static int days_in_month_wide(int64_t year, int month)
{
    static const uint8_t kDays[12] = {31, 28, 31, 30, 31, 30,
                                      31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 0;
    }
    if (month == 2) {
        bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
        return leap ? 29 : 28;
    }
    return (int)kDays[month - 1];
}

/** @brief Number of days in a proleptic-Gregorian month. */
int irr_days_in_month(int year, int month)
{
    return days_in_month_wide(year, month);
}

/** @brief Validate a selected recurrence rule and its basis fields. */
static unsigned start_count(const irr_recurrence_t *r)
{
    if (r->start_count == 0u) return 1u;
    return r->start_count > 4u ? 4u : r->start_count;
}

static int64_t start_seconds(const irr_recurrence_t *r, unsigned i)
{
    if (i == 0u) return (int64_t)r->hour * 3600 + (int64_t)r->minute * 60;
    return (int64_t)r->extra_hour[i - 1u] * 3600 + (int64_t)r->extra_minute[i - 1u] * 60;
}

bool irr_recurrence_valid(const irr_recurrence_t *r)
{
    if (r == NULL || r->hour > 23 || r->minute > 59 || r->window_minutes == 0 ||
        r->start_count > 4u)
        return false;
    for (unsigned i = 1; i < (r->start_count ? r->start_count : 1u); ++i) {
        if (r->extra_hour[i - 1u] > 23 || r->extra_minute[i - 1u] > 59)
            return false;
        for (unsigned j = 0; j < i; ++j)
            if (start_seconds(r, i) == start_seconds(r, j)) return false;
    }
    switch (r->kind) {
    case IRR_RECUR_DAILY: return true;
    case IRR_RECUR_WEEKLY:
        return (r->weekday_mask & 0x7f) != 0 && (r->weekday_mask & 0x80) == 0;
    case IRR_RECUR_N_DAYS: return r->n_days != 0 && r->anchor_epoch >= 0;
    case IRR_RECUR_MONTHLY: return r->day_of_month >= 1 && r->day_of_month <= 31;
    default: return false;
    }
}

/** @brief Test whether a recurrence fires on the day containing the epoch. */
bool irr_recur_matches_day(const irr_recurrence_t *r, int64_t epoch)
{
    if (!irr_recurrence_valid(r) || epoch < 0) {
        return false; /* negative epochs are outside the supported domain */
    }
    int64_t day = day_index(epoch);
    switch (r->kind) {
    case IRR_RECUR_DAILY:
        return true;
    case IRR_RECUR_WEEKLY:
        return (r->weekday_mask & (uint8_t)(1u << irr_epoch_weekday(epoch))) != 0u;
    case IRR_RECUR_N_DAYS:
        if (r->n_days == 0u || r->anchor_epoch < 0 ||
            day < day_index(r->anchor_epoch)) {
            return false;
        }
        return ((day - day_index(r->anchor_epoch)) % (int64_t)r->n_days) == 0;
    case IRR_RECUR_MONTHLY: {
        if (r->day_of_month == 0u || r->day_of_month > 31u) {
            return false;
        }
        int64_t y;
        unsigned m, d;
        civil_from_days(day, &y, &m, &d);
        unsigned dim = (unsigned)days_in_month_wide(y, (int)m);
        unsigned want = r->day_of_month;
        if (want > dim) {
            want = dim; /* 29..31 clamp to the last day of shorter months */
        }
        return d == want;
    }
    case IRR_RECUR_NONE:
    default:
        return false;
    }
}

/** @brief Occurrence epoch (day at hour:minute UTC), or -1 when no match. */
int64_t irr_recur_occurrence_epoch(const irr_recurrence_t *r, int64_t epoch)
{
    return occurrence_for_day(r, day_index(epoch));
}

/** @brief Initialise a scheduler with no claim and no scan watermark. */
void irr_scheduler_init(irr_scheduler_t *s, const irr_recurrence_t *rule)
{
    s->rule = *rule;
    s->last_claimed_epoch = -1;
    s->scanned_through_epoch = -1;
    s->pending_claim_epoch = -1;
    s->missed_count = 0;
    s->scan_incomplete = false;
}

/**
 * @brief Effective claim watermark, including a deferred restored claim.
 * @param s  Scheduler.
 * @return   Newest claimed occurrence epoch, or -1.
 */
static int64_t effective_claim_epoch(const irr_scheduler_t *s)
{
    return s->pending_claim_epoch > s->last_claimed_epoch
               ? s->pending_claim_epoch
               : s->last_claimed_epoch;
}

/**
 * @brief Promote a deferred claim once its window has been scanned.
 * @param s          Scheduler.
 * @param scanned_to Scan frontier.
 */
static void coalesce_pending_claim(irr_scheduler_t *s, int64_t scanned_to)
{
    if (s->pending_claim_epoch < 0) {
        return;
    }
    int64_t pending_close = add_sat(
        s->pending_claim_epoch, (int64_t)s->rule.window_minutes * 60);
    if (pending_close > scanned_to) {
        return;
    }
    if (s->pending_claim_epoch > s->last_claimed_epoch) {
        s->last_claimed_epoch = s->pending_claim_epoch;
    }
    s->pending_claim_epoch = -1;
}

/** @brief Restore a persisted claim without rewinding watermarks or counters. */
void irr_scheduler_restore(irr_scheduler_t *s, int64_t last_claimed_epoch)
{
    /* Restore is monotonic and must not move the scan watermark over an
     * unscanned interval. A newer claim discovered mid-scan is deferred until
     * the scan catches up, so misses before it are still counted. */
    if (last_claimed_epoch < 0 ||
        last_claimed_epoch <= effective_claim_epoch(s)) {
        return;
    }
    if (s->scanned_through_epoch >= 0 &&
        last_claimed_epoch > s->scanned_through_epoch) {
        s->pending_claim_epoch = last_claimed_epoch;
        return;
    }
    s->last_claimed_epoch = last_claimed_epoch;
    if (s->pending_claim_epoch >= 0 &&
        s->pending_claim_epoch <= s->scanned_through_epoch) {
        coalesce_pending_claim(s, s->scanned_through_epoch);
    }
    if (s->scanned_through_epoch < 0) {
        s->scanned_through_epoch = last_claimed_epoch;
        s->scan_incomplete = false;
    }
}

/** @brief Advance to now, counting windows that closed unclaimed. */
void irr_scheduler_advance(irr_scheduler_t *s, int64_t now_epoch)
{
    if (s == NULL || !irr_recurrence_valid(&s->rule) || now_epoch < 0) {
        return; /* negative epochs are outside the supported domain */
    }
    /* Walk occurrences whose window has fully closed without a claim. The
     * scanned-through watermark makes repeated calls at the same time
     * idempotent (F29). A large forward jump is consumed in bounded slices;
     * the watermark advances to the last fully covered occurrence close so the
     * next control tick resumes without discarding or recounting intervals. */
    int64_t scan_from = s->scanned_through_epoch;
    if (scan_from < 0) {
        if (s->last_claimed_epoch >= 0) {
            scan_from = s->last_claimed_epoch; /* restore: resume from claim */
        } else {
            /* Fresh scheduler: establish the watermark at commissioning time
             * and count nothing. Do not fabricate a decade of pre-commissioning
             * missed occurrences (GP-07). */
            s->scanned_through_epoch = now_epoch;
            s->scan_incomplete = false;
            return;
        }
    }
    /* Never rewind the scan frontier on a repeated or backward clock step. */
    if (now_epoch <= scan_from) {
        return;
    }

    int64_t window_seconds = (int64_t)s->rule.window_minutes * 60;
    int64_t lookback_days =
        (window_seconds + IRR_SECONDS_PER_DAY - 1) / IRR_SECONDS_PER_DAY;

    /* A window opened before midnight may close after the frontier. */
    int64_t first_day = day_index(scan_from) - lookback_days;
    int64_t now_day = day_index(now_epoch);
    int64_t last_day = now_day;
    int64_t budget = (int64_t)IRR_SCHEDULER_SCAN_DAYS_PER_ADVANCE;
    if (budget < 3) {
        budget = 3; /* guarantee forward progress for tiny overrides */
    }
    if (last_day - first_day >= budget) {
        last_day = first_day + budget - 1;
    }

    int64_t scanned_to = now_epoch;
    if (last_day < now_day) {
        int64_t first_start = start_seconds(&s->rule, 0);
        for (unsigned i = 1; i < start_count(&s->rule); ++i) {
            int64_t sec = start_seconds(&s->rule, i);
            if (sec < first_start) first_start = sec;
        }
        int64_t next_close = add_sat(mul_sat(last_day + 1, IRR_SECONDS_PER_DAY),
                                     first_start);
        next_close = add_sat(add_sat(next_close, window_seconds), -1);
        if (next_close < scanned_to) scanned_to = next_close;
    }

    for (int64_t d = first_day; d <= last_day; d++) {
        int64_t day_epoch = mul_sat(d, IRR_SECONDS_PER_DAY);
        if (!irr_recur_matches_day(&s->rule, day_epoch)) continue;
        for (unsigned i = 0; i < start_count(&s->rule); ++i) {
            int64_t occ = add_sat(day_epoch, start_seconds(&s->rule, i));
            int64_t close = add_sat(occ, window_seconds);
            if (occ <= s->last_claimed_epoch ||
                occ == s->pending_claim_epoch) {
                continue; /* claimed, or the deferred restored claim */
            }
            /* Late starts on the final processed day may close beyond the
             * frontier. Leave them for the next slice, rather than recounting. */
            if (close > scan_from && close <= scanned_to) {
                if (s->missed_count < UINT32_MAX) {
                    s->missed_count++;
                }
            }
        }
    }

    s->scanned_through_epoch = scanned_to;
    coalesce_pending_claim(s, scanned_to);
    s->scan_incomplete = scanned_to < now_epoch;
}

/** @brief Earliest open or future eligible window. */
bool irr_scheduler_next(const irr_scheduler_t *s, int64_t from_epoch,
                        int64_t *occurrence_epoch, int64_t *window_close)
{
    if (s == NULL || from_epoch < 0 ||
        (s->scan_incomplete && from_epoch > s->scanned_through_epoch)) {
        return false;
    }
    const irr_recurrence_t *r = &s->rule;
    if (!irr_recurrence_valid(r)) {
        return false;
    }
    int64_t window = (int64_t)r->window_minutes * 60;
    int64_t frontier = from_epoch > s->scanned_through_epoch
                           ? from_epoch : s->scanned_through_epoch;
    int64_t earliest = frontier >= window ? frontier - window + 1 : 0;
    if (s->last_claimed_epoch >= earliest) {
        if (s->last_claimed_epoch == INT64_MAX) return false;
        earliest = s->last_claimed_epoch + 1;
    }
    const unsigned n = start_count(r);
    int64_t day = earliest / IRR_SECONDS_PER_DAY;
    int64_t earliest_sec = earliest % IRR_SECONDS_PER_DAY;

    /* Advance the day to the next rule-matching day; the start times are then
     * re-selected for that day (the first start time, or the earliest at or
     * after the frontier when the day did not move). */
    /* One partial day and one deferred claim can each exhaust a day. */
    for (int attempt = 0; attempt < 3; attempt++) {
        if (r->kind == IRR_RECUR_N_DAYS) {
            int64_t anchor = day_index(r->anchor_epoch);
            if (day < anchor) day = anchor;
            int64_t rem = (day - anchor) % r->n_days;
            if (rem != 0) day += r->n_days - rem;
        } else if (r->kind == IRR_RECUR_WEEKLY) {
            int weekday = (int)((day + 3) % 7);
            int offset = 0;
            while (offset < 7 && !(r->weekday_mask & (1u << ((weekday + offset) % 7))))
                offset++;
            day += offset;
        } else if (r->kind == IRR_RECUR_MONTHLY) {
            int64_t year;
            unsigned month, date;
            civil_from_days(day, &year, &month, &date);
            unsigned dim = (unsigned)days_in_month_wide(year, (int)month);
            unsigned wanted = r->day_of_month < dim ? r->day_of_month : dim;
            if (date > wanted) {
                if (++month == 13) { month = 1; year++; }
                dim = (unsigned)days_in_month_wide(year, (int)month);
                wanted = r->day_of_month < dim ? r->day_of_month : dim;
            }
            day = days_from_civil(year, month, wanted);
        }
        /* Select the earliest start time on the (possibly adjusted) day that is
         * at or after the frontier, or the first start time when the day moved. */
        bool day_moved = day != earliest / IRR_SECONDS_PER_DAY;
        int64_t selected = -1;
        int64_t floor_sec = day_moved ? 0 : earliest_sec;
        for (unsigned i = 0; i < n; ++i) {
            int64_t sec = start_seconds(r, i);
            if (s->pending_claim_epoch >= 0 &&
                day == s->pending_claim_epoch / IRR_SECONDS_PER_DAY &&
                sec == s->pending_claim_epoch % IRR_SECONDS_PER_DAY) continue;
            if (sec >= floor_sec && (selected < 0 || sec < selected)) selected = sec;
        }
        if (selected < 0) { day++; continue; }
        if (day > (INT64_MAX - selected) / IRR_SECONDS_PER_DAY) return false;
        int64_t occ = day * IRR_SECONDS_PER_DAY + selected;
        if (occ > INT64_MAX - window) return false;
        int64_t close = occ + window;
        if (occurrence_epoch != NULL) {
            *occurrence_epoch = occ;
        }
        if (window_close != NULL) {
            *window_close = close;
        }
        return true;
    }
    return false;
}

/** @brief Test whether an unclaimed occurrence is due now. */
bool irr_scheduler_due(const irr_scheduler_t *s, int64_t now_epoch,
                       int64_t *occurrence_epoch, int64_t *window_close)
{
    int64_t occ, close;
    if (!irr_scheduler_next(s, now_epoch, &occ, &close) || occ > now_epoch)
        return false;
    if (occurrence_epoch != NULL) *occurrence_epoch = occ;
    if (window_close != NULL) *window_close = close;
    return true;
}

/** @brief Claim an occurrence; stale or duplicate claims are rejected. */
bool irr_scheduler_claim(irr_scheduler_t *s, int64_t occurrence_epoch)
{
    if (occurrence_epoch < 0) {
        return false; /* negative epochs are outside the supported domain */
    }
    if (occurrence_epoch <= s->last_claimed_epoch ||
        occurrence_epoch == s->pending_claim_epoch) {
        return false; /* stale/duplicate claim */
    }

    if (occurrence_epoch > s->pending_claim_epoch) {
        if (s->scanned_through_epoch >= 0 &&
            occurrence_epoch > s->scanned_through_epoch) {
            s->pending_claim_epoch = occurrence_epoch;
            return true; /* keep scanning misses that precede this claim */
        }
        s->last_claimed_epoch = occurrence_epoch;
        s->pending_claim_epoch = -1; /* any older pending claim is superseded */
        return true;
    }

    /* Claim older than a deferred newer claim: record it without moving the
     * scan watermark or replacing the newer pending claim. */
    s->last_claimed_epoch = occurrence_epoch;
    return true;
}

/* Target self-check: exercises a daily occurrence and claims it. */
/** @brief Target self-check: exercise a daily occurrence and claim it. */
int irr_scheduler_selfcheck(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.weekday_mask = 0;
    r.n_days = 0;
    r.day_of_month = 0;
    r.anchor_epoch = 0;
    r.hour = 6;
    r.minute = 0;
    r.window_minutes = 30;

    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    irr_calendar_t c;
    c.year = 2026;
    c.month = 1;
    c.day = 1;
    c.hour = 6;
    c.minute = 10;
    c.second = 0;
    c.millis = 0;
    c.valid = true;
    c.utc_offset_min = 0;

    int64_t now = irr_calendar_to_epoch(&c);
    int64_t occ = 0, close = 0;
    if (!irr_scheduler_due(&s, now, &occ, &close)) {
        return 1;
    }
    return irr_scheduler_claim(&s, occ) ? 0 : 1;
}
