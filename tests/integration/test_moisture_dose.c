// Requirements: WC-T-002
#include "unity.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "controllers/wc/api/wc_api.h"
#include "sim/api/sim_api.h"
#include "tests/helpers/shared_owner_fixture.h"

void setUp(void) {}
void tearDown(void) {}

/* Moisture-enabled config: dry below 50% (target 60%), 5 ml per dose. */
static void test_moisture_dose_released(void)
{
    TEST_ASSERT_TRUE(irr_test_owner_attach(2));
    irr_wc_watering_status_t st;
    int released = 0;
    int accounted = 0;

    /* The default topology VC reads 30% (300 permille) < 500 permille dry, so
     * the campaign releases a moisture dose while the window is open. Wait
     * until a dose has actually been delivered (accounted), then assert both. */
    for (int i = 0; i < 40000; i++) {
        irr_sim_api_tick();
        irr_sim_api_world_read_watering_status(&st);
        if (st.doses_released >= 1u) {
            released = 1;
        }
        if (st.accounted_ul >= 5000u) {
            accounted = 1;
            break;
        }
    }
    TEST_ASSERT_TRUE(released);
    TEST_ASSERT_TRUE(accounted);
}

int main(void)
{
    char fixture[128];
    snprintf(fixture, sizeof(fixture), "/tmp/irr_moisture_dose_%d.json",
             (int)getpid());
    unlink(fixture); /* fresh default-topology start */

    UNITY_BEGIN();

    irr_sim_api_set_fixture_path(fixture);
    irr_sim_api_init();

    RUN_TEST(test_moisture_dose_released);

    unlink(fixture);
    return UNITY_END();
}
