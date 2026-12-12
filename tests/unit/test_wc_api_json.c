// Requirements: COM-T-012, WC-T-011
#include "unity.h"

#include <string.h>
#include <stdio.h>

#include "controllers/wc/api/wc_api.h"
#include "controllers/wc/api/configuration_api.h"
#include "controllers/wc/api/control_run_api.h"
#include "controllers/wc/api/operation_api.h"
#include "controllers/wc/api/wc_api_util.h"

void setUp(void) {}
void tearDown(void) {}

static int count_substr(const char *hay, const char *needle)
{
    int count = 0;
    size_t len = strlen(needle);
    const char *p = hay;
    while ((p = strstr(p, needle)) != NULL) {
        count++;
        p += len;
    }
    return count;
}

static void test_parse_hhmm_valid(void)
{
    int hh = 0, mm = 0;
    TEST_ASSERT_TRUE(wc_parse_hhmm("00:00", &hh, &mm));
    TEST_ASSERT_EQUAL_INT(0, hh);
    TEST_ASSERT_EQUAL_INT(0, mm);

    TEST_ASSERT_TRUE(wc_parse_hhmm("23:59", &hh, &mm));
    TEST_ASSERT_EQUAL_INT(23, hh);
    TEST_ASSERT_EQUAL_INT(59, mm);

    TEST_ASSERT_TRUE(wc_parse_hhmm("18:05", &hh, &mm));
    TEST_ASSERT_EQUAL_INT(18, hh);
    TEST_ASSERT_EQUAL_INT(5, mm);
}

