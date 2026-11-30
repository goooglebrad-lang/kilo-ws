/* White-box fault injection without adding production fault-control endpoints. */
// Requirements: WC-T-013, SYS-T-009
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <unistd.h>
#include "controllers/wc/api/wc_api.c"
#include "unity.h"

static void init_ephemeral(void)
{
    irr_wc_api_init();
    irr_wc_api_set_network_persistence(NULL, NULL, true);
}
void setUp(void) { init_ephemeral(); }
void tearDown(void) {}

static void test_ambiguous_settings_write_cannot_erase_confirmed_slot_on_retry(void)
{
    for (unsigned readback = 0; readback < 2; ++readback) {
        init_ephemeral();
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
        init_ephemeral();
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
        init_ephemeral();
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
        /* Explicit recovery may adopt the complete but unacknowledged slot. */
        network_load();
        TEST_ASSERT_EQUAL_UINT32(2, g_net_commit);
        TEST_ASSERT_EQUAL_STRING("new-network", g_prov.ssid);
        TEST_ASSERT_EQUAL_STRING("new-secret", g_prov.passphrase);
        TEST_ASSERT_FALSE(g_net_write_fenced);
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

static void network_post(const char *json, char response[1024])
{
    irr_http_request_t req;
    memset(&req, 0, sizeof(req));
    req.body_len = strlen(json);
    memcpy(req.body, json, req.body_len);
    response[0] = '\0';
    irr_http_stream_t stream = {response, NULL, capture_response};
    irr_http_response_t resp = {&stream, false, false};
    handle_config_network_post(&req, &resp);
}

static void test_network_two_editors_stale_clear_does_not_touch_media(void)
{
    char response[1024];
    network_post("{\"ssid\":\"original\",\"passphrase\":\"old-secret\",\"expected_revision\":0}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    /* Both editors read revision 1. The first editor replaces the secret. */
    network_post("{\"ssid\":\"first-editor\",\"passphrase\":\"new-secret\",\"expected_revision\":1}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    irr_provisioning_t before = g_prov;
    uint8_t media[2u * IRR_WC_API_NET_SLOT_SIZE];
    memcpy(media, g_wc.backing + IRR_WC_API_NET_OFF, sizeof(media));
    network_post("{\"ssid\":\"stale-editor\",\"passphrase\":\"\",\"expected_revision\":1}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "409 Conflict"));
    TEST_ASSERT_NULL(strstr(response, "new-secret"));
    TEST_ASSERT_EQUAL_UINT32(2, g_net_commit);
    TEST_ASSERT_EQUAL_MEMORY(&before, &g_prov, sizeof(before));
    TEST_ASSERT_EQUAL_MEMORY(media, g_wc.backing + IRR_WC_API_NET_OFF, sizeof(media));
    TEST_ASSERT_FALSE(g_net_write_fenced);
    /* Lost-response replay is stale too, even when the payload is identical. */
    network_post("{\"ssid\":\"first-editor\",\"passphrase\":\"new-secret\",\"expected_revision\":1}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "409 Conflict"));
    TEST_ASSERT_EQUAL_MEMORY(media, g_wc.backing + IRR_WC_API_NET_OFF, sizeof(media));
    network_post("{\"ssid\":\"first-editor\",\"passphrase\":\"\",\"expected_revision\":2}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_EQUAL_STRING("", g_prov.passphrase);
    TEST_ASSERT_EQUAL_UINT32(3, g_net_commit);
}

static void test_network_revision_schema_rejections_leave_media_unchanged(void)
{
    const char *invalid[] = {
        "{}", "{\"ssid\":\"net\"}", "{\"expected_revision\":0}",
        "{\"ssid\":\"net\",\"expected_revision\":0,\"unknown\":1}",
        "{\"ssid\":\"net\",\"expected_revision\":0,\"expected_revision\":0}",
        "{\"ssid\":\"net\",\"ssid\":\"other\",\"expected_revision\":0}",
        "{\"ssid\":\"net\",\"passphrase\":\"\",\"passphrase\":\"\",\"expected_revision\":0}",
        "{\"ssid\":\"net\",\"expected_revision\":0,\"expected_\\u0072evision\":0}",
        "{\"ssid\":\"net\",\"expected_revision\":null}",
        "{\"ssid\":\"net\",\"expected_revision\":true}",
        "{\"ssid\":\"net\",\"expected_revision\":\"0\"}",
        "{\"ssid\":\"net\",\"expected_revision\":-0}",
        "{\"ssid\":\"net\",\"expected_revision\":-1}",
        "{\"ssid\":\"net\",\"expected_revision\":00}",
        "{\"ssid\":\"net\",\"expected_revision\":0.0}",
        "{\"ssid\":\"net\",\"expected_revision\":0e0}",
        "{\"ssid\":\"net\",\"expected_revision\":18446744073709551616}",
        "{\"ssid\":\"net\",\"expected_revision\":0} {}",
        "{\"ssid\":\"net\",\"expected_revision\":0,}",
        "{\"ssid\":\"net\",\"expected_revision\":0",
        "{\"ssid\":\"net\\u0000hidden\",\"expected_revision\":0}",
        "{\"ssid\":\"net\",\"expected_revision\\u0000hidden\":0}",
        "{\"ssid\":\"net\nraw\",\"expected_revision\":0}",
        "{\"ssid\":\"net\\u000x\",\"expected_revision\":0}",
        "{\"ssid\":\"net\\ud800\",\"expected_revision\":0}",
        "{\"ssid\":\"net\\udc00\",\"expected_revision\":0}",
        "{\"ssid\":\"net\\ud800\\u0041\",\"expected_revision\":0}",
        "{\"ssid\":\"net\xff\",\"expected_revision\":0}",
        "{\"ssid\":\"net\xc0\x80\",\"expected_revision\":0}",
        "{\"ssid\":\"net\xed\xa0\x80\",\"expected_revision\":0}",
    };
    uint8_t media[2u * IRR_WC_API_NET_SLOT_SIZE];
    memcpy(media, g_wc.backing + IRR_WC_API_NET_OFF, sizeof(media));
    irr_provisioning_t before = g_prov;
    char response[1024];
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        network_post(invalid[i], response);
        TEST_ASSERT_NOT_NULL(strstr(response, "400 Bad Request"));
        TEST_ASSERT_EQUAL_UINT32(0, g_net_commit);
        TEST_ASSERT_EQUAL_MEMORY(&before, &g_prov, sizeof(before));
        TEST_ASSERT_EQUAL_MEMORY(media, g_wc.backing + IRR_WC_API_NET_OFF, sizeof(media));
        TEST_ASSERT_FALSE(g_net_write_fenced);
    }
    /* Full uint64 values are valid integers, but cannot match the uint32 store. */
    network_post("{\"ssid\":\"net\",\"expected_revision\":18446744073709551615}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "409 Conflict"));
    network_post("{\"ssid\":\"net\",\"expected_revision\":4294967296}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "409 Conflict"));
    TEST_ASSERT_EQUAL_MEMORY(media, g_wc.backing + IRR_WC_API_NET_OFF, sizeof(media));
    TEST_ASSERT_EQUAL_UINT32(0, g_net_commit);
}

static void test_network_revision_recovers_from_retained_slots(void)
{
    char response[1024];
    network_post("{\"ssid\":\"retained\",\"passphrase\":\"retained-secret\",\"expected_revision\":0}", response);
    network_post("{\"ssid\":\"renamed\",\"expected_revision\":1}", response);
    TEST_ASSERT_EQUAL_UINT32(2, g_net_commit);
    uint8_t media[2u * IRR_WC_API_NET_SLOT_SIZE];
    memcpy(media, g_wc.backing + IRR_WC_API_NET_OFF, sizeof(media));
    init_ephemeral();
    memcpy(g_wc.backing + IRR_WC_API_NET_OFF, media, sizeof(media));
    network_load();
    TEST_ASSERT_EQUAL_UINT32(2, g_net_commit);
    TEST_ASSERT_EQUAL_STRING("renamed", g_prov.ssid);
    TEST_ASSERT_EQUAL_STRING("retained-secret", g_prov.passphrase);
    network_post("{\"ssid\":\"stale\",\"passphrase\":\"\",\"expected_revision\":1}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "409 Conflict"));
    TEST_ASSERT_EQUAL_MEMORY(media, g_wc.backing + IRR_WC_API_NET_OFF, sizeof(media));
}

static void test_network_post_storage_failure_does_not_publish_credentials(void)
{
    for (unsigned boundary = 0; boundary < 4; ++boundary) {
        init_ephemeral();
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
        const char *json = "{\"ssid\":\"unconfirmed\",\"passphrase\":\"new-secret\",\"expected_revision\":1}";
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

static uint8_t committed_image[sizeof(g_wc.backing)];
static unsigned commit_calls;
static int commit_failure;

static int snapshot_commit(void *ctx, const uint8_t *image, uint32_t size)
{
    char *response = ctx;
    commit_calls++;
    TEST_ASSERT_EQUAL_STRING("", response);
    TEST_ASSERT_EQUAL_STRING("confirmed", g_prov.ssid);
    TEST_ASSERT_EQUAL_STRING("old-secret", g_prov.passphrase);
    TEST_ASSERT_EQUAL_UINT32(1, g_net_commit);
    TEST_ASSERT_TRUE(g_net_write_fenced);
    TEST_ASSERT_EQUAL_UINT32(sizeof(committed_image), size);
    TEST_ASSERT_EQUAL_UINT32(2, get_be32(image + net_slot_off(1)));
    if (commit_failure != 1) memcpy(committed_image, image, size);
    return commit_failure == 0 ? 0 : -1;
}

static void test_network_host_barrier_precedes_publication_and_fences_ambiguity(void)
{
    for (int failure = 0; failure < 3; ++failure) {
        init_ephemeral();
        char response[1024];
        network_post("{\"ssid\":\"confirmed\",\"passphrase\":\"old-secret\",\"expected_revision\":0}", response);
        TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
        memcpy(committed_image, g_wc.backing, sizeof(committed_image));
        commit_calls = 0;
        commit_failure = failure;
        irr_wc_api_set_network_persistence(snapshot_commit, response, false);
        network_post("{\"ssid\":\"candidate\",\"passphrase\":\"new-secret\",\"expected_revision\":1}", response);
        TEST_ASSERT_EQUAL_UINT(1, commit_calls);
        if (failure == 0) {
            TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
            TEST_ASSERT_EQUAL_STRING("candidate", g_prov.ssid);
            TEST_ASSERT_EQUAL_UINT32(2, g_net_commit);
            TEST_ASSERT_FALSE(g_net_host_uncertain);
            continue;
        }
        TEST_ASSERT_NOT_NULL(strstr(response, "500 Internal"));
        TEST_ASSERT_EQUAL_STRING("confirmed", g_prov.ssid);
        TEST_ASSERT_EQUAL_STRING("old-secret", g_prov.passphrase);
        TEST_ASSERT_EQUAL_UINT32(1, g_net_commit);
        TEST_ASSERT_TRUE(g_net_host_uncertain);
        TEST_ASSERT_EQUAL_INT(-1, irr_wc_api_persist_save("must-not-write"));
        network_load();
        TEST_ASSERT_EQUAL_UINT32(1, g_net_commit);
        TEST_ASSERT_TRUE(g_net_host_uncertain);
        /* Neither re-registration nor switching scope permits revision reuse. */
        irr_wc_api_set_network_persistence(NULL, NULL, true);
        network_post("{\"ssid\":\"retry\",\"expected_revision\":1}", response);
        TEST_ASSERT_NOT_NULL(strstr(response, "500 Internal"));
        TEST_ASSERT_EQUAL_UINT(1, commit_calls);
        TEST_ASSERT_EQUAL_UINT32(1, g_net_commit);
        TEST_ASSERT_EQUAL_UINT32(failure == 1 ? UINT32_MAX : 2,
                               get_be32(committed_image + net_slot_off(1)));
    }
}

static void test_network_missing_persistence_is_not_ephemeral_by_default(void)
{
    irr_wc_api_init();
    char response[1024];
    network_post("{\"ssid\":\"rejected\",\"expected_revision\":0}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "500 Internal"));
    TEST_ASSERT_EQUAL_UINT32(0, g_net_commit);
    TEST_ASSERT_EQUAL_HEX8(0xff, g_wc.backing[IRR_WC_API_NET_OFF]);
    irr_wc_api_set_network_persistence(NULL, NULL, false);
    network_post("{\"ssid\":\"still-rejected\",\"expected_revision\":0}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "500 Internal"));
}

static int save_snapshot_then_report_uncertain(void *ctx, const uint8_t *image, uint32_t size)
{
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, (uint8_t *)image, size, 1u);
    irr_file_media_t file;
    irr_file_media_init(&file, &media, ctx);
    TEST_ASSERT_EQUAL_INT(0, irr_file_media_save(&file));
    /* Model an error after rename: disk may already contain the candidate. */
    return -1;
}

static void test_network_uncertain_publication_requires_actual_disk_recovery(void)
{
    char path[] = "/tmp/irr-network-uncertain-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    char response[1024];
    network_post("{\"ssid\":\"confirmed\",\"passphrase\":\"old-secret\",\"expected_revision\":0}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    irr_wc_api_set_network_persistence(save_snapshot_then_report_uncertain, path, false);
    network_post("{\"ssid\":\"candidate\",\"passphrase\":\"new-secret\",\"expected_revision\":1}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "500 Internal"));
    TEST_ASSERT_EQUAL_UINT32(1, g_net_commit);
    TEST_ASSERT_EQUAL_STRING("old-secret", g_prov.passphrase);
    TEST_ASSERT_TRUE(g_net_host_uncertain);
    TEST_ASSERT_EQUAL_INT(-1, irr_wc_api_persist_save(path));
    network_load();
    TEST_ASSERT_EQUAL_UINT32(1, g_net_commit);
    char missing[sizeof(path) + 8u];
    snprintf(missing, sizeof(missing), "%s.missing", path);
    TEST_ASSERT_EQUAL_INT(1, irr_wc_api_persist_load(missing));
    TEST_ASSERT_TRUE(g_net_host_uncertain);
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_load(path));
    TEST_ASSERT_EQUAL_UINT32(2, g_net_commit);
    TEST_ASSERT_EQUAL_STRING("candidate", g_prov.ssid);
    TEST_ASSERT_EQUAL_STRING("new-secret", g_prov.passphrase);
    TEST_ASSERT_FALSE(g_net_host_uncertain);
    TEST_ASSERT_FALSE(g_net_write_fenced);
    network_post("{\"ssid\":\"stale\",\"passphrase\":\"\",\"expected_revision\":1}", response);
    TEST_ASSERT_NOT_NULL(strstr(response, "409 Conflict"));
    TEST_ASSERT_EQUAL_STRING("new-secret", g_prov.passphrase);
    TEST_ASSERT_EQUAL_INT(0, unlink(path));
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
    RUN_TEST(test_network_two_editors_stale_clear_does_not_touch_media);
    RUN_TEST(test_network_revision_schema_rejections_leave_media_unchanged);
    RUN_TEST(test_network_revision_recovers_from_retained_slots);
    RUN_TEST(test_network_host_barrier_precedes_publication_and_fences_ambiguity);
    RUN_TEST(test_network_missing_persistence_is_not_ephemeral_by_default);
    RUN_TEST(test_network_uncertain_publication_requires_actual_disk_recovery);
    return UNITY_END();
}
