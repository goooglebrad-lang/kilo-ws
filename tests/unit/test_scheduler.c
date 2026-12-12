// Requirements: WC-F-003
#include "unity.h"

#include "shared/control/scheduler.h"
#include <string.h>

static irr_calendar_t cal(int y, int mo, int d, int h, int mi)
{
    irr_calendar_t c;
    c.year = (uint16_t)y;
    c.month = (uint8_t)mo;
    c.day = (uint8_t)d;
    c.hour = (uint8_t)h;
    c.minute = (uint8_t)mi;
    c.second = 0;
    c.millis = 0;
    c.valid = true;
    c.utc_offset_min = 0;
    return c;
}

static int64_t ep(int y, int mo, int d, int h, int mi)
{
    irr_calendar_t c = cal(y, mo, d, h, mi);
    return irr_calendar_to_epoch(&c);
}

static irr_recurrence_t daily_rule(int hour, int minute, int window_minutes)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.hour = (uint8_t)hour;
    r.minute = (uint8_t)minute;
    r.window_minutes = (uint16_t)window_minutes;
    return r;
}

static uint32_t expected_daily_misses(int64_t start, int64_t end)
{
    return (uint32_t)((end / 86400) - (start / 86400));
}

void setUp(void) {}
void tearDown(void) {}

static void check_preview(irr_scheduler_t *s, int64_t from, int64_t expected)
{
    irr_scheduler_t before = *s;
    int64_t occ = -1, close = -1, due_occ = -1, due_close = -1;
    TEST_ASSERT_TRUE(irr_scheduler_next(s, from, &occ, &close));
    TEST_ASSERT_EQUAL_INT64(expected, occ);
    TEST_ASSERT_EQUAL_INT64(expected + (int64_t)s->rule.window_minutes * 60, close);
    TEST_ASSERT_EQUAL_MEMORY(&before, s, sizeof(before));
    TEST_ASSERT_EQUAL_INT(expected <= from,
                          irr_scheduler_due(s, from, &due_occ, &due_close));
    if (expected <= from) {
        TEST_ASSERT_EQUAL_INT64(occ, due_occ);
        TEST_ASSERT_EQUAL_INT64(close, due_close);
    } else {
        TEST_ASSERT_EQUAL_INT64(-1, due_occ);
        TEST_ASSERT_EQUAL_INT64(-1, due_close);
        TEST_ASSERT_TRUE(irr_scheduler_due(s, occ, &due_occ, &due_close));
        TEST_ASSERT_EQUAL_INT64(occ, due_occ);
        TEST_ASSERT_EQUAL_INT64(close, due_close);
    }
}

static void test_next_recurrences(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);
    check_preview(&s, ep(2026, 1, 1, 5, 0), ep(2026, 1, 1, 6, 0));
    check_preview(&s, ep(2026, 1, 1, 6, 10), ep(2026, 1, 1, 6, 0));
    r.kind = IRR_RECUR_WEEKLY; r.weekday_mask = (1u << 0) | (1u << 3);
    irr_scheduler_init(&s, &r);
    check_preview(&s, ep(2026, 1, 2, 0, 0), ep(2026, 1, 5, 6, 0));
    r.kind = IRR_RECUR_N_DAYS; r.n_days = 14; r.anchor_epoch = ep(2026, 1, 1, 12, 0);
    irr_scheduler_init(&s, &r);
    check_preview(&s, ep(2025, 1, 1, 0, 0), ep(2026, 1, 1, 6, 0));
    check_preview(&s, ep(2026, 1, 2, 0, 0), ep(2026, 1, 15, 6, 0));
    r.n_days = 65535;
    irr_scheduler_init(&s, &r);
    check_preview(&s, ep(2026, 1, 2, 0, 0), ep(2026, 1, 1, 6, 0) + 65535LL * 86400);
    r.kind = IRR_RECUR_MONTHLY; r.day_of_month = 31;
    irr_scheduler_init(&s, &r);
    check_preview(&s, ep(2026, 2, 1, 0, 0), ep(2026, 2, 28, 6, 0));
    check_preview(&s, ep(2028, 2, 1, 0, 0), ep(2028, 2, 29, 6, 0));
    check_preview(&s, ep(2026, 4, 1, 0, 0), ep(2026, 4, 30, 6, 0));
    r.day_of_month = 29; irr_scheduler_init(&s, &r);
    check_preview(&s, ep(2026, 2, 1, 0, 0), ep(2026, 2, 28, 6, 0));
    r.day_of_month = 30; irr_scheduler_init(&s, &r);
    check_preview(&s, ep(2028, 2, 1, 0, 0), ep(2028, 2, 29, 6, 0));
    r = daily_rule(23, 30, 60); irr_scheduler_init(&s, &r);
    check_preview(&s, ep(2026, 1, 2, 0, 15), ep(2026, 1, 1, 23, 30));
    r = daily_rule(6, 0, 3 * 1440); irr_scheduler_init(&s, &r);
    check_preview(&s, ep(2026, 1, 4, 5, 0), ep(2026, 1, 1, 6, 0));
    TEST_ASSERT_TRUE(irr_scheduler_claim(&s, ep(2026, 1, 1, 6, 0)));
    check_preview(&s, ep(2026, 1, 4, 5, 0), ep(2026, 1, 2, 6, 0));
}

