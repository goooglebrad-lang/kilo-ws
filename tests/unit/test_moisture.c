#include "unity.h"

#include "shared/control/moisture.h"
#include <string.h>

void setUp(void) {}
void tearDown(void) {}

static irr_moisture_config_t g_cfg = {
    5000, /* dose_ul */
    15000, /* daily_cap_ul */
    300, /* dry_threshold_permille */
    600, /* wet_threshold_permille */
    30   /* soak_minutes */
};

static irr_telemetry_t moist(int32_t value)
{
    irr_telemetry_t t;
    t.value = value;
    t.scale = 0;
    t.quality = IRR_QUALITY_VALID;
    t.timestamp_us = 0;
    return t;
}

static irr_moisture_inputs_t in(int64_t now, int32_t value,
                                bool window)
{
    irr_moisture_inputs_t i;
    i.moisture = moist(value);
    i.now_us = now * INT64_C(1000000);
    i.window_open = window;
    return i;
}

static void update(irr_moisture_t *m, int64_t now, int32_t value,
                   bool window, irr_moisture_outputs_t *o)
{
    irr_moisture_inputs_t i = in(now, value, window);
    irr_moisture_update(m, &i, o);
}

static void test_dry_doses_in_window(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    update(&m, 0, 100, true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    TEST_ASSERT_EQUAL_UINT64(5000, o.dose_ul);

    irr_moisture_t m2;
    irr_moisture_init(&m2, &g_cfg);
    update(&m2, 0, 100, false, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_target_reached_after_soak(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    update(&m, 0, 100, true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    irr_moisture_record_dose(&m, o.dose_ul, 0);
    TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_AWAITING_SOAK, m.state);

    /* After soak (30 min = 1800 s), sensor is wet -> target reached. */
    update(&m, 1800, 700, true, &o);
    TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_TARGET_REACHED, o.state);
    TEST_ASSERT_FALSE(o.dose_now);

    /* A terminated campaign does not resume. */
    update(&m, 3600, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_no_premature_repeat_during_soak(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    update(&m, 0, 100, true, &o);
    irr_moisture_record_dose(&m, o.dose_ul, 0);

    /* Still dry but within soak -> no premature repeated dose (SC66). */
    update(&m, 60, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_daily_cap_prevents_repeat(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    /* Cap 15000 ul = 3 doses of 5000 ul. */
    for (int i = 0; i < 3; i++) {
        int64_t start = (int64_t)i * 1800;
        update(&m, start, 100, true, &o);
        TEST_ASSERT_TRUE(o.dose_now);
        TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, o.dose_ul,
                                                 start * INT64_C(1000000)));
        /* Let the soak window elapse and re-evaluate (still dry). */
        update(&m, start + 1800, 100, true, &o);
    }

    /* Cap reached -> no further dose despite dry sensor (SC18). */
    update(&m, 5400, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_short_elapsed_time_preserves_soak(void)
{
    /* Only elapsed monotonic time can end soak (F31 / GP-08). */
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    update(&m, 0, 100, true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    irr_moisture_record_dose(&m, o.dose_ul, 0);
    TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_AWAITING_SOAK, m.state);

    update(&m, 60, 100, true, &o);
    TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_AWAITING_SOAK, o.state);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_stale_sensor_inhibits(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    irr_moisture_inputs_t i = in(0, 100, true);
    i.moisture.quality = IRR_QUALITY_INVALID;
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_short_elapsed_time_does_not_replenish_water(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    update(&m, 0, 100, true, &o);
    irr_moisture_record_dose(&m, o.dose_ul, 0);
    TEST_ASSERT_EQUAL_UINT64(5000, m.reserved_ul);

    /* There is no civil-day input capable of resetting this reservation. */
    update(&m, 100, 100, true, &o);
    TEST_ASSERT_EQUAL_UINT64(5000, m.reserved_ul);
}

static void test_bucket_retains_all_charges_from_latest_dose(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000u, 0));
    update(&m, 1800, 100, true, &o);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000u, INT64_C(1800000000)));
    update(&m, 86400, 100, true, &o);
    TEST_ASSERT_EQUAL_UINT64(10000u, m.reserved_ul);
    update(&m, 88199, 100, true, &o);
    TEST_ASSERT_EQUAL_UINT64(10000u, m.reserved_ul);
    update(&m, 88200, 100, true, &o);
    TEST_ASSERT_EQUAL_UINT64(0u, m.reserved_ul);
    TEST_ASSERT_EQUAL_UINT32(0u, m.doses_reserved);
}

static void test_restore_restarts_soak_and_cap_aging_conservatively(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    TEST_ASSERT_TRUE(irr_moisture_restore(&m, 15000u, IRR_MOISTURE_AWAITING_SOAK, 3u, 0));
    irr_moisture_outputs_t o;
    update(&m, 1799, 100, true, &o);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, o.state);
    TEST_ASSERT_FALSE(o.dose_now);
    update(&m, 1800, 100, true, &o);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_IDLE, o.state);
    TEST_ASSERT_FALSE(o.dose_now); /* cap still retained */
    update(&m, 86399, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    update(&m, 86400, 100, true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
}

static void test_invalid_restore_fails_closed(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    TEST_ASSERT_FALSE(irr_moisture_restore(&m, 0u, IRR_MOISTURE_AWAITING_SOAK, 1u, 0));
    TEST_ASSERT_EQUAL(IRR_MOISTURE_INHIBITED, m.state);
    irr_moisture_reach_target(&m);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_INHIBITED, m.state);
    irr_moisture_outputs_t o;
    update(&m, 86400, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    TEST_ASSERT_FALSE(irr_moisture_restore(&m, UINT64_MAX, IRR_MOISTURE_IDLE, 1u, 0));
    TEST_ASSERT_FALSE(irr_moisture_restore(&m, 5000u, (irr_moisture_state_t)99, 1u, 0));
    TEST_ASSERT_FALSE(irr_moisture_restore(&m, 5000u, IRR_MOISTURE_IDLE, 1u, -1));
    TEST_ASSERT_FALSE(irr_moisture_restore(&m, 1u, IRR_MOISTURE_IDLE, 5000u, 0));
}

static void test_invalid_time_does_not_advance_or_mutate(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;
    update(&m, 10, 100, true, &o);
    irr_moisture_t before = m;
    update(&m, 9, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    TEST_ASSERT_EQUAL_MEMORY(&before, &m, sizeof(m));
    TEST_ASSERT_FALSE(irr_moisture_record_dose(&m, 5000u, -1));
    TEST_ASSERT_FALSE(irr_moisture_record_dose(&m, 5000u, IRR_TIME_NEVER));
    TEST_ASSERT_EQUAL_MEMORY(&before, &m, sizeof(m));
}

static void test_invalid_config_sensor_units_and_range_inhibit(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.dose_ul = 0u;
    TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg));
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_INHIBITED, m.state);
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;
    irr_moisture_inputs_t i = in(0, -1, true);
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    i.moisture = moist(1001);
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    i.moisture = moist(100);
    i.moisture.scale = -1;
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    i.moisture = moist(100);
    i.moisture.timestamp_us = 1; /* future sample */
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_record_rejects_repeat_oversize_and_counter_wrap(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    TEST_ASSERT_FALSE(irr_moisture_record_dose(&m, 0u, 0));
    TEST_ASSERT_FALSE(irr_moisture_record_dose(&m, 5001u, 0));
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000u, 0));
    TEST_ASSERT_FALSE(irr_moisture_record_dose(&m, 5000u, 1));
    TEST_ASSERT_EQUAL_UINT64(5000u, m.reserved_ul);
    TEST_ASSERT_TRUE(irr_moisture_restore(&m, UINT32_MAX, IRR_MOISTURE_IDLE, UINT32_MAX, 0));
    TEST_ASSERT_FALSE(irr_moisture_record_dose(&m, 5000u, 0));
    irr_moisture_outputs_t o;
    update(&m, 0, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_pending_hold_defers_soak_and_cap_expiry(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000u, 0));
    TEST_ASSERT_TRUE(irr_moisture_hold(&m, INT64_C(86400000000)));
    irr_moisture_outputs_t o;
    update(&m, 86400, 100, true, &o);
    TEST_ASSERT_EQUAL_UINT64(5000u, m.reserved_ul);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, o.state);
    TEST_ASSERT_FALSE(o.dose_now);
    update(&m, 88199, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    update(&m, 88200, 100, true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_dry_doses_in_window);
    RUN_TEST(test_target_reached_after_soak);
    RUN_TEST(test_no_premature_repeat_during_soak);
    RUN_TEST(test_daily_cap_prevents_repeat);
    RUN_TEST(test_short_elapsed_time_preserves_soak);
    RUN_TEST(test_stale_sensor_inhibits);
    RUN_TEST(test_short_elapsed_time_does_not_replenish_water);
    RUN_TEST(test_bucket_retains_all_charges_from_latest_dose);
    RUN_TEST(test_restore_restarts_soak_and_cap_aging_conservatively);
    RUN_TEST(test_invalid_restore_fails_closed);
    RUN_TEST(test_invalid_time_does_not_advance_or_mutate);
    RUN_TEST(test_invalid_config_sensor_units_and_range_inhibit);
    RUN_TEST(test_record_rejects_repeat_oversize_and_counter_wrap);
    RUN_TEST(test_pending_hold_defers_soak_and_cap_expiry);
    return UNITY_END();
}
