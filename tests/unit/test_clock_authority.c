// Requirements: SYS-T-004, SYS-F-002
#include "unity.h"

#include <string.h>

#include "shared/control/clock_authority.h"

void setUp(void) {}
void tearDown(void) {}

/* Test fixtures, not commissioning values. Every test that needs a valid
 * wall-clock configures its own finite limits explicitly. */
static const irr_time_us kHoldoverLimit = 10000000; /* 10 s */
static const uint64_t kErrorLimit = 1000000u;       /* 1 s */

static void configure_limits(irr_clock_authority_t *c)
{
    TEST_ASSERT_TRUE(irr_clock_set_limits(c, kHoldoverLimit, kErrorLimit));
}

static irr_calendar_t make_utc_full(int year, int month, int day, int hour,
                                    int minute, int second, int millis)
{
    irr_calendar_t c;
    memset(&c, 0, sizeof(c));
    c.year = (uint16_t)year;
    c.month = (uint8_t)month;
    c.day = (uint8_t)day;
    c.hour = (uint8_t)hour;
    c.minute = (uint8_t)minute;
    c.second = (uint8_t)second;
    c.millis = (uint16_t)millis;
    c.valid = true;
    c.utc_offset_min = 0;
    return c;
}

static irr_calendar_t make_utc(int hour, int minute)
{
    return make_utc_full(2026, 1, 1, hour, minute, 0, 0);
}

static void test_init_unsynced_defaults(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);

    TEST_ASSERT_FALSE(irr_clock_valid(&c, 0));
    TEST_ASSERT_EQUAL(IRR_CLOCK_SRC_UNSYNCED, c.source);
    TEST_ASSERT_FALSE(c.utc.valid);
    TEST_ASSERT_FALSE(c.limits_configured);
    TEST_ASSERT_EQUAL_INT64(IRR_TIME_NEVER, irr_clock_holdover_us(&c, 0));
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, irr_clock_error_bound_us(&c, 0));

    irr_calendar_t local;
    TEST_ASSERT_FALSE(irr_clock_local_now(&c, 0, &local));
    TEST_ASSERT_FALSE(local.valid);
}

static void test_set_limits_validation(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);

    TEST_ASSERT_TRUE(irr_clock_set_limits(&c, kHoldoverLimit, kErrorLimit));
    TEST_ASSERT_TRUE(c.limits_configured);
    TEST_ASSERT_EQUAL_INT64(kHoldoverLimit, c.max_holdover_us);
    TEST_ASSERT_EQUAL_UINT64(kErrorLimit, c.max_error_us);

    TEST_ASSERT_FALSE(irr_clock_set_limits(&c, -1, 5000u));
    TEST_ASSERT_FALSE(irr_clock_set_limits(&c, IRR_TIME_NEVER, 5000u));
    TEST_ASSERT_FALSE(irr_clock_set_limits(&c, kHoldoverLimit, UINT64_MAX));
    TEST_ASSERT_EQUAL_INT64(kHoldoverLimit, c.max_holdover_us);
    TEST_ASSERT_EQUAL_UINT64(kErrorLimit, c.max_error_us);

    TEST_ASSERT_TRUE(irr_clock_set_limits(&c, 0, 0));
    TEST_ASSERT_EQUAL_INT64(0, c.max_holdover_us);
    TEST_ASSERT_EQUAL_UINT64(0u, c.max_error_us);
}

static void test_unconfigured_limits_never_valid(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);

    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 0, 0));
    TEST_ASSERT_FALSE(irr_clock_valid(&c, 0));
    TEST_ASSERT_EQUAL(IRR_CLOCK_SRC_UNSYNCED, c.source);
}

static void test_set_utc_and_fixed_offset(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);

    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 0, 1000));
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, 60)); /* UTC+1 */

    TEST_ASSERT_TRUE(irr_clock_valid(&c, 1000000));
    TEST_ASSERT_EQUAL(IRR_CLOCK_SRC_NTP, c.source);
    TEST_ASSERT_EQUAL_INT64(1000000, irr_clock_holdover_us(&c, 1000000));

    irr_calendar_t local;
    TEST_ASSERT_TRUE(irr_clock_local_now(&c, 1000000, &local));
    TEST_ASSERT_TRUE(local.valid);
    TEST_ASSERT_EQUAL_UINT8(7, local.hour);
    TEST_ASSERT_EQUAL_UINT8(0, local.minute);
    TEST_ASSERT_EQUAL_UINT8(1, local.second);
    TEST_ASSERT_EQUAL_INT16(60, local.utc_offset_min);
}

