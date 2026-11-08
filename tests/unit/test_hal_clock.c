// Requirements: SYS-T-004
#include "unity.h"

#include "hal/host/hal_host.h"
#include "sim/api/sim_api.h"

void setUp(void) {}
void tearDown(void) {}

static void test_hal_clock_tracks_sim(void)
{
    irr_sim_api_init();
    TEST_ASSERT_EQUAL_UINT32(10000u, irr_hal_tick_interval_us());

    for (int i = 0; i < 10; i++) {
        irr_sim_api_tick();
        TEST_ASSERT_EQUAL_INT64((int64_t)irr_sim_api_now_us(),
                                (int64_t)irr_hal_now_us());
    }
}

static void test_hal_clock_scales_with_speed(void)
{
    irr_sim_api_set_speed(10.0);
    irr_time_us before = irr_hal_now_us();
    irr_sim_api_tick();
    TEST_ASSERT_EQUAL_INT64(before + 10 * 10000, irr_hal_now_us());
    irr_sim_api_set_speed(1.0);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_hal_clock_tracks_sim);
    RUN_TEST(test_hal_clock_scales_with_speed);
    return UNITY_END();
}