static void test_next_frontiers_and_invalid(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s, before;
    irr_scheduler_init(&s, &r);
    irr_scheduler_advance(&s, ep(2026, 1, 1, 0, 0));
    irr_scheduler_restore(&s, ep(2026, 1, 2, 6, 0));
    check_preview(&s, ep(2026, 1, 1, 0, 0), ep(2026, 1, 1, 6, 0));
    check_preview(&s, ep(2026, 1, 2, 0, 0), ep(2026, 1, 3, 6, 0));
    irr_scheduler_advance(&s, ep(2026, 1, 4, 7, 0));
    check_preview(&s, ep(2026, 1, 3, 6, 10), ep(2026, 1, 5, 6, 0));
    s.scan_incomplete = true;
    int64_t a = 123, b = 456;
    before = s;
    TEST_ASSERT_FALSE(irr_scheduler_next(&s, s.scanned_through_epoch + 1, &a, &b));
    TEST_ASSERT_EQUAL_INT64(123, a); TEST_ASSERT_EQUAL_INT64(456, b);
    TEST_ASSERT_EQUAL_MEMORY(&before, &s, sizeof(s));
    s.scan_incomplete = false;
    TEST_ASSERT_FALSE(irr_scheduler_next(NULL, 0, &a, &b));
    TEST_ASSERT_FALSE(irr_scheduler_next(&s, -1, &a, &b));
    TEST_ASSERT_FALSE(irr_scheduler_next(&s, INT64_MAX, &a, &b));
    s.rule.hour = 24; TEST_ASSERT_FALSE(irr_scheduler_next(&s, 0, &a, &b));
    s.rule = r; s.rule.minute = 60; TEST_ASSERT_FALSE(irr_scheduler_next(&s, 0, &a, &b));
    s.rule = r; s.rule.window_minutes = 0; TEST_ASSERT_FALSE(irr_scheduler_next(&s, 0, &a, &b));
    s.rule = r; s.rule.kind = (irr_recur_kind_t)99; TEST_ASSERT_FALSE(irr_scheduler_next(&s, 0, &a, &b));
    s.rule.kind = IRR_RECUR_WEEKLY; s.rule.weekday_mask = 128; TEST_ASSERT_FALSE(irr_scheduler_next(&s, 0, &a, &b));
    s.rule.kind = IRR_RECUR_N_DAYS; s.rule.n_days = 1; s.rule.anchor_epoch = -1; TEST_ASSERT_FALSE(irr_scheduler_next(&s, 0, &a, &b));
    s.rule.kind = IRR_RECUR_MONTHLY; s.rule.day_of_month = 32; TEST_ASSERT_FALSE(irr_scheduler_next(&s, 0, &a, &b));
    TEST_ASSERT_EQUAL_INT64(123, a); TEST_ASSERT_EQUAL_INT64(456, b);
    before = s;
    TEST_ASSERT_FALSE(irr_recurrence_valid(&s.rule));
    TEST_ASSERT_FALSE(irr_recur_matches_day(&s.rule, ep(2026, 1, 1, 0, 0)));
    irr_scheduler_advance(&s, ep(2026, 2, 1, 0, 0));
    TEST_ASSERT_EQUAL_MEMORY(&before, &s, sizeof(s));
}

static void test_epoch_roundtrip(void)
{
    irr_calendar_t c = cal(2026, 1, 1, 0, 0);
    int64_t e = irr_calendar_to_epoch(&c);
    irr_calendar_t back;
    irr_epoch_to_calendar(e, &back);
    TEST_ASSERT_EQUAL_UINT16(2026, back.year);
    TEST_ASSERT_EQUAL_UINT8(1, back.month);
    TEST_ASSERT_EQUAL_UINT8(1, back.day);
    TEST_ASSERT_EQUAL_UINT8(0, back.hour);

    /* 2026-01-01 is a Thursday (weekday index 3). */
    TEST_ASSERT_EQUAL_INT(3, irr_epoch_weekday(ep(2026, 1, 1, 0, 0)));
    /* 2026-01-05 is a Monday. */
    TEST_ASSERT_EQUAL_INT(0, irr_epoch_weekday(ep(2026, 1, 5, 0, 0)));
}

static void test_multiple_start_times(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.hour = 6; r.minute = 0;
    r.extra_hour[0] = 18; r.extra_minute[0] = 30;
    r.start_count = 2;
    r.window_minutes = 30;
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);
    int64_t occ = 0, close = 0;
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, ep(2026, 1, 1, 6, 10), &occ, &close));
    TEST_ASSERT_EQUAL_INT64(ep(2026, 1, 1, 6, 0), occ);
    TEST_ASSERT_TRUE(irr_scheduler_claim(&s, occ));
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, ep(2026, 1, 1, 18, 40), &occ, &close));
    TEST_ASSERT_EQUAL_INT64(ep(2026, 1, 1, 18, 30), occ);
}