static void test_bad_source_rejected(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);

    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_UNSYNCED, &utc, 0, 0, 0));
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, (irr_clock_source_t)99, &utc, 0, 0, 0));
    TEST_ASSERT_FALSE(irr_clock_valid(&c, 0));
    TEST_ASSERT_EQUAL(IRR_CLOCK_SRC_UNSYNCED, c.source);

    irr_calendar_t bad = make_utc(6, 0);
    bad.valid = false;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_MANUAL, &bad, 0, 0, 0));
}

static void test_invalid_calendar_rejected(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);

    irr_calendar_t good = make_utc_full(2000, 2, 29, 12, 34, 56, 789);
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &good, 0, 0, 0));

    irr_calendar_t bad;

    bad = make_utc(6, 0);
    bad.valid = false;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc(6, 0);
    bad.year = 0;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc(6, 0);
    bad.year = 10000;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc(6, 0);
    bad.month = 0;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc(6, 0);
    bad.month = 13;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc(6, 0);
    bad.day = 32;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc_full(2025, 2, 29, 6, 0, 0, 0);
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc_full(1900, 2, 29, 6, 0, 0, 0);
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc(6, 0);
    bad.hour = 24;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc(6, 0);
    bad.minute = 60;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc(6, 0);
    bad.second = 60;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc(6, 0);
    bad.millis = 1000;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));

    bad = make_utc(6, 0);
    bad.utc_offset_min = 60;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 0, 0, 0));
}

static void test_invalid_now_rejected(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);

    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, -1, 0, 0));
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, IRR_TIME_NEVER, 0, 0));
    TEST_ASSERT_FALSE(irr_clock_valid(&c, -1));
    TEST_ASSERT_FALSE(irr_clock_valid(&c, IRR_TIME_NEVER));
}

static void test_initial_error_above_limit_rejected(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    TEST_ASSERT_TRUE(irr_clock_set_limits(&c, kHoldoverLimit, 1000u));

    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 1001u, 0));
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 1000u, 0));
    TEST_ASSERT_TRUE(irr_clock_valid(&c, 0));
}

static void test_rejected_set_utc_preserves_state(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);

    irr_calendar_t utc = make_utc(6, 30);
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_RTC, &utc, 500, 100, 10));
    irr_clock_authority_t before = c;

    irr_calendar_t bad = make_utc(6, 30);
    bad.day = 0;
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &bad, 600, 0, 0));
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_UNSYNCED, &utc, 600, 0, 0));
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, -1, 0, 0));
    TEST_ASSERT_FALSE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 600, 2000000u, 0));

    TEST_ASSERT_EQUAL_MEMORY(&before, &c, sizeof(c));
    TEST_ASSERT_TRUE(irr_clock_valid(&c, 500));
}

static void test_stale_monotonic_sample_is_rejected(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);
    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_RTC, &utc, 1000, 0, 0));
    irr_clock_authority_t before = c;
    utc.hour = 7;
    TEST_ASSERT_FALSE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 999, 0, 0));
    TEST_ASSERT_EQUAL_MEMORY(&before, &c, sizeof(c));
    /* A civil-time correction is distinct from a stale monotonic sample. */
    utc.hour = 5;
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_MANUAL, &utc, 1001, 0, 0));
}

static void test_holdover_expiry_boundary(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    TEST_ASSERT_TRUE(irr_clock_set_limits(&c, 1000000, kErrorLimit));

    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_RTC, &utc, 0, 0, 0));

    TEST_ASSERT_TRUE(irr_clock_valid(&c, 1000000));
    TEST_ASSERT_EQUAL_INT64(1000000, irr_clock_holdover_us(&c, 1000000));
    TEST_ASSERT_FALSE(irr_clock_valid(&c, 1000001));
    TEST_ASSERT_EQUAL_INT64(1000001, irr_clock_holdover_us(&c, 1000001));
}