static void test_parse_hhmm_invalid(void)
{
    int hh = 0, mm = 0;
    TEST_ASSERT_FALSE(wc_parse_hhmm("24:00", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("12:60", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("123:00", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("1:00", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("12:5", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("12:30x", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("1200", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm(NULL, &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("ab:cd", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm(" 12:30", &hh, &mm));
}

static void test_mode_mappers(void)
{
    TEST_ASSERT_EQUAL_INT(0, wc_mode_from_str("auto"));
    TEST_ASSERT_EQUAL_INT(1, wc_mode_from_str("slave"));
    TEST_ASSERT_EQUAL_INT(2, wc_mode_from_str("test"));
    TEST_ASSERT_EQUAL_INT(-1, wc_mode_from_str("AUTO"));
    TEST_ASSERT_EQUAL_INT(-1, wc_mode_from_str(""));
    TEST_ASSERT_EQUAL_INT(-1, wc_mode_from_str("manual"));

    TEST_ASSERT_EQUAL_STRING("auto", wc_mode_str(0));
    TEST_ASSERT_EQUAL_STRING("slave", wc_mode_str(1));
    TEST_ASSERT_EQUAL_STRING("test", wc_mode_str(2));
    TEST_ASSERT_EQUAL_STRING("auto", wc_mode_str(99));
}

static void test_watering_mode_mappers(void)
{
    TEST_ASSERT_EQUAL_INT(0, wc_watering_mode_from_str("maintenance"));
    TEST_ASSERT_EQUAL_INT(1, wc_watering_mode_from_str("portion"));
    TEST_ASSERT_EQUAL_INT(-1, wc_watering_mode_from_str("drip"));

    TEST_ASSERT_EQUAL_STRING("maintenance", wc_watering_mode_str(0));
    TEST_ASSERT_EQUAL_STRING("portion", wc_watering_mode_str(1));
    TEST_ASSERT_EQUAL_STRING("maintenance", wc_watering_mode_str(7));
}

static void test_period_mappers(void)
{
    TEST_ASSERT_EQUAL_INT(0, wc_period_from_str("night"));
    TEST_ASSERT_EQUAL_INT(1, wc_period_from_str("day"));
    TEST_ASSERT_EQUAL_INT(2, wc_period_from_str("allday"));
    TEST_ASSERT_EQUAL_INT(-1, wc_period_from_str("noon"));

    TEST_ASSERT_EQUAL_STRING("night", wc_period_str(0));
    TEST_ASSERT_EQUAL_STRING("day", wc_period_str(1));
    TEST_ASSERT_EQUAL_STRING("allday", wc_period_str(2));
    TEST_ASSERT_EQUAL_STRING("night", wc_period_str(9));
}

static void test_lane_status_str(void)
{
    TEST_ASSERT_EQUAL_STRING("ok", wc_lane_status_str(0));
    TEST_ASSERT_EQUAL_STRING("partial", wc_lane_status_str(1));
    TEST_ASSERT_EQUAL_STRING("full", wc_lane_status_str(2));
    TEST_ASSERT_EQUAL_STRING("ok", wc_lane_status_str(42));
}

static void test_channel_mappers(void)
{
    TEST_ASSERT_EQUAL_UINT8(IRR_HISTORY_CH_TELEMETRY, wc_channel_from_str("telemetry"));
    TEST_ASSERT_EQUAL_UINT8(IRR_HISTORY_CH_EVENT, wc_channel_from_str("event"));
    TEST_ASSERT_EQUAL_UINT8(IRR_HISTORY_CH_CHECKRUN, wc_channel_from_str("checkrun"));
    TEST_ASSERT_EQUAL_UINT8(IRR_QUERY_CHANNEL_ANY, wc_channel_from_str("any"));
    TEST_ASSERT_EQUAL_UINT8(IRR_QUERY_CHANNEL_ANY, wc_channel_from_str(""));

    TEST_ASSERT_EQUAL_STRING("telemetry", wc_channel_str(IRR_HISTORY_CH_TELEMETRY));
    TEST_ASSERT_EQUAL_STRING("event", wc_channel_str(IRR_HISTORY_CH_EVENT));
    TEST_ASSERT_EQUAL_STRING("checkrun", wc_channel_str(IRR_HISTORY_CH_CHECKRUN));
    TEST_ASSERT_EQUAL_STRING("unknown", wc_channel_str(9));
}

static void test_query_str(void)
{
    irr_http_request_t req;
    memset(&req, 0, sizeof(req));
    strcpy(req.query, "channel=telemetry&format=csv");

    char out[16];
    TEST_ASSERT_TRUE(wc_query_str(&req, "channel", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("telemetry", out);

    TEST_ASSERT_TRUE(wc_query_str(&req, "format", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("csv", out);

    TEST_ASSERT_FALSE(wc_query_str(&req, "limit", out, sizeof(out)));

    /* Truncation keeps a NUL-terminated prefix. */
    char small[4];
    TEST_ASSERT_TRUE(wc_query_str(&req, "channel", small, sizeof(small)));
    TEST_ASSERT_EQUAL_STRING("tel", small);
}

typedef struct {
    char data[16384];
    size_t len;
} api_output_t;

static int api_write(void *ctx, const uint8_t *buf, size_t len)
{
    api_output_t *out = ctx;
    if (len >= sizeof(out->data) - out->len) return -1;
    memcpy(out->data + out->len, buf, len);
    out->len += len;
    out->data[out->len] = '\0';
    return 0;
}

static void api_request(const char *method, const char *path, const char *body,
                        api_output_t *out)
{
    irr_http_request_t req = {0};
    irr_http_stream_t stream = {out, NULL, api_write};
    irr_http_response_t resp = {.stream = &stream};
    size_t count = 0;
    const irr_http_route_t *routes = irr_wc_api_routes(&count);
    out->len = 0;
    out->data[0] = '\0';
    if (body != NULL) {
        req.body_len = strlen(body);
        TEST_ASSERT_TRUE(req.body_len <= sizeof(req.body));
        memcpy(req.body, body, req.body_len);
    }
    for (size_t i = 0; i < count; i++) {
        if (strcmp(routes[i].method, method) == 0 &&
            strcmp(routes[i].path, path) == 0) {
            routes[i].handler(&req, &resp);
            return;
        }
    }
    TEST_FAIL_MESSAGE("API route not found");
}

static void multi_json_history(const char *device, const char *sensor,
                               int64_t start, int64_t end, uint32_t bucket_sec,
                               irr_wc_sensor_history_t *out)
{
    (void)device;
    memset(out, 0, sizeof(*out));
    out->bucket_sec = bucket_sec;
    out->capacity = 64u;
    out->retained = 4u;
    if (strcmp(sensor, "3") == 0) {
        strcpy(out->parameter, "vc.moisture_pct");
        strcpy(out->unit, "percent");
    } else {
        strcpy(out->parameter, "vc.temp_mc");
        strcpy(out->unit, "millidegree_celsius");
    }
    if (bucket_sec == 0u || end <= start) return;
    int64_t epoch = start;
    if (epoch < start || epoch >= end) return;
    irr_wc_sensor_bucket_t *b = &out->buckets[0];
    b->bucket_start_epoch = epoch;
    b->count = 2u;
    b->min = 10;
    b->max = 12;
    b->mean = 11;
    b->has_data = true;
    out->count = 1u;
}

static void test_multi_series_json_contract(void)
{
    irr_wc_api_init();
    const irr_wc_world_source_t source = {
        .read_sensor_history = multi_json_history,
    };
    irr_wc_api_set_world_source(&source);
    size_t count = 0;
    const irr_http_route_t *routes = irr_wc_api_routes(&count);
    irr_http_handler_t handler = NULL;
    for (size_t i = 0; i < count; i++)
        if (strcmp(routes[i].path, "/api/v1/history/telemetry/series") == 0)
            handler = routes[i].handler;
    TEST_ASSERT_NOT_NULL(handler);
    irr_http_request_t req = {0};
    strcpy(req.query, "start=1000&end=1020&bucket=10&series=1:3,1:4");
    api_output_t output;
    memset(&output, 0, sizeof(output));
    irr_http_stream_t stream = {&output, NULL, api_write};
    irr_http_response_t resp = {.stream = &stream};
    handler(&req, &resp);
    irr_wc_api_set_world_source(NULL);

    TEST_ASSERT_NOT_NULL(strstr(output.data, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(output.data, "\"series\":["));
    TEST_ASSERT_NOT_NULL(strstr(output.data,
        "\"device\":\"1\",\"sensor\":\"3\",\"parameter\":\"vc.moisture_pct\""
        ",\"unit\":\"percent\""));
    TEST_ASSERT_NOT_NULL(strstr(output.data,
        "\"device\":\"1\",\"sensor\":\"4\",\"parameter\":\"vc.temp_mc\""
        ",\"unit\":\"millidegree_celsius\""));
    TEST_ASSERT_NOT_NULL(strstr(output.data, "\"bucket_sec\":10"));
    TEST_ASSERT_NOT_NULL(strstr(output.data,
        "\"bucket_bounds\":{\"total\":2,\"returned\":2,\"truncated\":false}"));
    TEST_ASSERT_NOT_NULL(strstr(output.data, "\"complete\":false"));
    TEST_ASSERT_NOT_NULL(strstr(output.data, "\"time_basis\":\"utc_epoch_s\""));
    TEST_ASSERT_EQUAL_INT(4, count_substr(output.data, "\"t\":"));
}


static void test_lane_numeric_rejection_is_atomic(void)
{
    static const char *const invalid[] = {
        "{\"id\":4294967297,\"volume_ml\":99}",
        "{\"id\":-4294967295,\"volume_ml\":99}",
        "{\"id\":0,\"volume_ml\":99}",
        "{\"id\":1,\"volume_ml\":2147483648,\"time\":\"00:00\"}",
        "{\"id\":1,\"volume_ml\":4294967297}",
        "{\"id\":1,\"volume_ml\":9223372036854775807}",
        "{\"id\":1,\"volume_ml\":0}",
        "{\"id\":1,\"volume_ml\":-1}",
        "{\"id\":1,\"volume_ml\":99,\"time\":\"24:00\"}",
    };
    api_output_t before, after, response;
    irr_wc_api_init();
    api_request("GET", "/api/v1/config/lanes", NULL, &before);
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        api_request("POST", "/api/v1/config/lanes", invalid[i], &response);
        TEST_ASSERT_NOT_NULL(strstr(response.data, "400 Bad Request"));
        api_request("GET", "/api/v1/config/lanes", NULL, &after);
        TEST_ASSERT_EQUAL_STRING(before.data, after.data);
    }
}

static void test_lane_numeric_boundaries(void)
{
    api_output_t response;
    irr_wc_api_init();
    api_request("POST", "/api/v1/config/lanes",
                "{\"id\":1,\"volume_ml\":2147483647,\"time\":\"23:59\"}", &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"volume_ml\":2147483647"));
    api_request("POST", "/api/v1/config/lanes", "{\"id\":1,\"volume_ml\":1}", &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "200 OK"));
    api_request("POST", "/api/v1/config/lanes", "{\"id\":4294967295}", &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "404 Not Found"));
}

static void test_vc_numeric_rejection_is_atomic(void)
{
    static const char *const invalid[] = {
        "\"calib_gain\":2147483648", "\"calib_gain\":4294967297",
        "\"calib_gain\":0", "\"calib_offset\":2147483648",
        "\"calib_offset\":-2147483649", "\"valve_cycles\":4294967296",
        "\"valve_cycles\":-1", "\"diag_pressure_low\":4294967296",
        "\"diag_pressure_high\":4294967296", "\"diag_pressure_low\":-1",
        "\"diag_pressure_high\":-1", "\"tolerance_pct\":101",
        "\"alarm_pct\":-1", "\"diag_pressure_low\":21",
        "\"diag_pressure_high\":9", "\"valve_open_us\":9223372036854775808",
    };
    api_output_t before, after, response;
    irr_wc_api_init();
    api_request("POST", "/api/v1/config/vc",
                "{\"serial\":\"RANGE-EXIST\",\"diag_pressure_low\":10,\"diag_pressure_high\":20}",
                &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "200 OK"));
    api_request("GET", "/api/v1/config/vc", NULL, &before);
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        char body[256];
        snprintf(body, sizeof(body), "{\"serial\":\"RANGE-EXIST\",\"valve_cycles\":123,%s}", invalid[i]);
        api_request("POST", "/api/v1/config/vc", body, &response);
        TEST_ASSERT_NOT_NULL(strstr(response.data, "400 Bad Request"));
        api_request("GET", "/api/v1/config/vc", NULL, &after);
        TEST_ASSERT_EQUAL_STRING(before.data, after.data);
        snprintf(body, sizeof(body), "{\"serial\":\"RANGE-NEW\",\"diag_pressure_low\":10,\"diag_pressure_high\":20,%s}", invalid[i]);
        api_request("POST", "/api/v1/config/vc", body, &response);
        TEST_ASSERT_NOT_NULL(strstr(response.data, "400 Bad Request"));
        api_request("GET", "/api/v1/config/vc", NULL, &after);
        TEST_ASSERT_EQUAL_STRING(before.data, after.data);
    }
}

static void test_vc_numeric_boundaries_and_partial_pressure_patch(void)
{
    api_output_t response;
    irr_wc_api_init();
    api_request("POST", "/api/v1/config/vc",
                "{\"serial\":\"RANGE-BOUNDS\",\"calib_gain\":2147483647,"
                "\"calib_offset\":-2147483648,\"valve_cycles\":4294967295,"
                "\"valve_open_us\":9223372036854775807,\"tolerance_pct\":0,"
                "\"alarm_pct\":100,\"diag_pressure_low\":2147483647,"
                "\"diag_pressure_high\":2147483647}", &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"calib_offset\":-2147483648"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"valve_cycles\":4294967295"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"valve_open_us\":9223372036854775807"));
    api_request("POST", "/api/v1/config/vc",
                "{\"serial\":\"RANGE-BOUNDS\",\"calib_gain\":1,\"calib_offset\":2147483647,"
                "\"valve_cycles\":0,\"tolerance_pct\":100,\"alarm_pct\":0,"
                "\"diag_pressure_low\":0}", &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"diag_pressure_high\":2147483647"));
    api_request("POST", "/api/v1/config/vc",
                "{\"serial\":\"RANGE-BOUNDS\",\"diag_pressure_high\":0}", &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "200 OK"));
}

static unsigned owner_writes;

static bool empty_owner_snapshot(void *ctx, irr_config_snapshot_t *out, uint64_t *effective)
{
    (void)ctx;
    memset(out, 0, sizeof(*out));
    *effective = 0;
    return true;
}

static irr_config_status_t unavailable_owner_upsert(void *ctx, const irr_config_zone_t *zone,
                                                   uint64_t expected, uint64_t *id,
                                                   uint64_t *revision)
{
    (void)ctx; (void)zone; (void)expected; (void)id; (void)revision;
    ++owner_writes;
    return IRR_CONFIG_NOT_READY;
}

static irr_config_status_t unavailable_owner_delete(void *ctx, uint64_t id,
                                                   uint64_t expected, uint64_t *revision)
{
    (void)ctx; (void)id; (void)expected; (void)revision;
    ++owner_writes;
    return IRR_CONFIG_NOT_READY;
}

static void test_attached_owner_rejects_legacy_writers_and_raw_bypasses(void)
{
    static const char *const paths[] = {
        "/api/v1/config/watering", "/api/v1/config/schedule",
        "/api/v1/config/lanes", "/api/v1/config/vc", "/api/v1/config/settings",
        "/api/v1/config/zones", "/api/v1/config/zones/add",
        "/api/v1/config/zones/remove", "/api/v1/config/zones/retype",
        "/api/v1/config/zones/vc/replace", "/api/v1/config/zones/vc/reassign",
        "/api/v1/control/mode", "/api/v1/control/pump", "/api/v1/control/valves",
        "/api/v1/control/pump/select", "/api/v1/control/power",
        "/api/v1/control/poweroff", "/api/v1/maintenance/fill",
        "/api/v1/maintenance/blowout", "/api/v1/maintenance/load",
        "/api/v1/updates/begin", "/api/v1/updates/activate", "/api/v1/check-runs"
    };
    api_output_t before, after, response;
    irr_wc_api_init();
    api_request("GET", "/api/v1/config/watering", NULL, &before);
    irr_wc_configuration_source_t source = {0};
    source.snapshot = empty_owner_snapshot;
    source.upsert = unavailable_owner_upsert;
    source.remove = unavailable_owner_delete;
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    owner_writes = 0;
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        const char *body = "{}";
        if (strcmp(paths[i], "/api/v1/control/pump") == 0) body = "{\"run\":true}";
        if (strcmp(paths[i], "/api/v1/control/valves") == 0) body = "{\"id\":1,\"open\":true}";
        api_request("POST", paths[i], body, &response);
        TEST_ASSERT_NOT_NULL(strstr(response.data, "409 Conflict"));
        TEST_ASSERT_NOT_NULL(strstr(response.data, "unsupported_in_owner_mode"));
    }
    TEST_ASSERT_EQUAL_UINT32(0, owner_writes);
    api_request("GET", "/api/v1/config/zones", NULL, &response);
    TEST_ASSERT_NULL(strstr(response.data, "\"irrigation\""));
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(NULL));
    api_request("GET", "/api/v1/config/watering", NULL, &after);
    TEST_ASSERT_EQUAL_STRING(before.data, after.data);
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    irr_wc_api_init();
    TEST_ASSERT_FALSE(irr_wc_configuration_attached());
}

typedef struct {
    irr_clock_authority_t clock;
    irr_time_us now;
    bool fail;
} clock_fixture_t;

static bool read_clock_fixture(void *ctx, irr_clock_snapshot_t *out)
{
    clock_fixture_t *fixture = ctx;
    if (fixture->fail) {
        out->valid = true; /* Partial writes on failure must never escape. */
        return false;
    }
    return irr_clock_snapshot(&fixture->clock, fixture->now, out);
}

static void test_current_clock_truth_and_optional_source_lifetime(void)
{
    irr_wc_api_init();
    api_output_t response;
    api_request("GET", "/api/v1/status", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_valid\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_age_us\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_uncertainty_us\":null"));

    clock_fixture_t fixture = {0};
    irr_clock_init(&fixture.clock);
    irr_wc_clock_source_t source = {&fixture, read_clock_fixture};
    TEST_ASSERT_TRUE(irr_wc_api_set_clock_source(&source));
    source.snapshot = NULL; /* Registration copies the port, not its address. */
    TEST_ASSERT_FALSE(irr_wc_api_set_clock_source(&source));
    irr_clock_snapshot_t snapshot;
    TEST_ASSERT_TRUE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    TEST_ASSERT_EQUAL_INT(IRR_CLOCK_SRC_UNSYNCED, snapshot.source);
    TEST_ASSERT_TRUE(irr_clock_set_limits(&fixture.clock, 1000000, 200));
    api_request("GET", "/api/v1/status", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_valid\":false"));

    irr_calendar_t utc = {0};
    utc.year = 2026; utc.month = 11; utc.day = 16; utc.valid = true;
    fixture.now = 100;
    TEST_ASSERT_TRUE(irr_clock_set_utc(&fixture.clock, IRR_CLOCK_SRC_MANUAL,
                                      &utc, fixture.now, 100, 100));
    const uint64_t generation = fixture.clock.generation;
    fixture.now = 1000100; /* Exact holdover/error limits remain usable. */
    api_request("GET", "/api/v1/status", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_valid\":true"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_source\":\"manual\""));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_age_us\":1000000"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_uncertainty_us\":200"));
    ++fixture.now;
    api_request("GET", "/api/v1/status", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_valid\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_uncertainty_us\":201"));
    TEST_ASSERT_EQUAL_UINT64(generation, fixture.clock.generation);
    TEST_ASSERT_EQUAL_INT64(100, fixture.clock.synced_at_us);

    /* Error expiry is independent of the holdover limit. */
    TEST_ASSERT_TRUE(irr_clock_set_limits(&fixture.clock, 10000000, 200));
    fixture.now = 1000100;
    TEST_ASSERT_TRUE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_TRUE(snapshot.valid);
    ++fixture.now;
    TEST_ASSERT_TRUE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    TEST_ASSERT_TRUE(snapshot.holdover_us < fixture.clock.max_holdover_us);

    /* Holdover expiry also applies when uncertainty is still acceptable. */
    TEST_ASSERT_TRUE(irr_clock_set_limits(&fixture.clock, 1000000, 1000));
    TEST_ASSERT_TRUE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    TEST_ASSERT_TRUE(snapshot.error_bound_us < fixture.clock.max_error_us);

    fixture.now = 99; /* Before the sample is not a fresh clock. */
    TEST_ASSERT_TRUE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    fixture.now = -1;
    snapshot.valid = true;
    TEST_ASSERT_FALSE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    fixture.now = 100;
    fixture.fail = true;
    TEST_ASSERT_FALSE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    fixture.fail = false;
    irr_clock_note_reset(&fixture.clock, 2, IRR_CLOCK_RST_SOFTWARE);
    TEST_ASSERT_TRUE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    TEST_ASSERT_TRUE(irr_wc_api_set_clock_source(NULL));
    TEST_ASSERT_FALSE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_FALSE(irr_wc_api_read_clock(NULL));
    source.snapshot = read_clock_fixture;
    TEST_ASSERT_TRUE(irr_wc_api_set_clock_source(&source));
    irr_wc_api_init();
    TEST_ASSERT_FALSE(irr_wc_api_read_clock(&snapshot));
}

