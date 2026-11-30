// Requirements: SYS-T-004
#include "unity.h"
#include "shared/control/time.h"

#include <stdint.h>

void setUp(void) {}
void tearDown(void) {}

static void test_add_saturates(void)
{
    TEST_ASSERT_EQUAL_INT64(5, irr_time_add_us(2, 3));
    TEST_ASSERT_EQUAL_INT64(IRR_TIME_NEVER, irr_time_add_us(INT64_MAX, 1));
    TEST_ASSERT_EQUAL_INT64(IRR_TIME_NEVER, irr_time_add_us(IRR_TIME_NEVER, 1));
    TEST_ASSERT_EQUAL_INT64(-1, irr_time_add_us(0, -1));
    TEST_ASSERT_EQUAL_INT64(2, irr_time_add_us(5, -3));
}

static void test_between_never_negative(void)
{
    TEST_ASSERT_EQUAL_INT64(0, irr_time_between(10, 10));
    TEST_ASSERT_EQUAL_INT64(0, irr_time_between(10, 5));
    TEST_ASSERT_EQUAL_INT64(5, irr_time_between(5, 10));
}

static void test_compare(void)
{
    TEST_ASSERT_EQUAL_INT(-1, irr_time_compare(1, 2));
    TEST_ASSERT_EQUAL_INT(0, irr_time_compare(2, 2));
    TEST_ASSERT_EQUAL_INT(1, irr_time_compare(2, 1));
}

static void test_is_due_inclusive(void)
{
    TEST_ASSERT_TRUE(irr_time_is_due(5, 5));
    TEST_ASSERT_TRUE(irr_time_is_due(5, 6));
    TEST_ASSERT_FALSE(irr_time_is_due(5, 4));
}

static void test_calendar_validity_field(void)
{
    irr_calendar_t t = {0};
    TEST_ASSERT_FALSE(t.valid);
    t.valid = true;
    TEST_ASSERT_TRUE(t.valid);
}

static void test_tick_wrap_preserves_elapsed_time(void)
{
    irr_tick_clock_t clock = {0};
    const uint64_t before = (uint64_t)UINT32_MAX - 1;
    TEST_ASSERT_EQUAL_INT64(before * 1000, irr_time_tick_ms(&clock, UINT32_MAX - 1));
    TEST_ASSERT_EQUAL_INT64((before + 1) * 1000, irr_time_tick_ms(&clock, UINT32_MAX));
    TEST_ASSERT_EQUAL_INT64((before + 2) * 1000, irr_time_tick_ms(&clock, 0));
    TEST_ASSERT_EQUAL_INT64((before + 3) * 1000, irr_time_tick_ms(&clock, 1));
    TEST_ASSERT_EQUAL_INT64((before + 3) * 1000, irr_time_tick_ms(&clock, 1));
    TEST_ASSERT_EQUAL_INT64((before + 4) * 1000, irr_time_tick_ms(&clock, 2));
    TEST_ASSERT_EQUAL_INT64((((uint64_t)1 << 33) - 1) * 1000,
        irr_time_tick_ms(&clock, UINT32_MAX));
    TEST_ASSERT_EQUAL_INT64(((uint64_t)1 << 33) * 1000,
        irr_time_tick_ms(&clock, 0));
}

static void test_tick_extension_saturates_and_keeps_sources_independent(void)
{
    irr_tick_clock_t a = {0}, b = {0};
    a.elapsed_us = IRR_TIME_NEVER - 500;
    TEST_ASSERT_EQUAL_INT64(IRR_TIME_NEVER, irr_time_tick_ms(&a, 1));
    TEST_ASSERT_EQUAL_INT64(IRR_TIME_NEVER, irr_time_tick_ms(&a, UINT32_MAX));
    TEST_ASSERT_EQUAL_INT64(IRR_TIME_NEVER, irr_time_tick_ms(&a, 0));
    TEST_ASSERT_EQUAL_INT64(1000, irr_time_tick_ms(&b, 1));
    TEST_ASSERT_EQUAL_INT64(2000, irr_time_tick_ms(&b, 2));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_add_saturates);
    RUN_TEST(test_between_never_negative);
    RUN_TEST(test_compare);
    RUN_TEST(test_is_due_inclusive);
    RUN_TEST(test_calendar_validity_field);
    RUN_TEST(test_tick_wrap_preserves_elapsed_time);
    RUN_TEST(test_tick_extension_saturates_and_keeps_sources_independent);
    return UNITY_END();
}