static void test_error_expiry_boundary(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    TEST_ASSERT_TRUE(irr_clock_set_limits(&c, kHoldoverLimit, 1100u));

    irr_calendar_t utc = make_utc(6, 0);
    /* 100 ppm: after 1 s the bound is exactly 1100 us. */
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_RTC, &utc, 0, 1000u, 100u));

    TEST_ASSERT_EQUAL_UINT64(1100u, irr_clock_error_bound_us(&c, 1000000));
    TEST_ASSERT_TRUE(irr_clock_valid(&c, 1000000));
    TEST_ASSERT_EQUAL_UINT64(1101u, irr_clock_error_bound_us(&c, 1000001));
    TEST_ASSERT_FALSE(irr_clock_valid(&c, 1000001));
}

static void test_error_growth_rounds_up_fractional_us(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    TEST_ASSERT_TRUE(
        irr_clock_set_limits(&c, kHoldoverLimit, UINT64_MAX - 1u));

    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_RTC, &utc, 0, 0, 1u));

    /* 1 ppm * 1 us = 0.000001 us -> rounds up to 1 us. */
    TEST_ASSERT_EQUAL_UINT64(1u, irr_clock_error_bound_us(&c, 1));
    /* Just under one second of drift still rounds up to 1 us. */
    TEST_ASSERT_EQUAL_UINT64(1u, irr_clock_error_bound_us(&c, 999999));
    TEST_ASSERT_EQUAL_UINT64(1u, irr_clock_error_bound_us(&c, 1000000));
    TEST_ASSERT_EQUAL_UINT64(2u, irr_clock_error_bound_us(&c, 1000001));

    irr_clock_authority_t half;
    irr_clock_init(&half);
    TEST_ASSERT_TRUE(
        irr_clock_set_limits(&half, kHoldoverLimit, UINT64_MAX - 1u));
    TEST_ASSERT_TRUE(irr_clock_set_utc(&half, IRR_CLOCK_SRC_RTC, &utc, 0, 0,
                                       500000u));
    /* 500000 ppm * 1 us = 0.5 us -> rounds up to 1 us. */
    TEST_ASSERT_EQUAL_UINT64(1u, irr_clock_error_bound_us(&half, 1));
}

static void test_error_growth_saturates_huge_ppm(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    TEST_ASSERT_TRUE(
        irr_clock_set_limits(&c, kHoldoverLimit, UINT64_MAX - 1u));

    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_RTC, &utc, 0, 0,
                                       UINT64_MAX));

    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX,
                             irr_clock_error_bound_us(&c, 1000000));
    TEST_ASSERT_FALSE(irr_clock_valid(&c, 1000000));
}

static void test_response_before_sync_instant(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);

    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_RTC, &utc, 1000, 0, 0));
    TEST_ASSERT_EQUAL_INT64(IRR_TIME_NEVER, irr_clock_holdover_us(&c, 999));
    TEST_ASSERT_FALSE(irr_clock_valid(&c, 999));
    TEST_ASSERT_EQUAL_INT64(0, irr_clock_holdover_us(&c, 1000));
}

static void test_local_preserves_millis_and_rolls_over(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);

    irr_calendar_t utc = make_utc_full(2026, 1, 1, 23, 59, 59, 900);
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 0, 0));
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, 60)); /* UTC+1 */

    irr_calendar_t local;
    TEST_ASSERT_TRUE(irr_clock_local_now(&c, 0, &local));
    TEST_ASSERT_EQUAL_UINT16(2026, local.year);
    TEST_ASSERT_EQUAL_UINT8(1, local.month);
    TEST_ASSERT_EQUAL_UINT8(2, local.day);
    TEST_ASSERT_EQUAL_UINT8(0, local.hour);
    TEST_ASSERT_EQUAL_UINT8(59, local.minute);
    TEST_ASSERT_EQUAL_UINT8(59, local.second);
    TEST_ASSERT_EQUAL_UINT16(900, local.millis);

    /* +100 ms crosses the second, minute and hour into 01:00:00.000. */
    TEST_ASSERT_TRUE(irr_clock_local_now(&c, 100000, &local));
    TEST_ASSERT_EQUAL_UINT8(2, local.day);
    TEST_ASSERT_EQUAL_UINT8(1, local.hour);
    TEST_ASSERT_EQUAL_UINT8(0, local.minute);
    TEST_ASSERT_EQUAL_UINT8(0, local.second);
    TEST_ASSERT_EQUAL_UINT16(0, local.millis);

    /* +200 ms: one second later, millis carry to 100. */
    TEST_ASSERT_TRUE(irr_clock_local_now(&c, 200000, &local));
    TEST_ASSERT_EQUAL_UINT8(2, local.day);
    TEST_ASSERT_EQUAL_UINT8(1, local.hour);
    TEST_ASSERT_EQUAL_UINT8(0, local.minute);
    TEST_ASSERT_EQUAL_UINT8(0, local.second);
    TEST_ASSERT_EQUAL_UINT16(100, local.millis);
}