static void test_multistart_pending_claim_preserves_same_day_candidates(void)
{
    irr_recurrence_t r = daily_rule(18, 0, 30);
    r.start_count = 4;
    r.extra_hour[0] = 6;
    r.extra_hour[1] = 23;
    r.extra_hour[2] = 12;
    for (int kind = IRR_RECUR_DAILY; kind <= IRR_RECUR_MONTHLY; ++kind) {
        r.kind = (irr_recur_kind_t)kind;
        r.weekday_mask = 1u << 3; /* Thursday, Jan 1. */
        r.n_days = 3;
        r.anchor_epoch = ep(2026, 1, 1, 0, 0);
        r.day_of_month = 1;
        irr_scheduler_t s;
        irr_scheduler_init(&s, &r);
        irr_scheduler_advance(&s, ep(2026, 1, 1, 0, 0));
        irr_scheduler_restore(&s, ep(2026, 1, 1, 6, 0));
        check_preview(&s, ep(2026, 1, 1, 5, 0), ep(2026, 1, 1, 12, 0));
        check_preview(&s, ep(2026, 1, 1, 6, 30), ep(2026, 1, 1, 12, 0));

        irr_scheduler_init(&s, &r);
        irr_scheduler_advance(&s, ep(2026, 1, 1, 0, 0));
        irr_scheduler_restore(&s, ep(2026, 1, 1, 12, 0));
        check_preview(&s, ep(2026, 1, 1, 11, 0), ep(2026, 1, 1, 18, 0));

        irr_scheduler_init(&s, &r);
        irr_scheduler_advance(&s, ep(2026, 1, 1, 0, 0));
        irr_scheduler_restore(&s, ep(2026, 1, 1, 23, 0));
        int64_t next_day = ep(2026, 1, kind == IRR_RECUR_WEEKLY ? 8 :
                                  kind == IRR_RECUR_N_DAYS ? 4 : 2, 6, 0);
        if (kind == IRR_RECUR_MONTHLY) next_day = ep(2026, 2, 1, 6, 0);
        check_preview(&s, ep(2026, 1, 1, 23, 0), next_day);
    }
}

static void test_multistart_bounded_scan_is_exact(void)
{
    const int hours[4] = {18, 0, 23, 6}; /* Primary start is not the earliest. */
    const int windows[] = {30, 180, 3 * 1440};
    for (unsigned w = 0; w < sizeof(windows) / sizeof(windows[0]); ++w) {
        irr_recurrence_t r = daily_rule(hours[0], 0, windows[w]);
        r.start_count = 4;
        for (unsigned i = 1; i < 4; ++i) r.extra_hour[i - 1] = (uint8_t)hours[i];
        irr_scheduler_t s;
        irr_scheduler_init(&s, &r);
        int64_t start = ep(2026, 1, 1, 0, 0);
        int64_t end = ep(2027, 1, 1, 12, 0);
        int64_t claim = ep(2026, 8, 1, 18, 0);
        irr_scheduler_advance(&s, start);
        irr_scheduler_restore(&s, claim);
        uint32_t expected = 0;
        int64_t lookback = ((int64_t)windows[w] * 60 + 86399) / 86400;
        for (int64_t day = start - lookback * 86400; day <= end; day += 86400) {
            for (unsigned i = 0; i < 4; ++i) {
                int64_t occ = day + hours[i] * 3600;
                int64_t close = occ + (int64_t)windows[w] * 60;
                if (occ != claim && close > start && close <= end) expected++;
            }
        }
        int iterations = 0;
        do {
            int64_t previous = s.scanned_through_epoch;
            irr_scheduler_advance(&s, end);
            TEST_ASSERT_TRUE(s.scanned_through_epoch > previous);
            if (iterations == 0) TEST_ASSERT_TRUE(s.scan_incomplete);
            uint32_t covered = 0;
            for (int64_t day = start - lookback * 86400;
                 day <= s.scanned_through_epoch; day += 86400) {
                for (unsigned i = 0; i < 4; ++i) {
                    int64_t occ = day + hours[i] * 3600;
                    int64_t close = occ + (int64_t)windows[w] * 60;
                    if (occ != claim && close > start &&
                        close <= s.scanned_through_epoch) covered++;
                }
            }
            TEST_ASSERT_EQUAL_UINT32(covered, s.missed_count);
            iterations++;
        } while (s.scan_incomplete && iterations < 1000);
        TEST_ASSERT_FALSE(s.scan_incomplete);
        TEST_ASSERT_EQUAL_UINT32(expected, s.missed_count);
        TEST_ASSERT_EQUAL_INT64(end, s.scanned_through_epoch);
        TEST_ASSERT_EQUAL_INT64(-1, s.pending_claim_epoch);
        irr_scheduler_advance(&s, end);
        TEST_ASSERT_EQUAL_UINT32(expected, s.missed_count);
    }
}

int irr_scheduler_selfcheck(void);

static void test_selfcheck_initializes_single_start_rule(void)
{
    TEST_ASSERT_EQUAL_INT(0, irr_scheduler_selfcheck());
}

static void test_daily_due_and_claim(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.weekday_mask = 0;
    r.n_days = 0;
    r.anchor_epoch = 0;
    r.hour = 6;
    r.minute = 0;
    r.window_minutes = 30;

    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t occ = 0, close = 0;
    int64_t now = ep(2026, 1, 1, 6, 10);
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, now, &occ, &close));
    TEST_ASSERT_EQUAL_INT64(ep(2026, 1, 1, 6, 0), occ);

    TEST_ASSERT_TRUE(irr_scheduler_claim(&s, occ));
    TEST_ASSERT_FALSE(irr_scheduler_due(&s, now, &occ, &close)); /* claimed */

    /* Next day is due again. */
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, ep(2026, 1, 2, 6, 10), &occ, &close));
    TEST_ASSERT_EQUAL_INT64(ep(2026, 1, 2, 6, 0), occ);
}

