// Requirements: WC-T-005, WC-T-006
#include "unity.h"

#include "controllers/wc/psu/psu_controller.h"

using namespace irr::psu;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static irr_telemetry_t mk(int32_t value)
{
    irr_telemetry_t t;
    t.value = value;
    t.scale = -3; /* mV / mC */
    t.quality = IRR_QUALITY_VALID;
    t.timestamp_us = 0;
    return t;
}

static PsuInputs good_inputs()
{
    PsuInputs in;
    in.rail_mv[0] = mk(12000);
    in.rail_mv[1] = mk(5000);
    in.rail_mv[2] = mk(3300);
    in.rail_mv[3] = mk(5000);
    in.rail_ma[0] = mk(1000);
    in.rail_ma[1] = mk(1000);
    in.rail_ma[2] = mk(100);
    in.rail_ma[3] = mk(100);
    in.battery_mv = mk(12000);
    in.temp_mc = mk(40000);
    in.mains_present = true;
    in.ccu_heartbeat_ok = true;
    in.shutdown_requested = false;
    in.update_in_progress = false;
    in.pc_externally_powered = false;
    in.now_us = 0;
    return in;
}

static void test_bringup_sequence(void)
{
    PsuController c;
    c.reset();

    PsuInputs in = good_inputs();
    PsuOutputs out;

    c.step(in, out);
    TEST_ASSERT_EQUAL_INT((int)Indicator::SupplyCheck, (int)out.indicator);
    TEST_ASSERT_TRUE(out.rail_enabled[0]);
    TEST_ASSERT_FALSE(out.ccu_boot_enable); /* CCU boot after rails verified */

    c.step(in, out);
    TEST_ASSERT_EQUAL_INT((int)Indicator::Running, (int)out.indicator);
    TEST_ASSERT_TRUE(out.ccu_boot_enable);
    TEST_ASSERT_EQUAL_INT((int)PowerSource::Mains, (int)out.source);
}

static void test_rail_failure(void)
{
    PsuController c;
    c.reset();
    PsuInputs in = good_inputs();
    PsuOutputs out;
    c.step(in, out);
    c.step(in, out); /* On */

    in.rail_mv[1] = mk(3000); /* 5 V rail collapses */
    c.step(in, out);
    TEST_ASSERT_TRUE(out.fault_latched);
    TEST_ASSERT_EQUAL_INT((int)Indicator::Fault, (int)out.indicator);
    TEST_ASSERT_FALSE(out.rail_enabled[1]);
    TEST_ASSERT_FALSE(out.ccu_boot_enable);
}

static void test_unavailable_feedback(void)
{
    PsuController c;
    c.reset();
    PsuInputs in = good_inputs();
    PsuOutputs out;
    c.step(in, out);
    c.step(in, out); /* On */

    in.rail_mv[2].quality = IRR_QUALITY_INVALID; /* sensor lost */
    c.step(in, out);
    TEST_ASSERT_TRUE(out.fault_latched); /* fail-safe: never blind power */
}

static void test_ccu_reset_psu_alive(void)
{
    PsuController c;
    c.reset();
    PsuInputs in = good_inputs();
    PsuOutputs out;
    c.step(in, out);
    c.step(in, out); /* On */

    in.ccu_heartbeat_ok = false;
    in.now_us = 1000000;
    c.step(in, out);
    TEST_ASSERT_EQUAL_INT((int)Indicator::CcuLost, (int)out.indicator);
    TEST_ASSERT_TRUE(out.rail_enabled[0]); /* PSU stays alive */
    TEST_ASSERT_TRUE(out.ccu_boot_enable); /* CCU may reboot */

    in.ccu_heartbeat_ok = true;
    in.now_us = 2000000; /* restored before grace */
    c.step(in, out);
    TEST_ASSERT_EQUAL_INT((int)Indicator::Running, (int)out.indicator);
}

static void test_ccu_loss_grace_expiry(void)
{
    PsuController c;
    c.reset();
    PsuInputs in = good_inputs();
    PsuOutputs out;
    c.step(in, out);
    c.step(in, out); /* On */

    in.ccu_heartbeat_ok = false;
    in.now_us = 1000;
    c.step(in, out); /* start grace */

    in.now_us = PsuController::kCcuLossGraceUs + 1000;
    c.step(in, out);
    TEST_ASSERT_EQUAL_INT((int)Indicator::Off, (int)out.indicator);
    TEST_ASSERT_FALSE(out.ccu_boot_enable);
    TEST_ASSERT_FALSE(out.fault_latched); /* controlled, not latched */
    /* F35: grace expiry must actually withdraw the gated rails. */
    for (int i = 0; i < kRailCount; i++) {
        TEST_ASSERT_FALSE(out.rail_enabled[i]);
    }
}

