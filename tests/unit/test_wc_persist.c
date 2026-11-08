// Requirements: WC-T-012
#include "unity.h"

#include <stdio.h>
#include <string.h>

#include "controllers/wc/api/wc_api.h"
#include "shared/data/config_store.h"
#include "shared/data/history.h"

#define PATH1 "/tmp/kilo/wc_persist_1.bin"
#define PATH3 "/tmp/kilo/wc_persist_zones.bin"
#define PATH2 "/tmp/kilo/wc_persist_2.bin"

void setUp(void) {}
void tearDown(void) {}

static void test_save_load_roundtrip(void)
{
    uint8_t a[IRR_WC_API_BACKING_SIZE];
    uint8_t b[IRR_WC_API_BACKING_SIZE];
    FILE *f;
    size_t n;

    (void)remove(PATH1);
    (void)remove(PATH2);

    irr_wc_api_init();
    irr_wc_api_append_watering(2000, 20, (uint8_t)(0x01u | 0x02u));
    irr_wc_api_append_watering(2050, 30, (uint8_t)(0x01u | 0x02u));
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_save(PATH1));

    /* Simulate a restart: re-init erases the backing, then load restores it. */
    irr_wc_api_init();
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_load(PATH1));
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_save(PATH2));

    /* The restored backing must be byte-identical to the original save. */
    f = fopen(PATH1, "rb");
    TEST_ASSERT_NOT_NULL(f);
    n = fread(a, 1u, sizeof(a), f);
    (void)fclose(f);
    TEST_ASSERT_EQUAL_UINT(sizeof(a), (unsigned)n);

    f = fopen(PATH2, "rb");
    TEST_ASSERT_NOT_NULL(f);
    n = fread(b, 1u, sizeof(b), f);
    (void)fclose(f);
    TEST_ASSERT_EQUAL_UINT(sizeof(b), (unsigned)n);

    TEST_ASSERT_EQUAL_UINT8_ARRAY(a, b, sizeof(a));

    (void)remove(PATH1);
    (void)remove(PATH2);
}


static uint8_t g_resp[8192];
static size_t g_resp_len;

static int sink_write(void *ctx, const uint8_t *buf, size_t len)
{
    (void)ctx;
    if (g_resp_len + len > sizeof(g_resp)) {
        len = sizeof(g_resp) - g_resp_len;
    }
    memcpy(&g_resp[g_resp_len], buf, len);
    g_resp_len += len;
    return 0;
}

static void post_zone(const char *body)
{
    size_t count = 0;
    const irr_http_route_t *routes = irr_wc_api_routes(&count);
    const irr_http_route_t *route = NULL;
    for (size_t i = 0; i < count; i++) {
        if (strcmp(routes[i].method, "POST") == 0 &&
            strcmp(routes[i].path, "/api/v1/config/zones") == 0) {
            route = &routes[i];
            break;
        }
    }
    TEST_ASSERT_NOT_NULL(route);

    irr_http_request_t req;
    memset(&req, 0, sizeof(req));
    strcpy(req.method, "POST");
    strcpy(req.path, "/api/v1/config/zones");
    strcpy(req.content_type, "application/json");
    req.body_len = strlen(body);
    memcpy(req.body, body, req.body_len);

    irr_http_stream_t stream = {NULL, NULL, sink_write};
    irr_http_response_t resp = {&stream, false, false};
    g_resp_len = 0;
    route->handler(&req, &resp);
    g_resp[g_resp_len < sizeof(g_resp) ? g_resp_len : sizeof(g_resp) - 1u] = '\0';
    TEST_ASSERT_NOT_NULL(strstr((const char *)g_resp, "200 OK"));
}

static int32_t zone_volume(const char *serial)
{
    irr_wc_zone_cfg_t zones[IRR_WC_MAX_ZONES];
    size_t n = irr_wc_api_get_zones(zones, IRR_WC_MAX_ZONES);
    for (size_t i = 0; i < n; i++) {
        if (zones[i].kind == IRR_WC_ZONE_KIND_VC &&
            strcmp(zones[i].vc_serial, serial) == 0) {
            return zones[i].volume_ml;
        }
    }
    return -1;
}

