// Requirements: WC-F-006
#include "unity.h"

#include "shared/control/maintenance.h"

void setUp(void) {}
void tearDown(void) {}

static void test_fill_bounded_commissioning(void)
{
    irr_maintenance_t m;
    irr_maint_init(&m, 100000); /* 100000 ul capacity */
    m.available_ul = 0;         /* start empty for a fill */

    TEST_ASSERT_TRUE(irr_maint_begin(&m, IRR_MAINT_OP_FILL, 30000));
    TEST_ASSERT_TRUE(irr_maint_apply(&m, 20000));
    TEST_ASSERT_EQUAL_UINT64(20000, m.commissioned_ul); /* commissioning, not dose */
    TEST_ASSERT_EQUAL_UINT64(0, m.lifetime_consumed_ul);

    /* Bounded by the limit: another 20000 exceeds the 30000 limit. */
    TEST_ASSERT_TRUE(irr_maint_apply(&m, 20000));
    TEST_ASSERT_EQUAL_UINT64(30000, m.op_applied_ul);
    TEST_ASSERT_FALSE(irr_maint_apply(&m, 1)); /* limit reached */
    irr_maint_end(&m);
}

static void test_blowout_no_accounting(void)
{
    irr_maintenance_t m;
    irr_maint_init(&m, 100000);
    uint64_t before_commissioned = m.commissioned_ul;
    uint64_t before_consumed = m.lifetime_consumed_ul;

    TEST_ASSERT_TRUE(irr_maint_begin(&m, IRR_MAINT_OP_BLOWOUT, 50000));
    TEST_ASSERT_TRUE(irr_maint_apply(&m, 50000));
    TEST_ASSERT_EQUAL_UINT64(before_commissioned, m.commissioned_ul);
    TEST_ASSERT_EQUAL_UINT64(before_consumed, m.lifetime_consumed_ul);
    irr_maint_end(&m);
}

static void test_refill_preserves_consumption(void)
{
    irr_maintenance_t m;
    irr_maint_init(&m, 100000);

    irr_maint_record_consumption(&m, 60000);
    m.empty_tank_fault = true; /* empty-tank fault raised */
    uint64_t consumed = m.lifetime_consumed_ul;

    TEST_ASSERT_TRUE(irr_tank_refill(&m, 50000));
    TEST_ASSERT_FALSE(m.empty_tank_fault); /* preflight clears the fault */
    TEST_ASSERT_EQUAL_UINT64(consumed, m.lifetime_consumed_ul); /* preserved */
}

static void test_reset_counters_retains_lifetime(void)
{
    irr_maintenance_t m;
    irr_maint_init(&m, 100000);
    m.counters.pump_cycles = 100;
    m.counters.valve_cycles = 200;
    m.counters.pump_runtime_s = 3600;
    m.counters.lifetime_volume_ul = 123456;

    irr_maint_reset_counters(&m, true, true);
    TEST_ASSERT_EQUAL_UINT32(0, m.counters.pump_cycles);
    TEST_ASSERT_EQUAL_UINT32(0, m.counters.valve_cycles);
    TEST_ASSERT_EQUAL_UINT64(0, m.counters.pump_runtime_s);
    TEST_ASSERT_EQUAL_UINT64(123456, m.counters.lifetime_volume_ul); /* retained */
}

static void test_ready_poweroff_requires_stop_and_flush(void)
{
    irr_maintenance_t m;
    irr_maint_init(&m, 100000);

    TEST_ASSERT_FALSE(irr_maint_ready_poweroff(&m, true, false));
    TEST_ASSERT_TRUE(irr_maint_ready_poweroff(&m, true, true));
    TEST_ASSERT_TRUE(m.ready_for_power_off);
}

static void test_no_maintenance_conflict(void)
{
    irr_maintenance_t m;
    irr_maint_init(&m, 100000);

    TEST_ASSERT_TRUE(irr_maint_begin(&m, IRR_MAINT_OP_FILL, 1000));
    TEST_ASSERT_FALSE(irr_maint_begin(&m, IRR_MAINT_OP_BLOWOUT, 1000));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_fill_bounded_commissioning);
    RUN_TEST(test_blowout_no_accounting);
    RUN_TEST(test_refill_preserves_consumption);
    RUN_TEST(test_reset_counters_retains_lifetime);
    RUN_TEST(test_ready_poweroff_requires_stop_and_flush);
    RUN_TEST(test_no_maintenance_conflict);
    return UNITY_END();
}
