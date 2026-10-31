#include "unity.h"

#include "shared/control/scheduler.h"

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

void setUp(void) {}
void tearDown(void) {}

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

static void test_daily_due_and_claim(void)
{
    irr_recurrence_t r;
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
    irr_recurrence_t r;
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
    irr_recurrence_t r;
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
    irr_recurrence_t r;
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
    irr_recurrence_t r;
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
    irr_recurrence_t r;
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
    irr_recurrence_t r;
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
    irr_recurrence_t r;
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
    irr_recurrence_t r;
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
    RUN_TEST(test_epoch_roundtrip);
    RUN_TEST(test_daily_due_and_claim);
    RUN_TEST(test_weekly_selected_days);
    RUN_TEST(test_n_days_anchored);
    RUN_TEST(test_night_window_crosses_midnight);
    RUN_TEST(test_clock_backwards_no_duplicate);
    RUN_TEST(test_clock_forward_skips_missed);
    RUN_TEST(test_days_in_month);
    RUN_TEST(test_monthly_due_and_month_rollover);
    RUN_TEST(test_monthly_day_clamps_to_month_end);
    RUN_TEST(test_monthly_backwards_clock_no_reclaim);
    return UNITY_END();
}