static void test_local_leap_day_and_negative_offset(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);

    irr_calendar_t utc = make_utc_full(2024, 2, 29, 23, 59, 59, 5);
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 0, 0));
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, 60));

    irr_calendar_t local;
    TEST_ASSERT_TRUE(irr_clock_local_now(&c, 1000000, &local));
    TEST_ASSERT_EQUAL_UINT16(2024, local.year);
    TEST_ASSERT_EQUAL_UINT8(3, local.month);
    TEST_ASSERT_EQUAL_UINT8(1, local.day);
    TEST_ASSERT_EQUAL_UINT8(1, local.hour);
    TEST_ASSERT_EQUAL_UINT8(0, local.minute);
    TEST_ASSERT_EQUAL_UINT8(0, local.second);
    TEST_ASSERT_EQUAL_UINT16(5, local.millis);

    irr_calendar_t utc2 = make_utc_full(2026, 3, 1, 0, 0, 0, 0);
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc2, 0, 0, 0));
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, -300)); /* UTC-5 */

    TEST_ASSERT_TRUE(irr_clock_local_now(&c, 0, &local));
    TEST_ASSERT_EQUAL_UINT16(2026, local.year);
    TEST_ASSERT_EQUAL_UINT8(2, local.month);
    TEST_ASSERT_EQUAL_UINT8(28, local.day);
    TEST_ASSERT_EQUAL_UINT8(19, local.hour);
    TEST_ASSERT_EQUAL_INT16(-300, local.utc_offset_min);
}

static void test_local_bounded_to_calendar(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    TEST_ASSERT_TRUE(
        irr_clock_set_limits(&c, kHoldoverLimit, UINT64_MAX - 1u));

    irr_calendar_t utc = make_utc_full(9999, 12, 31, 23, 59, 59, 999);
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 0, 0));

    irr_calendar_t local;
    TEST_ASSERT_TRUE(irr_clock_local_now(&c, 0, &local));
    TEST_ASSERT_EQUAL_UINT16(9999, local.year);
    TEST_ASSERT_EQUAL_UINT16(999, local.millis);

    /* One millisecond later is year 10000: unrepresentable. */
    TEST_ASSERT_FALSE(irr_clock_local_now(&c, 1000, &local));
    TEST_ASSERT_FALSE(local.valid);
    TEST_ASSERT_TRUE(irr_clock_valid(&c, 1000));

    irr_calendar_t first = make_utc_full(1, 1, 1, 0, 0, 0, 0);
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &first, 0, 0, 0));
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, -1439));
    TEST_ASSERT_FALSE(irr_clock_local_now(&c, 0, &local));
    TEST_ASSERT_FALSE(local.valid);
}

static void test_fixed_offset_range(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);

    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, -1439));
    TEST_ASSERT_EQUAL_INT16(-1439, c.fixed_offset_min);
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, 1439));
    TEST_ASSERT_EQUAL_INT16(1439, c.fixed_offset_min);
    TEST_ASSERT_FALSE(irr_clock_set_fixed_offset(&c, -1440));
    TEST_ASSERT_FALSE(irr_clock_set_fixed_offset(&c, 1440));
    TEST_ASSERT_EQUAL_INT16(1439, c.fixed_offset_min);
}

