#include "unity.h"

#include "shared/control/moisture.h"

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

static irr_moisture_inputs_t in(int64_t now, int32_t day, int32_t value,
                                bool window)
{
    irr_moisture_inputs_t i;
    i.moisture = moist(value);
    i.now_epoch = now;
    i.day_index = day;
    i.window_open = window;
    return i;
}

static void update(irr_moisture_t *m, int64_t now, int32_t day, int32_t value,
                   bool window, irr_moisture_outputs_t *o)
{
    irr_moisture_inputs_t i = in(now, day, value, window);
    irr_moisture_update(m, &i, o);
}

static void test_dry_doses_in_window(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    update(&m, 0, 0, 100, true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    TEST_ASSERT_EQUAL_UINT64(5000, o.dose_ul);

    irr_moisture_t m2;
    irr_moisture_init(&m2, &g_cfg);
    update(&m2, 0, 0, 100, false, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_target_reached_after_soak(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    update(&m, 0, 0, 100, true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    irr_moisture_record_dose(&m, o.dose_ul, 0);
    TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_AWAITING_SOAK, m.state);

    /* After soak (30 min = 1800 s), sensor is wet -> target reached. */
    update(&m, 1800, 0, 700, true, &o);
    TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_TARGET_REACHED, o.state);
    TEST_ASSERT_FALSE(o.dose_now);

    /* A terminated campaign does not resume. */
    update(&m, 3600, 0, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_no_premature_repeat_during_soak(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    update(&m, 0, 0, 100, true, &o);
    irr_moisture_record_dose(&m, o.dose_ul, 0);

    /* Still dry but within soak -> no premature repeated dose (SC66). */
    update(&m, 60, 0, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_daily_cap_prevents_repeat(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    /* Cap 15000 ul = 3 doses of 5000 ul. */
    for (int i = 0; i < 3; i++) {
        update(&m, 0, 0, 100, true, &o);
        TEST_ASSERT_TRUE(o.dose_now);
        irr_moisture_record_dose(&m, o.dose_ul, 0);
        /* Let the soak window elapse and re-evaluate (still dry). */
        update(&m, 1800, 0, 100, true, &o);
    }

    /* Cap reached -> no further dose despite dry sensor (SC18). */
    update(&m, 3600, 0, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_stale_sensor_inhibits(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    irr_moisture_inputs_t i = in(0, 0, 100, true);
    i.moisture.quality = IRR_QUALITY_INVALID;
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_rollover_resets_reservation(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    irr_moisture_outputs_t o;

    update(&m, 0, 0, 100, true, &o);
    irr_moisture_record_dose(&m, o.dose_ul, 0);
    TEST_ASSERT_EQUAL_UINT64(5000, m.reserved_today_ul);

    /* New day: reservation rolls over to zero. */
    update(&m, 100, 1, 100, true, &o);
    TEST_ASSERT_EQUAL_UINT64(0, m.reserved_today_ul);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_dry_doses_in_window);
    RUN_TEST(test_target_reached_after_soak);
    RUN_TEST(test_no_premature_repeat_during_soak);
    RUN_TEST(test_daily_cap_prevents_repeat);
    RUN_TEST(test_stale_sensor_inhibits);
    RUN_TEST(test_rollover_resets_reservation);
    return UNITY_END();
}
