// Requirements: WC-F-003, WC-T-003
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

static void test_tiny_budget_override_still_progresses(void)
{
    irr_recurrence_t r = {0};
    r.kind = IRR_RECUR_DAILY;
    r.hour = 6;
    r.window_minutes = 30;

    irr_scheduler_t s;
    irr_scheduler_init(&s, &r);

    int64_t start = ep(2026, 1, 1, 6, 0);
    int64_t end = ep(2027, 1, 1, 12, 0);
    irr_scheduler_restore(&s, start);

    int64_t previous = s.scanned_through_epoch;
    int iterations = 0;
    do {
        irr_scheduler_advance(&s, end);
        if (s.scan_incomplete) {
            TEST_ASSERT_TRUE(s.scanned_through_epoch > previous);
        }
        previous = s.scanned_through_epoch;
        iterations++;
    } while (s.scan_incomplete && iterations < 10000);

    TEST_ASSERT_TRUE(iterations < 10000);
    TEST_ASSERT_FALSE(s.scan_incomplete);
    TEST_ASSERT_EQUAL_INT64(end, s.scanned_through_epoch);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)((end / 86400) - (start / 86400)),
                             s.missed_count);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_tiny_budget_override_still_progresses);
    return UNITY_END();
}