static void test_reset_invalidates_and_saturates_restart_count(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);

    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_TRUE(
        irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 0, 0));
    TEST_ASSERT_TRUE(irr_clock_valid(&c, 0));

    c.restart_count = UINT32_MAX - 1u;
    irr_clock_note_reset(&c, 5u, IRR_CLOCK_RST_WATCHDOG);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, c.restart_count);
    TEST_ASSERT_EQUAL_UINT32(5u, c.boot_id);
    TEST_ASSERT_EQUAL(IRR_CLOCK_RST_WATCHDOG, c.reset_reason);
    TEST_ASSERT_FALSE(irr_clock_valid(&c, 0));

    irr_clock_note_reset(&c, 6u, IRR_CLOCK_RST_SOFTWARE);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, c.restart_count);
    TEST_ASSERT_EQUAL_UINT32(6u, c.boot_id);
    TEST_ASSERT_EQUAL(IRR_CLOCK_RST_SOFTWARE, c.reset_reason);

    irr_calendar_t local;
    TEST_ASSERT_FALSE(irr_clock_local_now(&c, 0, &local));
    TEST_ASSERT_FALSE(local.valid);
}

static void test_generation_tracks_only_accepted_changes(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    TEST_ASSERT_EQUAL_UINT64(0, c.generation);
    configure_limits(&c);
    TEST_ASSERT_EQUAL_UINT64(1, c.generation);
    configure_limits(&c);
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, 0));
    TEST_ASSERT_EQUAL_UINT64(1, c.generation);
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, 60));
    TEST_ASSERT_EQUAL_UINT64(2, c.generation);
    TEST_ASSERT_FALSE(irr_clock_set_fixed_offset(&c, 1440));
    TEST_ASSERT_FALSE(irr_clock_set_limits(&c, -1, 0));
    TEST_ASSERT_EQUAL_UINT64(2, c.generation);
    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 0, 0));
    TEST_ASSERT_EQUAL_UINT64(3, c.generation);
    utc.hour = 5;
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_MANUAL, &utc, 1, 0, 0));
    TEST_ASSERT_EQUAL_UINT64(4, c.generation);
    utc.hour = 7;
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_MANUAL, &utc, 2, 0, 0));
    TEST_ASSERT_EQUAL_UINT64(5, c.generation);
    irr_clock_note_reset(&c, 12, IRR_CLOCK_RST_SOFTWARE);
    TEST_ASSERT_EQUAL_UINT64(6, c.generation);
    TEST_ASSERT_FALSE(irr_clock_valid(&c, 2));
    /* New boot monotonic anchors need not follow the previous boot's uptime. */
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_RTC, &utc, 0, 0, 0));
}

static void test_generation_exhaustion_never_wraps_or_blocks_reset(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);
    irr_calendar_t utc = make_utc(6, 0);
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 0, 0));
    c.generation = UINT64_MAX - 1u;
    irr_clock_authority_t before = c;
    TEST_ASSERT_FALSE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 1, 0, 0));
    TEST_ASSERT_FALSE(irr_clock_set_fixed_offset(&c, 60));
    TEST_ASSERT_FALSE(irr_clock_set_limits(&c, 1, 0));
    TEST_ASSERT_EQUAL_MEMORY(&before, &c, sizeof(c));
    TEST_ASSERT_TRUE(irr_clock_valid(&c, 0));
    irr_clock_note_reset(&c, 13, (irr_clock_reset_reason_t)99);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, c.generation);
    TEST_ASSERT_EQUAL(IRR_CLOCK_RST_UNKNOWN, c.reset_reason);
    TEST_ASSERT_FALSE(irr_clock_valid(&c, 0));
    irr_clock_note_reset(&c, 14, IRR_CLOCK_RST_POWER_ON);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, c.generation);
    TEST_ASSERT_FALSE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 0, 0));
}

