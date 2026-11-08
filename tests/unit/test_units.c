// Requirements: SYS-T-015
#include "unity.h"
#include "shared/control/units.h"

#include <stdint.h>

void setUp(void)
{
}

void tearDown(void)
{
}

/* --- checked 64-bit multiplication -------------------------------------- */

static void test_mul_i64_basic(void)
{
    int64_t out = 0;
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OK, irr_mul_i64(2, 3, &out));
    TEST_ASSERT_EQUAL_INT64(6, out);
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OK, irr_mul_i64(-2, 3, &out));
    TEST_ASSERT_EQUAL_INT64(-6, out);
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OK, irr_mul_i64(0, INT64_MAX, &out));
    TEST_ASSERT_EQUAL_INT64(0, out);
}

static void test_mul_i64_overflow(void)
{
    int64_t out = 7;
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OVERFLOW, irr_mul_i64(INT64_MAX, 2, &out));
    TEST_ASSERT_EQUAL_INT64(7, out); /* out untouched on overflow */
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OVERFLOW, irr_mul_i64(INT64_MIN, -1, &out));
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OVERFLOW, irr_mul_i64(INT64_MIN, 2, &out));
}

static void test_mul_i64_boundary_no_overflow(void)
{
    int64_t out = 0;
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OK, irr_mul_i64(INT64_MIN, 1, &out));
    TEST_ASSERT_EQUAL_INT64(INT64_MIN, out);
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OK, irr_mul_i64(1, INT64_MIN, &out));
    TEST_ASSERT_EQUAL_INT64(INT64_MIN, out);
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OK, irr_mul_i64(INT64_MAX, -1, &out));
    TEST_ASSERT_EQUAL_INT64(-INT64_MAX, out);
}

static void test_mul_i64_null_out(void)
{
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_INVALID_ARG, irr_mul_i64(1, 1, NULL));
}

/* --- checked 64-bit division -------------------------------------------- */

static void test_div_i64_basic(void)
{
    int64_t out = 0;
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OK, irr_div_i64(6, 3, &out));
    TEST_ASSERT_EQUAL_INT64(2, out);
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OK, irr_div_i64(7, 3, &out));
    TEST_ASSERT_EQUAL_INT64(2, out);
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OK, irr_div_i64(-6, 3, &out));
    TEST_ASSERT_EQUAL_INT64(-2, out);
}

static void test_div_i64_by_zero(void)
{
    int64_t out = 0;
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_DIVIDE_BY_ZERO, irr_div_i64(1, 0, &out));
}

static void test_div_i64_overflow(void)
{
    int64_t out = 0;
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OVERFLOW, irr_div_i64(INT64_MIN, -1, &out));
}

/* --- scaled arithmetic --------------------------------------------------- */

static void test_scaled_mul_combines_scale(void)
{
    irr_scaled_t a = {2000, -3};
    irr_scaled_t b = {3000, -3};
    irr_scaled_t out = {0, 0};
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OK, irr_scaled_mul(a, b, &out));
    TEST_ASSERT_EQUAL_INT64(6000000, out.value);
    TEST_ASSERT_EQUAL_INT(-6, out.scale);
}

static void test_scaled_mul_overflow(void)
{
    irr_scaled_t a = {INT64_MAX, 0};
    irr_scaled_t b = {2, 0};
    irr_scaled_t out = {0, 0};
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OVERFLOW, irr_scaled_mul(a, b, &out));
}

static void test_scaled_mul_scale_range(void)
{
    irr_scaled_t a = {1, IRR_SCALE_MAX};
    irr_scaled_t b = {1, IRR_SCALE_MAX};
    irr_scaled_t out = {0, 0};
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_INVALID_ARG, irr_scaled_mul(a, b, &out));
}

static void test_scaled_div_subtracts_scale(void)
{
    irr_scaled_t a = {6000, -6};
    irr_scaled_t b = {3, -3};
    irr_scaled_t out = {0, 0};
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_OK, irr_scaled_div(a, b, &out));
    TEST_ASSERT_EQUAL_INT64(2000, out.value);
    TEST_ASSERT_EQUAL_INT(-3, out.scale);
}

static void test_scaled_div_by_zero(void)
{
    irr_scaled_t a = {1, 0};
    irr_scaled_t b = {0, 0};
    irr_scaled_t out = {0, 0};
    TEST_ASSERT_EQUAL_INT(IRR_UNITS_DIVIDE_BY_ZERO, irr_scaled_div(a, b, &out));
}

/* --- saturating add/sub -------------------------------------------------- */

static void test_sat_add(void)
{
    TEST_ASSERT_EQUAL_INT64(5, irr_sat_add_i64(2, 3));
    TEST_ASSERT_EQUAL_INT64(INT64_MAX, irr_sat_add_i64(INT64_MAX, 1));
    TEST_ASSERT_EQUAL_INT64(INT64_MIN, irr_sat_add_i64(INT64_MIN, -1));
    TEST_ASSERT_EQUAL_INT64(INT64_MAX, irr_sat_add_i64(INT64_MAX, 0));
}

static void test_sat_sub(void)
{
    TEST_ASSERT_EQUAL_INT64(-1, irr_sat_sub_i64(2, 3));
    TEST_ASSERT_EQUAL_INT64(INT64_MIN, irr_sat_sub_i64(INT64_MIN, 1));
    TEST_ASSERT_EQUAL_INT64(INT64_MAX, irr_sat_sub_i64(INT64_MAX, -1));
    TEST_ASSERT_EQUAL_INT64(INT64_MIN, irr_sat_sub_i64(INT64_MIN, 0));
}

/* --- range validation and clamping --------------------------------------- */

static void test_in_range_inclusive(void)
{
    TEST_ASSERT_TRUE(irr_in_range_i64(0, 0, 10));
    TEST_ASSERT_TRUE(irr_in_range_i64(10, 0, 10));
    TEST_ASSERT_FALSE(irr_in_range_i64(-1, 0, 10));
    TEST_ASSERT_FALSE(irr_in_range_i64(11, 0, 10));
    TEST_ASSERT_FALSE(irr_in_range_i64(0, 10, 0)); /* inverted range */
}

static void test_clamp(void)
{
    TEST_ASSERT_EQUAL_INT64(5, irr_clamp_i64(5, 0, 10));
    TEST_ASSERT_EQUAL_INT64(0, irr_clamp_i64(-1, 0, 10));
    TEST_ASSERT_EQUAL_INT64(10, irr_clamp_i64(11, 0, 10));
    TEST_ASSERT_EQUAL_INT64(0, irr_clamp_i64(INT64_MIN, 0, 10));
    TEST_ASSERT_EQUAL_INT64(10, irr_clamp_i64(INT64_MAX, 0, 10));
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_mul_i64_basic);
    RUN_TEST(test_mul_i64_overflow);
    RUN_TEST(test_mul_i64_boundary_no_overflow);
    RUN_TEST(test_mul_i64_null_out);

    RUN_TEST(test_div_i64_basic);
    RUN_TEST(test_div_i64_by_zero);
    RUN_TEST(test_div_i64_overflow);

    RUN_TEST(test_scaled_mul_combines_scale);
    RUN_TEST(test_scaled_mul_overflow);
    RUN_TEST(test_scaled_mul_scale_range);
    RUN_TEST(test_scaled_div_subtracts_scale);
    RUN_TEST(test_scaled_div_by_zero);

    RUN_TEST(test_sat_add);
    RUN_TEST(test_sat_sub);

    RUN_TEST(test_in_range_inclusive);
    RUN_TEST(test_clamp);

    return UNITY_END();
}
