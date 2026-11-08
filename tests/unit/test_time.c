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

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_add_saturates);
    RUN_TEST(test_between_never_negative);
    RUN_TEST(test_compare);
    RUN_TEST(test_is_due_inclusive);
    RUN_TEST(test_calendar_validity_field);
    return UNITY_END();
}
