// Requirements: SIM-T-003
#include "unity.h"

#include "sim/api/sim_api.h"

void setUp(void) {}
void tearDown(void) {}

static void test_speed_scales_tick(void)
{
    irr_time_us a;
    irr_time_us b;
    irr_time_us d1;
    irr_time_us d10;

    irr_sim_api_init();

    irr_sim_api_set_speed(1.0);
    irr_sim_api_tick();
    a = irr_sim_api_now_us();
    irr_sim_api_tick();
    d1 = irr_sim_api_now_us() - a;

    irr_sim_api_set_speed(10.0);
    irr_sim_api_tick();
    b = irr_sim_api_now_us();
    irr_sim_api_tick();
    d10 = irr_sim_api_now_us() - b;

    TEST_ASSERT_TRUE(d1 > 0);
    TEST_ASSERT_EQUAL_INT64(d1 * 10, d10);
}

static void test_zero_speed_ignored(void)
{
    irr_sim_api_set_speed(10.0);
    irr_sim_api_set_speed(0.0); /* must be ignored */
    irr_sim_api_tick();
    irr_time_us a = irr_sim_api_now_us();
    irr_sim_api_tick();
    irr_time_us d = irr_sim_api_now_us() - a;
    /* still x10: zero was rejected, so the step is 10x the base step */
    TEST_ASSERT_TRUE(d > 1000);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_speed_scales_tick);
    RUN_TEST(test_zero_speed_ignored);
    return UNITY_END();
}
