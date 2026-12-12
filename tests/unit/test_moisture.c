// Requirements: WC-T-001
#include "unity.h"

#include "shared/control/moisture.h"
#include <string.h>

void setUp(void) {}
void tearDown(void) {}

static bool restore(irr_moisture_t *m, uint64_t reserved, uint32_t doses,
                    uint64_t campaign, uint32_t campaign_doses,
                    irr_moisture_state_t state, irr_time_us now)
{
    irr_moisture_recovery_t e = {
        .reserved_ul = reserved, .doses_reserved = doses,
        .campaign_ul = campaign, .campaign_doses = campaign_doses, .state = state,
        .soak_duration_us = (irr_time_us)m->cfg.soak_minutes * INT64_C(60000000),
        .warmup_duration_us = m->cfg.sensor_warmup_us,
    };
    return irr_moisture_restore(m, &e, now);
}

static irr_moisture_config_t g_cfg = {
    5000, /* dose_ul */
    15000, /* daily_cap_ul */
    300, /* dry_threshold_permille */
    600, /* wet_threshold_permille */
    30,  /* soak_minutes */
    INT64_C(10000000), 0, 100000, 100,
    0 /* campaign_max_elapsed_s: disabled */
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
    i.moisture.timestamp_us = i.now_us;
    i.window_open = window;
    return i;
}

static void update(irr_moisture_t *m, int64_t now, int32_t value,
                   bool window, irr_moisture_outputs_t *o)
{
    irr_moisture_inputs_t i = in(now, value, window);
    irr_moisture_update(m, &i, o);
}

static void update_civil(irr_moisture_t *m, int64_t now, int32_t value,
                         bool window, int64_t civil_now_s, bool civil_valid,
                         irr_moisture_outputs_t *o)
{
    irr_moisture_inputs_t i = in(now, value, window);
    irr_moisture_update_civil(m, &i, civil_now_s, civil_valid, o);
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
    TEST_ASSERT_TRUE(restore(&m, 15000u, 3u, 15000u, 3u, IRR_MOISTURE_AWAITING_SOAK, 0));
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
    TEST_ASSERT_FALSE(restore(&m, 0u, 1u, 0u, 1u, IRR_MOISTURE_AWAITING_SOAK, 0));
    TEST_ASSERT_EQUAL(IRR_MOISTURE_INHIBITED, m.state);
    irr_moisture_reach_target(&m);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_INHIBITED, m.state);
    irr_moisture_outputs_t o;
    update(&m, 86400, 100, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    TEST_ASSERT_FALSE(restore(&m, UINT64_MAX, 1u, 5000u, 1u, IRR_MOISTURE_IDLE, 0));
    TEST_ASSERT_FALSE(restore(&m, 5000u, 1u, 5000u, 1u, (irr_moisture_state_t)99, 0));
    TEST_ASSERT_FALSE(restore(&m, 5000u, 1u, 5000u, 1u, IRR_MOISTURE_IDLE, -1));
    TEST_ASSERT_FALSE(restore(&m, 1u, 5000u, 5000u, 5000u, IRR_MOISTURE_IDLE, 0));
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
    irr_moisture_init(&m, &g_cfg);
    TEST_ASSERT_TRUE(restore(&m, UINT32_MAX - 1u, UINT32_MAX - 1u, UINT32_MAX - 1u, UINT32_MAX - 1u, IRR_MOISTURE_IDLE, 0));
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

static void test_freshness_and_warmup_boundaries(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.sensor_warmup_us = 10;
    cfg.max_sample_age_us = 5;
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    irr_moisture_inputs_t i = in(0, 100, true);
    irr_moisture_outputs_t o;
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    i.now_us = 9; i.moisture.timestamp_us = 9;
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    i.now_us = 10; i.moisture.timestamp_us = 5;
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_FALSE(o.dose_now); /* captured before sensor warmup completed */
    i.now_us = 15; i.moisture.timestamp_us = 10;
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    i.now_us = 16;
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    i.moisture.timestamp_us = 17;
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000, 16));
    i.now_us = INT64_C(1800000016); i.moisture.timestamp_us = 5; i.moisture.value = 700;
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, o.state);
    i.moisture.timestamp_us = i.now_us;
    irr_moisture_update(&m, &i, &o);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_TARGET_REACHED, o.state);
}