static void test_ccu_loss_shutdown_does_not_cycle(void)
{
    /* F35: after grace expiry the PSU must not auto-cycle back through
     * RailsUp on the next tick, even if the heartbeat recovers. */
    PsuController c;
    c.reset();
    PsuInputs in = good_inputs();
    PsuOutputs out;
    c.step(in, out);
    c.step(in, out); /* On */

    in.ccu_heartbeat_ok = false;
    in.now_us = 1000;
    c.step(in, out); /* start grace */

    in.now_us = PsuController::kCcuLossGraceUs + 1000;
    c.step(in, out); /* grace expiry -> inhibited */
    for (int i = 0; i < kRailCount; i++) {
        TEST_ASSERT_FALSE(out.rail_enabled[i]);
    }

    /* A later tick with a restored heartbeat must not re-raise rails. */
    in.ccu_heartbeat_ok = true;
    in.now_us = PsuController::kCcuLossGraceUs + 1000000;
    c.step(in, out);
    for (int i = 0; i < kRailCount; i++) {
        TEST_ASSERT_FALSE(out.rail_enabled[i]);
    }
    TEST_ASSERT_FALSE(out.ccu_boot_enable);
}

static void test_mains_to_battery(void)
{
    PsuController c;
    c.reset();
    PsuInputs in = good_inputs();
    PsuOutputs out;
    c.step(in, out);
    c.step(in, out); /* On (mains) */

    in.mains_present = false; /* battery valid -> stays on */
    c.step(in, out);
    TEST_ASSERT_EQUAL_INT((int)PowerSource::Battery, (int)out.source);
    TEST_ASSERT_TRUE(out.rail_enabled[0]);

    in.battery_mv = mk(9000); /* battery low, no mains */
    c.step(in, out);
    TEST_ASSERT_EQUAL_INT((int)PowerSource::Off, (int)out.source);
    TEST_ASSERT_FALSE(out.rail_enabled[0]);
}

static void test_critical_temperature(void)
{
    PsuController c;
    c.reset();
    PsuInputs in = good_inputs();
    PsuOutputs out;
    c.step(in, out);
    c.step(in, out); /* On */

    in.temp_mc = mk(PsuController::kTempCriticalMc);
    c.step(in, out);
    TEST_ASSERT_TRUE(out.fault_latched);
}

static void test_shutdown_preserves_external_pc(void)
{
    PsuController c;
    c.reset();
    PsuInputs in = good_inputs();
    in.pc_externally_powered = true;
    PsuOutputs out;
    c.step(in, out);
    c.step(in, out); /* On */

    in.shutdown_requested = true;
    c.step(in, out);
    TEST_ASSERT_EQUAL_INT((int)Indicator::Off, (int)out.indicator);
    TEST_ASSERT_TRUE(out.rail_enabled[0]); /* external PC rail preserved */
    TEST_ASSERT_FALSE(out.rail_enabled[1]); /* gated rails off */
}

static void test_update_preserves_power(void)
{
    PsuController c;
    c.reset();
    PsuInputs in = good_inputs();
    PsuOutputs out;
    c.step(in, out);
    c.step(in, out); /* On */

    in.update_in_progress = true;
    c.step(in, out);
    TEST_ASSERT_EQUAL_INT((int)Indicator::Update, (int)out.indicator);
    TEST_ASSERT_TRUE(out.power_state_for_update);
    TEST_ASSERT_TRUE(out.rail_enabled[0]);
    TEST_ASSERT_TRUE(out.ccu_boot_enable);
}

static void test_fault_latched_until_reset(void)
{
    PsuController c;
    c.reset();
    PsuInputs in = good_inputs();
    PsuOutputs out;
    c.step(in, out);
    c.step(in, out); /* On */

    in.temp_mc = mk(PsuController::kTempCriticalMc);
    c.step(in, out);
    TEST_ASSERT_TRUE(out.fault_latched);

    in.temp_mc = mk(40000); /* fault cleared input, but latch persists */
    c.step(in, out);
    TEST_ASSERT_TRUE(out.fault_latched);

    c.reset();
    c.step(in, out);
    TEST_ASSERT_FALSE(out.fault_latched);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_bringup_sequence);
    RUN_TEST(test_rail_failure);
    RUN_TEST(test_unavailable_feedback);
    RUN_TEST(test_ccu_reset_psu_alive);
    RUN_TEST(test_ccu_loss_grace_expiry);
    RUN_TEST(test_ccu_loss_shutdown_does_not_cycle);
    RUN_TEST(test_mains_to_battery);
    RUN_TEST(test_critical_temperature);
    RUN_TEST(test_shutdown_preserves_external_pc);
    RUN_TEST(test_update_preserves_power);
    RUN_TEST(test_fault_latched_until_reset);
    return UNITY_END();
}
