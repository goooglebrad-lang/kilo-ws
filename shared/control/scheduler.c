#include "shared/control/scheduler.h"

#include <stddef.h>

#define IRR_SECONDS_PER_DAY 86400

/* Howard Hinnant's civil <-> days-since-1970-01-01 algorithms. */
static int64_t days_from_civil(int64_t y, unsigned m, unsigned d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153u * (m + (m > 2 ? (unsigned)-3 : 9u)) + 2u) / 5u + d - 1u;
    unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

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

static int64_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    int64_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) {
        q -= 1;
    }
    return q;
}

int64_t irr_calendar_to_epoch(const irr_calendar_t *c)
{
    int64_t days = days_from_civil((int64_t)c->year, c->month, c->day);
    int64_t secs = (int64_t)c->hour * 3600 + (int64_t)c->minute * 60 +
                   (int64_t)c->second;
    return days * IRR_SECONDS_PER_DAY + secs;
}

void irr_epoch_to_calendar(int64_t epoch, irr_calendar_t *c)
{
    int64_t days = floor_div(epoch, IRR_SECONDS_PER_DAY);
    int64_t secs = epoch - days * IRR_SECONDS_PER_DAY;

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

int irr_epoch_weekday(int64_t epoch)
{
    int64_t days = floor_div(epoch, IRR_SECONDS_PER_DAY);
    int64_t w = (days + 3) % 7; /* 1970-01-01 (day 0) was a Thursday -> 3 */
    if (w < 0) {
        w += 7;
    }
    return (int)w;
}

static int64_t day_index(int64_t epoch)
{
    return floor_div(epoch, IRR_SECONDS_PER_DAY);
}

int irr_days_in_month(int year, int month)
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

bool irr_recur_matches_day(const irr_recurrence_t *r, int64_t epoch)
{
    int64_t day = day_index(epoch);
    switch (r->kind) {
    case IRR_RECUR_DAILY:
        return true;
    case IRR_RECUR_WEEKLY:
        return (r->weekday_mask & (uint8_t)(1u << irr_epoch_weekday(epoch))) != 0u;
    case IRR_RECUR_N_DAYS:
        if (r->n_days == 0u) {
            return false;
        }
        return ((day - day_index(r->anchor_epoch)) % (int64_t)r->n_days) == 0;
    case IRR_RECUR_MONTHLY: {
        if (r->day_of_month == 0u) {
            return false;
        }
        int64_t y;
        unsigned m, d;
        civil_from_days(day, &y, &m, &d);
        unsigned dim = (unsigned)irr_days_in_month((int)y, (int)m);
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

int64_t irr_recur_occurrence_epoch(const irr_recurrence_t *r, int64_t epoch)
{
    if (!irr_recur_matches_day(r, epoch)) {
        return -1;
    }
    return day_index(epoch) * IRR_SECONDS_PER_DAY + (int64_t)r->hour * 3600 +
           (int64_t)r->minute * 60;
}

void irr_scheduler_init(irr_scheduler_t *s, const irr_recurrence_t *rule)
{
    s->rule = *rule;
    s->last_claimed_epoch = -1;
    s->missed_count = 0;
}

void irr_scheduler_restore(irr_scheduler_t *s, int64_t last_claimed_epoch)
{
    s->last_claimed_epoch = last_claimed_epoch;
}

void irr_scheduler_advance(irr_scheduler_t *s, int64_t now_epoch)
{
    /* Walk occurrences whose window has fully closed without a claim. Bounded
     * scan so a huge forward jump cannot loop for an unbounded time. */
    const int64_t kMaxScanDays = 3660;

    int64_t start_epoch = s->last_claimed_epoch;
    int64_t day = (start_epoch < 0) ? day_index(now_epoch) - kMaxScanDays
                                    : day_index(start_epoch);
    if (day < day_index(now_epoch) - kMaxScanDays) {
        day = day_index(now_epoch) - kMaxScanDays;
    }

    for (int64_t d = day; d <= day_index(now_epoch); d++) {
        int64_t e = d * IRR_SECONDS_PER_DAY;
        int64_t occ = irr_recur_occurrence_epoch(&s->rule, e);
        if (occ < 0) {
            continue;
        }
        int64_t close = occ + (int64_t)s->rule.window_minutes * 60;
        if (occ <= s->last_claimed_epoch) {
            continue; /* already claimed or before the marker */
        }
        if (close <= now_epoch) {
            s->missed_count++;
        }
    }
}

bool irr_scheduler_due(const irr_scheduler_t *s, int64_t now_epoch,
                       int64_t *occurrence_epoch, int64_t *window_close)
{
    /* Check both today's occurrence and yesterday's (a night window may cross
     * midnight, SC19). */
    int64_t candidates[2];
    candidates[0] = irr_recur_occurrence_epoch(&s->rule, now_epoch);
    candidates[1] = irr_recur_occurrence_epoch(&s->rule,
                                               now_epoch - IRR_SECONDS_PER_DAY);

    for (int i = 0; i < 2; i++) {
        int64_t occ = candidates[i];
        if (occ < 0) {
            continue;
        }
        int64_t close = occ + (int64_t)s->rule.window_minutes * 60;
        if (now_epoch < occ) {
            continue; /* not yet due */
        }
        if (now_epoch >= close) {
            continue; /* window closed */
        }
        if (occ <= s->last_claimed_epoch) {
            continue; /* already claimed */
        }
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

bool irr_scheduler_claim(irr_scheduler_t *s, int64_t occurrence_epoch)
{
    if (occurrence_epoch <= s->last_claimed_epoch) {
        return false; /* stale/duplicate claim */
    }
    s->last_claimed_epoch = occurrence_epoch;
    return true;
}

/* Target self-check: exercises a daily occurrence and claims it. */
int irr_scheduler_selfcheck(void)
{
    irr_recurrence_t r;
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