static void test_hysteresis_and_idle_wet_latch(void)
{
    irr_moisture_t m;
    irr_moisture_outputs_t o;
    irr_moisture_init(&m, &g_cfg);
    update(&m, 0, 300, true, &o); TEST_ASSERT_FALSE(o.dose_now);
    update(&m, 1, 599, true, &o); TEST_ASSERT_FALSE(o.dose_now);
    update(&m, 2, 299, true, &o); TEST_ASSERT_TRUE(o.dose_now);
    update(&m, 3, 600, false, &o); TEST_ASSERT_EQUAL(IRR_MOISTURE_TARGET_REACHED, o.state);
    update(&m, 4, 100, true, &o); TEST_ASSERT_FALSE(o.dose_now);
}

static void test_campaign_partial_limit_and_rearm(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.campaign_cap_ul = 7500;
    cfg.soak_minutes = 0;
    irr_moisture_t m;
    irr_moisture_outputs_t o;
    irr_moisture_init(&m, &cfg);
    update(&m, 0, 100, true, &o);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, o.dose_ul, 0));
    update(&m, 1, 100, true, &o); TEST_ASSERT_EQUAL_UINT64(2500, o.dose_ul);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, o.dose_ul, INT64_C(1000000)));
    TEST_ASSERT_FALSE(irr_moisture_rearm(&m, INT64_C(1000000)));
    update(&m, 2, 100, true, &o); TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);
    TEST_ASSERT_TRUE(irr_moisture_rearm(&m, INT64_C(2000000)));
    TEST_ASSERT_EQUAL_UINT64(7500, m.reserved_ul);
    TEST_ASSERT_EQUAL_UINT64(0, m.campaign_ul);
    update(&m, 2, 100, true, &o); TEST_ASSERT_EQUAL_UINT64(5000, o.dose_ul);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000, INT64_C(2000000)));
    update(&m, 3, 100, true, &o); TEST_ASSERT_EQUAL_UINT64(2500, o.dose_ul);
}

static void test_count_limit_survives_day_and_raise(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.max_campaign_doses = 1;
    cfg.soak_minutes = 0;
    irr_moisture_t m;
    irr_moisture_outputs_t o;
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000, 0));
    cfg.max_campaign_doses = 10;
    TEST_ASSERT_TRUE(irr_moisture_reconfigure(&m, &cfg, 1));
    update(&m, 86401, 100, true, &o);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);
    TEST_ASSERT_EQUAL_UINT64(0, m.reserved_ul);
    TEST_ASSERT_EQUAL_UINT64(5000, m.campaign_ul);
    TEST_ASSERT_FALSE(o.dose_now);
}

static void test_reconfigure_preserves_soak_and_restrictions(void)
{
    irr_moisture_config_t cfg = g_cfg;
    irr_moisture_t m;
    irr_moisture_outputs_t o;
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000, 0));
    cfg.soak_minutes = 60;
    TEST_ASSERT_TRUE(irr_moisture_reconfigure(&m, &cfg, 1));
    cfg.soak_minutes = 1;
    cfg.campaign_cap_ul = 5000;
    TEST_ASSERT_TRUE(irr_moisture_reconfigure(&m, &cfg, 2));
    cfg.campaign_cap_ul = 100000;
    TEST_ASSERT_TRUE(irr_moisture_reconfigure(&m, &cfg, 3));
    update(&m, 3599, 100, true, &o); TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, o.state);
    update(&m, 3600, 100, true, &o); TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);
    irr_moisture_t before = m;
    cfg.max_sample_age_us = 0;
    TEST_ASSERT_FALSE(irr_moisture_reconfigure(&m, &cfg, INT64_C(3600000000)));
    TEST_ASSERT_EQUAL_MEMORY(&before, &m, sizeof(m));
    TEST_ASSERT_FALSE(irr_moisture_rearm(&m, 1));
    before.campaign_age_known = false;
    TEST_ASSERT_EQUAL_MEMORY(&before, &m, sizeof(m));
}

