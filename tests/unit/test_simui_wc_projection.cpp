// Requirements: SIM-T-008
#include <cstring>

#include "unity.h"

#include "sim/world/wc_projection.h"

using namespace irr;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static void test_capacity_clamp(void)
{
    SimTopology t = makeDefaultTopology();
    irr_wc_world_t w;

    t.wc.tank_capacity_ml = 50000;

    t.wc.tank_water_ml = 25000;
    projectWcView(t, &w);
    TEST_ASSERT_TRUE(w.capacity_valid);
    TEST_ASSERT_EQUAL_INT32(50, w.capacity_pct);
    TEST_ASSERT_EQUAL_INT64(50000, w.capacity_ml);
    TEST_ASSERT_EQUAL_INT64(25000, w.water_ml);

    /* above capacity clamps to 100% */
    t.wc.tank_water_ml = 60000;
    projectWcView(t, &w);
    TEST_ASSERT_EQUAL_INT32(100, w.capacity_pct);

    /* empty tank -> 0% */
    t.wc.tank_water_ml = 0;
    projectWcView(t, &w);
    TEST_ASSERT_EQUAL_INT32(0, w.capacity_pct);

    /* zero capacity -> invalid, no division by zero */
    t.wc.tank_water_ml = 50000;
    t.wc.tank_capacity_ml = 0;
    projectWcView(t, &w);
    TEST_ASSERT_FALSE(w.capacity_valid);
    TEST_ASSERT_EQUAL_INT64(0, w.capacity_ml);
    TEST_ASSERT_EQUAL_INT64(50000, w.water_ml);
}

static void test_pump_projection(void)
{
    SimTopology t = makeDefaultTopology();
    irr_wc_world_t w;

    t.pcs[0].pump_on = false;
    t.pcs[0].fault_pump = false;
    projectWcView(t, &w);
    TEST_ASSERT_FALSE(w.pump_running);
    TEST_ASSERT_TRUE(w.pump_available);

    t.pcs[0].pump_on = true;
    projectWcView(t, &w);
    TEST_ASSERT_TRUE(w.pump_running);
    TEST_ASSERT_TRUE(w.pump_available);

    /* running tracks pump_on; a pump fault only removes availability */
    t.pcs[0].fault_pump = true;
    projectWcView(t, &w);
    TEST_ASSERT_TRUE(w.pump_running);
    TEST_ASSERT_FALSE(w.pump_available);
}

static void test_valve_projection(void)
{
    SimTopology t = makeDefaultTopology();
    irr_wc_world_t w;

    t.pcs[0].lines[1].valve_open = true;
    t.pcs[0].lines[2].fault_break = true;
    projectWcView(t, &w);

    TEST_ASSERT_EQUAL_UINT8(0, w.valve_open[0]);
    TEST_ASSERT_EQUAL_UINT8(1, w.valve_open[1]);
    TEST_ASSERT_EQUAL_UINT8(0, w.valve_open[2]);

    TEST_ASSERT_EQUAL_UINT8(1, w.valve_available[0]);
    TEST_ASSERT_EQUAL_UINT8(1, w.valve_available[1]);
    TEST_ASSERT_EQUAL_UINT8(0, w.valve_available[2]); /* line 3 broken */
    TEST_ASSERT_EQUAL_UINT8(1, w.valve_available[3]);
}

static void test_degraded(void)
{
    SimTopology t = makeDefaultTopology();
    irr_wc_world_t w;

    projectWcView(t, &w);
    TEST_ASSERT_FALSE(w.degraded);

    /* WC peripheral fault */
    t.wc.fault_oled = true;
    projectWcView(t, &w);
    TEST_ASSERT_TRUE(w.degraded);

    /* PC pump fault */
    t = makeDefaultTopology();
    t.pcs[0].fault_pump = true;
    projectWcView(t, &w);
    TEST_ASSERT_TRUE(w.degraded);

    /* line break */
    t = makeDefaultTopology();
    t.pcs[0].lines[0].fault_break = true;
    projectWcView(t, &w);
    TEST_ASSERT_TRUE(w.degraded);
}

static void test_empty_pcs_defensive(void)
{
    SimTopology t = makeDefaultTopology();
    t.pcs.clear();
    irr_wc_world_t w;
    projectWcView(t, &w);
    TEST_ASSERT_FALSE(w.pump_running);
    TEST_ASSERT_FALSE(w.pump_available);
    TEST_ASSERT_TRUE(w.capacity_valid);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_capacity_clamp);
    RUN_TEST(test_pump_projection);
    RUN_TEST(test_valve_projection);
    RUN_TEST(test_degraded);
    RUN_TEST(test_empty_pcs_defensive);
    return UNITY_END();
}
