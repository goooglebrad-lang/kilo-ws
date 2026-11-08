// Requirements: WC-T-002
#include "unity.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "controllers/wc/api/wc_api.h"
#include "sim/api/sim_api.h"

void setUp(void) {}
void tearDown(void) {}

/* Moisture-enabled config: dry below 50% (target 60%), 5 ml per dose. */
static void watering_cfg(irr_wc_watering_cfg_t *out)
{
    memset(out, 0, sizeof(*out));
    out->period = 2u; /* IRR_WC_PERIOD_ALLDAY */
    strcpy(out->start_time, "00:00");
    out->freq_times = 1;
    out->freq_per_days = 1;
    out->portion_ml = 5;
    out->moisture_enabled = true;
    out->humidity_target_pct = 60;
}

static void test_moisture_dose_released(void)
{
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
    irr_sim_api_set_watering_cfg_source(watering_cfg);
    irr_sim_api_init();

    RUN_TEST(test_moisture_dose_released);

    unlink(fixture);
    return UNITY_END();
}