static void test_restore_terminal_and_evidence(void)
{
    irr_moisture_t m;
    irr_moisture_outputs_t o;
    irr_moisture_init(&m, &g_cfg);
    TEST_ASSERT_TRUE(restore(&m, 5000, 1, 10000, 2, IRR_MOISTURE_LIMIT_REACHED, 100));
    update(&m, 1, 100, true, &o); TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, o.state);
    TEST_ASSERT_FALSE(o.dose_now);
    TEST_ASSERT_FALSE(irr_moisture_rearm(&m, INT64_C(1000000)));
    update(&m, 1801, 100, true, &o); TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);
    TEST_ASSERT_FALSE(o.dose_now);
    irr_moisture_init(&m, &g_cfg);
    TEST_ASSERT_TRUE(restore(&m, 5000, 1, 0, 0, IRR_MOISTURE_IDLE, 0));
    TEST_ASSERT_EQUAL_UINT64(5000, m.reserved_ul); /* prior campaign, retained daily charge */
    TEST_ASSERT_FALSE(irr_moisture_rearm(&m, 0));
    irr_moisture_init(&m, &g_cfg);
    TEST_ASSERT_FALSE(restore(&m, 1, 1, 2, UINT32_MAX, IRR_MOISTURE_IDLE, 0));
}

static void test_recovered_limits_require_soak_and_post_soak_sample_before_rearm(void)
{
    for (unsigned reason = 0; reason < 4; ++reason) {
        for (unsigned wet = 0; wet < 2; ++wet) {
            irr_moisture_config_t cfg = g_cfg;
            cfg.soak_minutes = 1;
            if (reason == 1) cfg.campaign_cap_ul = 5000;
            if (reason == 2) cfg.max_campaign_doses = 1;
            if (reason == 3) cfg.campaign_max_elapsed_s = 120;
            irr_moisture_recovery_t evidence = {
                .reserved_ul = 5000, .doses_reserved = 1,
                .campaign_ul = 5000, .campaign_doses = 1,
                .state = reason == 0 ? IRR_MOISTURE_LIMIT_REACHED : IRR_MOISTURE_AWAITING_SOAK,
                .soak_duration_us = INT64_C(120000000),
            };
            irr_moisture_t m;
            irr_moisture_init(&m, &cfg);
            TEST_ASSERT_TRUE(irr_moisture_restore(&m, &evidence, 100));
            TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, m.state);
            TEST_ASSERT_EQUAL_INT64(INT64_C(120000000), m.soak_duration_us);
            TEST_ASSERT_FALSE(irr_moisture_rearm(&m, 100));
            irr_moisture_inputs_t i = in(0, wet ? 700 : 100, true);
            irr_moisture_outputs_t o;
            i.now_us = INT64_C(120000099); i.moisture.timestamp_us = i.now_us;
            irr_moisture_update_civil(&m, &i, 1000, true, &o);
            TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, o.state);
            TEST_ASSERT_FALSE(o.dose_now);
            TEST_ASSERT_FALSE(irr_moisture_rearm(&m, i.now_us));
            i.now_us++;
            /* Even a fresh acquisition one microsecond before soak expiry is insufficient. */
            irr_moisture_update_civil(&m, &i, 1000, true, &o);
            TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, o.state);
            TEST_ASSERT_FALSE(o.dose_now);
            i.moisture.timestamp_us = i.now_us;
            i.moisture.quality = IRR_QUALITY_INVALID;
            irr_moisture_update_civil(&m, &i, 1000, true, &o);
            TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, o.state);
            TEST_ASSERT_FALSE(irr_moisture_rearm(&m, i.now_us));
            i.moisture.quality = IRR_QUALITY_VALID;
            irr_moisture_update_civil(&m, &i, 1000, true, &o);
            /* A wet post-soak sample wins over unknown elapsed age unless a
             * previously latched terminal/volume/count limit is pending. */
            TEST_ASSERT_EQUAL(reason == 3 && wet ? IRR_MOISTURE_TARGET_REACHED :
                              IRR_MOISTURE_LIMIT_REACHED, o.state);
            TEST_ASSERT_FALSE(o.dose_now);
            if (reason == 3 && !wet) TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_ELAPSED, o.limit_reason);
            TEST_ASSERT_EQUAL_UINT64(5000, m.campaign_ul);
            TEST_ASSERT_TRUE(irr_moisture_rearm(&m, i.now_us));
            TEST_ASSERT_EQUAL_UINT64(0, m.campaign_ul);
            TEST_ASSERT_EQUAL_UINT64(5000, m.reserved_ul);
        }
    }
}