static void test_weekly_selected_days(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_WEEKLY;
    r.weekday_mask = (uint8_t)((1u << 0) | (1u << 3)); /* Monday + Thursday */
    r.n_days = 0;
    r.anchor_epoch = 0;
    r.hour = 6;
    r.minute = 0;
    r.window_minutes = 30;

    TEST_ASSERT_TRUE(irr_recur_matches_day(&r, ep(2026, 1, 1, 0, 0))); /* Thu */
    TEST_ASSERT_FALSE(irr_recur_matches_day(&r, ep(2026, 1, 2, 0, 0))); /* Fri */
    TEST_ASSERT_TRUE(irr_recur_matches_day(&r, ep(2026, 1, 5, 0, 0))); /* Mon */
}

static void test_n_days_anchored(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_N_DAYS;
    r.weekday_mask = 0;
    r.n_days = 3;
    r.anchor_epoch = ep(2026, 1, 1, 0, 0);
    r.hour = 6;
    r.minute = 0;
    r.window_minutes = 30;

    TEST_ASSERT_TRUE(irr_recur_matches_day(&r, ep(2026, 1, 1, 0, 0)));
    TEST_ASSERT_FALSE(irr_recur_matches_day(&r, ep(2026, 1, 2, 0, 0)));
    TEST_ASSERT_FALSE(irr_recur_matches_day(&r, ep(2026, 1, 3, 0, 0)));
    TEST_ASSERT_TRUE(irr_recur_matches_day(&r, ep(2026, 1, 4, 0, 0)));
}

static void test_night_window_crosses_midnight(void)
{
    /* 23:30 with a 60-minute window extends to 00:30 the next day. */
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.weekday_mask = 0;
    r.n_days = 0;
    r.anchor_epoch = 0;
    r.hour = 23;
    r.minute = 30;
    r.window_minutes = 60;

    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t occ = 0, close = 0;
    /* 00:15 on Jan 2 is still inside Jan 1's window. */
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, ep(2026, 1, 2, 0, 15), &occ, &close));
    TEST_ASSERT_EQUAL_INT64(ep(2026, 1, 1, 23, 30), occ);
}

static void test_clock_backwards_no_duplicate(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.weekday_mask = 0;
    r.n_days = 0;
    r.anchor_epoch = 0;
    r.hour = 6;
    r.minute = 0;
    r.window_minutes = 30;

    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t occ = 0, close = 0;
    int64_t now = ep(2026, 1, 2, 6, 10);
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, now, &occ, &close));
    irr_scheduler_claim(&s, occ);

    /* Clock moves backwards to before the claim: no duplicate occurrence. */
    TEST_ASSERT_FALSE(irr_scheduler_due(&s, ep(2026, 1, 1, 6, 10), &occ, &close));
}

static void test_clock_forward_skips_missed(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.weekday_mask = 0;
    r.n_days = 0;
    r.anchor_epoch = 0;
    r.hour = 6;
    r.minute = 0;
    r.window_minutes = 30;

    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    /* Claim Jan 1, then jump forward 3 days. Jan 2 and Jan 3 are missed. */
    int64_t occ = 0, close = 0;
    int64_t jan1 = ep(2026, 1, 1, 6, 10);
    irr_scheduler_due(&s, jan1, &occ, &close);
    irr_scheduler_claim(&s, occ);

    int64_t jan4 = ep(2026, 1, 4, 6, 10);
    irr_scheduler_advance(&s, jan4);
    TEST_ASSERT_EQUAL_UINT32(2, s.missed_count); /* Jan 2 + Jan 3 missed */

    /* Only Jan 4 is due now, not a replay of missed days. */
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, jan4, &occ, &close));
    TEST_ASSERT_EQUAL_INT64(ep(2026, 1, 4, 6, 0), occ);
}


static void test_advance_idempotent_same_time(void)
{
    /* F29: advancing twice at an unchanged time must not recount a missed
     * occurrence. */
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.weekday_mask = 0;
    r.n_days = 0;
    r.anchor_epoch = 0;
    r.hour = 6;
    r.minute = 0;
    r.window_minutes = 30;

    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);
    irr_scheduler_restore(&s, ep(2026, 1, 1, 6, 0));

    int64_t jan3 = ep(2026, 1, 3, 6, 10);
    irr_scheduler_advance(&s, jan3);
    TEST_ASSERT_EQUAL_UINT32(1, s.missed_count); /* Jan 2 closed, Jan 3 open */

    irr_scheduler_advance(&s, jan3);
    TEST_ASSERT_EQUAL_UINT32(1, s.missed_count); /* idempotent */
}

static void test_fresh_init_no_fabricated_misses(void)
{
    /* GP-07: a freshly commissioned scheduler must not fabricate a decade of
     * pre-commissioning missed occurrences on its first advance. */
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.weekday_mask = 0;
    r.n_days = 0;
    r.anchor_epoch = 0;
    r.hour = 6;
    r.minute = 0;
    r.window_minutes = 30;

    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    irr_scheduler_advance(&s, ep(2026, 6, 1, 12, 0));
    TEST_ASSERT_EQUAL_UINT32(0, s.missed_count);
}

static void test_closed_window_not_recounted_on_later_ticks(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.hour = 6;
    r.window_minutes = 30;
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);
    irr_scheduler_restore(&s, ep(2026, 1, 1, 6, 0));

    irr_scheduler_advance(&s, ep(2026, 1, 2, 6, 30));
    TEST_ASSERT_EQUAL_UINT32(1, s.missed_count);
    irr_scheduler_advance(&s, ep(2026, 1, 2, 6, 31));
    TEST_ASSERT_EQUAL_UINT32(1, s.missed_count);

    irr_scheduler_advance(&s, ep(2026, 1, 2, 6, 0)); /* backward step */
    TEST_ASSERT_EQUAL_INT64(ep(2026, 1, 2, 6, 31), s.scanned_through_epoch);
    irr_scheduler_advance(&s, ep(2026, 1, 2, 7, 0));
    TEST_ASSERT_EQUAL_UINT32(1, s.missed_count);
}

