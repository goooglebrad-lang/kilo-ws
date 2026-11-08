// Requirements: PC-T-001, PC-T-004
#include "unity.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "controllers/wc/api/wc_api.h"
#include "sim/api/sim_api.h"

void setUp(void) {}
void tearDown(void) {}

/* Fixed WC watering config: 5 ml daily at 00:00 all-day (due at epoch 0). */
static void watering_cfg(irr_wc_watering_cfg_t *out)
{
    memset(out, 0, sizeof(*out));
    out->period = 2u; /* IRR_WC_PERIOD_ALLDAY */
    strcpy(out->start_time, "00:00");
    out->freq_times = 1;
    out->freq_per_days = 1;
    out->portion_ml = 5; /* 5000 ul per dose */
}

static void test_full_dose_cycle(void)
{
    irr_wc_watering_status_t st;
    irr_wc_topology_t topo;
    int delivered = 0;

    /* The default topology has four VCs (two on line 1, one each on lines 2
     * and 3) plus the VC-less line 4: five destinations, each a 5 ml dose
     * (per-VC watering + D10). Drive the loop until all five are accounted. */
    for (int i = 0; i < 20000; i++) {
        irr_sim_api_tick();
        irr_sim_api_world_read_watering_status(&st);
        if (st.accounted_ul >= 5u * 5000u) {
            delivered = 1;
            break;
        }
    }
    TEST_ASSERT_TRUE(delivered);
    TEST_ASSERT_EQUAL_UINT(5, st.schedules_claimed);
    TEST_ASSERT_EQUAL_UINT64(5u * 5000u, st.accounted_ul);

    /* Let the final VC isolation settle, then assert every VC closed again. */
    for (int i = 0; i < 500; i++) {
        irr_sim_api_tick();
    }
    irr_sim_api_world_read_topology(&topo);
    TEST_ASSERT_TRUE(topo.net_vc_count > 0);
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        TEST_ASSERT_FALSE(topo.net_vcs[i].open);
    }
}

int main(void)
{
    char fixture[128];
    snprintf(fixture, sizeof(fixture), "/tmp/irr_dose_cycle_%d.json",
             (int)getpid());
    unlink(fixture); /* fresh default-topology start */

    UNITY_BEGIN();

    irr_sim_api_set_fixture_path(fixture);
    irr_sim_api_set_watering_cfg_source(watering_cfg);
    irr_sim_api_init();

    RUN_TEST(test_full_dose_cycle);

    unlink(fixture);
    return UNITY_END();
}