static void test_new_config_validation_and_restore_warmup(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.max_sample_age_us = 0; TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg));
    cfg = g_cfg; cfg.max_sample_age_us = IRR_TIME_NEVER; TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg));
    cfg = g_cfg; cfg.sensor_warmup_us = -1; TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg));
    cfg = g_cfg; cfg.sensor_warmup_us = IRR_TIME_NEVER; TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg));
    cfg = g_cfg; cfg.campaign_cap_ul = 0; TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg));
    cfg = g_cfg; cfg.campaign_cap_ul = UINT64_MAX; TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg));
    cfg = g_cfg; cfg.max_campaign_doses = 0; TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg));
    cfg = g_cfg; cfg.max_campaign_doses = UINT32_MAX; TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg));
    cfg = g_cfg; cfg.sensor_warmup_us = 10;
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(restore(&m, 0, 0, 0, 0, IRR_MOISTURE_IDLE, 100));
    irr_moisture_inputs_t i = in(0, 100, true);
    irr_moisture_outputs_t o;
    i.now_us = 109; i.moisture.timestamp_us = 109;
    irr_moisture_update(&m, &i, &o); TEST_ASSERT_FALSE(o.dose_now);
    i.now_us = 110; i.moisture.timestamp_us = 110;
    irr_moisture_update(&m, &i, &o); TEST_ASSERT_TRUE(o.dose_now);
}

static void test_recovery_preserves_prior_longer_waits_and_pending_limit(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.sensor_warmup_us = 10000000;
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000, 0));
    cfg.soak_minutes = 0;
    cfg.sensor_warmup_us = 0;
    cfg.max_campaign_doses = 1;
    TEST_ASSERT_TRUE(irr_moisture_reconfigure(&m, &cfg, 1));
    cfg.max_campaign_doses = 10;
    TEST_ASSERT_TRUE(irr_moisture_reconfigure(&m, &cfg, 2));
    irr_moisture_recovery_t e = {
        .reserved_ul = m.reserved_ul, .doses_reserved = m.doses_reserved,
        .campaign_ul = m.campaign_ul, .campaign_doses = m.campaign_doses,
        .state = m.state, .soak_duration_us = m.soak_duration_us,
        .warmup_duration_us = m.warmup_duration_us, .limit_pending = m.limit_pending,
    };
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(irr_moisture_restore(&m, &e, 0));
    TEST_ASSERT_EQUAL_INT64(10000000, m.warmup_duration_us);
    irr_moisture_outputs_t out;
    update(&m, 1799, 100, true, &out);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, out.state);
    update(&m, 1800, 100, true, &out);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, out.state);
    TEST_ASSERT_FALSE(out.dose_now);
}

static void test_restore_cannot_erase_a_live_campaign(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000, 0));
    irr_moisture_t before = m;
    irr_moisture_recovery_t zero = {0};
    TEST_ASSERT_FALSE(irr_moisture_restore(&m, &zero, 0));
    TEST_ASSERT_EQUAL_MEMORY(&before, &m, sizeof(m));
}

static void test_long_soak_recovery_is_independent_of_daily_aging(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.soak_minutes = 2880;
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000, 0));
    irr_moisture_outputs_t out;
    update(&m, 86400, 100, true, &out);
    TEST_ASSERT_EQUAL_UINT64(0, m.reserved_ul);
    TEST_ASSERT_EQUAL_UINT64(5000, m.campaign_ul);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, out.state);
    irr_moisture_recovery_t e = {
        .campaign_ul = 5000, .campaign_doses = 1, .state = m.state,
        .soak_duration_us = m.soak_duration_us,
    };
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(irr_moisture_restore(&m, &e, 0));
    update(&m, 86400, 100, true, &out);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, out.state);
    TEST_ASSERT_FALSE(out.dose_now);
}