static void test_overnight_window_counted_when_it_closes(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.hour = 23;
    r.window_minutes = 120;
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);
    irr_scheduler_restore(&s, ep(2026, 1, 1, 23, 0));

    irr_scheduler_advance(&s, ep(2026, 1, 3, 0, 30));
    TEST_ASSERT_EQUAL_UINT32(0, s.missed_count);
    irr_scheduler_advance(&s, ep(2026, 1, 3, 1, 0));
    TEST_ASSERT_EQUAL_UINT32(1, s.missed_count);
    irr_scheduler_advance(&s, ep(2026, 1, 3, 1, 1));
    TEST_ASSERT_EQUAL_UINT32(1, s.missed_count);
}

static void test_missed_counter_saturates(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.hour = 6;
    r.window_minutes = 30;
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);
    irr_scheduler_restore(&s, ep(2026, 1, 1, 6, 0));
    s.missed_count = UINT32_MAX - 1;
    irr_scheduler_advance(&s, ep(2026, 1, 4, 7, 0));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, s.missed_count);
}

static void test_large_forward_jump_is_bounded_and_exact(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t start = ep(2026, 1, 1, 6, 0);
    int64_t end = ep(2126, 1, 1, 12, 0);
    irr_scheduler_restore(&s, start);

    irr_scheduler_advance(&s, end);

    /* One call must not consume a century of days, and it must retain the
     * remaining interval for the next control tick. */
    TEST_ASSERT_TRUE(s.scan_incomplete);
    TEST_ASSERT_TRUE(s.scanned_through_epoch > start);
    TEST_ASSERT_TRUE(s.scanned_through_epoch - start <=
                     ((int64_t)IRR_SCHEDULER_SCAN_DAYS_PER_ADVANCE + 2) *
                         86400);
    TEST_ASSERT_FALSE(irr_scheduler_due(&s, end, NULL, NULL));

    int64_t previous = s.scanned_through_epoch;
    int iterations = 0;
    while (s.scan_incomplete && iterations < 100000) {
        irr_scheduler_advance(&s, end);
        if (s.scan_incomplete) {
            TEST_ASSERT_TRUE(s.scanned_through_epoch > previous);
            TEST_ASSERT_TRUE(s.scanned_through_epoch - previous <=
                             ((int64_t)IRR_SCHEDULER_SCAN_DAYS_PER_ADVANCE + 2) *
                                 86400);
        }
        previous = s.scanned_through_epoch;
        iterations++;
    }

    TEST_ASSERT_FALSE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_INT64(end, s.scanned_through_epoch);
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(start, end), s.missed_count);

    /* A repeated advance at the same time must not add or drop occurrences. */
    irr_scheduler_advance(&s, end);
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(start, end), s.missed_count);
    TEST_ASSERT_EQUAL_INT64(end, s.scanned_through_epoch);
}

static void test_backward_during_large_jump_resumes_without_recount(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t start = ep(2026, 1, 1, 6, 0);
    int64_t end = ep(2080, 1, 1, 12, 0);
    irr_scheduler_restore(&s, start);

    irr_scheduler_advance(&s, end);
    TEST_ASSERT_TRUE(s.scan_incomplete);
    uint32_t partial_count = s.missed_count;
    int64_t partial_frontier = s.scanned_through_epoch;

    /* Clock moves back below the resumable frontier: keep the frontier and do
     * not recount anything already covered. */
    int64_t backwards = ep(2026, 2, 1, 6, 10);
    TEST_ASSERT_TRUE(backwards < partial_frontier);
    irr_scheduler_advance(&s, backwards);
    TEST_ASSERT_EQUAL_UINT32(partial_count, s.missed_count);
    TEST_ASSERT_EQUAL_INT64(partial_frontier, s.scanned_through_epoch);
    TEST_ASSERT_TRUE(s.scan_incomplete);

    int iterations = 0;
    while (s.scan_incomplete && iterations < 100000) {
        irr_scheduler_advance(&s, end);
        iterations++;
    }
    TEST_ASSERT_FALSE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(start, end), s.missed_count);

    /* A backward step after the catch-up completes is also idempotent. */
    irr_scheduler_advance(&s, backwards);
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(start, end), s.missed_count);
    TEST_ASSERT_EQUAL_INT64(end, s.scanned_through_epoch);
}

static void test_restore_does_not_rewind_watermarks(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t earlier = ep(2026, 1, 1, 6, 0);
    int64_t scanned = ep(2026, 1, 5, 12, 0);
    int64_t end = ep(2100, 1, 1, 12, 0);

    irr_scheduler_advance(&s, scanned);
    TEST_ASSERT_FALSE(s.scan_incomplete);
    irr_scheduler_restore(&s, earlier);

    /* Restore may only move accountancy forward; the newer watermark stays. */
    TEST_ASSERT_EQUAL_INT64(scanned, s.scanned_through_epoch);
    TEST_ASSERT_FALSE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_UINT32(0, s.missed_count);

    irr_scheduler_advance(&s, end);
    int iterations = 0;
    while (s.scan_incomplete && iterations < 100000) {
        irr_scheduler_advance(&s, end);
        iterations++;
    }
    TEST_ASSERT_FALSE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_INT64(end, s.scanned_through_epoch);
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(scanned, end), s.missed_count);
}