static void test_owner_presence_and_legacy_edits_do_not_establish_time(void)
{
    irr_wc_api_init();
    api_output_t response;
    api_request("POST", "/api/v1/config/schedule",
                "{\"period\":\"day\"}", &response);
    irr_wc_configuration_source_t owner = {0};
    owner.snapshot = empty_owner_snapshot;
    owner.upsert = unavailable_owner_upsert;
    owner.remove = unavailable_owner_delete;
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&owner));
    api_request("GET", "/api/v1/status", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_valid\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_source\":\"unsynced\""));
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(NULL));
    irr_wc_api_init();
    api_request("GET", "/api/v1/status", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"time_valid\":false"));
}

typedef struct {
    irr_operation_store_run_state_t run;
    irr_ccu_readiness_t readiness;
    irr_budget_t budget;
    irr_operation_budget_profile_t profile;
    bool fail;
    unsigned mutations;
} owner_projection_fixture_t;

static bool projection_state(void *ctx, irr_operation_store_run_state_t *out)
{
    owner_projection_fixture_t *f = ctx;
    *out = f->run;
    return !f->fail;
}

static bool projection_readiness(void *ctx, uint64_t zone_id, irr_ccu_readiness_t *out)
{
    owner_projection_fixture_t *f = ctx;
    TEST_ASSERT_EQUAL_UINT64(0, zone_id);
    *out = f->readiness;
    return !f->fail;
}