static void test_rearm_recovery_preserves_independent_daily_bucket(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.soak_minutes = 0;
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000, 0));
    irr_moisture_outputs_t out;
    update(&m, 0, 700, true, &out);
    TEST_ASSERT_TRUE(irr_moisture_rearm(&m, 0));
    TEST_ASSERT_EQUAL_UINT64(5000, m.reserved_ul);
    TEST_ASSERT_EQUAL_UINT64(0, m.campaign_ul);
    irr_moisture_recovery_t e = {.reserved_ul = 5000, .doses_reserved = 1};
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(irr_moisture_restore(&m, &e, 0));
    update(&m, 0, 100, true, &out);
    TEST_ASSERT_TRUE(out.dose_now);
    TEST_ASSERT_EQUAL_UINT64(5000, m.reserved_ul);
}

static void test_soak_requires_an_acquisition_after_held_or_restored_wait(void)
{
    for (unsigned recovered = 0; recovered < 2; ++recovered) {
        irr_moisture_config_t cfg = g_cfg;
        cfg.soak_minutes = 1;
        cfg.max_sample_age_us = INT64_C(3600000000);
        irr_moisture_t m;
        irr_moisture_init(&m, &cfg);
        if (recovered) {
            irr_moisture_recovery_t e = {
                .reserved_ul = 5000, .doses_reserved = 1,
                .campaign_ul = 5000, .campaign_doses = 1,
                .state = IRR_MOISTURE_AWAITING_SOAK,
                .soak_duration_us = 60000000,
            };
            TEST_ASSERT_TRUE(irr_moisture_restore(&m, &e, 10));
        } else {
            TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000, 0));
            TEST_ASSERT_TRUE(irr_moisture_hold(&m, 10));
        }
        irr_moisture_inputs_t i = in(0, 100, true);
        i.now_us = 60000010;
        i.moisture.timestamp_us = i.now_us - 1;
        irr_moisture_outputs_t out;
        irr_moisture_update(&m, &i, &out);
        TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, out.state);
        TEST_ASSERT_FALSE(out.dose_now);
        i.moisture.timestamp_us = i.now_us;
        irr_moisture_update(&m, &i, &out);
        TEST_ASSERT_TRUE(out.dose_now);
    }
}

static void test_elapsed_cap_validation_boundaries(void)
{
    irr_moisture_config_t cfg = g_cfg; /* soak 30 min = 1800 s */
    cfg.campaign_max_elapsed_s = 0;
    TEST_ASSERT_TRUE(irr_moisture_config_valid(&cfg)); /* disabled */
    cfg.campaign_max_elapsed_s = 1800;
    TEST_ASSERT_TRUE(irr_moisture_config_valid(&cfg)); /* equal to soak */
    cfg.campaign_max_elapsed_s = 1799;
    TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg)); /* below soak */
    cfg.campaign_max_elapsed_s = UINT32_MAX - 2u;
    TEST_ASSERT_TRUE(irr_moisture_config_valid(&cfg));
    cfg.campaign_max_elapsed_s = UINT32_MAX - 1u;
    TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg));
    cfg.campaign_max_elapsed_s = UINT32_MAX;
    TEST_ASSERT_FALSE(irr_moisture_config_valid(&cfg));
    cfg = g_cfg; cfg.soak_minutes = 0; cfg.campaign_max_elapsed_s = 1;
    TEST_ASSERT_TRUE(irr_moisture_config_valid(&cfg));
}

