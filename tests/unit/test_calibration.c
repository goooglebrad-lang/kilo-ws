// Requirements: WC-T-001
#include "unity.h"

#include "shared/control/calibration.h"

void setUp(void) {}
void tearDown(void) {}

static void test_order_validation(void)
{
    irr_calibration_t c;
    irr_calibration_init(&c);
    uint32_t rev = c.revision;

    /* dry >= wet violates order. */
    TEST_ASSERT_FALSE(irr_calibration_set(&c, IRR_CAL_DRY, 700));
    TEST_ASSERT_FALSE(irr_calibration_set(&c, IRR_CAL_WET, 200));
    TEST_ASSERT_EQUAL_UINT32(rev, c.revision); /* nothing committed */
}

static void test_infeasible_budget_rejected(void)
{
    irr_calibration_t c;
    irr_calibration_init(&c);
    uint32_t rev = c.revision;

    TEST_ASSERT_FALSE(irr_calibration_set(&c, IRR_CAL_DOSE, 0));
    TEST_ASSERT_FALSE(irr_calibration_set(&c, IRR_CAL_MAX_PRESSURE, 0));
    TEST_ASSERT_EQUAL_UINT32(rev, c.revision);
}

static void test_valid_commit_increments_revision(void)
{
    irr_calibration_t c;
    irr_calibration_init(&c);
    uint32_t rev = c.revision;

    TEST_ASSERT_TRUE(irr_calibration_set(&c, IRR_CAL_DRY, 250));
    TEST_ASSERT_EQUAL_UINT32(rev + 1, c.revision);
    TEST_ASSERT_EQUAL_INT32(250, c.dry_permille);

    TEST_ASSERT_TRUE(irr_calibration_set(&c, IRR_CAL_DOSE, 8000));
    TEST_ASSERT_EQUAL_UINT32(rev + 2, c.revision);
    TEST_ASSERT_EQUAL_UINT64(8000, c.dose_ul);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_order_validation);
    RUN_TEST(test_infeasible_budget_rejected);
    RUN_TEST(test_valid_commit_increments_revision);
    return UNITY_END();
}