static void test_126_day_jump_final_slice_clears_pending(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t start = ep(2026, 1, 1, 6, 0);
    int64_t end = ep(2026, 5, 7, 6, 10); /* 126 days later, before close */
    irr_scheduler_restore(&s, start);

    int iterations = 0;
    do {
        irr_scheduler_advance(&s, end);
        iterations++;
    } while (s.scan_incomplete && iterations < 1000);

    TEST_ASSERT_LESS_THAN_INT(1000, iterations);
    TEST_ASSERT_FALSE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_INT64(end, s.scanned_through_epoch);
    /* The 06:10 occurrence is still open, so only Jan 2 .. May 6 are missed. */
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(start, end) - 1,
                             s.missed_count);
}

static void test_backward_after_missed_does_not_resurrect(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t start = ep(2026, 1, 1, 6, 0);
    int64_t missed_through = ep(2026, 1, 4, 7, 0);
    irr_scheduler_restore(&s, start);

    irr_scheduler_advance(&s, missed_through);
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(start, missed_through),
                             s.missed_count);

    /* Jan 2..4 were already counted as missed; moving the clock back inside
     * those closed windows must not make them due again. */
    TEST_ASSERT_FALSE(irr_scheduler_due(&s, ep(2026, 1, 3, 6, 10), NULL, NULL));
    TEST_ASSERT_FALSE(irr_scheduler_due(&s, ep(2026, 1, 4, 6, 10), NULL, NULL));
    irr_scheduler_advance(&s, ep(2026, 1, 3, 6, 10));
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(start, missed_through),
                             s.missed_count);
}

static void test_repeated_restore_does_not_recount(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t start = ep(2026, 1, 1, 6, 0);
    int64_t end = ep(2100, 1, 1, 12, 0);
    irr_scheduler_restore(&s, start);
    irr_scheduler_advance(&s, end);
    TEST_ASSERT_TRUE(s.scan_incomplete);

    uint32_t partial_count = s.missed_count;
    int64_t partial_frontier = s.scanned_through_epoch;
    irr_scheduler_restore(&s, start);
    TEST_ASSERT_EQUAL_UINT32(partial_count, s.missed_count);
    TEST_ASSERT_EQUAL_INT64(partial_frontier, s.scanned_through_epoch);
    TEST_ASSERT_TRUE(s.scan_incomplete);

    int iterations = 0;
    while (s.scan_incomplete && iterations < 100000) {
        irr_scheduler_advance(&s, end);
        iterations++;
    }
    TEST_ASSERT_FALSE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(start, end), s.missed_count);

    /* Restoring the same persisted claim after completion must not restart or
     * duplicate the count. */
    irr_scheduler_restore(&s, start);
    irr_scheduler_advance(&s, end);
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(start, end), s.missed_count);
    TEST_ASSERT_EQUAL_INT64(end, s.scanned_through_epoch);
}

static void test_restore_newer_claim_midscan_keeps_preceding_misses(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t start = ep(2026, 1, 1, 6, 0);
    int64_t newer_claim = ep(2026, 4, 1, 6, 0);
    int64_t end = ep(2026, 8, 1, 12, 0);
    irr_scheduler_restore(&s, start);

    irr_scheduler_advance(&s, end);
    TEST_ASSERT_TRUE(s.scan_incomplete);
    TEST_ASSERT_TRUE(newer_claim > s.scanned_through_epoch);
    uint32_t partial_count = s.missed_count;
    int64_t partial_frontier = s.scanned_through_epoch;

    irr_scheduler_restore(&s, newer_claim);
    TEST_ASSERT_EQUAL_UINT32(partial_count, s.missed_count);
    TEST_ASSERT_EQUAL_INT64(partial_frontier, s.scanned_through_epoch);
    TEST_ASSERT_TRUE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_INT64(newer_claim, s.pending_claim_epoch);

    /* Repeating the same restore must still not rewind or duplicate work. */
    irr_scheduler_restore(&s, newer_claim);
    TEST_ASSERT_EQUAL_UINT32(partial_count, s.missed_count);
    TEST_ASSERT_EQUAL_INT64(partial_frontier, s.scanned_through_epoch);

    int iterations = 0;
    while (s.scan_incomplete && iterations < 100000) {
        irr_scheduler_advance(&s, end);
        iterations++;
    }
    TEST_ASSERT_FALSE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_INT64(end, s.scanned_through_epoch);
    TEST_ASSERT_EQUAL_INT64(-1, s.pending_claim_epoch);
    TEST_ASSERT_EQUAL_INT64(newer_claim, s.last_claimed_epoch);
    /* Every daily occurrence is missed except the start claim and newer claim. */
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(start, end) - 1,
                             s.missed_count);
}

