/* White-box fault injection without adding production fault-control endpoints. */
// Requirements: WC-T-013, SYS-T-009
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

static void test_network_ambiguous_commit_preserves_confirmed_slot(void)
{
    for (unsigned readback = 0; readback < 2; ++readback) {
        irr_wc_api_init();
        irr_provisioning_t candidate = g_prov;
        TEST_ASSERT_TRUE(irr_provisioning_set_credentials(&candidate, "old-network", "old-secret"));
        TEST_ASSERT_TRUE(network_persist_candidate(&candidate));
        g_prov = candidate;
        uint8_t confirmed[IRR_WC_API_NET_SLOT_SIZE];
        memcpy(confirmed, g_wc.backing + net_slot_off(0), sizeof(confirmed));
        TEST_ASSERT_TRUE(irr_provisioning_set_credentials(&candidate, "new-network", "new-secret"));
        if (readback) g_wc.media.fault.fail_read_off = net_slot_off(1);
        else g_wc.media.fault.fail_sync = true;
        TEST_ASSERT_FALSE(network_persist_candidate(&candidate));
        TEST_ASSERT_TRUE(g_net_write_fenced);
        TEST_ASSERT_EQUAL_STRING("old-network", g_prov.ssid);
        TEST_ASSERT_EQUAL_UINT32(1, g_net_commit);
        TEST_ASSERT_EQUAL_INT(0, g_net_active_slot);
        uint8_t ambiguous[IRR_WC_API_NET_SLOT_SIZE];
        memcpy(ambiguous, g_wc.backing + net_slot_off(1), sizeof(ambiguous));
        g_wc.media.fault.fail_read_off = UINT32_MAX;
        g_wc.media.fault.fail_sync = false;
        TEST_ASSERT_FALSE(network_persist_candidate(&candidate));
        TEST_ASSERT_EQUAL_MEMORY(confirmed, g_wc.backing + net_slot_off(0), sizeof(confirmed));
        TEST_ASSERT_EQUAL_MEMORY(ambiguous, g_wc.backing + net_slot_off(1), sizeof(ambiguous));
    }
}

static void test_network_commit_exhaustion_does_not_wrap(void)
{
    g_net_commit = UINT32_MAX - 1u;
    TEST_ASSERT_FALSE(network_persist_candidate(&g_prov));
    TEST_ASSERT_EQUAL_HEX8(0xff, g_wc.backing[IRR_WC_API_NET_OFF]);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX - 1u, g_net_commit);
}

static int capture_response(void *ctx, const uint8_t *data, size_t len)
{
    char *response = ctx;
    size_t used = strlen(response);
    if (len >= 1024u - used) return -1;
    memcpy(response + used, data, len);
    response[used + len] = '\0';
    return 0;
}

static void test_network_post_storage_failure_does_not_publish_credentials(void)
{
    for (unsigned boundary = 0; boundary < 4; ++boundary) {
        irr_wc_api_init();
        irr_provisioning_t candidate = g_prov;
        TEST_ASSERT_TRUE(irr_provisioning_set_credentials(&candidate, "confirmed", "old-secret"));
        TEST_ASSERT_TRUE(network_persist_candidate(&candidate));
        g_prov = candidate;
        irr_provisioning_t before = g_prov;
        const uint32_t target = net_slot_off(1);
        if (boundary == 0) g_wc.media.fault.fail_erase_off = target;
        if (boundary == 1) g_wc.media.fault.fail_write_off = target;
        if (boundary == 2) g_wc.media.fault.fail_sync = true;
        if (boundary == 3) g_wc.media.fault.fail_read_off = target;
        irr_http_request_t req;
        memset(&req, 0, sizeof(req));
        const char *json = "{\"ssid\":\"unconfirmed\",\"passphrase\":\"new-secret\"}";
        req.body_len = strlen(json);
        memcpy(req.body, json, req.body_len);
        char response[1024] = {0};
        irr_http_stream_t stream = {response, NULL, capture_response};
        irr_http_response_t resp = {&stream, false, false};
        handle_config_network_post(&req, &resp);
        TEST_ASSERT_NOT_NULL(strstr(response, "500 Internal"));
        TEST_ASSERT_NULL(strstr(response, "new-secret"));
        TEST_ASSERT_EQUAL_MEMORY(&before, &g_prov, sizeof(before));
        TEST_ASSERT_TRUE(g_net_write_fenced);
        TEST_ASSERT_EQUAL_UINT32(1, g_net_commit);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_ambiguous_settings_write_cannot_erase_confirmed_slot_on_retry);
    RUN_TEST(test_ambiguous_zone_write_requires_explicit_owner_recovery);
    RUN_TEST(test_legacy_commit_counter_exhaustion_does_not_wrap);
    RUN_TEST(test_network_ambiguous_commit_preserves_confirmed_slot);
    RUN_TEST(test_network_commit_exhaustion_does_not_wrap);
    RUN_TEST(test_network_post_storage_failure_does_not_publish_credentials);
    return UNITY_END();
}