static void test_snapshot_is_consistent_read_only_and_expiry_aware(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    configure_limits(&c);
    irr_clock_note_reset(&c, 12, IRR_CLOCK_RST_BROWNOUT);
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, -60));
    irr_calendar_t utc = make_utc_full(2026, 1, 1, 0, 0, 0, 250);
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_RTC, &utc, 0, 10, 100));
    irr_clock_authority_t before = c;
    irr_clock_snapshot_t snapshot;
    TEST_ASSERT_TRUE(irr_clock_snapshot(&c, 1000000, &snapshot));
    TEST_ASSERT_TRUE(snapshot.valid);
    TEST_ASSERT_TRUE(snapshot.utc.valid);
    TEST_ASSERT_EQUAL_UINT16(2026, snapshot.utc.year);
    TEST_ASSERT_EQUAL_UINT8(0, snapshot.utc.hour);
    TEST_ASSERT_EQUAL_UINT8(1, snapshot.utc.second);
    TEST_ASSERT_EQUAL_UINT16(250, snapshot.utc.millis);
    TEST_ASSERT_EQUAL_UINT16(2025, snapshot.local.year);
    TEST_ASSERT_EQUAL_UINT8(23, snapshot.local.hour);
    TEST_ASSERT_EQUAL_INT16(-60, snapshot.local.utc_offset_min);
    TEST_ASSERT_EQUAL_INT64(1000000, snapshot.monotonic_us);
    TEST_ASSERT_EQUAL_INT64(1000000, snapshot.holdover_us);
    TEST_ASSERT_EQUAL_UINT64(110, snapshot.error_bound_us);
    TEST_ASSERT_EQUAL_UINT64(c.generation, snapshot.generation);
    TEST_ASSERT_EQUAL_UINT32(12, snapshot.boot_id);
    TEST_ASSERT_EQUAL(IRR_CLOCK_RST_BROWNOUT, snapshot.reset_reason);
    TEST_ASSERT_EQUAL_UINT32(1, snapshot.restart_count);
    TEST_ASSERT_TRUE(irr_clock_snapshot(&c, kHoldoverLimit + 1, &snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    TEST_ASSERT_FALSE(snapshot.utc.valid);
    TEST_ASSERT_FALSE(snapshot.local.valid);
    TEST_ASSERT_EQUAL_UINT16(0, snapshot.utc.year);
    TEST_ASSERT_EQUAL_MEMORY(&before, &c, sizeof(c));
}

static void test_snapshot_invalid_arguments_preserve_output(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    irr_clock_snapshot_t snapshot;
    memset(&snapshot, 0x5a, sizeof(snapshot));
    irr_clock_snapshot_t before = snapshot;
    TEST_ASSERT_FALSE(irr_clock_snapshot(NULL, 0, &snapshot));
    TEST_ASSERT_FALSE(irr_clock_snapshot(&c, -1, &snapshot));
    TEST_ASSERT_FALSE(irr_clock_snapshot(&c, IRR_TIME_NEVER, &snapshot));
    TEST_ASSERT_FALSE(irr_clock_snapshot(&c, 0, NULL));
    TEST_ASSERT_EQUAL_MEMORY(&before, &snapshot, sizeof(snapshot));
    TEST_ASSERT_TRUE(irr_clock_snapshot(&c, 0, &snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    TEST_ASSERT_EQUAL_INT64(IRR_TIME_NEVER, snapshot.holdover_us);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, snapshot.error_bound_us);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_unsynced_defaults);
    RUN_TEST(test_set_limits_validation);
    RUN_TEST(test_unconfigured_limits_never_valid);
    RUN_TEST(test_set_utc_and_fixed_offset);
    RUN_TEST(test_bad_source_rejected);
    RUN_TEST(test_invalid_calendar_rejected);
    RUN_TEST(test_invalid_now_rejected);
    RUN_TEST(test_initial_error_above_limit_rejected);
    RUN_TEST(test_rejected_set_utc_preserves_state);
    RUN_TEST(test_stale_monotonic_sample_is_rejected);
    RUN_TEST(test_holdover_expiry_boundary);
    RUN_TEST(test_error_expiry_boundary);
    RUN_TEST(test_error_growth_rounds_up_fractional_us);
    RUN_TEST(test_error_growth_saturates_huge_ppm);
    RUN_TEST(test_response_before_sync_instant);
    RUN_TEST(test_local_preserves_millis_and_rolls_over);
    RUN_TEST(test_local_leap_day_and_negative_offset);
    RUN_TEST(test_local_bounded_to_calendar);
    RUN_TEST(test_fixed_offset_range);
    RUN_TEST(test_reset_invalidates_and_saturates_restart_count);
    RUN_TEST(test_generation_tracks_only_accepted_changes);
    RUN_TEST(test_generation_exhaustion_never_wraps_or_blocks_reset);
    RUN_TEST(test_snapshot_is_consistent_read_only_and_expiry_aware);
    RUN_TEST(test_snapshot_invalid_arguments_preserve_output);
    return UNITY_END();
}