static void test_elapsed_cap_starts_on_first_dose_and_rearms(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.soak_minutes = 0;
    cfg.campaign_max_elapsed_s = 3600;
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    irr_moisture_outputs_t o;
    update_civil(&m, 0, 100, true, INT64_C(1000), true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    TEST_ASSERT_TRUE(irr_moisture_record_dose_civil(&m, o.dose_ul, 0, INT64_C(1000), true));
    TEST_ASSERT_EQUAL_INT64(1000, m.campaign_start_epoch_s);
    /* A later dose preserves the original start. */
    update_civil(&m, 1, 100, true, INT64_C(1200), true, &o);
    TEST_ASSERT_TRUE(irr_moisture_record_dose_civil(&m, o.dose_ul, INT64_C(1000000),
                                                    INT64_C(1200), true));
    TEST_ASSERT_EQUAL_INT64(1000, m.campaign_start_epoch_s);
    /* Re-arm clears both counters and the durable start. */
    m.state = IRR_MOISTURE_LIMIT_REACHED;
    TEST_ASSERT_TRUE(irr_moisture_rearm(&m, INT64_C(2000000)));
    TEST_ASSERT_EQUAL_INT64(0, m.campaign_start_epoch_s);
    TEST_ASSERT_EQUAL_UINT32(0, m.campaign_doses);
}

static void test_elapsed_cap_boundaries_and_saturating_limit(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.soak_minutes = 0;
    cfg.campaign_max_elapsed_s = 100;
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    irr_moisture_outputs_t o;
    update_civil(&m, 0, 100, true, INT64_C(1000), true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    TEST_ASSERT_TRUE(irr_moisture_record_dose_civil(&m, o.dose_ul, 0, INT64_C(1000), true));
    /* cap-1: not yet limited (elapsed evidence is exposed). */
    update_civil(&m, 99, 100, true, INT64_C(1), true, &o);
    TEST_ASSERT_NOT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_NONE, o.limit_reason);
    TEST_ASSERT_TRUE(o.elapsed_known);
    TEST_ASSERT_EQUAL_INT64(99, o.elapsed_s);
    TEST_ASSERT_EQUAL_UINT32(100, o.cap_s);
    /* cap: terminates before another dose. */
    update_civil(&m, 100, 100, true, INT64_C(200000), true, &o);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_ELAPSED, o.limit_reason);
    TEST_ASSERT_EQUAL_INT64(100, o.elapsed_s);
    TEST_ASSERT_FALSE(o.dose_now);

}

static void test_elapsed_toggle_recovery_and_invalid_time(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.soak_minutes = 0;
    irr_moisture_t m;
    irr_moisture_outputs_t o;
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(irr_moisture_record_dose(&m, 5000, 1000000));
    cfg.campaign_max_elapsed_s = 10;
    TEST_ASSERT_TRUE(irr_moisture_reconfigure(&m, &cfg, 2000000));
    update_civil(&m, 10, 100, true, 500, true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    TEST_ASSERT_EQUAL_INT64(9, o.elapsed_s);
    cfg.campaign_max_elapsed_s = 0;
    TEST_ASSERT_TRUE(irr_moisture_reconfigure(&m, &cfg, 10000000));
    cfg.campaign_max_elapsed_s = 10;
    TEST_ASSERT_TRUE(irr_moisture_reconfigure(&m, &cfg, 11000000));
    update_civil(&m, 11, 100, true, 999999, true, &o);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);
    TEST_ASSERT_TRUE(irr_moisture_rearm(&m, 11000000));
    TEST_ASSERT_TRUE(irr_moisture_record_dose_civil(&m, 5000, 11000000, 50, true));
    TEST_ASSERT_EQUAL_INT64(11000000, m.campaign_start_us);

    irr_moisture_t before = m;
    TEST_ASSERT_FALSE(irr_moisture_record_dose_civil(&m, 5000, 1, 50, true));
    TEST_ASSERT_FALSE(irr_moisture_rearm(&m, IRR_TIME_NEVER));
    before.campaign_age_known = false;
    TEST_ASSERT_EQUAL_MEMORY(&before, &m, sizeof(m));
    update_civil(&m, 12, 100, true, 50, true, &o);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);

    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(restore(&m, 5000, 1, 5000, 1, IRR_MOISTURE_IDLE, 0));
    update_civil(&m, 1, 100, true, 1000, true, &o);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);
    TEST_ASSERT_FALSE(o.dose_now);
    TEST_ASSERT_EQUAL_UINT64(5000, m.campaign_ul);
    TEST_ASSERT_TRUE(irr_moisture_rearm(&m, 1000000));
}