static irr_wc_clean_result_t projection_transition(void *ctx, uint64_t rev, bool enable)
{
    (void)rev; (void)enable;
    ++((owner_projection_fixture_t *)ctx)->mutations;
    return IRR_WC_CLEAN_UNSUPPORTED;
}

static bool projection_ready(void *ctx) { return !((owner_projection_fixture_t *)ctx)->fail; }

static irr_operation_store_status_t projection_start(void *ctx, uint64_t zone,
    uint64_t revision, const irr_operation_key_t *key, irr_operation_view_t *out, bool *duplicate)
{
    (void)zone; (void)revision; (void)key; (void)out; (void)duplicate;
    ++((owner_projection_fixture_t *)ctx)->mutations;
    return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
}

static bool projection_operation(void *ctx, irr_operation_id_t id, irr_operation_view_t *out)
{
    (void)ctx; (void)id; (void)out;
    return false;
}

static bool projection_budget(void *ctx, irr_budget_t *budget,
                              irr_operation_budget_profile_t *profile, bool *ready)
{
    owner_projection_fixture_t *f = ctx;
    *budget = f->budget;
    *profile = f->profile;
    *ready = true;
    return !f->fail;
}

static void test_owner_projections_share_facts_and_wet_refusals_preserve_ledger(void)
{
    irr_wc_api_init();
    owner_projection_fixture_t f = {0};
    f.run.owned = true;
    f.readiness.readable = f.readiness.run_owned = f.readiness.global_ready = true;
    f.readiness.reasons = IRR_CCU_READINESS_CLOCK | IRR_CCU_READINESS_BUDGET;
    f.profile.id = UINT64_MAX;
    f.budget.capacity_ul = UINT64_MAX;
    f.budget.available_ul = UINT64_MAX - 1u;
    f.budget.reserve_ul = UINT64_MAX - 2u;
    f.budget.lifetime_consumed_ul = UINT64_MAX;
    f.budget.uncertain = true;
    irr_wc_control_run_source_t run = {
        &f, true, projection_state, projection_transition, projection_transition, projection_readiness, NULL
    };
    irr_wc_operation_source_t operations = {0};
    operations.ctx = &f; operations.durable = true; operations.ready = projection_ready;
    operations.start = projection_start; operations.get = projection_operation;
    operations.budget = projection_budget;
    TEST_ASSERT_TRUE(irr_wc_control_run_set_source(&run));
    TEST_ASSERT_TRUE(irr_wc_operation_set_source(&operations));
    api_output_t response, before, after;
    api_request("GET", "/api/v1/control", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"phase\":\"open\""));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"state\":\"inhibited\""));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"code\":\"clock_invalid\""));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"code\":\"budget_not_ready\""));
    char projection[2048]; size_t length;
    TEST_ASSERT_TRUE(irr_wc_control_run_project(projection, sizeof(projection), &length));
    api_request("GET", "/api/v1/events", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "text/event-stream"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, projection));
    TEST_ASSERT_NULL(strstr(response.data, "\"state\":\"ready\""));
    api_request("GET", "/api/v1/maintenance", NULL, &before);
    TEST_ASSERT_NOT_NULL(strstr(before.data, "\"source\":\"owner\""));
    TEST_ASSERT_NOT_NULL(strstr(before.data, "\"capacity_ul\":\"18446744073709551615\""));
    TEST_ASSERT_NOT_NULL(strstr(before.data, "\"inventory_ul\":null"));
    TEST_ASSERT_NOT_NULL(strstr(before.data, "\"uncertain\":true"));
    TEST_ASSERT_NOT_NULL(strstr(before.data, "\"prime\":false"));
    TEST_ASSERT_NOT_NULL(strstr(before.data, "\"reconcile\":false"));
    irr_budget_t unchanged = f.budget;
    static const char *const paths[] = {
        "/api/v1/maintenance/fill", "/api/v1/maintenance/blowout", "/api/v1/maintenance/load"
    };
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        api_request("POST", paths[i], "{\"volume_ml\":100}", &response);
        TEST_ASSERT_NOT_NULL(strstr(response.data, "409 Conflict"));
        TEST_ASSERT_NOT_NULL(strstr(response.data, "unsupported_in_owner_mode"));
        TEST_ASSERT_EQUAL_MEMORY(&unchanged, &f.budget, sizeof(unchanged));
    }
    api_request("GET", "/api/v1/maintenance", NULL, &after);
    TEST_ASSERT_EQUAL_STRING(before.data, after.data);
    f.budget.tank_known = true;
    api_request("GET", "/api/v1/maintenance", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"inventory_ul\":\"18446744073709551614\""));
    f.fail = true;
    api_request("GET", "/api/v1/maintenance", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"readable\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"budget\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"durable\":null"));
    TEST_ASSERT_NULL(strstr(response.data, "commissioned_ul"));
    api_request("GET", "/api/v1/control", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"phase\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"state\":\"unavailable\""));
    TEST_ASSERT_NULL(strstr(response.data, "\"mode\":\"auto\""));
    TEST_ASSERT_EQUAL_UINT(0, f.mutations);
    TEST_ASSERT_TRUE(irr_wc_operation_set_source(NULL));
    TEST_ASSERT_TRUE(irr_wc_control_run_set_source(NULL));
    api_request("GET", "/api/v1/control", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "\"mode\":\"auto\""));
    api_request("GET", "/api/v1/maintenance", NULL, &response);
    TEST_ASSERT_NOT_NULL(strstr(response.data, "commissioned_ul"));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_owner_projections_share_facts_and_wet_refusals_preserve_ledger);
    RUN_TEST(test_current_clock_truth_and_optional_source_lifetime);
    RUN_TEST(test_owner_presence_and_legacy_edits_do_not_establish_time);

    RUN_TEST(test_parse_hhmm_valid);
    RUN_TEST(test_parse_hhmm_invalid);
    RUN_TEST(test_mode_mappers);
    RUN_TEST(test_watering_mode_mappers);
    RUN_TEST(test_period_mappers);
    RUN_TEST(test_lane_status_str);
    RUN_TEST(test_channel_mappers);
    RUN_TEST(test_query_str);
    RUN_TEST(test_multi_series_json_contract);
    RUN_TEST(test_lane_numeric_rejection_is_atomic);
    RUN_TEST(test_lane_numeric_boundaries);
    RUN_TEST(test_vc_numeric_rejection_is_atomic);
    RUN_TEST(test_vc_numeric_boundaries_and_partial_pressure_patch);
    RUN_TEST(test_attached_owner_rejects_legacy_writers_and_raw_bypasses);

    return UNITY_END();
}