static void test_backward_below_partial_frontier_keeps_open_window_due(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t start = ep(2026, 1, 1, 6, 0);
    int64_t end = ep(2027, 1, 1, 12, 0);
    irr_scheduler_restore(&s, start);

    irr_scheduler_advance(&s, end);
    TEST_ASSERT_TRUE(s.scan_incomplete);
    int64_t partial_frontier = s.scanned_through_epoch;
    uint32_t partial_count = s.missed_count;

    int64_t backwards = partial_frontier - 10;
    irr_scheduler_advance(&s, backwards);
    TEST_ASSERT_TRUE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_INT64(partial_frontier, s.scanned_through_epoch);
    TEST_ASSERT_EQUAL_UINT32(partial_count, s.missed_count);

    /* The occurrence just beyond the frontier is still inside its window and
     * must remain eligible even though catch-up itself is paused. */
    int64_t occ = 0, close = 0;
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, backwards, &occ, &close));
    TEST_ASSERT_EQUAL_INT64(partial_frontier + 1, close);
    TEST_ASSERT_TRUE(occ < backwards);
    TEST_ASSERT_TRUE(close > s.scanned_through_epoch);
    int64_t preview_occ = -1, preview_close = -1;
    TEST_ASSERT_TRUE(irr_scheduler_next(&s, backwards, &preview_occ, &preview_close));
    TEST_ASSERT_EQUAL_INT64(occ, preview_occ);
    TEST_ASSERT_EQUAL_INT64(close, preview_close);
    TEST_ASSERT_FALSE(irr_scheduler_next(&s, end, NULL, NULL));

    int iterations = 0;
    while (s.scan_incomplete && iterations < 100000) {
        irr_scheduler_advance(&s, end);
        iterations++;
    }
    TEST_ASSERT_FALSE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_UINT32(expected_daily_misses(start, end), s.missed_count);
}

static void test_long_window_due_and_exact_coverage(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 3 * 1440); /* three-day window */
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t occ = 0, close = 0;
    /* Jan 1 06:00 occurrence is still open at Jan 4 05:00 (closes Jan 4 06:00). */
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, ep(2026, 1, 4, 5, 0), &occ, &close));
    TEST_ASSERT_EQUAL_INT64(ep(2026, 1, 1, 6, 0), occ);
    TEST_ASSERT_EQUAL_INT64(ep(2026, 1, 4, 6, 0), close);

    irr_scheduler_restore(&s, ep(2026, 1, 1, 6, 0));
    int64_t end = ep(2026, 1, 10, 12, 0);
    int iterations = 0;
    do {
        irr_scheduler_advance(&s, end);
        iterations++;
    } while (s.scan_incomplete && iterations < 1000);

    TEST_ASSERT_LESS_THAN_INT(1000, iterations);
    TEST_ASSERT_FALSE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_UINT32(6, s.missed_count);
    TEST_ASSERT_EQUAL_INT64(end, s.scanned_through_epoch);
}

static void test_extreme_epochs_are_bounded_and_safe(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s;

    int64_t high_start = INT64_MAX - 200LL * 86400;
    int64_t high_end = INT64_MAX - 1000;
    irr_scheduler_init(&s, &r);
    irr_scheduler_restore(&s, high_start);
    int iterations = 0;
    do {
        irr_scheduler_advance(&s, high_end);
        iterations++;
    } while (s.scan_incomplete && iterations < 1000);
    TEST_ASSERT_LESS_THAN_INT(1000, iterations);
    TEST_ASSERT_FALSE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_INT64(high_end, s.scanned_through_epoch);

    irr_calendar_t c;
    irr_epoch_to_calendar(INT64_MAX, &c);
    TEST_ASSERT_TRUE(c.valid);
    int64_t occ, close;
    irr_scheduler_init(&s, &r);
    TEST_ASSERT_TRUE(irr_scheduler_next(&s, INT64_MAX - 200000, &occ, &close));
    TEST_ASSERT_TRUE(close > INT64_MAX - 200000);
    r.kind = IRR_RECUR_MONTHLY;
    r.day_of_month = 31;
    irr_scheduler_init(&s, &r);
    TEST_ASSERT_TRUE(irr_scheduler_next(&s, INT64_MAX - 6000000, &occ, &close));
    TEST_ASSERT_TRUE(irr_recur_matches_day(&r, occ));
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, occ, NULL, NULL));
}

static void test_negative_epochs_are_rejected(void)
{
    irr_recurrence_t r = daily_rule(6, 0, 30);
    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    TEST_ASSERT_FALSE(irr_recur_matches_day(&r, -86400));
    TEST_ASSERT_EQUAL_INT64(-1, irr_recur_occurrence_epoch(&r, -86400));

    irr_calendar_t c;
    irr_epoch_to_calendar(-1, &c);
    TEST_ASSERT_FALSE(c.valid);

    int64_t start = ep(2026, 1, 1, 6, 0);
    irr_scheduler_restore(&s, start);
    TEST_ASSERT_EQUAL_INT64(start, s.scanned_through_epoch);

    irr_scheduler_advance(&s, -1);
    TEST_ASSERT_EQUAL_INT64(start, s.scanned_through_epoch);
    TEST_ASSERT_EQUAL_UINT32(0, s.missed_count);
    TEST_ASSERT_FALSE(irr_scheduler_due(&s, -1, NULL, NULL));
    TEST_ASSERT_FALSE(irr_scheduler_claim(&s, -1));
    TEST_ASSERT_EQUAL_INT64(start, s.last_claimed_epoch);

    irr_scheduler_restore(&s, -2);
    TEST_ASSERT_EQUAL_INT64(start, s.scanned_through_epoch);
    TEST_ASSERT_EQUAL_INT64(start, s.last_claimed_epoch);
}

static void test_days_in_month(void)
{
    TEST_ASSERT_EQUAL_INT(31, irr_days_in_month(2026, 1));
    TEST_ASSERT_EQUAL_INT(28, irr_days_in_month(2026, 2));
    TEST_ASSERT_EQUAL_INT(29, irr_days_in_month(2028, 2));
    TEST_ASSERT_EQUAL_INT(30, irr_days_in_month(2026, 4));
    TEST_ASSERT_EQUAL_INT(0, irr_days_in_month(2026, 13));
}