static void test_zone_persist_roundtrip(void)
{
    (void)remove(PATH3);

    irr_wc_api_init();
    /* Without a persisted region the zones seed from the legacy config. */
    TEST_ASSERT_TRUE(irr_wc_api_get_zones(NULL, 0) > 0);

    post_zone("{\"vc_serial\":\"VC-0001\",\"volume_ml\":123}");
    TEST_ASSERT_EQUAL_INT32(123, zone_volume("VC-0001"));
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_save(PATH3));

    irr_wc_api_init();
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_load(PATH3));
    TEST_ASSERT_EQUAL_INT32(123, zone_volume("VC-0001"));

    post_zone("{\"vc_serial\":\"VC-0001\",\"volume_ml\":456}");
    TEST_ASSERT_EQUAL_INT32(456, zone_volume("VC-0001"));
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_save(PATH3));

    /* Corrupt the newest slot (higher commit counter) to simulate a torn
     * write: recovery must keep the previous valid zone set. */
    FILE *f = fopen(PATH3, "r+b");
    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_EQUAL_INT(0, fseek(f, 0, SEEK_END));
    long size = ftell(f);
    TEST_ASSERT_EQUAL_INT((int)IRR_WC_API_BACKING_SIZE, (int)size);

    uint32_t c0 = 0, c1 = 0;
    TEST_ASSERT_EQUAL_INT(0, fseek(f, (long)IRR_WC_API_ZONES_OFF + 0, SEEK_SET));
    uint8_t hdr[6];
    TEST_ASSERT_EQUAL_INT(6, (int)fread(hdr, 1u, 6u, f));
    c0 = ((uint32_t)hdr[0] << 24) | ((uint32_t)hdr[1] << 16) |
         ((uint32_t)hdr[2] << 8) | hdr[3];
    uint16_t n0 = (uint16_t)((hdr[4] << 8) | hdr[5]);
    TEST_ASSERT_EQUAL_INT(0, fseek(f, (long)IRR_WC_API_ZONES_OFF +
                                     (long)IRR_WC_API_ZONE_SLOT_SIZE, SEEK_SET));
    TEST_ASSERT_EQUAL_INT(6, (int)fread(hdr, 1u, 6u, f));
    c1 = ((uint32_t)hdr[0] << 24) | ((uint32_t)hdr[1] << 16) |
         ((uint32_t)hdr[2] << 8) | hdr[3];
    uint16_t n1 = (uint16_t)((hdr[4] << 8) | hdr[5]);

    long newer = (c1 >= c0) ? (long)IRR_WC_API_ZONES_OFF + IRR_WC_API_ZONE_SLOT_SIZE
                            : (long)IRR_WC_API_ZONES_OFF;
    uint16_t nnew = (c1 >= c0) ? n1 : n0;
    long crc_off = newer + 6 + (long)nnew * IRR_WC_API_ZONE_RECORD_SIZE;
    TEST_ASSERT_EQUAL_INT(0, fseek(f, crc_off, SEEK_SET));
    uint8_t crc;
    TEST_ASSERT_EQUAL_INT(1, (int)fread(&crc, 1u, 1u, f));
    crc ^= 0xFFu;
    TEST_ASSERT_EQUAL_INT(0, fseek(f, crc_off, SEEK_SET));
    TEST_ASSERT_EQUAL_INT(1, (int)fwrite(&crc, 1u, 1u, f));
    (void)fclose(f);

    irr_wc_api_init();
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_load(PATH3));
    TEST_ASSERT_EQUAL_INT32(123, zone_volume("VC-0001"));

    (void)remove(PATH3);
}

static void test_zone_empty_schedule_and_noop(void)
{
    irr_wc_zone_cfg_t zones[IRR_WC_MAX_ZONES];
    uint8_t before[IRR_WC_API_ZONE_SLOT_SIZE * 2u];
    uint8_t after[sizeof(before)];
    irr_wc_api_init();
    size_t count = irr_wc_api_get_zones(zones, IRR_WC_MAX_ZONES);
    TEST_ASSERT_TRUE(count > 0);
    TEST_ASSERT_FALSE(zones[0].explicit_schedule);
    post_zone("{\"vc_serial\":\"VC-0001\",\"schedule\":{}}");
    count = irr_wc_api_get_zones(zones, IRR_WC_MAX_ZONES);
    TEST_ASSERT_TRUE(count > 0);
    TEST_ASSERT_FALSE(zones[0].explicit_schedule);
    post_zone("{\"vc_serial\":\"VC-0001\",\"volume_ml\":123,\"schedule\":{\"interval_basis\":\"month\"}}");
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_save(PATH1));
    FILE *f = fopen(PATH1, "rb");
    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_EQUAL_INT(0, fseek(f, IRR_WC_API_ZONES_OFF, SEEK_SET));
    TEST_ASSERT_EQUAL_UINT(sizeof(before), fread(before, 1, sizeof(before), f));
    fclose(f);
    post_zone("{\"vc_serial\":\"VC-0001\",\"volume_ml\":123,\"schedule\":{}}");
    count = irr_wc_api_get_zones(zones, IRR_WC_MAX_ZONES);
    TEST_ASSERT_TRUE(count > 0);
    TEST_ASSERT_TRUE(zones[0].explicit_schedule);
    TEST_ASSERT_EQUAL_INT(IRR_WC_BASIS_MONTH, zones[0].interval_basis);
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_save(PATH2));
    f = fopen(PATH2, "rb");
    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_EQUAL_INT(0, fseek(f, IRR_WC_API_ZONES_OFF, SEEK_SET));
    TEST_ASSERT_EQUAL_UINT(sizeof(after), fread(after, 1, sizeof(after), f));
    fclose(f);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(before, after, sizeof(before));
    (void)remove(PATH1);
    (void)remove(PATH2);
}
static void test_load_missing_returns_1(void)
{
    (void)remove(PATH1);
    irr_wc_api_init();
    TEST_ASSERT_EQUAL_INT(1, irr_wc_api_persist_load(PATH1));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_save_load_roundtrip);
    RUN_TEST(test_zone_persist_roundtrip);
    RUN_TEST(test_zone_empty_schedule_and_noop);
    RUN_TEST(test_load_missing_returns_1);
    return UNITY_END();
}
