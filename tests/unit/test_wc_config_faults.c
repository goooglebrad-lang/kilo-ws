/* White-box fault injection without adding production fault-control endpoints. */
// Requirements: WC-T-013
#include "controllers/wc/api/wc_api.c"
#include "unity.h"

void setUp(void) { irr_wc_api_init(); }
void tearDown(void) {}

static void test_ambiguous_settings_write_cannot_erase_confirmed_slot_on_retry(void)
{
    for (unsigned readback = 0; readback < 2; ++readback) {
        irr_wc_api_init();
        TEST_ASSERT_TRUE(settings_persist(&g_settings));
        uint32_t confirmed = g_settings_store.slot_a_off;
        uint8_t old[IRR_CONFIG_SLOT_SIZE];
        memcpy(old, g_wc.backing + confirmed, sizeof(old));
        irr_wc_settings_t candidate = g_settings;
        candidate.timeout_ms++;
        if (readback) g_wc.media.fault.fail_read_off = g_settings_store.slot_b_off;
        else g_wc.media.fault.fail_sync = true;
        TEST_ASSERT_FALSE(settings_persist(&candidate));
        TEST_ASSERT_TRUE(g_settings_write_fenced);
        g_wc.media.fault.fail_read_off = UINT32_MAX;
        g_wc.media.fault.fail_sync = false;
        uint8_t before[2u * IRR_CONFIG_SLOT_SIZE];
        memcpy(before, g_wc.backing + confirmed, sizeof(before));
        candidate.timeout_ms++;
        TEST_ASSERT_FALSE(settings_persist(&candidate));
        TEST_ASSERT_EQUAL_MEMORY(before, g_wc.backing + confirmed, sizeof(before));
        TEST_ASSERT_EQUAL_MEMORY(old, g_wc.backing + confirmed, sizeof(old));
    }
}

static void test_ambiguous_zone_write_requires_explicit_owner_recovery(void)
{
    for (unsigned readback = 0; readback < 2; ++readback) {
        irr_wc_api_init();
        zones_seed();
        TEST_ASSERT_TRUE(zones_persist_candidate(g_zones));
        uint8_t old[IRR_WC_API_ZONE_SLOT_SIZE];
        memcpy(old, g_wc.backing + zone_slot_off(0), sizeof(old));
        irr_wc_zone_t candidate[IRR_WC_MAX_ZONES];
        memcpy(candidate, g_zones, sizeof(candidate));
        candidate[0].volume_ml++;
        if (readback) g_wc.media.fault.fail_read_off = zone_slot_off(1);
        else g_wc.media.fault.fail_sync = true;
        TEST_ASSERT_FALSE(zones_persist_candidate(candidate));
        TEST_ASSERT_TRUE(g_zone_write_fenced);
        g_wc.media.fault.fail_read_off = UINT32_MAX;
        g_wc.media.fault.fail_sync = false;
        uint8_t before[IRR_WC_API_ZONE_SLOT_SIZE];
        memcpy(before, g_wc.backing + zone_slot_off(1), sizeof(before));
        candidate[0].volume_ml++;
        TEST_ASSERT_FALSE(zones_persist_candidate(candidate));
        TEST_ASSERT_EQUAL_MEMORY(before, g_wc.backing + zone_slot_off(1), sizeof(before));
        TEST_ASSERT_EQUAL_MEMORY(old, g_wc.backing + zone_slot_off(0), sizeof(old));
    }
}

static void test_legacy_commit_counter_exhaustion_does_not_wrap(void)
{
    g_settings_store.last_commit = UINT32_MAX - 1u;
    g_zone_commit = UINT32_MAX - 1u;
    TEST_ASSERT_FALSE(settings_persist(&g_settings));
    TEST_ASSERT_FALSE(zones_persist_candidate(g_zones));
    TEST_ASSERT_EQUAL_HEX8(0xff, g_wc.backing[IRR_WC_API_SETTINGS_OFF]);
    TEST_ASSERT_EQUAL_HEX8(0xff, g_wc.backing[IRR_WC_API_ZONES_OFF]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_ambiguous_settings_write_cannot_erase_confirmed_slot_on_retry);
    RUN_TEST(test_ambiguous_zone_write_requires_explicit_owner_recovery);
    RUN_TEST(test_legacy_commit_counter_exhaustion_does_not_wrap);
    return UNITY_END();
}