static void test_elapsed_cap_requires_valid_civil_clock(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.soak_minutes = 0;
    cfg.campaign_max_elapsed_s = 3600;
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    irr_moisture_outputs_t o;
    update_civil(&m, 0, 100, true, 0, false, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_CLOCK_UNAVAILABLE, o.limit_reason);
    TEST_ASSERT_FALSE(irr_moisture_record_dose_civil(&m, 5000, 0, 0, false));
    TEST_ASSERT_EQUAL_UINT32(0, m.campaign_doses);
    TEST_ASSERT_EQUAL_INT64(0, m.campaign_start_epoch_s);
    /* Once civil time is valid the campaign may start. */
    update_civil(&m, 0, 100, true, INT64_C(2000), true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    TEST_ASSERT_TRUE(irr_moisture_record_dose_civil(&m, o.dose_ul, 0, INT64_C(2000), true));
    TEST_ASSERT_EQUAL_INT64(2000, m.campaign_start_epoch_s);
    /* Losing the clock after the start still blocks any further dose. */
    update_civil(&m, 1, 100, true, 0, false, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_CLOCK_UNAVAILABLE, o.limit_reason);
}

static void test_no_elapsed_cap_ignores_civil_clock(void)
{
    irr_moisture_t m;
    irr_moisture_init(&m, &g_cfg); /* cap 0 */
    irr_moisture_outputs_t o;
    update_civil(&m, 0, 100, true, 0, false, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_NONE, o.limit_reason);
    TEST_ASSERT_FALSE(o.elapsed_known);
    TEST_ASSERT_TRUE(irr_moisture_record_dose_civil(&m, o.dose_ul, 0, 0, false));
    TEST_ASSERT_EQUAL_INT64(0, m.campaign_start_epoch_s);
}

static void test_restore_validates_and_preserves_campaign_start(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.campaign_max_elapsed_s = 3600;
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    irr_moisture_recovery_t e = {
        .reserved_ul = 5000, .doses_reserved = 1,
        .campaign_ul = 5000, .campaign_doses = 1,
        .campaign_start_epoch_s = INT64_C(1234),
        .state = IRR_MOISTURE_IDLE,
    };
    TEST_ASSERT_TRUE(irr_moisture_restore(&m, &e, 0));
    TEST_ASSERT_EQUAL_INT64(1234, m.campaign_start_epoch_s);
    /* A start cannot exist without a campaign counter. */
    irr_moisture_init(&m, &cfg);
    e.campaign_ul = 0; e.campaign_doses = 0; e.reserved_ul = 0; e.doses_reserved = 0;
    TEST_ASSERT_FALSE(irr_moisture_restore(&m, &e, 0));
    TEST_ASSERT_EQUAL(IRR_MOISTURE_INHIBITED, m.state);
    /* Out-of-calendar start evidence is rejected. */
    irr_moisture_init(&m, &cfg);
    e.campaign_ul = 5000; e.campaign_doses = 1; e.reserved_ul = 5000; e.doses_reserved = 1;
    e.campaign_start_epoch_s = IRR_MOISTURE_EPOCH_MAX + 1;
    TEST_ASSERT_FALSE(irr_moisture_restore(&m, &e, 0));
    /* Legacy policy/evidence decodes with 0 and remains accepted. */
    irr_moisture_init(&m, &cfg);
    e.campaign_start_epoch_s = 0;
    TEST_ASSERT_TRUE(irr_moisture_restore(&m, &e, 0));
    TEST_ASSERT_EQUAL_INT64(0, m.campaign_start_epoch_s);
}

static void test_elapsed_observation_is_pure(void)
{
    irr_moisture_t m, before;
    irr_moisture_init(&m, &g_cfg);
    int64_t elapsed = -1;
    TEST_ASSERT_FALSE(irr_moisture_elapsed(&m, 100, true, &elapsed));
    m.campaign_start_epoch_s = 100;
    before = m;
    TEST_ASSERT_FALSE(irr_moisture_elapsed(&m, 110, false, &elapsed));
    TEST_ASSERT_TRUE(irr_moisture_elapsed(&m, 90, true, &elapsed));
    TEST_ASSERT_EQUAL_INT64(0, elapsed);
    TEST_ASSERT_TRUE(irr_moisture_elapsed(&m, 125, true, &elapsed));
    TEST_ASSERT_EQUAL_INT64(25, elapsed);
    TEST_ASSERT_EQUAL_MEMORY(&before, &m, sizeof(m));
}

static void test_elapsed_cap_microsecond_boundary_and_clock_changes(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.soak_minutes = 0;
    cfg.campaign_max_elapsed_s = 10;
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    TEST_ASSERT_TRUE(irr_moisture_record_dose_civil(&m, 5000, 123, 1000, true));
    irr_moisture_inputs_t i = in(0, 100, true);
    irr_moisture_outputs_t o;
    i.now_us = 10000122; i.moisture.timestamp_us = i.now_us;
    irr_moisture_update_civil(&m, &i, 1, true, &o);
    TEST_ASSERT_TRUE(o.dose_now);
    TEST_ASSERT_TRUE(o.elapsed_known);
    TEST_ASSERT_EQUAL_INT64(9, o.elapsed_s);
    i.now_us++; i.moisture.timestamp_us = i.now_us;
    TEST_ASSERT_FALSE(irr_moisture_record_dose_civil(&m, 5000, i.now_us, 200000, true));
    irr_moisture_update_civil(&m, &i, 200000, true, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_ELAPSED, o.limit_reason);
    TEST_ASSERT_EQUAL_INT64(10, o.elapsed_s);
}

static void test_unknown_recovered_age_cannot_be_reset_by_cap_toggle(void)
{
    irr_moisture_config_t cfg = g_cfg;
    cfg.soak_minutes = 0;
    irr_moisture_t m;
    irr_moisture_init(&m, &cfg);
    irr_moisture_recovery_t evidence = {
        .reserved_ul = 5000, .doses_reserved = 1,
        .campaign_ul = 5000, .campaign_doses = 1,
        .campaign_start_epoch_s = 1000, .state = IRR_MOISTURE_IDLE,
    };
    TEST_ASSERT_TRUE(irr_moisture_restore(&m, &evidence, 0));
    TEST_ASSERT_FALSE(m.campaign_age_known);
    irr_moisture_outputs_t o;
    update_civil(&m, 1, 100, true, 1001, true, &o);
    TEST_ASSERT_TRUE(o.dose_now); /* disabled cap retains the unknown age */
    cfg.campaign_max_elapsed_s = 100;
    TEST_ASSERT_TRUE(irr_moisture_reconfigure(&m, &cfg, 1000000));
    TEST_ASSERT_FALSE(irr_moisture_record_dose_civil(&m, 5000, 1000000, 1001, true));
    update_civil(&m, 1, 100, true, 1001, true, &o);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_ELAPSED, o.limit_reason);
    TEST_ASSERT_FALSE(o.elapsed_known);
    cfg.campaign_max_elapsed_s = 0;
    TEST_ASSERT_TRUE(irr_moisture_reconfigure(&m, &cfg, 1000000));
    update_civil(&m, 2, 100, true, 0, false, &o);
    TEST_ASSERT_FALSE(o.dose_now);
    TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, o.state);
    TEST_ASSERT_EQUAL_UINT64(5000, m.campaign_ul);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_elapsed_cap_microsecond_boundary_and_clock_changes);
    RUN_TEST(test_unknown_recovered_age_cannot_be_reset_by_cap_toggle);
    RUN_TEST(test_elapsed_observation_is_pure);
    RUN_TEST(test_elapsed_cap_validation_boundaries);
    RUN_TEST(test_elapsed_toggle_recovery_and_invalid_time);
    RUN_TEST(test_elapsed_cap_starts_on_first_dose_and_rearms);
    RUN_TEST(test_elapsed_cap_boundaries_and_saturating_limit);
    RUN_TEST(test_elapsed_cap_requires_valid_civil_clock);
    RUN_TEST(test_no_elapsed_cap_ignores_civil_clock);
    RUN_TEST(test_restore_validates_and_preserves_campaign_start);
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
    RUN_TEST(test_freshness_and_warmup_boundaries);
    RUN_TEST(test_hysteresis_and_idle_wet_latch);
    RUN_TEST(test_campaign_partial_limit_and_rearm);
    RUN_TEST(test_count_limit_survives_day_and_raise);
    RUN_TEST(test_reconfigure_preserves_soak_and_restrictions);
    RUN_TEST(test_restore_terminal_and_evidence);
    RUN_TEST(test_recovered_limits_require_soak_and_post_soak_sample_before_rearm);
    RUN_TEST(test_new_config_validation_and_restore_warmup);
    RUN_TEST(test_recovery_preserves_prior_longer_waits_and_pending_limit);
    RUN_TEST(test_restore_cannot_erase_a_live_campaign);
    RUN_TEST(test_long_soak_recovery_is_independent_of_daily_aging);
    RUN_TEST(test_rearm_recovery_preserves_independent_daily_bucket);
    RUN_TEST(test_soak_requires_an_acquisition_after_held_or_restored_wait);
    return UNITY_END();
}