static void test_monthly_due_and_month_rollover(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_MONTHLY;
    r.weekday_mask = 0;
    r.n_days = 0;
    r.day_of_month = 15;
    r.anchor_epoch = 0;
    r.hour = 6;
    r.minute = 0;
    r.window_minutes = 30;

    TEST_ASSERT_FALSE(irr_recur_matches_day(&r, ep(2026, 1, 14, 0, 0)));
    TEST_ASSERT_TRUE(irr_recur_matches_day(&r, ep(2026, 1, 15, 0, 0)));

    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);
    int64_t occ = 0, close = 0;
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, ep(2026, 1, 15, 6, 10), &occ, &close));
    TEST_ASSERT_EQUAL_INT64(ep(2026, 1, 15, 6, 0), occ);
    TEST_ASSERT_TRUE(irr_scheduler_claim(&s, occ));
    TEST_ASSERT_FALSE(irr_scheduler_due(&s, ep(2026, 1, 15, 6, 20), &occ, &close));

    /* Month boundary rollover: next occurrence is the 15th of February. */
    TEST_ASSERT_FALSE(irr_scheduler_due(&s, ep(2026, 2, 14, 6, 10), &occ, &close));
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, ep(2026, 2, 15, 6, 10), &occ, &close));
    TEST_ASSERT_EQUAL_INT64(ep(2026, 2, 15, 6, 0), occ);
}

static void test_monthly_day_clamps_to_month_end(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_MONTHLY;
    r.weekday_mask = 0;
    r.n_days = 0;
    r.day_of_month = 31;
    r.anchor_epoch = 0;
    r.hour = 6;
    r.minute = 0;
    r.window_minutes = 30;

    /* 2026-02 has 28 days: the 31st clamps to Feb 28. */
    TEST_ASSERT_TRUE(irr_recur_matches_day(&r, ep(2026, 2, 28, 0, 0)));
    TEST_ASSERT_FALSE(irr_recur_matches_day(&r, ep(2026, 2, 27, 0, 0)));
    TEST_ASSERT_TRUE(irr_recur_matches_day(&r, ep(2026, 1, 31, 0, 0)));
    TEST_ASSERT_FALSE(irr_recur_matches_day(&r, ep(2026, 1, 30, 0, 0)));
    /* April has 30 days: clamps to Apr 30. */
    TEST_ASSERT_TRUE(irr_recur_matches_day(&r, ep(2026, 4, 30, 0, 0)));
}

static void test_monthly_backwards_clock_no_reclaim(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_MONTHLY;
    r.weekday_mask = 0;
    r.n_days = 0;
    r.day_of_month = 15;
    r.anchor_epoch = 0;
    r.hour = 6;
    r.minute = 0;
    r.window_minutes = 30;

    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);
    int64_t occ = 0, close = 0;
    TEST_ASSERT_TRUE(irr_scheduler_due(&s, ep(2026, 1, 15, 6, 10), &occ, &close));
    TEST_ASSERT_TRUE(irr_scheduler_claim(&s, occ));

    TEST_ASSERT_FALSE(irr_scheduler_due(&s, ep(2026, 1, 15, 6, 10), &occ, &close));
    TEST_ASSERT_FALSE(irr_scheduler_due(&s, ep(2026, 1, 1, 6, 10), &occ, &close));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_next_recurrences);
    RUN_TEST(test_next_frontiers_and_invalid);
    RUN_TEST(test_epoch_roundtrip);
    RUN_TEST(test_daily_due_and_claim);
    RUN_TEST(test_multiple_start_times);
    RUN_TEST(test_multistart_pending_claim_preserves_same_day_candidates);
    RUN_TEST(test_multistart_bounded_scan_is_exact);
    RUN_TEST(test_selfcheck_initializes_single_start_rule);
    RUN_TEST(test_weekly_selected_days);
    RUN_TEST(test_n_days_anchored);
    RUN_TEST(test_night_window_crosses_midnight);
    RUN_TEST(test_clock_backwards_no_duplicate);
    RUN_TEST(test_clock_forward_skips_missed);
    RUN_TEST(test_advance_idempotent_same_time);
    RUN_TEST(test_fresh_init_no_fabricated_misses);
    RUN_TEST(test_closed_window_not_recounted_on_later_ticks);
    RUN_TEST(test_overnight_window_counted_when_it_closes);
    RUN_TEST(test_missed_counter_saturates);
    RUN_TEST(test_large_forward_jump_is_bounded_and_exact);
    RUN_TEST(test_backward_during_large_jump_resumes_without_recount);
    RUN_TEST(test_restore_does_not_rewind_watermarks);
    RUN_TEST(test_126_day_jump_final_slice_clears_pending);
    RUN_TEST(test_backward_after_missed_does_not_resurrect);
    RUN_TEST(test_repeated_restore_does_not_recount);
    RUN_TEST(test_restore_newer_claim_midscan_keeps_preceding_misses);
    RUN_TEST(test_backward_below_partial_frontier_keeps_open_window_due);
    RUN_TEST(test_long_window_due_and_exact_coverage);
    RUN_TEST(test_extreme_epochs_are_bounded_and_safe);
    RUN_TEST(test_negative_epochs_are_rejected);
    RUN_TEST(test_days_in_month);
    RUN_TEST(test_monthly_due_and_month_rollover);
    RUN_TEST(test_monthly_day_clamps_to_month_end);
    RUN_TEST(test_monthly_backwards_clock_no_reclaim);
    return UNITY_END();
}
