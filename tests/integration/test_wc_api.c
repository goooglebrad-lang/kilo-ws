// Requirements: WC-T-011, COM-T-012
#define _DEFAULT_SOURCE 1

#include "unity.h"

#include <pthread.h>
#include <netinet/in.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "controllers/wc/api/wc_api.h"
#include "controllers/wc/api/control_run_api.h"
#include "controllers/wc/api/configuration_api.h"
#include "controllers/wc/ccu/check_run_c_api.h"
#include "hal/host/socket.h"
#include "shared/comm/hash.h"
#include "shared/comm/json.h"
#include "shared/control/scheduler.h"
#include "shared/data/config_service.h"
#include "shared/data/config_store.h"
#include "shared/data/history.h"
#include "shared/net/http.h"

static bool g_network_characterization_cleanup;
static bool g_check_abort_cleanup;
static void network_characterization_cleanup(void);
void setUp(void) {}
void tearDown(void)
{
    if (g_check_abort_cleanup) {
        /* The coordinator is process-global and has no reset: cancellation
         * retains the last plan and increments are not undone. Subsequent
         * check tests start a fresh run and do not assume a particular ID. */
        (void)irr_ccu_checkrun_cancel();
        irr_wc_api_set_world_source(NULL);
        g_check_abort_cleanup = false;
    }
    if (g_network_characterization_cleanup) {
        network_characterization_cleanup();
        g_network_characterization_cleanup = false;
    }
}

static uint16_t test_port;
static int test_listener;
static atomic_bool server_stop;

static int count_substr(const char *hay, const char *needle);

static void *server_thread(void *arg)
{
    (void)arg;
    size_t route_count = 0;
    const irr_http_route_t *routes = irr_wc_api_routes(&route_count);
    int lfd = test_listener;
    while (!atomic_load(&server_stop)) {
        int cfd = irr_socket_accept(lfd);
        if (cfd < 0) {
            continue;
        }
        irr_http_stream_t stream;
        irr_socket_stream_init(&stream, cfd);
        irr_http_request_t req;
        (void)irr_http_serve(&stream, &req, routes, route_count);
        irr_socket_close(cfd);
    }
    return NULL;
}

/* Send a request, read the full response (server closes after each). */
static size_t request(const char *text, uint8_t *out, size_t cap)
{
    int fd = irr_socket_connect(test_port);
    TEST_ASSERT_TRUE(fd >= 0);
    size_t tl = strlen(text);
    size_t off = 0;
    while (off < tl) {
        ssize_t n = send(fd, text + off, tl - off, 0);
        TEST_ASSERT_TRUE(n > 0);
        off += (size_t)n;
    }
    TEST_ASSERT_EQUAL_INT(0, shutdown(fd, SHUT_WR));
    size_t total = 0;
    for (;;) {
        ssize_t n = recv(fd, out + total, cap - total - 1u, 0);
        if (n <= 0) {
            break;
        }
        total += (size_t)n;
        if (total >= cap - 1u) {
            break;
        }
    }
    out[total] = '\0';
    irr_socket_close(fd);
    return total;
}

/* POST a JSON body to a path and read the response. */
static size_t post_json(const char *path, const char *body, uint8_t *out, size_t cap)
{
    char text[2048];
    snprintf(text, sizeof(text),
             "POST %s HTTP/1.1\r\n"
             "Content-Type: application/json\r\n"
             "Content-Length: %zu\r\n\r\n%s",
             path, strlen(body), body);
    return request(text, out, cap);
}

static void test_status(void)
{
    uint8_t out[512];
    size_t n = request("GET /api/v1/status HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ok\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"state\":\"ready\""));
    /* Authoritative clock epoch/offset/identity are always present; a fixture
     * without a registered clock source yields null, never a fabricated value. */
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"time_epoch_s\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"time_offset_min\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"clock_generation\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"clock_boot_id\":null"));
}

static void test_mutation_origin_boundary_over_socket(void)
{
    uint8_t out[1024];
    char original[sizeof(out)];
    (void)request("GET /api/v1/control HTTP/1.1\r\nHost: localhost\r\n\r\n",
                   out, sizeof(out));
    char *body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    strcpy(original, body + 4);
    /* Rejected headers must respond without reading a declared body. Sending
     * that unread body would let TCP close/reset race the denial response. */
    size_t n = request("POST /api/v1/control/mode HTTP/1.1\r\nHost: localhost\r\n"
        "Origin: http://evil.example\r\nContent-Type: application/json\r\n"
        "Content-Length: 15\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "403 Forbidden"));
    TEST_ASSERT_NULL(strstr((char *)out, "Access-Control-Allow-Origin:"));
    (void)request("GET /api/v1/control HTTP/1.1\r\nHost: localhost\r\n\r\n",
                   out, sizeof(out));
    body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_EQUAL_STRING(original, body + 4);
    n = request("POST /api/v1/control/mode HTTP/1.1\r\nHost: localhost\r\n"
        "Content-Type: text/plain\r\nContent-Length: 15\r\n\r\n",
        out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "415 Unsupported Media Type"));
}

static void test_checkrun_lifecycle(void)
{
    uint8_t out[1024];
    /* Start a run. */
    size_t n = request("POST /api/v1/check-runs HTTP/1.1\r\n"
                       "Content-Type: application/json\r\n"
                       "Content-Length: 18\r\n\r\n"
                       "{\"checks\":[1,2,3]}",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "201"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "run_id"));

    /* List shows running + planned checks. */
    n = request("GET /api/v1/check-runs HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"status\":\"running\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "3"));

    /* Cancel. */
    n = request("POST /api/v1/check-runs/cancel HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "cancelled"));
}

static atomic_uint check_abort_calls;
static atomic_bool check_abort_arguments_valid;

/* Records forwarding only: this fixture has no physical executor. */
static bool record_check_abort(uint8_t op, uint32_t serial, uint64_t volume_ul)
{
    atomic_fetch_add(&check_abort_calls, 1u);
    atomic_store(&check_abort_arguments_valid,
                 op == IRR_WC_WATER_ABORT && serial == 0u && volume_ul == 0u);
    return true;
}

static void test_global_abort_leaves_legacy_check_running_known_gap(void)
{
    uint8_t out[1024];
    char before[512];
    const irr_wc_world_source_t source = {.watering_cmd = record_check_abort};
    g_check_abort_cleanup = true;
    (void)irr_ccu_checkrun_cancel();
    atomic_store(&check_abort_calls, 0u);
    atomic_store(&check_abort_arguments_valid, false);
    irr_wc_api_set_world_source(&source);

    (void)post_json("/api/v1/check-runs", "{\"checks\":[1,2]}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "201 Created"));
    (void)request("GET /api/v1/check-runs HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    char *body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_NOT_NULL(strstr(body, "\"status\":\"running\""));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"planned\":[1,2]"));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"results\":[]"));
    TEST_ASSERT_TRUE(strlen(body + 4) < sizeof(before));
    strcpy(before, body + 4);

    (void)post_json("/api/v1/watering/abort", "{}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"abort_requested\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"completion\":\"pending\""));
    TEST_ASSERT_EQUAL_UINT(1u, atomic_load(&check_abort_calls));
    TEST_ASSERT_TRUE(atomic_load(&check_abort_arguments_valid));

    /* Known API-state gap, not evidence about physical cancellation. */
    (void)request("GET /api/v1/check-runs HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_EQUAL_STRING(before, body + 4);
    (void)post_json("/api/v1/check-runs", "{\"checks\":[3]}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409 Conflict"));

    (void)request("POST /api/v1/check-runs/cancel HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"status\":\"cancelled\""));
    (void)request("GET /api/v1/check-runs HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"status\":\"cancelled\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"planned\":[1,2]"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"results\":[]"));
}


static void test_comm_load_check(void)
{
    uint8_t out[4096];
    size_t n = request("POST /api/v1/check-runs HTTP/1.1\r\n"
                       "Content-Type: application/json\r\n"
                       "Content-Length: 14\r\n\r\n"
                       "{\"checks\":[6]}",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "201"));

    n = request("GET /api/v1/check-runs HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"id\":6"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pass\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"poll_cycle_us\":"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"lease_us\":"));

    (void)request("POST /api/v1/check-runs/cancel HTTP/1.1\r\nHost: x\r\n\r\n",
                  out, sizeof(out));
}

static void test_bad_checkrun_rejected(void)
{
    uint8_t out[512];
    size_t n = request("POST /api/v1/check-runs HTTP/1.1\r\n"
                       "Content-Type: application/json\r\n"
                       "Content-Length: 12\r\n\r\n"
                       "{\"checks\": }",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_telemetry_aggregation(void)
{
    uint8_t out[2048];
    size_t n = request("GET /api/v1/history/telemetry?start=1000&end=1200&bucket=100 HTTP/1.1\r\n"
                       "Host: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    /* Seeded buckets: [1000,1100) mean 20, [1100,1200) mean 50. */
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mean\":20"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mean\":50"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"bucket_sec\":100"));
}

static void catalog_topology_read(irr_wc_topology_t *out)
{
    memset(out, 0, sizeof(*out));
    out->pc_count = 1;
    out->pcs[0].id = 1;
    out->pcs[0].online = true;
    snprintf(out->pcs[0].serial, sizeof(out->pcs[0].serial), "PC-0001");
    out->net_vc_count = 2;
    for (unsigned i = 0; i < 2u; ++i) {
        out->net_vcs[i].id = (uint8_t)(i + 1u);
        out->net_vcs[i].pc_id = 1;
        out->net_vcs[i].line_id = 1;
        out->net_vcs[i].online = i == 0u;
        snprintf(out->net_vcs[i].serial, sizeof(out->net_vcs[i].serial),
                 "VC-%04u", i + 1u);
    }
}

static void test_telemetry_catalog_without_topology(void)
{
    irr_wc_api_set_world_source(NULL);
    uint8_t out[16384];
    size_t n = request("GET /api/v1/telemetry/catalog HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"schema\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"devices_status\":\"unsupported\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"devices_reason\":\"no_topology_source\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"retired_identity\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"basis\":\"utc_epoch_s\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"start_inclusive\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"end_exclusive\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"end_anchor\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"calendar_day\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"calendar_week\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"calendar_month\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"calendar_year\""));
    TEST_ASSERT_EQUAL_INT(4, count_substr((char *)out, "\"kind\":\"calendar\""));
    TEST_ASSERT_EQUAL_INT(4, count_substr((char *)out,
        "\"requires\":\"valid_controller_clock\""));
    TEST_ASSERT_NULL(strstr((char *)out,
        "\"calendar_ranges_have_no_trusted_civil_source\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"max_scalar_buckets\":16"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"max_sensor_buckets\":64"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"calibration\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"conversion\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ring_exhausted\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"qualification\":\"retained_only_not_complete_history\""));
    /* Percent is a unit, never a compatibility class. */
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"battery_state_of_charge\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"tank_fill_fraction\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"soil_moisture_fraction\""));
    TEST_ASSERT_NULL(strstr((char *)out, "\"quantity\":\"percent\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"canonical_unit\":\"percent\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"interchangeable\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"compatible_with\":[]"));
}

static void test_telemetry_catalog_keeps_offline_devices(void)
{
    const irr_wc_world_source_t source = {.read_topology = catalog_topology_read};
    irr_wc_api_set_world_source(&source);
    uint8_t out[16384];
    size_t n = request("GET /api/v1/telemetry/catalog HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    irr_wc_api_set_world_source(NULL);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"devices_status\":\"supported\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"PC-0001\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"VC-0001\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"VC-0002\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"lifecycle\":\"online\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"lifecycle\":\"offline\""));
    /* Host topology carries no retired flag: the gap is typed, not guessed. */
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"retired\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"retired_identity\""));
}

static void test_telemetry_range_metadata_and_unsupported_outcomes(void)
{
    uint8_t out[8192];
    size_t n = request("GET /api/v1/history/telemetry?range=rolling_300s"
                       "&end=1300&bucket=100 HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"start\":1000"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"end\":1300"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"anchor\":\"rolling_end\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"end_exclusive\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"quality\":\"measured\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"quality\":\"empty\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ring_exhausted\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"qualification\":\"retained_only_not_complete_history\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unclassified_scalar\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"calibration\":\"unsupported_no_calibration_revision\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"bucket_bounds\":{\"total\":3,\"returned\":3,\"truncated\":false}"));

    n = request("GET /api/v1/history/telemetry?range=rolling_604800s"
                "&end=1300&bucket=1 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"bucket_bounds\":{\"total\":604800,\"returned\":16,\"truncated\":true}"));

    n = request("GET /api/v1/history/telemetry?range=calendar_day"
                "&end=1300&bucket=100 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"range_conflict\""));

    n = request("GET /api/v1/history/telemetry?range=rolling_300s"
                "&start=1000&end=1300&bucket=100 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"range_conflict\""));

    n = request("GET /api/v1/history/telemetry?range=unknown&end=1300"
                "&bucket=100 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"unsupported_range\""));
}

typedef struct {
    irr_clock_snapshot_t snapshot;
    bool available;
} fixed_clock_t;

static bool fixed_clock_read(void *ctx, irr_clock_snapshot_t *out)
{
    const fixed_clock_t *clock = ctx;
    *out = clock->snapshot;
    return clock->available;
}

static void fixed_clock_at(fixed_clock_t *clock, int64_t utc_epoch,
                           int16_t offset_min)
{
    memset(clock, 0, sizeof(*clock));
    clock->available = true;
    clock->snapshot.valid = true;
    clock->snapshot.fixed_offset_min = offset_min;
    irr_epoch_to_calendar(utc_epoch, &clock->snapshot.utc);
    irr_epoch_to_calendar(utc_epoch + (int64_t)offset_min * 60,
                          &clock->snapshot.local);
}

static int64_t civil_epoch(int year, int month, int day)
{
    irr_calendar_t c = {0};
    c.year = (uint16_t)year;
    c.month = (uint8_t)month;
    c.day = (uint8_t)day;
    c.valid = true;
    return irr_calendar_to_epoch(&c);
}

static void install_fixed_clock(fixed_clock_t *clock)
{
    const irr_wc_clock_source_t source = {clock, fixed_clock_read};
    TEST_ASSERT_TRUE(irr_wc_api_set_clock_source(&source));
}

static void test_telemetry_calendar_day_offset_and_errors(void)
{
    irr_wc_api_init();
    uint8_t out[8192];

    /* No source and an invalid snapshot are typed clock-unavailable outcomes. */
    (void)irr_wc_api_set_clock_source(NULL);
    size_t n = request("GET /api/v1/history/telemetry?range=calendar_day"
                       "&bucket=3600 HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"clock_unavailable\""));

    fixed_clock_t invalid = {0};
    invalid.available = true;
    install_fixed_clock(&invalid);
    n = request("GET /api/v1/history/telemetry?range=calendar_day"
                "&bucket=3600 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"clock_unavailable\""));

    /* Caller bounds conflict with a calendar range regardless of the clock. */
    n = request("GET /api/v1/history/telemetry?range=calendar_day&start=1000"
                " HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"range_conflict\""));
    n = request("GET /api/v1/history/telemetry?range=calendar_day&end=1000"
                " HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"range_conflict\""));

    /* Local noon 2023-11-15 at +120: the UTC day starts 2h before civil. */
    const int16_t offset = 120;
    const int64_t local_start = civil_epoch(2023, 11, 15);
    const int64_t local_now = local_start + 12 * 3600;
    const int64_t utc_start = local_start - (int64_t)offset * 60;
    const int64_t utc_now = local_now - (int64_t)offset * 60;
    fixed_clock_t clock;
    fixed_clock_at(&clock, utc_now, offset);
    install_fixed_clock(&clock);

    irr_wc_api_append_telemetry(utc_start, 1, 3u);
    irr_wc_api_append_telemetry(utc_now - 1, 2, 3u);
    irr_wc_api_append_telemetry(utc_start - 1, 3, 3u);
    irr_wc_api_append_telemetry(utc_now, 4, 3u);

    n = request("GET /api/v1/history/telemetry?range=calendar_day"
                "&bucket=43200 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_INT(1, count_substr((char *)out, "\"count\":2"));
    char expected[128];
    snprintf(expected, sizeof(expected), "\"start\":%lld", (long long)utc_start);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    snprintf(expected, sizeof(expected), "\"end\":%lld", (long long)utc_now);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    snprintf(expected, sizeof(expected), "\"local_start\":%lld",
             (long long)local_start);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    snprintf(expected, sizeof(expected), "\"local_end\":%lld",
             (long long)local_now);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"kind\":\"calendar\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"range\":\"calendar_day\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"anchor\":\"controller_local_fixed_offset\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"utc_offset_min\":120"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"time_basis\":\"controller_local_fixed_offset_not_utc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"end_exclusive\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"bucket_bounds\":{\"total\":1,\"returned\":1,\"truncated\":false}"));

    (void)n;
    (void)irr_wc_api_set_clock_source(NULL);
}

static void test_telemetry_calendar_week_starts_monday(void)
{
    irr_wc_api_init();
    /* Sunday 2023-11-19 noon UTC: the week starts Monday 2023-11-13 00:00. */
    const int64_t local_now = civil_epoch(2023, 11, 19) + 12 * 3600;
    const int64_t local_start = civil_epoch(2023, 11, 13);
    fixed_clock_t clock;
    fixed_clock_at(&clock, local_now, 0);
    install_fixed_clock(&clock);

    irr_wc_api_append_telemetry(local_start, 1, 3u);
    irr_wc_api_append_telemetry(local_now - 1, 2, 3u);

    uint8_t out[8192];
    size_t n = request("GET /api/v1/history/telemetry?range=calendar_week"
                       "&bucket=86400 HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    char expected[128];
    snprintf(expected, sizeof(expected), "\"start\":%lld",
             (long long)local_start);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    snprintf(expected, sizeof(expected), "\"end\":%lld", (long long)local_now);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    snprintf(expected, sizeof(expected), "\"local_start\":%lld",
             (long long)local_start);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    /* Both sampled days are inside the seven-day grid. */
    snprintf(expected, sizeof(expected), "\"t\":%lld",
             (long long)(local_start + 6 * 86400));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"bucket_bounds\":{\"total\":7,\"returned\":7,\"truncated\":false}"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"range\":\"calendar_week\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"utc_offset_min\":0"));

    (void)n;
    (void)irr_wc_api_set_clock_source(NULL);
}

static void test_telemetry_calendar_month_year_leap_and_extremes(void)
{
    irr_wc_api_init();
    /* Leap day 2024-02-29 at local -300: UTC is five hours later. */
    const int16_t offset = -300;
    const int64_t month_start = civil_epoch(2024, 2, 1);
    const int64_t year_start = civil_epoch(2024, 1, 1);
    const int64_t local_now = civil_epoch(2024, 2, 29) + 10 * 3600;
    const int64_t utc = local_now - (int64_t)offset * 60;
    fixed_clock_t clock;
    fixed_clock_at(&clock, utc, offset);
    install_fixed_clock(&clock);

    irr_wc_api_append_telemetry(month_start - (int64_t)offset * 60, 1, 3u);
    irr_wc_api_append_telemetry(utc - 1, 2, 3u);

    uint8_t out[8192];
    size_t n = request("GET /api/v1/history/telemetry?range=calendar_month"
                       "&bucket=2505600 HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    char expected[128];
    snprintf(expected, sizeof(expected), "\"start\":%lld",
             (long long)(month_start - (int64_t)offset * 60));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    snprintf(expected, sizeof(expected), "\"end\":%lld", (long long)utc);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    snprintf(expected, sizeof(expected), "\"local_start\":%lld",
             (long long)month_start);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"range\":\"calendar_month\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"utc_offset_min\":-300"));

    n = request("GET /api/v1/history/telemetry?range=calendar_year"
                "&bucket=5184000 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    snprintf(expected, sizeof(expected), "\"start\":%lld",
             (long long)(year_start - (int64_t)offset * 60));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    snprintf(expected, sizeof(expected), "\"local_start\":%lld",
             (long long)year_start);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"range\":\"calendar_year\""));

    /* A calendar boundary near the maximum valid year stays bounded. */
    const int64_t extreme_now = civil_epoch(9999, 12, 31) + 23 * 3600 + 3599;
    fixed_clock_at(&clock, extreme_now + 1439 * 60, -1439);
    install_fixed_clock(&clock);
    n = request("GET /api/v1/history/telemetry?range=calendar_day"
                "&bucket=3600 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    snprintf(expected, sizeof(expected), "\"local_start\":%lld",
             (long long)civil_epoch(9999, 12, 31));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    snprintf(expected, sizeof(expected), "\"local_end\":%lld",
             (long long)extreme_now);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);

    (void)n;
    (void)irr_wc_api_set_clock_source(NULL);
}

static void test_telemetry_calendar_empty_range_at_period_start(void)
{
    irr_wc_api_init();
    const int16_t offset = 120;
    const int64_t local_start = civil_epoch(2023, 11, 15);
    fixed_clock_t clock;
    fixed_clock_at(&clock, local_start - (int64_t)offset * 60, offset);
    install_fixed_clock(&clock);

    uint8_t out[8192];
    size_t n = request("GET /api/v1/history/telemetry?range=calendar_day"
                       "&bucket=3600 HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    char expected[128];
    snprintf(expected, sizeof(expected), "\"start\":%lld",
             (long long)(local_start - (int64_t)offset * 60));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    snprintf(expected, sizeof(expected), "\"end\":%lld",
             (long long)(local_start - (int64_t)offset * 60));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    snprintf(expected, sizeof(expected),
             "\"local_start\":%lld,\"local_end\":%lld",
             (long long)local_start, (long long)local_start);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, expected), expected);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"buckets\":[]"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"bucket_bounds\":{\"total\":0,\"returned\":0,\"truncated\":false}"));

    (void)n;
    (void)irr_wc_api_set_clock_source(NULL);
}

static void test_telemetry_bucket_continuation(void)
{
    uint8_t out[4096];
    /* [1000,1100) at 1s is 100 buckets: first page is 16. */
    size_t n = request("GET /api/v1/history/telemetry?start=1000&end=1100"
                       "&bucket=1 HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"bucket_bounds\":{\"total\":100,\"returned\":16,\"truncated\":true}"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"t\":1000"));

    /* The second page continues the same grid at bucket 50 (t=1050). */
    n = request("GET /api/v1/history/telemetry?start=1000&end=1100&bucket=1"
                "&bucket_offset=50 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"offset\":50"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total\":100"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":16"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_offset\":66"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"t\":1050"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mean\":20"));

    /* A final page returns the remaining buckets and marks the end. */
    n = request("GET /api/v1/history/telemetry?start=1000&end=1100&bucket=1"
                "&bucket_offset=99 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"offset\":99"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_offset\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"t\":1099"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mean\":30"));

    /* offset == total is an empty page, never a claim of complete history. */
    n = request("GET /api/v1/history/telemetry?start=1000&end=1100&bucket=1"
                "&bucket_offset=100 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"offset\":100"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_offset\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"qualification\":\"retained_only_not_complete_history\""));
}

static void test_telemetry_bucket_offset_validation(void)
{
    static const char *const bad[] = {
        "abc", "-1", "+1", "1.5", "", "999999999999999999999999999999",
    };
    uint8_t out[1024];
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        char text[256];
        snprintf(text, sizeof(text),
                 "GET /api/v1/history/telemetry?start=1000&end=1100&bucket=10"
                 "&bucket_offset=%s HTTP/1.1\r\nHost: x\r\n\r\n",
                 bad[i]);
        size_t n = request(text, out, sizeof(out));
        TEST_ASSERT_TRUE(n > 0);
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out,
            "\"error\":\"bucket_offset_invalid\""));
    }

    /* [1000,1100) at 10s has 10 buckets; 11 is beyond the reported total. */
    size_t n = request("GET /api/v1/history/telemetry?start=1000&end=1100"
                       "&bucket=10&bucket_offset=11 HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"error\":\"bucket_offset_out_of_range\""));

    n = request("GET /api/v1/history/telemetry?start=1000&end=1100"
                "&bucket=10&bucket_offset=10 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"offset\":10"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":false"));
}

static void test_telemetry_bucket_param_validation(void)
{
    uint8_t out[1024];
    size_t n = request("GET /api/v1/history/telemetry?start=1000&end=1100"
                       "&bucket=10&unknown=1 HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"unknown_parameter\""));

    n = request("GET /api/v1/history/telemetry?start=1000&end=1100&bucket=10"
                "&bucket_offset=1&bucket_offset=2 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"error\":\"duplicate_parameter\""));

    n = request("GET /api/v1/history/telemetry?start=1000&start=1000"
                "&end=1100&bucket=10 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"error\":\"duplicate_parameter\""));

    /* Continuation never reinterprets the range, bucket or series. */
    n = request("GET /api/v1/history/telemetry?range=rolling_300s"
                "&start=1000&end=1300&bucket=10&bucket_offset=1"
                " HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"range_conflict\""));

    n = request("GET /api/v1/history/telemetry?start=1000&end=1100&bucket=10"
                "&device=VC-0001&bucket_offset=1 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"error\":\"device_sensor_pair_required\""));

    /* A different bucket changes the total; the old offset is now invalid. */
    n = request("GET /api/v1/history/telemetry?start=1000&end=1100&bucket=10"
                "&bucket_offset=50 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"error\":\"bucket_offset_out_of_range\""));
}

static void test_telemetry_bucket_empty_vs_truncated(void)
{
    uint8_t out[8192];
    /* No samples here, but 100 buckets still truncate after the first page. */
    size_t n = request("GET /api/v1/history/telemetry?start=5000&end=5100"
                       "&bucket=1 HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total\":100"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":16"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"quality\":\"empty\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"qualification\":\"retained_only_not_complete_history\""));

    /* The same empty range inside one page is not truncated. */
    n = request("GET /api/v1/history/telemetry?start=5000&end=5010&bucket=1"
                " HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total\":10"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":10"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"quality\":\"empty\""));

    /* A continuation page can be empty and still be the end, not truncation. */
    n = request("GET /api/v1/history/telemetry?start=5000&end=5100&bucket=1"
                "&bucket_offset=90 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"offset\":90"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":10"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_offset\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"quality\":\"empty\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"qualification\":\"retained_only_not_complete_history\""));
}

static void catalog_sensor_history(const char *device, const char *sensor,
                                   int64_t start, int64_t end,
                                   uint32_t bucket_sec,
                                   irr_wc_sensor_history_t *out)
{
    memset(out, 0, sizeof(*out));
    out->bucket_sec = bucket_sec;
    if (strcmp(device, "VC-0001") != 0 || strcmp(sensor, "moisture") != 0 ||
        bucket_sec == 0u || end <= start) {
        return;
    }
    static const int64_t epochs[] = {1050, 2050};
    for (size_t e = 0; e < sizeof(epochs) / sizeof(epochs[0]); e++) {
        int64_t epoch = epochs[e];
        if (epoch < start || epoch >= end) {
            continue;
        }
        int64_t idx = (epoch - start) / (int64_t)bucket_sec;
        if (idx < 0 || idx >= (int64_t)IRR_WC_SENSOR_BUCKETS) {
            continue;
        }
        irr_wc_sensor_bucket_t *b = &out->buckets[idx];
        b->bucket_start_epoch = start + idx * (int64_t)bucket_sec;
        if (!b->has_data) {
            b->min = 41;
            b->max = 41;
            b->has_data = true;
            out->count++;
        }
        b->count++;
        b->sum += 41;
        b->mean = (int32_t)(b->sum / (int64_t)b->count);
    }
}

static void counted_sensor_history(const char *device, const char *sensor,
                                   int64_t start, int64_t end,
                                   uint32_t bucket_sec,
                                   irr_wc_sensor_history_t *out)
{
    memset(out, 0, sizeof(*out));
    out->bucket_sec = bucket_sec;
    out->capacity = 64u;
    out->ring_exhausted = false;
    if (strcmp(device, "VC-0001") != 0 || strcmp(sensor, "moisture") != 0 ||
        bucket_sec == 0u || end <= start) {
        return;
    }
    static const int64_t epochs[] = {1050, 2050};
    for (size_t e = 0; e < sizeof(epochs) / sizeof(epochs[0]); e++) {
        int64_t epoch = epochs[e];
        out->retained++;
        if (epoch < start || epoch >= end) {
            continue;
        }
        int64_t idx = (epoch - start) / (int64_t)bucket_sec;
        if (idx < 0 || idx >= (int64_t)IRR_WC_SENSOR_BUCKETS) {
            continue;
        }
        irr_wc_sensor_bucket_t *b = &out->buckets[idx];
        b->bucket_start_epoch = start + idx * (int64_t)bucket_sec;
        if (!b->has_data) {
            b->min = 41;
            b->max = 41;
            b->has_data = true;
            out->count++;
        }
        b->count++;
        b->sum += 41;
        b->mean = (int32_t)(b->sum / (int64_t)b->count);
    }
}

static void test_telemetry_sensor_source_metadata(void)
{
    const irr_wc_world_source_t source = {
        .read_topology = catalog_topology_read,
        .read_sensor_history = catalog_sensor_history,
    };
    irr_wc_api_set_world_source(&source);
    uint8_t out[8192];
    size_t n = request("GET /api/v1/history/telemetry?device=VC-0001"
                       "&sensor=moisture&start=1000&end=1100&bucket=10"
                       " HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    irr_wc_api_set_world_source(NULL);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"device\":\"VC-0001\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"sensor\":\"moisture\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"anchor\":\"caller_supplied\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"quantity\":\"soil_moisture_fraction\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"canonical_unit\":\"percent\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"conversion\":\"identity\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ring_exhausted\":\"unknown\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"retention_metadata\":\"unsupported_sensor_source_exposes_no_counters\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"qualification\":\"rolling_window_only_not_full_history\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"bucket_bounds\":{\"total\":10,\"returned\":1,\"truncated\":false}"));
}

static void test_telemetry_sensor_retention_counters(void)
{
    const irr_wc_world_source_t source = {
        .read_topology = catalog_topology_read,
        .read_sensor_history = counted_sensor_history,
    };
    irr_wc_api_set_world_source(&source);
    uint8_t out[8192];
    size_t n = request("GET /api/v1/history/telemetry?device=VC-0001"
                       "&sensor=moisture&start=1000&end=1100&bucket=10"
                       " HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    irr_wc_api_set_world_source(NULL);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"source\":\"rolling_sensor_ring\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"retained\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"capacity\":64"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ring_exhausted\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"qualification\":\"rolling_window_only_not_full_history\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"retention_metadata\":\"bounded_sensor_ring_source_counters\""));
}

static void test_telemetry_sensor_bucket_continuation(void)
{
    const irr_wc_world_source_t source = {
        .read_topology = catalog_topology_read,
        .read_sensor_history = catalog_sensor_history,
    };
    irr_wc_api_set_world_source(&source);
    uint8_t out[8192];
    /* [1000,3000) at 10s is 200 buckets; the sensor page holds 64. */
    size_t n = request("GET /api/v1/history/telemetry?device=VC-0001"
                       "&sensor=moisture&start=1000&end=3000&bucket=10"
                       " HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total\":200"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"t\":1050"));

    /* Continuation page [1640,3000) holds the second retained bucket. */
    n = request("GET /api/v1/history/telemetry?device=VC-0001"
                "&sensor=moisture&start=1000&end=3000&bucket=10"
                "&bucket_offset=64 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"offset\":64"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total\":200"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_offset\":128"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"t\":2050"));

    /* The last 8 buckets are a complete, empty page. */
    n = request("GET /api/v1/history/telemetry?device=VC-0001"
                "&sensor=moisture&start=1000&end=3000&bucket=10"
                "&bucket_offset=192 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"offset\":192"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_offset\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"buckets\":[]"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"qualification\":\"rolling_window_only_not_full_history\""));
    irr_wc_api_set_world_source(NULL);
}

static void test_telemetry_sensor_source_is_typed_not_scalar_fallback(void)
{
    irr_wc_api_set_world_source(NULL);
    uint8_t out[4096];
    size_t n = request("GET /api/v1/history/telemetry?device=VC-0001"
                       "&sensor=moisture&start=0&end=100&bucket=10"
                       " HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "501"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"error\":\"telemetry_source_unsupported\""));
    TEST_ASSERT_NULL(strstr((char *)out, "\"buckets\""));

    n = request("GET /api/v1/history/telemetry?device=VC-0001"
                "&start=0&end=100&bucket=10 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"error\":\"device_sensor_pair_required\""));
}

static void multi_series_history(const char *device, const char *sensor,
                                 int64_t start, int64_t end,
                                 uint32_t bucket_sec,
                                 irr_wc_sensor_history_t *out)
{
    (void)device;
    memset(out, 0, sizeof(*out));
    out->bucket_sec = bucket_sec;
    out->capacity = 64u;
    const char *parameter = NULL;
    const char *unit = NULL;
    unsigned index = 0u;
    int32_t value = 0;
    if (strcmp(sensor, "3") == 0) {
        parameter = "vc.moisture_pct";
        unit = "percent";
        index = 1u;
        value = 30;
    } else if (strcmp(sensor, "4") == 0) {
        parameter = "vc.temp_mc";
        unit = "millidegree_celsius";
        index = 2u;
        value = 40;
    } else if (strcmp(sensor, "5") == 0) {
        parameter = "pc.flow_ml_min";
        unit = "millilitre_per_minute";
        index = 3u;
        value = 50;
    } else if (strcmp(sensor, "6") == 0) {
        parameter = "pc.pressure_in_pa";
        unit = "pascal";
        index = 4u;
        value = 60;
        out->ring_exhausted = true;
    }
    if (parameter == NULL) {
        return;
    }
    (void)snprintf(out->parameter, sizeof(out->parameter), "%s", parameter);
    (void)snprintf(out->unit, sizeof(out->unit), "%s", unit);
    out->retained = out->ring_exhausted ? 64u : 2u + index;
    if (bucket_sec == 0u || end <= start || index >= IRR_WC_SENSOR_BUCKETS) {
        return;
    }
    const int64_t epoch = start + (int64_t)index * (int64_t)bucket_sec;
    if (epoch < start || epoch >= end) {
        return;
    }
    irr_wc_sensor_bucket_t *b = &out->buckets[index];
    b->bucket_start_epoch = epoch;
    b->count = 3u;
    b->min = value - 1;
    b->max = value + 1;
    b->mean = value;
    b->has_data = true;
    out->count = 1u;
}

static void test_telemetry_series_two_pairs_are_coherent(void)
{
    const irr_wc_world_source_t source = {
        .read_sensor_history = multi_series_history,
    };
    irr_wc_api_set_world_source(&source);
    uint8_t out[32768];
    size_t n = request("GET /api/v1/history/telemetry/series?start=1000"
                       "&end=1100&bucket=10&series=1:3,1:4"
                       " HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    irr_wc_api_set_world_source(NULL);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"device\":\"1\",\"sensor\":\"3\",\"parameter\":\"vc.moisture_pct\""
        ",\"unit\":\"percent\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"device\":\"1\",\"sensor\":\"4\",\"parameter\":\"vc.temp_mc\""
        ",\"unit\":\"millidegree_celsius\""));
    TEST_ASSERT_EQUAL_INT(2, count_substr((char *)out, "\"device\":"));
    TEST_ASSERT_EQUAL_INT(20, count_substr((char *)out, "\"t\":"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"quality\":\"measured\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"quality\":\"empty\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"bucket_sec\":10"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"start\":1000"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"end\":1100"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"anchor\":\"caller_supplied\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"bucket_bounds\":{\"total\":10,\"returned\":10,\"truncated\":false}"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"time_basis\":\"utc_epoch_s\""));
    TEST_ASSERT_EQUAL_INT(2, count_substr((char *)out,
        "\"source\":\"rolling_sensor_ring\""));
}

static void test_telemetry_series_four_pairs_share_window_and_coverage(void)
{
    const irr_wc_world_source_t source = {
        .read_sensor_history = multi_series_history,
    };
    irr_wc_api_set_world_source(&source);
    uint8_t out[32768];
    size_t n = request("GET /api/v1/history/telemetry/series?start=1000"
                       "&end=1100&bucket=10&series=1:3,1:4,2:5,2:6"
                       " HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    irr_wc_api_set_world_source(NULL);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_INT(4, count_substr((char *)out, "\"device\":"));
    TEST_ASSERT_EQUAL_INT(40, count_substr((char *)out, "\"t\":"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"sensor\":\"3\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"sensor\":\"4\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"sensor\":\"5\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"sensor\":\"6\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unit\":\"pascal\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ring_exhausted\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"bucket_bounds\":{\"total\":10,\"returned\":10,\"truncated\":false}"));
}

static void test_telemetry_series_bucket_continuation_keeps_pairs(void)
{
    const irr_wc_world_source_t source = {
        .read_sensor_history = multi_series_history,
    };
    irr_wc_api_set_world_source(&source);
    uint8_t out[32768];
    /* [1000,3000) at 10s is 200 buckets; a multi-series page holds 16. */
    size_t n = request("GET /api/v1/history/telemetry/series?start=1000"
                       "&end=3000&bucket=10&series=1:3,1:4"
                       "&bucket_offset=64 HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"offset\":64"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total\":200"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":16"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_offset\":80"));
    TEST_ASSERT_EQUAL_INT(32, count_substr((char *)out, "\"t\":"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"device\":\"1\",\"sensor\":\"3\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"device\":\"1\",\"sensor\":\"4\""));

    /* Final partial page: eight aligned buckets per series and no next page. */
    n = request("GET /api/v1/history/telemetry/series?start=1000"
                "&end=3000&bucket=10&series=1:3,1:4"
                "&bucket_offset=192 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"offset\":192"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":8"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_offset\":null"));
    TEST_ASSERT_EQUAL_INT(16, count_substr((char *)out, "\"t\":"));

    /* Offset == total is a valid empty end page, not an error or truncation. */
    n = request("GET /api/v1/history/telemetry/series?start=1000"
                "&end=3000&bucket=10&series=1:3,1:4"
                "&bucket_offset=200 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_offset\":null"));
    TEST_ASSERT_EQUAL_INT(0, count_substr((char *)out, "\"t\":"));
    irr_wc_api_set_world_source(NULL);
}

static void test_telemetry_series_rejections_are_typed_and_atomic(void)
{
    irr_wc_api_set_world_source(NULL);
    uint8_t out[4096];
    struct {
        const char *query;
        const char *error;
    } cases[] = {
        {"start=1000&end=1100&bucket=10&series=1:3,1:3", "series_duplicate"},
        {"start=1000&end=1100&bucket=10&series=1:2,1:3,1:4,1:5,1:6",
         "series_too_many"},
        {"start=1000&end=1100&bucket=10&series=1:", "series_invalid"},
        {"start=1000&end=1100&bucket=10&series=:3", "series_invalid"},
        {"start=1000&end=1100&bucket=10&series=1:3,", "series_invalid"},
        {"start=1000&end=1100&bucket=10&series=01:3", "series_invalid"},
        {"start=1000&end=1100&bucket=10&series=0:3", "series_invalid"},
        {"start=1000&end=1100&bucket=10&series=1:3x", "series_invalid"},
        {"start=1000&end=1100&bucket=10&series=1-3", "series_invalid"},
        {"start=1000&end=1100&bucket=10&series=1:3%202:4", "series_invalid"},
        {"start=1000&end=1100&bucket=10", "series_parameter_required"},
        {"start=1000&end=1100&bucket=10&series=1:3&device=1",
         "unknown_parameter"},
        {"start=1000&end=1100&bucket=10&series=1:3&series=1:4",
         "duplicate_parameter"},
        {"start=1000&end=1100&bucket=10&series=1:3&bucket_offset=x",
         "bucket_offset_invalid"},
        {"start=1000&end=1100&bucket=10&series=1:3&bucket_offset=99",
         "bucket_offset_out_of_range"},
    };
    char text[512];
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        (void)snprintf(text, sizeof(text),
                       "GET /api/v1/history/telemetry/series?%s"
                       " HTTP/1.1\r\nHost: x\r\n\r\n",
                       cases[i].query);
        size_t n = request(text, out, sizeof(out));
        TEST_ASSERT_TRUE(n > 0);
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, cases[i].error));
        TEST_ASSERT_NULL(strstr((char *)out, "\"buckets\""));
        TEST_ASSERT_NULL(strstr((char *)out, "\"device\""));
    }

    /* One bad pair in an otherwise valid list is rejected before any source
     * call, so there is no partial series JSON. */
    size_t n = request("GET /api/v1/history/telemetry/series?start=1000"
                       "&end=1100&bucket=10&series=1:3,2:"
                       " HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "series_invalid"));
    TEST_ASSERT_NULL(strstr((char *)out, "\"buckets\""));
    TEST_ASSERT_NULL(strstr((char *)out, "\"series\":["));
}

static void test_telemetry_series_source_unavailable_is_503(void)
{
    irr_wc_api_set_world_source(NULL);
    uint8_t out[4096];
    size_t n = request("GET /api/v1/history/telemetry/series?start=1000"
                       "&end=1100&bucket=10&series=1:3"
                       " HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"error\":\"telemetry_source_unsupported\""));
    TEST_ASSERT_NULL(strstr((char *)out, "\"buckets\""));
    TEST_ASSERT_NULL(strstr((char *)out, "\"series\":["));
}

static void test_telemetry_series_range_and_calendar_semantics(void)
{
    const irr_wc_world_source_t source = {
        .read_sensor_history = multi_series_history,
    };
    irr_wc_api_set_world_source(&source);
    uint8_t out[32768];

    /* Rolling metadata is shared, with the same pairs echoed. */
    size_t n = request("GET /api/v1/history/telemetry/series"
                       "?range=rolling_300s&end=1300&bucket=100&series=1:3"
                       " HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"start\":1000"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"end\":1300"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"anchor\":\"rolling_end\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"device\":\"1\",\"sensor\":\"3\""));

    /* Calendar ranges require a valid controller clock. */
    (void)irr_wc_api_set_clock_source(NULL);
    n = request("GET /api/v1/history/telemetry/series?range=calendar_day"
                "&bucket=3600&series=1:3 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"clock_unavailable\""));

    fixed_clock_t clock;
    fixed_clock_at(&clock, 1700000000, 60);
    install_fixed_clock(&clock);
    n = request("GET /api/v1/history/telemetry/series?range=calendar_day"
                "&bucket=3600&series=1:3 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"kind\":\"calendar\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"anchor\":\"controller_local_fixed_offset\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"time_basis\":\"controller_local_fixed_offset_not_utc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"device\":\"1\",\"sensor\":\"3\""));
    (void)irr_wc_api_set_clock_source(NULL);

    n = request("GET /api/v1/history/telemetry/series?range=rolling_300s"
                "&start=1000&end=1300&bucket=100&series=1:3"
                " HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"range_conflict\""));
    n = request("GET /api/v1/history/telemetry/series?range=rolling_300s"
                "&bucket=100&series=1:3 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"range_conflict\""));
    n = request("GET /api/v1/history/telemetry/series?range=unknown"
                "&end=1300&bucket=100&series=1:3 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"unsupported_range\""));
    n = request("GET /api/v1/history/telemetry/series?start=1100&end=1000"
                "&bucket=10&series=1:3 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    irr_wc_api_set_world_source(NULL);
}

static void test_single_series_telemetry_unchanged_after_multi_series(void)
{
    const irr_wc_world_source_t source = {
        .read_sensor_history = catalog_sensor_history,
    };
    irr_wc_api_set_world_source(&source);
    uint8_t out[8192];
    size_t n = request("GET /api/v1/history/telemetry?device=VC-0001"
                       "&sensor=moisture&start=1000&end=1100&bucket=10"
                       " HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    irr_wc_api_set_world_source(NULL);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"device\":\"VC-0001\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"sensor\":\"moisture\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"bucket_bounds\":{\"total\":10,\"returned\":1,\"truncated\":false}"));
    TEST_ASSERT_NULL(strstr((char *)out, "\"series\":[{"));
}

static void test_telemetry_catalog_reports_ring_exhaustion(void)
{
    irr_wc_api_init();
    irr_wc_api_set_network_persistence(NULL, NULL, true);
    for (unsigned i = 0; i < 70u; ++i) {
        irr_wc_api_append_telemetry(10000 + (int64_t)i, (int32_t)i, 3u);
    }

    uint8_t out[16384];
    size_t n = request("GET /api/v1/telemetry/catalog HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"retained\":64"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"capacity\":64"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"evicted\":6"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"wrapped\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ring_exhausted\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"qualification\":\"retained_only_not_complete_history\""));

    n = request("GET /api/v1/history/telemetry?range=rolling_300s"
                "&end=10100&bucket=10 HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ring_exhausted\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
}

static void test_update_flow(void)
{
    uint8_t out[512];
    uint8_t image[4] = {0xAA, 0xBB, 0xCC, 0xDD};
    uint32_t hash = irr_crc32(image, 4u);

    char body[64];
    snprintf(body, sizeof(body), "{\"role\":2,\"version\":3,\"length\":4,\"hash\":%u}", hash);

    char begin[256];
    snprintf(begin, sizeof(begin),
             "POST /api/v1/updates/begin HTTP/1.1\r\n"
             "Content-Type: application/json\r\n"
             "Content-Length: %zu\r\n\r\n%s",
             strlen(body), body);
    size_t n = request(begin, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "staging"));
    char *response_body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(response_body);
    response_body += 4;
    TEST_ASSERT_EQUAL_size_t(strlen("{\"status\":\"staging\"}"), n - (size_t)(response_body - (char *)out));
    TEST_ASSERT_EQUAL_MEMORY("{\"status\":\"staging\"}", response_body, strlen("{\"status\":\"staging\"}"));

    /* Chunk (raw body bytes). */
    char chunk[128];
    snprintf(chunk, sizeof(chunk),
             "POST /api/v1/updates/chunk HTTP/1.1\r\n"
             "Content-Type: application/octet-stream\r\n"
             "Content-Length: 4\r\n\r\n"
             "\xAA\xBB\xCC\xDD");
    n = request(chunk, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"received\":4"));

    /* Activate (finalize + activate). */
    n = request("POST /api/v1/updates/activate HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"status\":\"active\""));
    response_body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(response_body);
    response_body += 4;
    TEST_ASSERT_EQUAL_size_t(strlen("{\"status\":\"active\"}"), n - (size_t)(response_body - (char *)out));
    TEST_ASSERT_EQUAL_MEMORY("{\"status\":\"active\"}", response_body, strlen("{\"status\":\"active\"}"));
}

static void test_update_begin_integer_ranges(void)
{
    const int64_t valid[] = {2, 3, 4, 0};
    uint8_t out[512];
    const uint8_t image[] = "ABCD";
    uint32_t hash = irr_crc32(image, 4u);
    for (size_t field = 0; field < 4u; ++field) {
        /* Include values that would narrow to otherwise valid manifest fields. */
        int64_t values[] = {-1, INT64_MIN, 4294967296LL, INT64_MAX,
            4294967296LL + (field == 3u ? hash : valid[field]),
            (field == 3u ? (int64_t)hash : valid[field]) - 4294967296LL};
        for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i) {
            irr_wc_api_init();
            int64_t manifest[] = {2, 3, 4, hash};
            manifest[field] = values[i];
            char body[192];
            snprintf(body, sizeof(body),
                "{\"role\":%lld,\"version\":%lld,\"length\":%lld,\"hash\":%lld}",
                (long long)manifest[0], (long long)manifest[1],
                (long long)manifest[2], (long long)manifest[3]);
            (void)post_json("/api/v1/updates/begin", body, out, sizeof(out));
            TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, "400 Bad Request"), body);
            TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, "\"error\":\"bad_request\""), body);
            /* A rejected integer must not start a transfer or leave it busy. */
            snprintf(body, sizeof(body),
                "{\"role\":2,\"version\":4294967295,\"length\":4,\"hash\":%u}", hash);
            (void)post_json("/api/v1/updates/begin", body, out, sizeof(out));
            TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
        }
    }
    /* A bad manifest must also leave an existing partial transfer intact. */
    (void)request("POST /api/v1/updates/chunk HTTP/1.1\r\n"
        "Content-Type: application/octet-stream\r\nContent-Length: 2\r\n\r\nAB",
        out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"received\":2"));
    (void)post_json("/api/v1/updates/begin",
        "{\"role\":2,\"version\":4294967297,\"length\":4,\"hash\":0}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"bad_request\""));
    (void)request("POST /api/v1/updates/chunk HTTP/1.1\r\n"
        "Content-Type: application/octet-stream\r\nContent-Length: 2\r\n\r\nCD",
        out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"received\":4"));
    (void)request("POST /api/v1/updates/activate HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"status\":\"active\""));
    /* Both ends of the hash's unsigned domain remain accepted at begin. */
    const char *hashes[] = {"0", "4294967295"};
    for (size_t i = 0; i < 2u; ++i) {
        irr_wc_api_init();
        char body[96];
        snprintf(body, sizeof(body),
            "{\"role\":2,\"version\":1,\"length\":4,\"hash\":%s}", hashes[i]);
        (void)post_json("/api/v1/updates/begin", body, out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    }
}

static bool update_owner_state(void *ctx, irr_operation_store_run_state_t *out)
{
    (void)ctx;
    (void)out;
    TEST_FAIL_MESSAGE("Update refusal must not call the owner");
    return false;
}

static irr_wc_clean_result_t update_owner_transition(void *ctx, uint64_t revision,
                                                    bool enable)
{
    (void)ctx;
    (void)revision;
    (void)enable;
    TEST_FAIL_MESSAGE("Update refusal must not call the owner");
    return IRR_WC_CLEAN_UNSUPPORTED;
}

static void test_update_owner_refusal_preserves_staging(void)
{
    irr_wc_api_init();
    uint8_t out[512];
    const uint8_t image[] = "ABCD";
    char body[96];
    snprintf(body, sizeof(body),
        "{\"role\":2,\"version\":3,\"length\":4,\"hash\":%u}", irr_crc32(image, 4u));
    (void)post_json("/api/v1/updates/begin", body, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    const irr_wc_control_run_source_t owner = {
        .state = update_owner_state,
        .close = update_owner_transition,
        .open = update_owner_transition
    };
    const char *requests[] = {
        "POST /api/v1/updates/begin HTTP/1.1\r\nHost: x\r\n\r\n",
        "POST /api/v1/updates/chunk HTTP/1.1\r\nHost: x\r\n\r\n",
        "POST /api/v1/updates/chunk HTTP/1.1\r\n"
        "Content-Type: application/octet-stream\r\nContent-Length: 2\r\n\r\nAB",
        "POST /api/v1/updates/activate HTTP/1.1\r\nHost: x\r\n\r\n"
    };
    for (size_t i = 0; i < sizeof(requests) / sizeof(requests[0]); ++i) {
        TEST_ASSERT_TRUE(irr_wc_control_run_set_source(&owner));
        (void)request(requests[i], out, sizeof(out));
        TEST_ASSERT_TRUE(irr_wc_control_run_set_source(NULL));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "409 Conflict"));
        char *response_body = strstr((char *)out, "\r\n\r\n");
        TEST_ASSERT_NOT_NULL(response_body);
        TEST_ASSERT_EQUAL_STRING("{\"error\":\"unsupported_in_owner_mode\","
            "\"configuration_endpoint\":\"/api/v1/config/owner\"}", response_body + 4);
    }
    /* Refused chunks cannot consume bytes, change the hash, or reject staging. */
    (void)request("POST /api/v1/updates/chunk HTTP/1.1\r\n"
        "Content-Type: application/octet-stream\r\nContent-Length: 4\r\n\r\nABCD",
        out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"received\":4"));
    (void)request("POST /api/v1/updates/activate HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"status\":\"active\""));
}

static void test_sse_resnapshot(void)
{
    uint8_t out[1024];
    size_t n = request("GET /api/v1/events HTTP/1.1\r\n"
                       "Accept: text/event-stream\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "text/event-stream"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "event: snapshot"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"state\":\"ready\""));
}

static void test_status_degraded(void)
{
    uint8_t out[512];
    size_t n = request("GET /api/v1/status HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"degraded\":false"));
}

static void test_telemetry_current(void)
{
    uint8_t out[512];
    size_t n = request("GET /api/v1/telemetry/current HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"battery_pct\":68"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"flow_ml_min\":750"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"capacity_pct\":92"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"capacity_ml\":50000"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"water_ml\":46000"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"valid\":{\"battery\":true"));
}

static void test_control_get(void)
{
    uint8_t out[1024];
    size_t n = request("GET /api/v1/control HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mode\":\"auto\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pump\":{\"running\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"id\":1"));
}

static void test_control_mode_roundtrip(void)
{
    uint8_t out[512];
    size_t n = post_json("/api/v1/control/mode", "{\"mode\":\"test\"}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mode\":\"test\""));

    n = request("GET /api/v1/control HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mode\":\"test\""));
}

static void test_control_mode_invalid(void)
{
    uint8_t out[512];
    size_t n = post_json("/api/v1/control/mode", "{\"mode\":\"banana\"}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_control_pump(void)
{
    uint8_t out[512];
    size_t n = post_json("/api/v1/control/pump", "{\"run\":true}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"running\":true"));
}

static void test_control_valves(void)
{
    uint8_t out[512];
    size_t n = post_json("/api/v1/control/valves", "{\"id\":3,\"open\":true}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"id\":3"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"open\":true"));

    /* Unknown valve id -> 404. */
    n = post_json("/api/v1/control/valves", "{\"id\":99,\"open\":true}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));

    /* Malformed body -> 400. */
    n = post_json("/api/v1/control/valves", "{\"id\": }", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_config_watering_roundtrip(void)
{
    uint8_t out[512];
    size_t n = post_json("/api/v1/config/watering",
                         "{\"mode\":\"maintenance\",\"humidity_target_pct\":55}",
                         out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mode\":\"maintenance\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"humidity_target_pct\":55"));

    n = request("GET /api/v1/config/watering HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mode\":\"maintenance\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"humidity_target_pct\":55"));
}

static void test_config_watering_invalid(void)
{
    uint8_t out[512];
    size_t n = post_json("/api/v1/config/watering",
                         "{\"humidity_target_pct\":101}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_config_schedule_roundtrip(void)
{
    uint8_t out[512];
    size_t n = post_json("/api/v1/config/schedule",
                         "{\"period\":\"day\",\"start_time\":\"07:30\","
                         "\"frequency_times\":2,\"frequency_per_days\":3}",
                         out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"period\":\"day\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"start_time\":\"07:30\""));

    n = request("GET /api/v1/config/schedule HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"period\":\"day\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"frequency_times\":2"));
}

static void test_config_schedule_invalid(void)
{
    uint8_t out[512];
    size_t n = post_json("/api/v1/config/schedule",
                         "{\"start_time\":\"25:00\"}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_config_lanes_roundtrip(void)
{
    uint8_t out[1024];
    size_t n = post_json("/api/v1/config/lanes", "{\"id\":1,\"volume_ml\":25}",
                         out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_ml\":25"));

    n = request("GET /api/v1/config/lanes HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_ml\":25"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"valve\":\"V01\""));
}

static void test_config_lanes_notfound(void)
{
    uint8_t out[512];
    size_t n = post_json("/api/v1/config/lanes", "{\"id\":99,\"volume_ml\":10}",
                         out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));
}

static void test_config_vc_roundtrip(void)
{
    uint8_t out[2048];
    size_t n = post_json("/api/v1/config/vc",
                         "{\"serial\":\"VC-0001\",\"tolerance_pct\":15}",
                         out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"VC-0001\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"tolerance_pct\":15"));

    n = request("GET /api/v1/config/vc HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"VC-0001\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"tolerance_pct\":15"));
}

static void test_config_vc_invalid(void)
{
    uint8_t out[512];
    size_t n = post_json("/api/v1/config/vc",
                         "{\"serial\":\"VC-0001\",\"tolerance_pct\":101}",
                         out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));

    /* Missing serial -> 400. */
    n = post_json("/api/v1/config/vc", "{\"tolerance_pct\":10}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_config_zones(void)
{
    uint8_t out[512];
    size_t n = request("GET /api/v1/config/zones HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"configured\":false"));
}

static void test_network_stub(void)
{
    uint8_t out[1024];
    size_t n = request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"bus\":\"fault\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pc_count\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"vc_count\":0"));
}

static void test_devices_stub(void)
{
    uint8_t out[512];
    size_t n = request("GET /api/v1/devices HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"id\":\"ccu\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"online\":true"));
}

static void test_telemetry_devices_stub(void)
{
    uint8_t out[512];
    size_t n = request("GET /api/v1/telemetry/devices HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"devices\":[]"));
}

static void test_history_logs_pagination(void)
{
    uint8_t out[4096];
    /* First page (limit 2): next_cursor must point at the first unconsumed
     * record (index 2), not skip it (F18). */
    size_t n = request("GET /api/v1/history/logs?channel=telemetry&limit=2 HTTP/1.1\r\n"
                       "Host: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"entries\":["));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"channel\":\"telemetry\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_cursor\":2"));
    TEST_ASSERT_NULL(strstr((char *)out, "\"next_cursor\":null"));

    /* Resume at cursor 2: the remaining records are still covered. */
    n = request("GET /api/v1/history/logs?channel=telemetry&limit=2&cursor=2 HTTP/1.1\r\n"
                "Host: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_cursor\":4"));
}

static void test_history_logs_limit_zero(void)
{
    uint8_t out[512];
    size_t n = request("GET /api/v1/history/logs?limit=0 HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_history_export_json(void)
{
    uint8_t out[8192];
    size_t n = request("GET /api/v1/history/export?format=json HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "application/json"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"seq\":1"));
}


static int count_substr(const char *hay, const char *needle)
{
    int n = 0;
    const char *p = hay;
    while ((p = strstr(p, needle)) != NULL) {
        n++;
        p += strlen(needle);
    }
    return n;
}

static void test_history_export_streams_pages(void)
{
    /* More samples than one hot-ring page (64): the SD ring retains them and
     * the export streams multiple chunks with a terminating chunk. */
    for (int i = 0; i < 150; i++) {
        irr_wc_api_append_telemetry(3000 + i, i,
                                    (uint8_t)(0x01u | 0x02u));
    }
    static uint8_t out[65536];
    size_t n = request("GET /api/v1/history/export?format=json HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "Transfer-Encoding: chunked"));
    TEST_ASSERT_TRUE(count_substr((char *)out, "\"seq\":") >= 150);
    size_t len = strlen((char *)out);
    TEST_ASSERT_TRUE(len >= 5u);
    TEST_ASSERT_EQUAL_STRING("0\r\n\r\n", (char *)out + len - 5u);
}

static void test_history_export_invalid_format(void)
{
    uint8_t out[512];
    size_t n = request("GET /api/v1/history/export?format=xml HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_history_usage(void)
{
    uint8_t out[2048];
    size_t n = request("GET /api/v1/history/usage HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total_ml\":50"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"count\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"min_ml\":20"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"max_ml\":30"));
}

static void usage_request(const char *query, uint8_t *out, size_t cap)
{
    char text[512];
    snprintf(text, sizeof(text), "GET /api/v1/history/usage%s HTTP/1.1\r\nHost: x\r\n\r\n",
             query);
    TEST_ASSERT_TRUE(request(text, out, cap) > 0u);
}

static void test_usage_strict_queries(void)
{
    const char *bad[] = {
        "?other=1", "?start=1&start=2", "?end=1&end=2", "?start=",
        "?start=01", "?start=-0", "?start=+1", "?start=%31", "?%73tart=1",
        "?start=1x", "?start=1.0", "?start=1e2", "?start=--1",
        "?start=9223372036854775808", "?end=-9223372036854775809",
        "?start=2&end=1", "?start=1&", "?&start=1", "?start=1&&end=2",
        "?start=1;end=2", "?start=1=2", "?start=1&zone=2"
    };
    uint8_t out[2048];
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        usage_request(bad[i], out, sizeof(out));
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, "400 Bad Request"), bad[i]);
    }
    (void)request("GET /api/v1/history/usage?start=1 HTTP/1.1\r\nHost: x\r\n"
                  "Content-Length: 2\r\n\r\n{}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
    usage_request("?start=-9223372036854775808&end=9223372036854775807", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"start\":-9223372036854775808"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"end\":9223372036854775807"));
}

static void test_usage_range_and_unknown_evidence(void)
{
    irr_wc_api_init();
    irr_wc_api_append_watering(10, 20, 3u);
    irr_wc_api_append_watering(20, 30, 3u);
    irr_wc_api_append_watering(30, 40, 3u);
    irr_wc_api_append_watering(15, 500, IRR_HISTORY_FLAG_TIME_VALID);
    irr_wc_api_append_watering(0, 7, IRR_HISTORY_FLAG_SAMPLE_VALID);
    irr_wc_api_append_watering(15, 900, 0u);
    irr_wc_api_append_telemetry(15, 999, 3u);
    uint8_t out[2048];
    usage_request("?start=10&end=30", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total_ml\":50,\"count\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"min_ml\":20,\"max_ml\":30,\"mean_ml\":25"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"watering_count\":6"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_count\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_policy\":\"excluded\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"invalid_sample_count\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source\":\"hot\",\"source_policy\":\"hot_only\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"owner_ledger\":false,\"per_zone\":false"));
    usage_request("?start=20", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total_ml\":70,\"count\":2"));
    usage_request("?end=20", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total_ml\":20,\"count\":1"));
    usage_request("?start=20&end=20", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total_ml\":0,\"count\":0,\"min_ml\":0,\"max_ml\":0,\"mean_ml\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_count\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    usage_request("", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total_ml\":97,\"count\":4"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"start\":null,\"end\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"applied\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_policy\":\"included_legacy_no_range\""));
}

static void test_usage_empty_and_large_scalar_totals(void)
{
    irr_wc_api_init();
    uint8_t out[2048];
    usage_request("?start=0&end=1", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total_ml\":0,\"count\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"retained_count\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    irr_wc_api_append_watering(0, INT32_MAX, 3u);
    irr_wc_api_append_watering(0, INT32_MAX, 3u);
    usage_request("?start=0&end=1", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total_ml\":4294967294,\"count\":2"));
    irr_wc_api_init();
    irr_wc_api_append_watering(-1, INT32_MIN, 3u);
    irr_wc_api_append_watering(-1, INT32_MIN, 3u);
    usage_request("?start=-1&end=0", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total_ml\":-4294967296,\"count\":2"));
}

static void test_usage_hot_only_wrap_and_recovered_gap(void)
{
    irr_wc_api_init();
    for (uint32_t i = 0; i < IRR_WC_API_HISTORY_SLOTS + 2u; ++i) {
        irr_wc_api_append_watering(i, 1, 3u);
    }
    uint8_t out[2048];
    usage_request("?start=0&end=1000", out, sizeof(out));
    char expected[64];
    snprintf(expected, sizeof(expected), "\"total_ml\":%u,\"count\":%u",
             IRR_WC_API_HISTORY_SLOTS, IRR_WC_API_HISTORY_SLOTS);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, expected));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"evictions\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source_policy\":\"hot_only\""));
    /* SD still has the two evicted samples; usage must not merge or switch. */
    usage_request("?start=0&end=2", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"total_ml\":0,\"count\":0"));
    (void)request("GET /api/v1/history/export?format=json&start=0&end=2 HTTP/1.1\r\nHost: x\r\n\r\n",
                  out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ts_epoch\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ts_epoch\":1"));

    char path[] = "/tmp/irr-usage-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_save(path));
    FILE *f = fopen(path, "r+b");
    TEST_ASSERT_NOT_NULL(f);
    /* Corrupt a retained slot and recover: a later valid slot must not be
     * dropped simply because recovered count is now smaller than capacity. */
    TEST_ASSERT_EQUAL_INT(0, fseek(f, 2u * IRR_CONFIG_SLOT_SIZE + IRR_WC_API_STAGE_SIZE, SEEK_SET));
    TEST_ASSERT_TRUE(fputc(0, f) != EOF);
    TEST_ASSERT_EQUAL_INT(0, fclose(f));
    int loaded = irr_wc_api_persist_load(path);
    char sdpath[sizeof(path) + 3u];
    snprintf(sdpath, sizeof(sdpath), "%s.sd", path);
    TEST_ASSERT_EQUAL_INT(0, unlink(path));
    TEST_ASSERT_EQUAL_INT(0, unlink(sdpath));
    TEST_ASSERT_EQUAL_INT(0, loaded);
    usage_request("?start=0&end=1000", out, sizeof(out));
    snprintf(expected, sizeof(expected), "\"total_ml\":%u,\"count\":%u",
             IRR_WC_API_HISTORY_SLOTS - 1u, IRR_WC_API_HISTORY_SLOTS - 1u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, expected));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"gaps\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unreadable_count\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
}

static void qualified_request(const char *query, uint8_t *out, size_t cap)
{
    char text[1024];
    (void)snprintf(text, sizeof(text),
        "GET /api/v1/history/export/qualified%s HTTP/1.1\r\nHost: x\r\n\r\n", query);
    size_t size = request(text, out, cap);
    if (strstr((char *)out, "Transfer-Encoding: chunked") == NULL) return;
    TEST_ASSERT_TRUE(size >= 5u);
    TEST_ASSERT_EQUAL_STRING("0\r\n\r\n", (char *)out + size - 5u);
    char *read = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(read);
    read += 4;
    char *body = read;
    char *write = read;
    for (;;) {
        char *end = NULL;
        unsigned long bytes = strtoul(read, &end, 16);
        TEST_ASSERT_TRUE(end != read && end[0] == '\r' && end[1] == '\n');
        read = end + 2;
        TEST_ASSERT_TRUE((size_t)(read - (char *)out) <= size);
        TEST_ASSERT_TRUE(bytes + 2u <= size - (size_t)(read - (char *)out));
        TEST_ASSERT_TRUE(read[bytes] == '\r' && read[bytes + 1u] == '\n');
        if (bytes == 0u) break;
        memmove(write, read, bytes);
        write += bytes;
        read += bytes + 2u;
    }
    *write = '\0';
    irr_json_reader_t reader;
    irr_json_reader_init(&reader, body, (size_t)(write - body));
    TEST_ASSERT_TRUE(irr_json_begin_object(&reader));
    char key[64];
    while (irr_json_next_key(&reader, key, sizeof(key))) irr_json_skip_value(&reader);
    TEST_ASSERT_TRUE(irr_json_end_object(&reader));
}

static void test_qualified_export_strict_range(void)
{
    const char *invalid[] = {"?start=", "?start=00", "?start=-0", "?start=+1",
        "?start=%31", "?start=1&start=2", "?end=1&start=2", "?end=1&end=2",
        "?start=9223372036854775808", "?start=-9223372036854775809",
        "?end=2&", "?format=json", "?cursor=0"};
    uint8_t out[4096];
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        qualified_request(invalid[i], out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
        TEST_ASSERT_NULL(strstr((char *)out, "Transfer-Encoding: chunked"));
    }
    (void)request("GET /api/v1/history/export/qualified HTTP/1.1\r\nHost: x\r\n"
        "Content-Length: 1\r\n\r\nx", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
}

static void test_qualified_export_evidence_and_boundaries(void)
{
    irr_wc_api_init();
    irr_wc_api_append_telemetry(10, 7, 3u);
    irr_wc_api_append_telemetry(20, 99, IRR_HISTORY_FLAG_TIME_VALID);
    irr_wc_api_append_watering(30, 8, 3u);
    irr_wc_api_append_telemetry(15, 555, IRR_HISTORY_FLAG_SAMPLE_VALID);
    irr_wc_api_append_telemetry(0, -4, 0u);
    uint8_t out[8192];
    qualified_request("?start=10&end=30", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"schema\":1,\"read_only\":true,\"source\":\"sd\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source_policy\":\"sd_else_hot_not_merged\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unit\":null,\"owner_ledger\":false,\"per_zone\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"start\":\"10\",\"end\":\"30\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"value\":99,\"time_valid\":true,\"sample_valid\":false"));
    TEST_ASSERT_NULL(strstr((char *)out, "\"ts_epoch\":\"30\""));
    TEST_ASSERT_NULL(strstr((char *)out, "\"value\":555"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"readable_count\":5,\"unreadable_count\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_count\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"invalid_sample_count\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"outside_range_count\":1,\"returned_count\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source_counters_unchanged\":true,\"scan_complete\":true,\"complete\":false"));
    qualified_request("?start=20&end=20", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"entries\":[]"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned_count\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    qualified_request("", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"start\":null,\"end\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned_count\":3"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_policy\":\"excluded\""));
    irr_wc_api_append_telemetry(INT64_MIN, INT32_MIN, 3u);
    qualified_request("?start=-9223372036854775808&end=-9223372036854775807", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ts_epoch\":\"-9223372036854775808\",\"value\":-2147483648"));
}

static void test_qualified_export_wrap_and_recovered_hole(void)
{
    irr_wc_api_init();
    for (uint32_t i = 0; i < IRR_WC_API_SD_HISTORY_SLOTS + 2u; ++i)
        irr_wc_api_append_telemetry(i, (int32_t)i, 3u);
    uint8_t out[8192];
    qualified_request("?start=0&end=2", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"entries\":[]"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"evictions\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    char path[] = "/tmp/irr-export-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_sd_save(path));
    FILE *f = fopen(path, "r+b");
    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_TRUE(fputc(0, f) != EOF);
    TEST_ASSERT_EQUAL_INT(0, fclose(f));
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_sd_load(path));
    TEST_ASSERT_EQUAL_INT(0, unlink(path));
    char query[80], expected[80];
    (void)snprintf(query, sizeof(query), "?start=%u&end=%u", IRR_WC_API_SD_HISTORY_SLOTS + 1u,
                   IRR_WC_API_SD_HISTORY_SLOTS + 2u);
    qualified_request(query, out, sizeof(out));
    (void)snprintf(expected, sizeof(expected), "\"ts_epoch\":\"%u\"", IRR_WC_API_SD_HISTORY_SLOTS + 1u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, expected));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"recorded_gaps\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unreadable_count\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"returned_count\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"scan_complete\":true,\"complete\":false"));
}

typedef struct {
    char data[65536];
    size_t used;
    unsigned calls, fail_call;
    bool mutate;
} qualified_stream_t;

static int qualified_write(void *ctx, const uint8_t *data, size_t len)
{
    qualified_stream_t *stream = ctx;
    if (++stream->calls == stream->fail_call) return -1;
    if (len >= sizeof(stream->data) - stream->used) return -1;
    memcpy(stream->data + stream->used, data, len);
    stream->used += len;
    stream->data[stream->used] = '\0';
    if (stream->mutate && strstr(stream->data, "\"entries\":[") != NULL) {
        stream->mutate = false;
        irr_wc_api_append_telemetry(99, 99, 3u);
    }
    return 0;
}

static void test_qualified_export_stream_failure_and_source_change(void)
{
    irr_wc_api_init();
    for (unsigned i = 0; i < 150u; ++i) irr_wc_api_append_telemetry(i, (int32_t)i, 3u);
    size_t count = 0;
    const irr_http_route_t *routes = irr_wc_api_routes(&count);
    irr_http_handler_t handler = NULL;
    for (size_t i = 0; i < count; ++i)
        if (strcmp(routes[i].path, "/api/v1/history/export/qualified") == 0) handler = routes[i].handler;
    TEST_ASSERT_NOT_NULL(handler);
    irr_http_request_t req = {0};
    static qualified_stream_t output;
    memset(&output, 0, sizeof(output));
    irr_http_stream_t stream = {&output, NULL, qualified_write};
    irr_http_response_t resp = {.stream = &stream};
    handler(&req, &resp);
    TEST_ASSERT_FALSE(resp.write_failed);
    TEST_ASSERT_EQUAL_INT(150, count_substr(output.data, "\"seq\":"));
    TEST_ASSERT_NOT_NULL(strstr(output.data, "\"scan_complete\":true"));
    unsigned calls = output.calls;
    for (unsigned fail = 1; fail <= calls; ++fail) {
        memset(&output, 0, sizeof(output)); output.fail_call = fail;
        resp = (irr_http_response_t){.stream = &stream};
        handler(&req, &resp);
        TEST_ASSERT_TRUE(resp.write_failed);
        TEST_ASSERT_EQUAL_UINT(fail, output.calls);
        TEST_ASSERT_FALSE(output.used >= 5u && strcmp(output.data + output.used - 5u, "0\r\n\r\n") == 0);
    }
    memset(&output, 0, sizeof(output)); output.mutate = true;
    resp = (irr_http_response_t){.stream = &stream};
    handler(&req, &resp);
    TEST_ASSERT_NOT_NULL(strstr(output.data, "\"source_counters_unchanged\":false,\"scan_complete\":false"));
    TEST_ASSERT_NULL(strstr(output.data, "\"scan_complete\":true"));
}

static void history_pages_request(const char *query, uint8_t *out, size_t cap)
{
    char text[1024];
    int n = snprintf(text, sizeof(text),
        "GET /api/v1/history/pages%s HTTP/1.1\r\nHost: x\r\n\r\n", query);
    TEST_ASSERT_TRUE(n > 0 && (size_t)n < sizeof(text));
    (void)request(text, out, cap);
    char *body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    body += 4;
    irr_json_reader_t reader;
    irr_json_reader_init(&reader, body, strlen(body));
    TEST_ASSERT_TRUE(irr_json_begin_object(&reader));
    char key[64];
    while (irr_json_next_key(&reader, key, sizeof(key))) irr_json_skip_value(&reader);
    TEST_ASSERT_TRUE(irr_json_end_object(&reader));
}

static atomic_bool fault_active;

static void fault_world_read(irr_wc_world_t *out)
{
    memset(out, 0, sizeof(*out));
}

static void fault_topology_read(irr_wc_topology_t *out)
{
    memset(out, 0, sizeof(*out));
    out->wc_fault_rs485 = atomic_load(&fault_active);
}

typedef struct {
    irr_clock_snapshot_t snapshot;
    bool available;
} fault_clock_t;

static bool fault_clock_read(void *ctx, irr_clock_snapshot_t *out)
{
    const fault_clock_t *clock = ctx;
    *out = clock->snapshot;
    return clock->available;
}

static void test_fault_event_controller_time(void)
{
    /* A failed callback even supplies plausible UTC: its return value must win. */
    for (unsigned scenario = 0; scenario < 4u; ++scenario) {
        irr_wc_api_init();
        fault_clock_t clock = {.available = scenario != 1u};
        clock.snapshot.valid = scenario != 2u;
        clock.snapshot.fixed_offset_min = 120;
        irr_epoch_to_calendar(1700000000, &clock.snapshot.utc);
        irr_epoch_to_calendar(1700007200, &clock.snapshot.local);
        const irr_wc_clock_source_t clock_source = {&clock, fault_clock_read};
        if (scenario != 0u)
            TEST_ASSERT_TRUE(irr_wc_api_set_clock_source(&clock_source));
        const irr_wc_world_source_t world_source = {
            .read = fault_world_read, .read_topology = fault_topology_read
        };
        atomic_store(&fault_active, false);
        irr_wc_api_set_world_source(&world_source);
        uint8_t out[8192];
        (void)request("GET /api/v1/status HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
        atomic_store(&fault_active, true);
        (void)request("GET /api/v1/status HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
        /* A subsequent sync and repeated observation must neither duplicate nor
         * retrospectively assign UTC to the already appended event. */
        clock.available = true;
        clock.snapshot.valid = true;
        TEST_ASSERT_TRUE(irr_wc_api_set_clock_source(&clock_source));
        (void)request("GET /api/v1/status HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
        irr_wc_api_set_world_source(NULL);
        TEST_ASSERT_TRUE(irr_wc_api_set_clock_source(NULL));

        const bool valid = scenario == 3u;
        const char *sources[] = {"hot", "sd"};
        for (unsigned source = 0; source < 2u; ++source) {
            char query[160];
            snprintf(query, sizeof(query), "?source=%s&channel=event", sources[source]);
            history_pages_request(query, out, sizeof(out));
            TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
            TEST_ASSERT_EQUAL_INT(1, count_substr((char *)out, "\"seq\":"));
            TEST_ASSERT_NOT_NULL(strstr((char *)out, valid ?
                "\"ts_epoch\":\"1700000000\",\"value\":101,\"flags\":3,\"time_valid\":true,\"sample_valid\":true" :
                "\"ts_epoch\":\"0\",\"value\":101,\"flags\":2,\"time_valid\":false,\"sample_valid\":true"));
            snprintf(query, sizeof(query),
                "?source=%s&channel=event&start=0&end=1800000000", sources[source]);
            history_pages_request(query, out, sizeof(out));
            TEST_ASSERT_NOT_NULL(strstr((char *)out, valid ?
                "\"matching_count\":1" : "\"entries\":[]"));
            if (!valid)
                TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_count\":1"));
        }
        qualified_request("?start=0&end=1800000000", out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, valid ?
            "\"ts_epoch\":\"1700000000\",\"value\":101,\"time_valid\":true,\"sample_valid\":true" :
            "\"entries\":[]"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, valid ?
            "\"unknown_time_count\":0" : "\"unknown_time_count\":1"));
    }
}

static void history_pages_snapshot(const uint8_t *out, char snapshot[65])
{
    const char *p = strstr((const char *)out, "\"snapshot\":\"");
    TEST_ASSERT_NOT_NULL(p);
    p += strlen("\"snapshot\":\"");
    for (unsigned i = 0; i < 64u; ++i)
        TEST_ASSERT_TRUE((p[i] >= '0' && p[i] <= '9') || (p[i] >= 'a' && p[i] <= 'f'));
    TEST_ASSERT_EQUAL_CHAR('"', p[64]);
    memcpy(snapshot, p, 64u);
    snapshot[64] = '\0';
}

static void test_history_pages_strict_queries(void)
{
    const char *invalid[] = {
        "?limit=0", "?limit=33", "?limit=4294967297", "?limit=01", "?limit=-1",
        "?limit=+1", "?limit=1.0", "?limit=%31", "?limit=1x", "?limit=",
        "?cursor=0", "?cursor=4294967296", "?source=other", "?channel=other",
        "?start=9223372036854775808", "?end=-9223372036854775809", "?start=-0",
        "?start=00", "?end=+1", "?start=-", "?start=1&end=1", "?start=2&end=1",
        "?start=0&&end=3", "?start=0&", "?start=0;end=3", "?start", "?=0",
        "?unknown=1", "?limit=1&limit=2", "?source=sd&source=sd",
        "?channel=any&channel=telemetry", "?start=0&start=0", "?end=1&end=1",
        "?snapshot=abc&cursor=0", "?snapshot=abc", "?%73tart=0"
    };
    uint8_t out[16384];
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        history_pages_request(invalid[i], out, sizeof(out));
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, "400 Bad Request"), invalid[i]);
        TEST_ASSERT_NULL(strstr((char *)out, "\"entries\":"));
    }
    char pin[65], query[256];
    history_pages_request("", out, sizeof(out));
    history_pages_snapshot(out, pin);
    const char *tails[] = {"&cursor=00", "&cursor=-1", "&cursor=4294967296",
        "&cursor=0&cursor=1", "&cursor=0&snapshot=abc", "", "&cursor=0&unknown=1"};
    for (size_t i = 0; i < sizeof(tails) / sizeof(tails[0]); ++i) {
        snprintf(query, sizeof(query), "?snapshot=%s%s", pin, tails[i]);
        history_pages_request(query, out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
    }
    memset(pin, 'A', 64u);
    snprintf(query, sizeof(query), "?snapshot=%s&cursor=0", pin);
    history_pages_request(query, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
}

static void test_history_pages_exact_filtered_set(void)
{
    irr_wc_api_init();
    for (unsigned i = 0; i < 40u; ++i) {
        irr_wc_api_append_watering(i, -(int32_t)i, 3u);
        irr_wc_api_append_telemetry(i, (int32_t)i, 3u);
    }
    uint8_t out[16384];
    char pin[65], query[256], row[96];
    for (unsigned page = 0; page < 2u; ++page) {
        snprintf(query, sizeof(query), "?source=sd&channel=telemetry&start=4&end=36&limit=16%s%s",
            page == 0u ? "" : "&snapshot=", page == 0u ? "" : pin);
        if (page != 0u) strcat(query, "&cursor=16");
        history_pages_request(query, out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
        if (page == 0u) history_pages_snapshot(out, pin);
        TEST_ASSERT_EQUAL_INT(16, count_substr((char *)out, "\"seq\":"));
        for (unsigned i = 4u + page * 16u; i < 20u + page * 16u; ++i) {
            snprintf(row, sizeof(row), "\"seq\":%u,\"channel\":\"telemetry\"", 2u * i + 2u);
            TEST_ASSERT_NOT_NULL(strstr((char *)out, row));
        }
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"matching_count\":32,\"returned_count\":16"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, page == 0u ?
            "\"next_cursor\":\"16\"" : "\"next_cursor\":null"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, page == 0u ?
            "\"page_complete\":false" : "\"page_complete\":true"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false,\"qualification\":\"retained_only\""));
    }
    snprintf(query, sizeof(query), "?source=sd&channel=telemetry&start=4&end=36&snapshot=%s&cursor=32", pin);
    history_pages_request(query, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"entries\":[]"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"page_complete\":true"));
    /* A well-formed but out-of-range cursor is not an empty completed page. */
    query[strlen(query) - 1u] = '3';
    history_pages_request(query, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"error\":\"invalid_cursor\""));
}

static void test_history_pages_content_pin_conflicts(void)
{
    irr_wc_api_init();
    irr_wc_api_append_telemetry(10, 10, 3u);
    uint8_t out[16384];
    char pin[65], query[256];
    history_pages_request("?source=sd", out, sizeof(out));
    history_pages_snapshot(out, pin);
    const char *filters[] = {"source=hot", "source=sd&channel=watering", "source=sd&start=0"};
    for (size_t i = 0; i < sizeof(filters) / sizeof(filters[0]); ++i) {
        snprintf(query, sizeof(query), "?%s&snapshot=%s&cursor=0", filters[i], pin);
        history_pages_request(query, out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "409 Conflict"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "snapshot_changed"));
    }
    snprintf(query, sizeof(query), "?source=sd&snapshot=%s&cursor=1", pin);
    irr_wc_api_append_telemetry(20, 20, 3u);
    history_pages_request(query, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409 Conflict"));

    char path[] = "/tmp/irr-pages-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);
    irr_wc_api_init();
    irr_wc_api_append_telemetry(10, 99, 3u);
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_sd_save(path));
    /* Original counters and sequence/head, different scalar content after reload. */
    irr_wc_api_init();
    irr_wc_api_append_telemetry(10, 10, 3u);
    history_pages_request(query, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_sd_load(path));
    TEST_ASSERT_EQUAL_INT(0, unlink(path));
    history_pages_request(query, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409 Conflict"));

    history_pages_request("?source=hot", out, sizeof(out));
    history_pages_snapshot(out, pin);
    for (unsigned i = 0; i < IRR_WC_API_HISTORY_SLOTS; ++i)
        irr_wc_api_append_telemetry(i, (int32_t)i, 3u);
    snprintf(query, sizeof(query), "?source=hot&snapshot=%s&cursor=1", pin);
    history_pages_request(query, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409 Conflict"));
}

static void test_history_pages_holes_and_unknown_evidence(void)
{
    irr_wc_api_init();
    uint8_t out[16384];
    history_pages_request("?limit=32", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"entries\":[]"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"page_complete\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    irr_wc_api_append_telemetry(INT64_MIN, INT32_MIN, 3u);
    irr_wc_api_append_telemetry(0, 55, 3u);
    irr_wc_api_append_telemetry(INT64_MAX, INT32_MAX, 1u);
    irr_wc_api_append_telemetry(0, 77, 2u);
    char path[] = "/tmp/irr-pages-hole-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_sd_save(path));
    FILE *f = fopen(path, "r+b");
    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_EQUAL_INT(0, fseek(f, IRR_HISTORY_ENTRY_SIZE + 14u, SEEK_SET));
    TEST_ASSERT_TRUE(fputc(0, f) != EOF);
    TEST_ASSERT_EQUAL_INT(0, fclose(f));
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_sd_load(path));
    TEST_ASSERT_EQUAL_INT(0, unlink(path));
    history_pages_request("?limit=32", out, sizeof(out));
    TEST_ASSERT_EQUAL_INT(3, count_substr((char *)out, "\"seq\":"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"value\":77,\"flags\":2,\"time_valid\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unreadable_count\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_count\":1,\"invalid_sample_count\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unit\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source_policy\":\"selected_source_not_merged\""));
    history_pages_request("?start=-9223372036854775808", out, sizeof(out));
    TEST_ASSERT_EQUAL_INT(2, count_substr((char *)out, "\"seq\":"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ts_epoch\":\"9223372036854775807\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_policy\":\"excluded\""));
    history_pages_request("?end=9223372036854775807", out, sizeof(out));
    TEST_ASSERT_EQUAL_INT(1, count_substr((char *)out, "\"seq\":"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ts_epoch\":\"-9223372036854775808\""));
}

static void test_history_pages_wrapped_max_pages(void)
{
    irr_wc_api_init();
    for (unsigned i = 0; i < IRR_WC_API_HISTORY_SLOTS + 7u; ++i)
        irr_wc_api_append_telemetry(i, (int32_t)i, 3u);
    uint8_t out[16384];
    char pin[65], query[256], row[96];
    for (unsigned page = 0; page < 2u; ++page) {
        if (page == 0u) strcpy(query, "?source=hot&limit=32");
        else snprintf(query, sizeof(query), "?source=hot&limit=32&snapshot=%s&cursor=32", pin);
        history_pages_request(query, out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
        TEST_ASSERT_EQUAL_INT(32, count_substr((char *)out, "\"seq\":"));
        if (page == 0u) history_pages_snapshot(out, pin);
        const char *previous = (char *)out;
        for (unsigned i = 7u + page * 32u; i < 39u + page * 32u; ++i) {
            snprintf(row, sizeof(row), "\"seq\":%u,\"channel\":\"telemetry\"", i + 1u);
            const char *found = strstr(previous, row);
            TEST_ASSERT_NOT_NULL(found);
            previous = found + strlen(row);
        }
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"evictions\":7"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, page == 0u ?
            "\"next_cursor\":\"32\"" : "\"next_cursor\":null"));
    }
}

static void test_history_pages_output_is_already_pinned(void)
{
    irr_wc_api_init();
    irr_wc_api_append_telemetry(10, 10, 3u);
    size_t count = 0;
    const irr_http_route_t *routes = irr_wc_api_routes(&count);
    irr_http_handler_t handler = NULL;
    for (size_t i = 0; i < count; ++i)
        if (strcmp(routes[i].path, "/api/v1/history/pages") == 0) handler = routes[i].handler;
    TEST_ASSERT_NOT_NULL(handler);
    irr_http_request_t req = {0};
    static qualified_stream_t output;
    memset(&output, 0, sizeof(output));
    output.mutate = true;
    irr_http_stream_t stream = {&output, NULL, qualified_write};
    irr_http_response_t resp = {.stream = &stream};
    handler(&req, &resp);
    TEST_ASSERT_FALSE(resp.write_failed);
    TEST_ASSERT_FALSE(output.mutate);
    TEST_ASSERT_EQUAL_INT(1, count_substr(output.data, "\"seq\":"));
    TEST_ASSERT_NULL(strstr(output.data, "\"value\":99"));
    char pin[65], query[256];
    history_pages_snapshot((const uint8_t *)output.data, pin);
    snprintf(query, sizeof(query), "?snapshot=%s&cursor=1", pin);
    uint8_t out[16384];
    history_pages_request(query, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409 Conflict"));
    TEST_ASSERT_NULL(strstr((char *)out, "\"entries\":"));
}

static void test_maintenance_lifecycle(void)
{
    uint8_t out[1024];
    size_t n = request("GET /api/v1/maintenance HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"op\":\"none\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"capacity_ul\":50000000"));

    n = post_json("/api/v1/maintenance/fill", "{\"volume_ml\":100}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));

    n = post_json("/api/v1/maintenance/blowout", "{\"volume_ml\":50}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));

    n = post_json("/api/v1/maintenance/load", "{\"volume_ml\":100}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));

    /* Missing volume -> 400. */
    n = post_json("/api/v1/maintenance/fill", "{}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_config_settings_roundtrip(void)
{
    uint8_t out[1024];
    size_t n = request("GET /api/v1/config/settings HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"diagnostic_mode\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"battery_alarm_pct\":10"));

    n = post_json("/api/v1/config/settings",
                  "{\"diagnostic_mode\":true,\"battery_alarm_pct\":15}",
                  out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"diagnostic_mode\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"battery_alarm_pct\":15"));

    /* Negative value rejected. */
    n = post_json("/api/v1/config/settings", "{\"poll_period_ms\":-1}",
                  out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_config_zones_watering(void)
{
    uint8_t out[8192];
    size_t n = request("GET /api/v1/config/zones HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"configured\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"irrigation\":["));

    /* Upsert a per-zone config by serial. */
    n = post_json("/api/v1/config/zones",
                  "{\"kind\":\"vc\",\"vc_serial\":\"VC-0001\","
                  "\"irrigation_mode\":\"moisture\",\"target_moisture_pct\":55}",
                  out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"irrigation_mode\":\"moisture\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"target_moisture_pct\":55"));

    /* Invalid target rejected. */
    n = post_json("/api/v1/config/zones",
                  "{\"kind\":\"vc\",\"vc_serial\":\"VC-0001\",\"target_moisture_pct\":101}",
                  out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_config_transactional_validation(void)
{
    static const struct { const char *path; const char *body; } cases[] = {
        {"watering", "{\"mode\":\"humidity\",\"portion_ml\":2147483648}"},
        {"watering", "{\"portion_ml\":10,\"humidity_target_pct\":101}"},
        {"watering", "{\"portion_ml\":1.5}"},
        {"watering", "{\"portion_ml\":10,\"portion_ml\":11}"},
        {"schedule", "{\"start_time\":\"12:00\",\"frequency_per_days\":2147483648}"},
        {"schedule", "{\"frequency_times\":2,\"start_time\":\"99:00\"}"},
        {"settings", "{\"diagnostic_mode\":false,\"timeout_ms\":2147483648}"},
        {"settings", "{\"poll_period_ms\":4} true"},
        {"settings", "{\"expected_revision\":1}"},
        {"watering", "{\"portion_ml\":10,}"},
        {"zones", "{\"vc_serial\":\"VC-0001\",\"schedule\":{\"interval_days\":2,}}"},
        {"zones", "{\"vc_serial\":\"VC-0001\",\"volume_ml\":123,\"schedule\":{\"interval_days\":-1}}"},
        {"zones", "{\"vc_serial\":\"VC-0001\",\"expected_revision\":1}"},
    };
    uint8_t out[8192];
    char before[8192], path[80], get[128];
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        snprintf(path, sizeof(path), "/api/v1/config/%s", cases[i].path);
        snprintf(get, sizeof(get), "GET %s HTTP/1.1\r\nHost: x\r\n\r\n", path);
        (void)request(get, out, sizeof(out));
        char *body = strstr((char *)out, "\r\n\r\n");
        TEST_ASSERT_NOT_NULL(body);
        strcpy(before, body + 4);
        (void)post_json(path, cases[i].body, out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
        (void)request(get, out, sizeof(out));
        body = strstr((char *)out, "\r\n\r\n");
        TEST_ASSERT_NOT_NULL(body);
        TEST_ASSERT_EQUAL_STRING(before, body + 4);
    }
    (void)post_json("/api/v1/config/zones",
                    "{\"vc_serial\":\"unseeded\",\"volume_ml\":100}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));
    (void)post_json("/api/v1/config/zones",
                    "{\"vc_serial\":\"VC-0001\",\"schedule\":{\"interval_basis\":\"month\"}}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    (void)post_json("/api/v1/config/zones",
                    "{\"vc_serial\":\"VC-0001\",\"volume_ml\":321,\"schedule\":{}}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"interval_basis\":\"month\""));
}


static void test_config_network_provisioning(void)
{
    uint8_t out[2048];
    size_t n = post_json("/api/v1/config/network",
                         "{\"ssid\":\"GardenNet\",\"passphrase\":\"correct-horse\",\"expected_revision\":0}",
                         out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ssid\":\"GardenNet\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"passphrase_set\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"status\":\"disconnected\""));

    /* The passphrase is never returned. */
    TEST_ASSERT_NULL(strstr((char *)out, "correct-horse"));

    n = request("GET /api/v1/config/network HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "GardenNet"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":1"));

    n = post_json("/api/v1/config/network", "{\"ssid\":\"\",\"expected_revision\":1}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void assert_persisted_passphrase(const char *expected)
{
    const char *tmpdir = getenv("TMPDIR");
    char path[1024];
    int path_len = snprintf(path, sizeof(path), "%s/irr-wifi-XXXXXX",
                            tmpdir != NULL && *tmpdir != '\0' ? tmpdir : "/tmp");
    TEST_ASSERT_TRUE(path_len > 0 && (size_t)path_len < sizeof(path));
    int fd = mkstemp(path);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);
    int save_result = irr_wc_api_persist_save(path);
    FILE *f = fopen(path, "rb");
    uint8_t slots[2][IRR_WC_API_NET_SLOT_SIZE];
    int seek_result = -1;
    size_t n = 0;
    if (f != NULL) {
        seek_result = fseek(f, IRR_WC_API_NET_OFF, SEEK_SET);
        if (seek_result == 0) n = fread(slots, 1, sizeof(slots), f);
        fclose(f);
    }
    /* persist_save also creates an SD companion; clean both before assertions. */
    char sdpath[sizeof(path) + 3u];
    snprintf(sdpath, sizeof(sdpath), "%s.sd", path);
    int remove_result = unlink(path);
    int remove_sd_result = unlink(sdpath);
    TEST_ASSERT_EQUAL_INT(0, save_result);
    TEST_ASSERT_EQUAL_INT(0, seek_result);
    TEST_ASSERT_EQUAL_INT(0, remove_result);
    TEST_ASSERT_EQUAL_INT(0, remove_sd_result);
    TEST_ASSERT_EQUAL_size_t(sizeof(slots), n);
    uint32_t generation[2];
    for (size_t i = 0; i < 2; ++i) {
        generation[i] = ((uint32_t)slots[i][0] << 24) |
                        ((uint32_t)slots[i][1] << 16) |
                        ((uint32_t)slots[i][2] << 8) | slots[i][3];
    }
    size_t newest = generation[1] > generation[0] ? 1u : 0u;
    uint8_t secret[64] = {0};
    TEST_ASSERT_TRUE(strlen(expected) <= sizeof(secret));
    memcpy(secret, expected, strlen(expected));
    TEST_ASSERT_EQUAL_MEMORY(secret, &slots[newest][37], sizeof(secret));
}

static void test_network_passphrase_preservation(void)
{
    uint8_t out[2048];
    (void)request("GET /api/v1/config/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":1"));
    (void)post_json("/api/v1/config/network", "{\"ssid\":\"RenamedNet\",\"expected_revision\":1}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"passphrase_set\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ssid\":\"RenamedNet\""));
    TEST_ASSERT_NULL(strstr((char *)out, "correct-horse"));
    assert_persisted_passphrase("correct-horse");

    /* A second editor's explicit clear is stale after the first editor's rename. */
    (void)post_json("/api/v1/config/network",
                    "{\"ssid\":\"StaleEditor\",\"passphrase\":\"\",\"expected_revision\":1}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409 Conflict"));
    (void)request("GET /api/v1/config/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ssid\":\"RenamedNet\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"passphrase_set\":true"));
    assert_persisted_passphrase("correct-horse");

    const char *invalid[] = {
        "{\"ssid\":\"Rejected\",\"passphrase\":\"short\",\"expected_revision\":2}",
        "{\"ssid\":\"Rejected\",\"passphrase\":null,\"expected_revision\":2}",
        "{\"ssid\":\"Rejected\",\"passphrase\":12345678,\"expected_revision\":2}",
        "{\"ssid\":\"Rejected\",\"passphrase\":\"\",\"passphrase\":\"replacement\",\"expected_revision\":2}",
        "{\"ssid\":\"Rejected\",\"ssid\":\"Other\",\"expected_revision\":2}",
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        (void)post_json("/api/v1/config/network", invalid[i], out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
        (void)request("GET /api/v1/config/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":2"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ssid\":\"RenamedNet\""));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"passphrase_set\":true"));
    }
    assert_persisted_passphrase("correct-horse");
    (void)post_json("/api/v1/config/network",
                    "{\"ssid\":\"RenamedNet\",\"passphrase\":\"replacement\",\"expected_revision\":2}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NULL(strstr((char *)out, "replacement"));
    assert_persisted_passphrase("replacement");
    (void)post_json("/api/v1/config/network",
                    "{\"ssid\":\"RenamedNet\",\"passphrase\":\"\",\"expected_revision\":3}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"passphrase_set\":false"));
    assert_persisted_passphrase("");
}

static void test_network_revision_survives_saved_backing_reload(void)
{
    uint8_t out[2048];
    (void)post_json("/api/v1/config/network",
                    "{\"ssid\":\"RestartNet\",\"passphrase\":\"restart-secret\",\"expected_revision\":4}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":5"));

    const char *tmpdir = getenv("TMPDIR");
    char path[1024];
    int n = snprintf(path, sizeof(path), "%s/irr-net-revision-XXXXXX",
                     tmpdir != NULL && *tmpdir != '\0' ? tmpdir : "/tmp");
    TEST_ASSERT_TRUE(n > 0 && (size_t)n < sizeof(path));
    int fd = mkstemp(path);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);
    int saved = irr_wc_api_persist_save(path);
    irr_wc_api_init();
    int loaded = irr_wc_api_persist_load(path);
    irr_wc_api_set_network_persistence(NULL, NULL, true);
    char sdpath[sizeof(path) + 3u];
    snprintf(sdpath, sizeof(sdpath), "%s.sd", path);
    int removed = unlink(path);
    int removed_sd = unlink(sdpath);
    TEST_ASSERT_EQUAL_INT(0, saved);
    TEST_ASSERT_EQUAL_INT(0, loaded);
    TEST_ASSERT_EQUAL_INT(0, removed);
    TEST_ASSERT_EQUAL_INT(0, removed_sd);

    (void)request("GET /api/v1/config/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":5"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ssid\":\"RestartNet\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"passphrase_set\":true"));
    TEST_ASSERT_NULL(strstr((char *)out, "restart-secret"));
    (void)post_json("/api/v1/config/network",
                    "{\"ssid\":\"StaleRestartEditor\",\"passphrase\":\"\",\"expected_revision\":4}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409 Conflict"));
    assert_persisted_passphrase("restart-secret");
}

static void test_watering_no_source(void)
{
    uint8_t out[512];
    /* With no world source registered, manual watering forwards return 404. */
    size_t n = post_json("/api/v1/watering/start", "{}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));
}

static void test_power_no_source(void)
{
    uint8_t out[512];
    size_t n = post_json("/api/v1/control/power", "{\"line\":\"pwr1\",\"on\":true}",
                         out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));

    n = post_json("/api/v1/control/pump/select", "{\"pump\":\"main\"}",
                  out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));

    n = post_json("/api/v1/stats/reset", "{\"scope\":\"all\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));

    n = post_json("/api/v1/config/zones/add", "{\"pc\":1,\"line\":1}",
                  out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));
}

/* ---- WUI-24 durable informational fault acknowledgements --------------- */

#define FAULT_ACK_REGION 8192u
static uint8_t g_fault_ack_backing[FAULT_ACK_REGION];
static irr_media_t g_fault_ack_media;
static irr_operation_store_t g_fault_ack_store;
static irr_wc_topology_t g_fault_ack_topo;
static irr_time_us g_fault_ack_now = 1000;

static void network_characterization_cleanup(void)
{
    irr_wc_api_set_world_source(NULL);
    irr_fault_reset(&g_fault_ack_media.fault);
}

static void fault_ack_topology_read(irr_wc_topology_t *out)
{
    *out = g_fault_ack_topo;
}

static irr_operation_store_status_t fault_ack_cb(uint8_t source,
    uint32_t serial, const char *code, size_t len)
{
    return irr_operation_store_fault_ack(&g_fault_ack_store, source, serial,
        code, (uint8_t)len, g_fault_ack_now);
}

static irr_operation_store_status_t fault_ack_list_cb(
    irr_operation_fault_ack_t *out, size_t cap, size_t *out_count)
{
    return irr_operation_store_fault_ack_list(&g_fault_ack_store, out, cap,
        out_count);
}

static irr_operation_store_status_t fault_ack_prune_cb(
    const irr_operation_fault_key_t *retain, size_t count)
{
    return irr_operation_store_fault_ack_prune(&g_fault_ack_store, retain, count);
}

static irr_operation_store_status_t fault_events_cb(
    const irr_operation_fault_key_t *observed, size_t count)
{
    return irr_operation_store_fault_events(&g_fault_ack_store, observed, count);
}

static irr_operation_store_status_t fault_event_list_cb(bool have_cursor,
    uint64_t cursor, size_t limit, irr_operation_store_event_t *out, size_t cap,
    size_t *out_count, uint64_t *out_next_cursor, size_t *out_retained,
    bool *out_truncated)
{
    return irr_operation_store_event_list(&g_fault_ack_store, have_cursor,
        cursor, limit, out, cap, out_count, out_next_cursor, out_retained,
        out_truncated);
}

static void fault_ack_store_reset(void)
{
    memset(g_fault_ack_backing, 0xFF, sizeof(g_fault_ack_backing));
    irr_media_init(&g_fault_ack_media, IRR_MEDIA_FRAM, g_fault_ack_backing,
                   sizeof(g_fault_ack_backing), 1u);
    irr_fault_reset(&g_fault_ack_media.fault);
    irr_operation_store_init(&g_fault_ack_store, &g_fault_ack_media, 0u,
        FAULT_ACK_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&g_fault_ack_store));
    TEST_ASSERT_TRUE(g_fault_ack_store.ready);
    memset(&g_fault_ack_topo, 0, sizeof(g_fault_ack_topo));
}

static void fault_ack_source_register(void)
{
    irr_wc_world_source_t source;
    memset(&source, 0, sizeof(source));
    source.read_topology = fault_ack_topology_read;
    source.fault_ack = fault_ack_cb;
    source.fault_ack_list = fault_ack_list_cb;
    source.fault_ack_prune = fault_ack_prune_cb;
    source.fault_events = fault_events_cb;
    source.fault_event_list = fault_event_list_cb;
    irr_wc_api_set_world_source(&source);
}

static irr_operation_store_status_t soil_cal_capture_cb(uint32_t sensor_serial,
    uint16_t dry, uint16_t wet, uint16_t gain, int32_t offset,
    irr_operation_calibration_t *out, bool *unchanged)
{
    return irr_operation_store_capture_soil_calibration(&g_fault_ack_store,
        sensor_serial, dry, wet, gain, offset, g_fault_ack_now, out, unchanged);
}

static irr_operation_store_status_t soil_cal_list_cb(
    irr_operation_calibration_t *out, size_t cap, size_t *out_count)
{
    return irr_operation_store_soil_calibration_list(&g_fault_ack_store, out,
        cap, out_count);
}

static bool soil_sensor_known_cb(void *ctx, uint32_t serial)
{
    (void)ctx;
    return serial == 7u || serial == 9u || serial == 99u;
}

static void soil_calibration_source_register(void)
{
    irr_wc_world_source_t source;
    memset(&source, 0, sizeof(source));
    source.soil_calibration_capture = soil_cal_capture_cb;
    source.soil_calibration_list = soil_cal_list_cb;
    source.soil_sensor_known = soil_sensor_known_cb;
    irr_wc_api_set_world_source(&source);
}

static void soil_calibration_source_register_without_known(void)
{
    irr_wc_world_source_t source;
    memset(&source, 0, sizeof(source));
    source.soil_calibration_capture = soil_cal_capture_cb;
    source.soil_calibration_list = soil_cal_list_cb;
    irr_wc_api_set_world_source(&source);
}

static size_t get_fault_acks(uint8_t *out, size_t cap)
{
    return request("GET /api/v1/diagnostics/fault-acks HTTP/1.1\r\nHost: x\r\n\r\n",
                   out, cap);
}

static size_t get_soil_calibrations(uint8_t *out, size_t cap)
{
    return request("GET /api/v1/config/soil-calibrations HTTP/1.1\r\nHost: x\r\n\r\n",
                   out, cap);
}

static void test_fault_ack_api_unattached(void)
{
    irr_wc_api_init();
    irr_wc_api_set_world_source(NULL);
    uint8_t out[4096];
    size_t n = get_fault_acks(out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    n = post_json("/api/v1/diagnostics/fault-acks/ack",
        "{\"source\":\"wc\",\"code\":\"rs485\"}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
}

static void test_fault_ack_api_ack_list_and_rejections(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    uint8_t out[4096];

    size_t n = post_json("/api/v1/diagnostics/fault-acks/ack",
        "{\"source\":\"wc\",\"code\":\"rs485\"}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ok\":true"));

    n = post_json("/api/v1/diagnostics/fault-acks/ack",
        "{\"source\":\"pc\",\"serial\":\"7\",\"code\":\"leak\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    n = post_json("/api/v1/diagnostics/fault-acks/ack",
        "{\"source\":\"vc\",\"serial\":\"9\",\"code\":\"valve\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));

    n = get_fault_acks(out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"acks\":["));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source\":\"wc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"code\":\"rs485\""));
    /* WC has no device identity, so its entry omits serial entirely. */
    TEST_ASSERT_NULL(strstr((char *)out, "\"source\":\"wc\",\"serial\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source\":\"pc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"code\":\"leak\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source\":\"vc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"acked_us\":\"1000\""));
    TEST_ASSERT_EQUAL_INT(3, count_substr((char *)out, "\"acked_us\":"));

    static const char *const bad[] = {
        "{\"source\":\"wc\",\"serial\":\"7\",\"code\":\"rs485\"}",
        "{\"source\":\"pc\",\"code\":\"leak\"}",
        "{\"source\":\"pc\",\"serial\":\"0\",\"code\":\"leak\"}",
        "{\"source\":\"pc\",\"serial\":\"007\",\"code\":\"leak\"}",
        "{\"source\":\"pc\",\"serial\":\"-7\",\"code\":\"leak\"}",
        "{\"source\":\"xx\",\"serial\":\"7\",\"code\":\"leak\"}",
        "{\"source\":\"pc\",\"serial\":\"7\",\"code\":\"bogus\"}",
        "{\"source\":\"wc\"}",
        "{\"code\":\"rs485\"}",
        "{\"source\":\"wc\",\"code\":\"\"}",
        "{\"source\":\"wc\",\"code\":5}",
        "{\"source\":\"wc\",\"code\":\"rs485\",\"x\":1}",
        "{\"source\":\"wc\",\"source\":\"wc\",\"code\":\"rs485\"}",
        "{\"source\":\"wc\",\"code\":\"rs\\u0034\\u0038\\u0035\"}",
    };
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        n = post_json("/api/v1/diagnostics/fault-acks/ack", bad[i], out,
                      sizeof(out));
        TEST_ASSERT_TRUE(n > 0u);
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
    }
    char long_code[50];
    memset(long_code, 'a', 49u);
    long_code[49] = '\0';
    char body[160];
    snprintf(body, sizeof(body),
        "{\"source\":\"pc\",\"serial\":\"7\",\"code\":\"%s\"}", long_code);
    n = post_json("/api/v1/diagnostics/fault-acks/ack", body, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));

    n = get_fault_acks(out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_INT(3, count_substr((char *)out, "\"acked_us\":"));
    irr_wc_api_set_world_source(NULL);
}

static void test_fault_ack_observation_qualifies_online_evidence(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_fault_ack(&g_fault_ack_store,
            IRR_OPERATION_FAULT_SOURCE_WC, 0u, "rs485", 5u, 1001));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_fault_ack(&g_fault_ack_store,
            IRR_OPERATION_FAULT_SOURCE_PC, 7u, "leak", 4u, 1002));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_fault_ack(&g_fault_ack_store,
            IRR_OPERATION_FAULT_SOURCE_PC, 8u, "pump", 4u, 1003));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_fault_ack(&g_fault_ack_store,
            IRR_OPERATION_FAULT_SOURCE_VC, 9u, "valve", 5u, 1004));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_fault_ack(&g_fault_ack_store,
            IRR_OPERATION_FAULT_SOURCE_VC, 10u, "temp_sensor", 11u, 1005));
    fault_ack_source_register();

    /* WC fault absent; PC7 online + valid empty list; PC8 offline; PC3 online
     * but malformed serial; VC9 currently faulted; VC10 online + valid empty. */
    g_fault_ack_topo.pc_count = 3;
    g_fault_ack_topo.pcs[0].id = 1u;
    g_fault_ack_topo.pcs[0].online = true;
    strcpy(g_fault_ack_topo.pcs[0].serial, "7");
    g_fault_ack_topo.pcs[1].id = 2u;
    g_fault_ack_topo.pcs[1].online = false;
    strcpy(g_fault_ack_topo.pcs[1].serial, "8");
    g_fault_ack_topo.pcs[1].fault_pump = true;
    g_fault_ack_topo.pcs[2].id = 3u;
    g_fault_ack_topo.pcs[2].online = true;
    strcpy(g_fault_ack_topo.pcs[2].serial, "not-a-serial");
    g_fault_ack_topo.pcs[2].fault_flow = true;
    g_fault_ack_topo.net_vc_count = 2u;
    g_fault_ack_topo.net_vcs[0].online = true;
    strcpy(g_fault_ack_topo.net_vcs[0].serial, "9");
    g_fault_ack_topo.net_vcs[0].fault_valve = true;
    g_fault_ack_topo.net_vcs[1].online = true;
    strcpy(g_fault_ack_topo.net_vcs[1].serial, "10");

    uint8_t out[8192];
    size_t n = request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"bus\""));

    n = get_fault_acks(out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_INT(2, count_substr((char *)out, "\"acked_us\":"));
    /* Offline PC8 and the current VC9 fault are retained. */
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"8\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"code\":\"pump\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"9\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"code\":\"valve\""));
    /* Proven-absent WC/PC7/VC10 acks were pruned. */
    TEST_ASSERT_NULL(strstr((char *)out, "\"code\":\"rs485\""));
    TEST_ASSERT_NULL(strstr((char *)out, "\"code\":\"leak\""));
    TEST_ASSERT_NULL(strstr((char *)out, "\"code\":\"temp_sensor\""));

    /* PC8 becomes known-online; its absent fault is now pruned. */
    g_fault_ack_topo.pcs[1].online = true;
    g_fault_ack_topo.pcs[1].fault_pump = false;
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    n = get_fault_acks(out, sizeof(out));
    TEST_ASSERT_EQUAL_INT(1, count_substr((char *)out, "\"acked_us\":"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"9\""));

    /* A malformed/offline device is never reported, so its ack survives. */
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_fault_ack(&g_fault_ack_store,
            IRR_OPERATION_FAULT_SOURCE_PC, 3u, "flow", 4u, 1006));
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    n = get_fault_acks(out, sizeof(out));
    TEST_ASSERT_EQUAL_INT(2, count_substr((char *)out, "\"acked_us\":"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"3\""));
    irr_wc_api_set_world_source(NULL);
}

static void test_fault_ack_api_unready_is_503(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    irr_operation_store_init(&g_fault_ack_store, &g_fault_ack_media, 0u,
        FAULT_ACK_REGION);
    TEST_ASSERT_FALSE(g_fault_ack_store.ready);
    fault_ack_source_register();
    uint8_t out[4096];
    size_t n = get_fault_acks(out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    n = post_json("/api/v1/diagnostics/fault-acks/ack",
        "{\"source\":\"wc\",\"code\":\"rs485\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    irr_wc_api_set_world_source(NULL);
}

/* Known defects, not requirements: move durable observation out of GET and
 * retain unknown device presence until qualified evidence proves a clear. */
static void test_known_defect_network_get_false_clears_offline_presence(void)
{
    g_network_characterization_cleanup = true;
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    g_fault_ack_topo.pc_count = 1u;
    g_fault_ack_topo.pcs[0].online = true;
    strcpy(g_fault_ack_topo.pcs[0].serial, "7");
    g_fault_ack_topo.pcs[0].fault_pump = true;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_fault_ack(&g_fault_ack_store,
            IRR_OPERATION_FAULT_SOURCE_PC, 7u, "pump", 4u, 1000));
    uint8_t out[8192];
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(1u, g_fault_ack_store.fault_presence_count);
    TEST_ASSERT_EQUAL_UINT32(2u, g_fault_ack_store.event_count);
    g_fault_ack_topo.pcs[0].online = false;
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(0u, g_fault_ack_store.fault_presence_count);
    TEST_ASSERT_EQUAL_UINT32(3u, g_fault_ack_store.event_count);
    TEST_ASSERT_EQUAL_UINT32(1u, g_fault_ack_store.fault_ack_count);
    irr_operation_store_t cold;
    irr_operation_store_init(&cold, &g_fault_ack_media, 0u, FAULT_ACK_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&cold));
    TEST_ASSERT_EQUAL_UINT32(0u, cold.fault_presence_count);
    TEST_ASSERT_EQUAL_UINT32(3u, cold.event_count);
    TEST_ASSERT_EQUAL_UINT32(1u, cold.fault_ack_count);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_FAULT_RAISED, cold.events[1].event_type);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_FAULT_CLEARED, cold.events[2].event_type);
    g_fault_ack_topo.pcs[0].online = true;
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(1u, g_fault_ack_store.fault_presence_count);
    TEST_ASSERT_EQUAL_UINT32(4u, g_fault_ack_store.event_count);
    g_fault_ack_topo.pcs[0].fault_pump = false;
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(0u, g_fault_ack_store.fault_ack_count);
    irr_operation_store_init(&cold, &g_fault_ack_media, 0u, FAULT_ACK_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&cold));
    TEST_ASSERT_EQUAL_UINT32(0u, cold.fault_ack_count);
    TEST_ASSERT_EQUAL_UINT32(5u, cold.event_count);
}

static void assert_original_vc_presence(const irr_operation_store_t *store)
{
    TEST_ASSERT_EQUAL_UINT32(32u, store->fault_presence_count);
    for (uint32_t serial = 1u; serial <= 32u; ++serial) {
        unsigned matches = 0u;
        for (uint32_t i = 0u; i < store->fault_presence_count; ++i) {
            const irr_operation_fault_presence_t *p = &store->fault_presence[i];
            if (p->source == IRR_OPERATION_FAULT_SOURCE_VC && p->serial == serial &&
                p->code_len == 5u && memcmp(p->code, "valve", 5u) == 0) ++matches;
        }
        TEST_ASSERT_EQUAL_UINT32(1u, matches);
    }
}

/* Known defect: overflow and a full replacement silently discard lifecycle
 * updates on GET. Follow-up should make capacity handling observable and safe. */
static void test_known_defect_network_get_capacity_overflow_and_replacement(void)
{
    g_network_characterization_cleanup = true;
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    g_fault_ack_topo.net_vc_count = 32u;
    for (unsigned i = 0u; i < 32u; ++i) {
        g_fault_ack_topo.net_vcs[i].online = true;
        snprintf(g_fault_ack_topo.net_vcs[i].serial,
            sizeof(g_fault_ack_topo.net_vcs[i].serial), "%u", i + 1u);
        g_fault_ack_topo.net_vcs[i].fault_valve = true;
    }
    uint8_t out[32768];
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(32u, g_fault_ack_store.fault_presence_count);
    TEST_ASSERT_EQUAL_UINT32(32u, g_fault_ack_store.event_count);
    assert_original_vc_presence(&g_fault_ack_store);
    g_fault_ack_topo.wc_fault_rs485 = true;
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(32u, g_fault_ack_store.fault_presence_count);
    TEST_ASSERT_EQUAL_UINT32(32u, g_fault_ack_store.event_count);
    assert_original_vc_presence(&g_fault_ack_store);
    g_fault_ack_topo.net_vcs[0].fault_valve = false;
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(32u, g_fault_ack_store.fault_presence_count);
    TEST_ASSERT_EQUAL_UINT32(32u, g_fault_ack_store.event_count);
    assert_original_vc_presence(&g_fault_ack_store);
    irr_operation_store_t cold;
    irr_operation_store_init(&cold, &g_fault_ack_media, 0u, FAULT_ACK_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&cold));
    TEST_ASSERT_EQUAL_UINT32(32u, cold.event_count);
    assert_original_vc_presence(&cold);
}

/* Known defect: GET hides a failed durable write. Follow-up should separate
 * observation from reads and surface/reconcile partial failures explicitly. */
static void test_known_defect_network_get_write_failure_and_recovery(void)
{
    g_network_characterization_cleanup = true;
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_fault_ack(&g_fault_ack_store,
            IRR_OPERATION_FAULT_SOURCE_PC, 7u, "pump", 4u, 1000));
    g_fault_ack_topo.wc_fault_rs485 = true;
    g_fault_ack_media.fault.fail_write_off = g_fault_ack_store.journal.head;
    uint8_t out[8192];
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_FALSE(g_fault_ack_store.ready);
    irr_fault_reset(&g_fault_ack_media.fault);
    irr_operation_store_init(&g_fault_ack_store, &g_fault_ack_media, 0u, FAULT_ACK_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&g_fault_ack_store));
    TEST_ASSERT_EQUAL_UINT32(1u, g_fault_ack_store.fault_ack_count);
    TEST_ASSERT_EQUAL_UINT32(1u, g_fault_ack_store.event_count);
    TEST_ASSERT_EQUAL_UINT32(0u, g_fault_ack_store.fault_presence_count);
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(1u, g_fault_ack_store.fault_presence_count);
    TEST_ASSERT_EQUAL_UINT32(2u, g_fault_ack_store.event_count);
}

/* Known defect: a single GET can persist only a prefix of its transitions and
 * still return success. Follow-up must reconcile and expose partial failure. */
static void test_known_defect_network_get_partial_transition_recovery(void)
{
    g_network_characterization_cleanup = true;
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    uint8_t out[8192];
    g_fault_ack_topo.wc_fault_rs485 = true;
    uint32_t start = g_fault_ack_store.journal.head;
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(1u, g_fault_ack_store.event_count);
    uint32_t first_frame = g_fault_ack_store.journal.head - start;
    TEST_ASSERT_TRUE(first_frame > 0u);

    fault_ack_store_reset();
    g_fault_ack_topo.wc_fault_rs485 = true;
    g_fault_ack_topo.wc_fault_oled = true;
    g_fault_ack_media.fault.fail_write_off = g_fault_ack_store.journal.head + first_frame;
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_FALSE(g_fault_ack_store.ready);
    TEST_ASSERT_EQUAL_UINT32(1u, g_fault_ack_media.fault.faults);
    irr_fault_reset(&g_fault_ack_media.fault);
    irr_operation_store_init(&g_fault_ack_store, &g_fault_ack_media, 0u, FAULT_ACK_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&g_fault_ack_store));
    TEST_ASSERT_TRUE(g_fault_ack_store.ready);
    TEST_ASSERT_EQUAL_UINT32(1u, g_fault_ack_store.event_count);
    TEST_ASSERT_EQUAL_UINT32(1u, g_fault_ack_store.fault_presence_count);
    TEST_ASSERT_EQUAL_MEMORY("rs485", g_fault_ack_store.fault_presence[0].code, 5u);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_FAULT_RAISED, g_fault_ack_store.events[0].event_type);
    (void)request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(2u, g_fault_ack_store.event_count);
    TEST_ASSERT_EQUAL_UINT32(2u, g_fault_ack_store.fault_presence_count);
    TEST_ASSERT_EQUAL_MEMORY("oled", g_fault_ack_store.fault_presence[1].code, 4u);
    irr_operation_store_t cold;
    irr_operation_store_init(&cold, &g_fault_ack_media, 0u, FAULT_ACK_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&cold));
    TEST_ASSERT_EQUAL_UINT32(2u, cold.event_count);
    TEST_ASSERT_EQUAL_UINT32(2u, cold.fault_presence_count);
}

/* ---- WUI-13 per-sensor soil calibration -------------------------------- */

static void soil_calibration_store_unready(void)
{
    memset(g_fault_ack_backing, 0xFF, sizeof(g_fault_ack_backing));
    irr_media_init(&g_fault_ack_media, IRR_MEDIA_FRAM, g_fault_ack_backing,
                   sizeof(g_fault_ack_backing), 1u);
    irr_fault_reset(&g_fault_ack_media.fault);
    irr_operation_store_init(&g_fault_ack_store, &g_fault_ack_media, 0u,
        FAULT_ACK_REGION);
}

static void test_soil_calibration_api_unattached_and_unready_are_503(void)
{
    irr_wc_api_init();
    irr_wc_api_set_world_source(NULL);
    uint8_t out[4096];
    size_t n = get_soil_calibrations(out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
        "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"0\"}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));

    soil_calibration_store_unready();
    TEST_ASSERT_FALSE(g_fault_ack_store.ready);
    soil_calibration_source_register();
    n = get_soil_calibrations(out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
        "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"0\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    irr_wc_api_set_world_source(NULL);
}

static void test_soil_calibration_api_requires_known_sensor(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    soil_calibration_source_register_without_known();
    uint8_t out[4096];
    uint32_t head = g_fault_ack_store.journal.head;

    size_t n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
        "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"0\"}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    TEST_ASSERT_EQUAL_UINT32(head, g_fault_ack_store.journal.head);
    TEST_ASSERT_EQUAL_UINT32(0u, g_fault_ack_store.soil_calibration_count);

    n = get_soil_calibrations(out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"calibrations\":[]"));
    irr_wc_api_set_world_source(NULL);
}

static void test_soil_calibration_api_rejects_unknown_sensor_without_append(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    soil_calibration_source_register();
    uint8_t before[4096], after[4096], out[4096];
    uint32_t head = g_fault_ack_store.journal.head;

    /* Unknown VC-like serial is rejected with a typed error before any append. */
    size_t n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"42\",\"dry_permille\":\"200\","
        "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"0\"}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "unknown_soil_sensor"));
    TEST_ASSERT_EQUAL_UINT32(head, g_fault_ack_store.journal.head);
    TEST_ASSERT_EQUAL_UINT32(0u, g_fault_ack_store.soil_calibration_count);

    /* Zero fails strict body validation and still never appends. */
    n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"0\",\"dry_permille\":\"200\","
        "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"0\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
    TEST_ASSERT_EQUAL_UINT32(head, g_fault_ack_store.journal.head);

    /* A PC/foreign serial never qualifies as an own-VC soil sensor. */
    n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"2147483649\",\"dry_permille\":\"200\","
        "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"0\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "unknown_soil_sensor"));
    TEST_ASSERT_EQUAL_UINT32(head, g_fault_ack_store.journal.head);

    /* Known serial still captures normally. */
    n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
        "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"-50\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":\"1\""));

    size_t before_len = get_soil_calibrations(before, sizeof(before));
    head = g_fault_ack_store.journal.head;

    /* A later unknown capture leaves the list and revision untouched. */
    n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"42\",\"dry_permille\":\"100\","
        "\"wet_permille\":\"900\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"0\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "unknown_soil_sensor"));
    TEST_ASSERT_EQUAL_UINT32(head, g_fault_ack_store.journal.head);

    size_t after_len = get_soil_calibrations(after, sizeof(after));
    TEST_ASSERT_EQUAL_size_t(before_len, after_len);
    TEST_ASSERT_EQUAL_STRING((char *)before, (char *)after);
    TEST_ASSERT_NOT_NULL(strstr((char *)after, "\"sensor_serial\":\"7\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)after, "\"revision\":\"1\""));
    TEST_ASSERT_NULL(strstr((char *)after, "\"sensor_serial\":\"42\""));
    irr_wc_api_set_world_source(NULL);
}

static void test_soil_calibration_api_strict_rejections(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    soil_calibration_source_register();
    uint8_t out[4096];
    uint32_t head = g_fault_ack_store.journal.head;

    static const char *const bad[] = {
        "{}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
            "\"gain_permille\":\"1000\",\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"0\",\"extra\":\"1\"}",
        "{\"sensor_serial\":\"7\",\"sensor_serial\":\"8\","
            "\"dry_permille\":\"200\",\"wet_permille\":\"800\","
            "\"gain_permille\":\"1000\",\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"20\\0\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":200,"
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"0\",\"dry_permille\":\"200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"07\",\"dry_permille\":\"200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"-7\",\"dry_permille\":\"200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"800\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"1001\","
            "\"wet_permille\":\"2000\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"0\","
            "\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"4001\","
            "\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"-1001\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"1001\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"+1\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"-0\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"0200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"0\"}",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
            "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
            "\"offset_permille\":\"0\"}x",
        "{\"sensor_serial\":",
    };
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        size_t n = post_json("/api/v1/config/soil-calibrations", bad[i], out,
                             sizeof(out));
        TEST_ASSERT_TRUE(n > 0u);
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
        TEST_ASSERT_EQUAL_UINT32(head, g_fault_ack_store.journal.head);
    }

    char oversized[321];
    oversized[0] = '{';
    memset(oversized + 1, ' ', 300u);
    oversized[301] = '}';
    oversized[302] = '\0';
    size_t n = post_json("/api/v1/config/soil-calibrations", oversized, out,
                         sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
    TEST_ASSERT_EQUAL_UINT32(head, g_fault_ack_store.journal.head);
    irr_wc_api_set_world_source(NULL);
}

static void test_soil_calibration_api_success_unchanged_and_list(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    soil_calibration_source_register();
    uint8_t out[4096];

    size_t n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
        "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"-50\"}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"sensor_serial\":\"7\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":\"1\""));
    TEST_ASSERT_NULL(strstr((char *)out, "unchanged"));
    uint32_t head = g_fault_ack_store.journal.head;

    n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
        "\"wet_permille\":\"800\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"-50\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":\"1\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unchanged\":true"));
    TEST_ASSERT_EQUAL_UINT32(head, g_fault_ack_store.journal.head);

    n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"7\",\"dry_permille\":\"200\","
        "\"wet_permille\":\"850\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"-50\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":\"2\""));
    TEST_ASSERT_NULL(strstr((char *)out, "unchanged"));

    n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"9\",\"dry_permille\":\"100\","
        "\"wet_permille\":\"900\",\"gain_permille\":\"2000\","
        "\"offset_permille\":\"25\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"sensor_serial\":\"9\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":\"1\""));

    n = get_soil_calibrations(out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"calibrations\":["));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"sensor_serial\":\"7\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"sensor_serial\":\"9\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"dry_permille\":200"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"wet_permille\":850"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"gain_permille\":1000"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"offset_permille\":-50"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":\"2\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"captured_us\":\"1000\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source\":\"operator\""));
    /* Serial-ordered: sensor 7 precedes sensor 9. */
    TEST_ASSERT_TRUE(strstr((char *)out, "\"sensor_serial\":\"7\"") <
                     strstr((char *)out, "\"sensor_serial\":\"9\""));

    /* The API never grants authority or mutates operation identifiers. */
    TEST_ASSERT_EQUAL_UINT32(0u, g_fault_ack_store.active_count);
    TEST_ASSERT_EQUAL_UINT64(1u, g_fault_ack_store.next_id);
    irr_wc_api_set_world_source(NULL);
}

static void test_soil_calibration_api_full_is_503(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    soil_calibration_source_register();
    for (uint32_t i = 1u; i <= IRR_OPERATION_STORE_CALIBRATION_CAPACITY; ++i) {
        irr_operation_calibration_t record;
        bool unchanged = false;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_capture_soil_calibration(&g_fault_ack_store, i,
                100u, 900u, 1000u, 0, g_fault_ack_now, &record, &unchanged));
    }
    uint32_t head = g_fault_ack_store.journal.head;
    uint8_t out[4096];
    size_t n = post_json("/api/v1/config/soil-calibrations",
        "{\"sensor_serial\":\"99\",\"dry_permille\":\"100\","
        "\"wet_permille\":\"900\",\"gain_permille\":\"1000\","
        "\"offset_permille\":\"0\"}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    TEST_ASSERT_EQUAL_UINT32(head, g_fault_ack_store.journal.head);
    irr_wc_api_set_world_source(NULL);
}

/* ---- owner zone JSON: soil calibration reference ----------------------- */

static irr_config_service_t g_owner_config;
static irr_config_snapshot_t g_owner_staging;
static uint8_t g_owner_config_bytes[16384];
static irr_media_t g_owner_config_media;

static bool owner_config_validate(void *ctx, const irr_config_zone_t *zone)
{
    (void)ctx; (void)zone; return true;
}
static bool owner_config_prepare(void *ctx, const irr_config_zone_t *old_zone,
                                  const irr_config_zone_t *new_zone)
{
    (void)ctx; (void)old_zone; (void)new_zone; return true;
}
static bool owner_config_snapshot(void *ctx, irr_config_snapshot_t *out,
                                  uint64_t *effective)
{
    (void)ctx;
    *effective = g_owner_config.snapshot.revision;
    return irr_config_service_snapshot(&g_owner_config, out);
}
static irr_config_status_t owner_config_upsert(void *ctx,
    const irr_config_zone_t *zone, uint64_t expected, uint64_t *id,
    uint64_t *revision)
{
    (void)ctx;
    return irr_config_service_upsert(&g_owner_config, zone, expected, id,
                                     revision);
}
static irr_config_status_t owner_config_remove(void *ctx, uint64_t id,
    uint64_t expected, uint64_t *revision)
{
    (void)ctx;
    return irr_config_service_delete(&g_owner_config, id, expected, revision);
}
static irr_config_status_t owner_config_import_validate(void *ctx,
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected,
    irr_config_import_validation_t *out)
{
    (void)ctx;
    return irr_config_import_validate(&g_owner_config, zones, count, expected,
                                      out);
}
static irr_config_status_t owner_config_import_commit(void *ctx,
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected,
    uint64_t *revision)
{
    (void)ctx;
    return irr_config_service_import_commit(&g_owner_config, zones, count,
                                            expected, revision);
}
static void owner_config_source_register(void)
{
    memset(g_owner_config_bytes, 0xff, sizeof(g_owner_config_bytes));
    irr_media_init(&g_owner_config_media, IRR_MEDIA_FRAM, g_owner_config_bytes,
                   sizeof(g_owner_config_bytes), 1);
    irr_config_service_init(&g_owner_config, &g_owner_config_media, 0,
        sizeof(g_owner_config_bytes), owner_config_validate,
        owner_config_prepare, NULL);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
        irr_config_service_recover(&g_owner_config, &g_owner_staging));
    irr_wc_configuration_source_t source;
    memset(&source, 0, sizeof(source));
    source.snapshot = owner_config_snapshot;
    source.upsert = owner_config_upsert;
    source.remove = owner_config_remove;
    source.import_validate = owner_config_import_validate;
    source.import_commit = owner_config_import_commit;
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
}

static void test_owner_zone_soil_calibration_revision_json(void)
{
    owner_config_source_register();
    uint8_t out[4096];
    const char *zone =
        "\"zone\":{\"id\":\"0\",\"pc_serial\":1,\"vc_serial\":0,"
        "\"soil_serial\":0,\"outlet\":0,\"plant_count\":1,\"network\":1,"
        "\"policy\":0,\"basis\":0,\"soil_calibration_revision\":\"0\"}";
    char body[512];
    snprintf(body, sizeof(body), "{\"expected_revision\":\"0\",%s}", zone);
    size_t n = post_json("/api/v1/config/owner/zones", body, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200"));
    n = request("GET /api/v1/config/owner/zones HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"soil_calibration_revision\":\"0\""));
    /* UINT32_MAX is not a valid reference and is rejected before any write. */
    snprintf(body, sizeof(body),
        "{\"expected_revision\":\"1\",\"zone\":{\"id\":\"1\",\"pc_serial\":1,"
        "\"vc_serial\":0,\"soil_serial\":0,\"outlet\":0,\"plant_count\":1,"
        "\"network\":1,\"policy\":0,\"basis\":0,"
        "\"soil_calibration_revision\":\"4294967295\"}}");
    n = post_json("/api/v1/config/owner/zones", body, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_EQUAL_UINT64(1u, g_owner_config.snapshot.revision);
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(NULL));
}

static void test_owner_zone_campaign_max_elapsed_json(void)
{
    owner_config_source_register();
    uint8_t out[8192];
    const char *zone =
        "\"zone\":{\"id\":\"0\",\"pc_serial\":1,\"vc_serial\":7,"
        "\"soil_serial\":7,\"outlet\":0,\"plant_count\":1,\"network\":2,"
        "\"policy\":2,\"basis\":0,\"dose_ul\":\"10\",\"volume_limit_ul\":\"100\","
        "\"max_runtime_us\":\"10000\",\"recurrence\":{\"kind\":1,"
        "\"weekday_mask\":0,\"n_days\":0,\"day_of_month\":0,"
        "\"anchor_epoch\":\"0\",\"hour\":7,\"minute\":0,\"window_minutes\":30},"
        "\"moisture\":{\"daily_cap_ul\":\"500\",\"campaign_cap_ul\":\"200\","
        "\"dry_threshold_permille\":200,\"wet_threshold_permille\":400,"
        "\"soak_minutes\":5,\"max_sample_age_us\":\"1000\","
        "\"sensor_warmup_us\":\"10\",\"max_campaign_doses\":3,"
        "\"campaign_max_elapsed_s\":\"3600\"}}";
    char body[1024];
    snprintf(body, sizeof(body), "{\"expected_revision\":\"0\",%s}", zone);
    size_t n = post_json("/api/v1/config/owner/zones", body, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200"));
    n = request("GET /api/v1/config/owner/zones HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"campaign_max_elapsed_s\":\"3600\""));
    n = request("GET /api/v1/config/owner/export HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"campaign_max_elapsed_s\":\"3600\""));
    /* A cap below the configured soak is rejected before any write. */
    snprintf(body, sizeof(body),
        "{\"expected_revision\":\"1\",\"zone\":{\"id\":\"1\",\"pc_serial\":1,"
        "\"vc_serial\":7,\"soil_serial\":7,\"outlet\":0,\"plant_count\":1,"
        "\"network\":2,\"policy\":2,\"basis\":0,\"dose_ul\":\"10\","
        "\"volume_limit_ul\":\"100\",\"max_runtime_us\":\"10000\","
        "\"recurrence\":{\"kind\":1,\"weekday_mask\":0,\"n_days\":0,"
        "\"day_of_month\":0,\"anchor_epoch\":\"0\",\"hour\":7,\"minute\":0,"
        "\"window_minutes\":30},\"moisture\":{\"daily_cap_ul\":\"500\","
        "\"campaign_cap_ul\":\"200\",\"dry_threshold_permille\":200,"
        "\"wet_threshold_permille\":400,\"soak_minutes\":5,"
        "\"max_sample_age_us\":\"1000\",\"sensor_warmup_us\":\"10\","
        "\"max_campaign_doses\":3,\"campaign_max_elapsed_s\":\"299\"}}");
    n = post_json("/api/v1/config/owner/zones", body, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
    TEST_ASSERT_EQUAL_UINT64(1u, g_owner_config.snapshot.revision);
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(NULL));
}

/* ---- WUI-20 canonical history/events endpoint -------------------------- */
static size_t get_history_events(const char *query, uint8_t *out, size_t cap)
{
    char line[256];
    snprintf(line, sizeof(line),
        "GET /api/v1/history/events%s HTTP/1.1\r\nHost: x\r\n\r\n",
        query != NULL ? query : "");
    return request(line, out, cap);
}

static irr_operation_store_status_t append_terminal_event(
    irr_operation_store_t *store, uint64_t link, uint64_t volume_ul,
    irr_time_us now_us)
{
    return irr_operation_store_event_append_volume(store,
        IRR_OPERATION_EVENT_OPERATION_TERMINAL,
        IRR_OPERATION_EVENT_SEVERITY_UNKNOWN, IRR_OPERATION_FAULT_SOURCE_OWNER,
        0u, "completed", 9u, link, volume_ul, now_us, NULL);
}

static size_t get_history_usage_canonical(const char *query, uint8_t *out,
                                          size_t cap)
{
    char line[256];
    snprintf(line, sizeof(line),
        "GET /api/v1/history/usage/canonical%s HTTP/1.1\r\nHost: x\r\n\r\n",
        query != NULL ? query : "");
    return request(line, out, cap);
}

static void test_history_events_unattached_and_unready_are_503(void)
{
    irr_wc_api_init();
    irr_wc_api_set_world_source(NULL);
    uint8_t out[4096];
    size_t n = get_history_events(NULL, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));

    fault_ack_store_reset();
    irr_operation_store_init(&g_fault_ack_store, &g_fault_ack_media, 0u,
        FAULT_ACK_REGION);
    TEST_ASSERT_FALSE(g_fault_ack_store.ready);
    fault_ack_source_register();
    n = get_history_events("?limit=1", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    irr_wc_api_set_world_source(NULL);
}

static void test_history_events_strict_parsing_and_paging(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_event_append(&g_fault_ack_store,
            IRR_OPERATION_EVENT_FAULT_ACKNOWLEDGED,
            IRR_OPERATION_EVENT_SEVERITY_INFO, IRR_OPERATION_FAULT_SOURCE_WC, 0u,
            "rs485", 5u, 50, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_event_append(&g_fault_ack_store,
            IRR_OPERATION_EVENT_FAULT_ACKNOWLEDGED,
            IRR_OPERATION_EVENT_SEVERITY_WARNING, IRR_OPERATION_FAULT_SOURCE_PC, 7u,
            "first", 5u, 100, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_event_append(&g_fault_ack_store,
            IRR_OPERATION_EVENT_FAULT_ACKNOWLEDGED,
            IRR_OPERATION_EVENT_SEVERITY_ERROR, IRR_OPERATION_FAULT_SOURCE_PC, 7u,
            "second", 6u, 200, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_event_append(&g_fault_ack_store,
            IRR_OPERATION_EVENT_FAULT_ACKNOWLEDGED,
            IRR_OPERATION_EVENT_SEVERITY_CRITICAL, IRR_OPERATION_FAULT_SOURCE_VC, 9u,
            "third", 5u, 300, NULL));

    uint8_t out[8192];
    size_t n = get_history_events("?limit=2", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"event_id\":\"4\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"event_id\":\"3\""));
    TEST_ASSERT_NULL(strstr((char *)out, "\"event_id\":\"2\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"event_type\":\"fault_acknowledged\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"severity\":\"critical\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source\":\"vc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"9\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"code\":\"third\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"time_us\":\"300\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"time_basis\":\"owner_monotonic_us_not_utc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_cursor\":\"3\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"retained\":4"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));

    /* The cursor resumes strictly older; WC entries omit serial. */
    n = get_history_events("?limit=2&cursor=3", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"event_id\":\"2\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"event_id\":\"1\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"code\":\"rs485\""));
    TEST_ASSERT_NULL(strstr((char *)out, "\"source\":\"wc\",\"serial\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_cursor\":null"));

    /* An explicit cursor of zero means strictly older than zero: empty. */
    n = get_history_events("?cursor=0", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"entries\":[]"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"next_cursor\":null"));

    static const char *const bad[] = {
        "?limit=0", "?limit=33", "?limit=", "?limit=-1", "?limit=1.5",
        "?limit=abc", "?limit=18446744073709551616",
        "?cursor=", "?cursor=-1", "?cursor=1.5", "?cursor=abc",
        "?cursor=18446744073709551616",
        "?limit=1&limit=2", "?cursor=1&cursor=2", "?foo=1",
        "?limit=1&foo=2",
    };
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        n = get_history_events(bad[i], out, sizeof(out));
        TEST_ASSERT_TRUE(n > 0u);
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
    }
    irr_wc_api_set_world_source(NULL);
}

static void test_history_events_observation_and_offline_exclusion(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();

    g_fault_ack_topo.wc_fault_rs485 = true;
    g_fault_ack_topo.pc_count = 3u;
    g_fault_ack_topo.pcs[0].online = true;
    strcpy(g_fault_ack_topo.pcs[0].serial, "7");
    g_fault_ack_topo.pcs[0].fault_pump = true;
    g_fault_ack_topo.pcs[1].online = false;
    strcpy(g_fault_ack_topo.pcs[1].serial, "8");
    g_fault_ack_topo.pcs[1].fault_leak = true;
    g_fault_ack_topo.pcs[2].online = true;
    strcpy(g_fault_ack_topo.pcs[2].serial, "not-a-serial");
    g_fault_ack_topo.pcs[2].fault_flow = true;
    g_fault_ack_topo.net_vc_count = 1u;
    g_fault_ack_topo.net_vcs[0].online = true;
    strcpy(g_fault_ack_topo.net_vcs[0].serial, "9");
    g_fault_ack_topo.net_vcs[0].fault_valve = true;

    uint8_t out[8192];
    size_t n = request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(3u, g_fault_ack_store.fault_presence_count);
    TEST_ASSERT_EQUAL_UINT32(3u, g_fault_ack_store.event_count);

    /* Offline and malformed devices never enter presence or emit events. */
    for (uint32_t i = 0u; i < g_fault_ack_store.fault_presence_count; ++i) {
        const irr_operation_fault_presence_t *p =
            &g_fault_ack_store.fault_presence[i];
        TEST_ASSERT_FALSE(p->serial == 8u);
        TEST_ASSERT_FALSE(p->code_len == 4u && memcmp(p->code, "flow", 4u) == 0);
    }

    /* Clearing WC and PC7 faults emits exactly two cleared transitions. */
    g_fault_ack_topo.wc_fault_rs485 = false;
    g_fault_ack_topo.pcs[0].fault_pump = false;
    n = request("GET /api/v1/network HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(1u, g_fault_ack_store.fault_presence_count);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_FAULT_SOURCE_VC,
        g_fault_ack_store.fault_presence[0].source);
    TEST_ASSERT_EQUAL_UINT32(5u, g_fault_ack_store.event_count);

    irr_operation_store_event_t events[8];
    size_t count = 0u, retained = 0u;
    uint64_t next = 0u;
    bool truncated = false;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_event_list(&g_fault_ack_store, false, 0u, 8u, events,
            8u, &count, &next, &retained, &truncated));
    TEST_ASSERT_EQUAL_UINT32(5u, count);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_FAULT_CLEARED, events[0].event_type);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_FAULT_CLEARED, events[1].event_type);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_FAULT_RAISED, events[2].event_type);
    irr_wc_api_set_world_source(NULL);
}

static void test_history_events_ack_emission(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    uint8_t out[8192];
    size_t n = post_json("/api/v1/diagnostics/fault-acks/ack",
        "{\"source\":\"pc\",\"serial\":\"7\",\"code\":\"pump\"}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));

    n = get_history_events("?limit=4", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"event_type\":\"fault_acknowledged\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"severity\":\"unknown\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source\":\"pc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"7\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"code\":\"pump\""));

    /* The ack and its event survive a fresh store. */
    irr_operation_store_t cold;
    irr_operation_store_init(&cold, &g_fault_ack_media, 0u, FAULT_ACK_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&cold));
    TEST_ASSERT_TRUE(cold.ready);
    TEST_ASSERT_EQUAL_UINT32(1u, cold.event_count);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_FAULT_ACKNOWLEDGED,
        cold.events[0].event_type);
    irr_wc_api_set_world_source(NULL);
}

static void test_history_events_owner_links_and_source(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_event_append_linked(&g_fault_ack_store,
            IRR_OPERATION_EVENT_OPERATION_ADMITTED,
            IRR_OPERATION_EVENT_SEVERITY_UNKNOWN, IRR_OPERATION_FAULT_SOURCE_OWNER,
            0u, "accepted", 8u, 42u, 400, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_event_append_linked(&g_fault_ack_store,
            IRR_OPERATION_EVENT_CONFIG_COMMITTED,
            IRR_OPERATION_EVENT_SEVERITY_UNKNOWN, IRR_OPERATION_FAULT_SOURCE_OWNER,
            0u, "import", 6u, 7u, 500, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        append_terminal_event(&g_fault_ack_store, 42u, 1234u, 450));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_event_append(&g_fault_ack_store,
            IRR_OPERATION_EVENT_FAULT_ACKNOWLEDGED,
            IRR_OPERATION_EVENT_SEVERITY_UNKNOWN, IRR_OPERATION_FAULT_SOURCE_PC,
            7u, "pump", 4u, 600, NULL));

    uint8_t out[8192];
    size_t n = get_history_events("?limit=4", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"event_type\":\"config_committed\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"source\":\"owner\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"link\":\"7\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"link_kind\":\"revision\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"event_type\":\"operation_terminal\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"link\":\"42\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_ul\":\"1234\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_basis\":\"common_meter\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"event_type\":\"operation_admitted\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"link_kind\":\"operation\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"event_type\":\"fault_acknowledged\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"link\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"link_kind\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_ul\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_basis\":null"));
    irr_wc_api_set_world_source(NULL);
}

/* ---- WUI-20 retained canonical usage endpoint -------------------------- */

static void test_history_usage_canonical_unattached_and_unready_are_503(void)
{
    irr_wc_api_init();
    irr_wc_api_set_world_source(NULL);
    uint8_t out[4096];
    size_t n = get_history_usage_canonical(NULL, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));

    fault_ack_store_reset();
    irr_operation_store_init(&g_fault_ack_store, &g_fault_ack_media, 0u,
        FAULT_ACK_REGION);
    TEST_ASSERT_FALSE(g_fault_ack_store.ready);
    fault_ack_source_register();
    n = get_history_usage_canonical("?start=1", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    irr_wc_api_set_world_source(NULL);
}

static void test_history_usage_canonical_empty_and_strict_queries(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    uint8_t out[8192];
    size_t n = get_history_usage_canonical(NULL, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_ul\":\"0\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"qualified_operations\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"zero_operations\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_operations\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"retained_events\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out,
        "\"time_basis\":\"owner_monotonic_us_not_utc\""));

    n = get_history_usage_canonical("?start=0&end=0", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_ul\":\"0\""));

    static const char *const bad[] = {
        "?start=", "?end=", "?start=01", "?end=01", "?start=+1", "?start=-1",
        "?start=1.5", "?start=abc", "?start=9223372036854775808",
        "?end=9223372036854775808", "?start=1&start=2", "?end=1&end=2",
        "?foo=1", "?start=1&foo=2", "?start=2&end=1", "?start=1&",
    };
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        n = get_history_usage_canonical(bad[i], out, sizeof(out));
        TEST_ASSERT_TRUE(n > 0u);
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "400 Bad Request"));
    }
    irr_wc_api_set_world_source(NULL);
}

static void test_history_usage_canonical_dedupe_range_and_classes(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        append_terminal_event(&g_fault_ack_store, 10u, 1000u, 100));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_event_append(&g_fault_ack_store,
            IRR_OPERATION_EVENT_FAULT_ACKNOWLEDGED,
            IRR_OPERATION_EVENT_SEVERITY_UNKNOWN, IRR_OPERATION_FAULT_SOURCE_WC,
            0u, "rs485", 5u, 150, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        append_terminal_event(&g_fault_ack_store, 11u, 0u, 200));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        append_terminal_event(&g_fault_ack_store, 12u,
            IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN, 300));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        append_terminal_event(&g_fault_ack_store, 13u, 2000u, 400));
    /* A repeated terminal for one operation ID never contributes twice. */
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        append_terminal_event(&g_fault_ack_store, 10u, 1000u, 150));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        append_terminal_event(&g_fault_ack_store, 14u, 3000u, 500));

    uint8_t out[8192];
    size_t n = get_history_usage_canonical(NULL, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_ul\":\"6000\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"qualified_operations\":4"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"zero_operations\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_operations\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"retained_events\":7"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":false"));

    /* Half-open [200,500): 200 included, 500 excluded; duplicate at 150 out. */
    n = get_history_usage_canonical("?start=200&end=500", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_ul\":\"2000\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"qualified_operations\":2"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"zero_operations\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_operations\":1"));

    /* end is exclusive: time 150 itself is outside [0,150). */
    n = get_history_usage_canonical("?end=150", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_ul\":\"1000\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"qualified_operations\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_operations\":0"));
    irr_wc_api_set_world_source(NULL);
}

static void test_history_usage_canonical_overflow_is_500(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        append_terminal_event(&g_fault_ack_store, 20u, UINT64_MAX - 1u, 100));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        append_terminal_event(&g_fault_ack_store, 21u, 2u, 200));
    uint8_t out[8192];
    size_t n = get_history_usage_canonical(NULL, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "500 Internal Server Error"));
    irr_wc_api_set_world_source(NULL);
}

static void test_history_usage_canonical_truncated_ring(void)
{
    irr_wc_api_init();
    fault_ack_store_reset();
    fault_ack_source_register();
    for (uint64_t i = 1u; i <= IRR_OPERATION_STORE_EVENT_CAPACITY + 1u; ++i) {
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            append_terminal_event(&g_fault_ack_store, i, 1u, (irr_time_us)i));
    }
    TEST_ASSERT_TRUE(g_fault_ack_store.event_truncated);
    uint8_t out[8192];
    size_t n = get_history_usage_canonical(NULL, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_ul\":\"64\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"qualified_operations\":64"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"retained_events\":64"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"truncated\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"complete\":false"));
    irr_wc_api_set_world_source(NULL);
}

int main(void)
{
    UNITY_BEGIN();

    irr_wc_api_init();
    /* Seed telemetry for the aggregation test. */
    irr_wc_api_set_network_persistence(NULL, NULL, true);
    irr_wc_api_append_telemetry(1000, 10, (uint8_t)(0x01u | 0x02u));
    irr_wc_api_append_telemetry(1050, 20, (uint8_t)(0x01u | 0x02u));
    irr_wc_api_append_telemetry(1099, 30, (uint8_t)(0x01u | 0x02u));
    irr_wc_api_append_telemetry(1100, 40, (uint8_t)(0x01u | 0x02u));
    irr_wc_api_append_telemetry(1150, 60, (uint8_t)(0x01u | 0x02u));

    irr_wc_api_append_watering(2000, 20, (uint8_t)(0x01u | 0x02u));
    irr_wc_api_append_watering(2050, 30, (uint8_t)(0x01u | 0x02u));

    pthread_t tid;
    /* Retain the assigned listener so concurrent build suites cannot collide. */
    test_listener = irr_socket_listen(0);
    TEST_ASSERT_TRUE(test_listener >= 0);
    struct sockaddr_in address;
    socklen_t length = sizeof(address);
    TEST_ASSERT_EQUAL_INT(0, getsockname(test_listener, (struct sockaddr *)&address, &length));
    test_port = ntohs(address.sin_port);
    atomic_init(&server_stop, false);
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&tid, NULL, server_thread, NULL));

    RUN_TEST(test_status);
    RUN_TEST(test_mutation_origin_boundary_over_socket);
    RUN_TEST(test_checkrun_lifecycle);
    RUN_TEST(test_global_abort_leaves_legacy_check_running_known_gap);
    RUN_TEST(test_comm_load_check);
    RUN_TEST(test_bad_checkrun_rejected);
    RUN_TEST(test_telemetry_aggregation);
    RUN_TEST(test_telemetry_catalog_without_topology);
    RUN_TEST(test_telemetry_catalog_keeps_offline_devices);
    RUN_TEST(test_telemetry_range_metadata_and_unsupported_outcomes);
    RUN_TEST(test_telemetry_bucket_continuation);
    RUN_TEST(test_telemetry_bucket_offset_validation);
    RUN_TEST(test_telemetry_bucket_param_validation);
    RUN_TEST(test_telemetry_bucket_empty_vs_truncated);
    RUN_TEST(test_telemetry_sensor_source_is_typed_not_scalar_fallback);
    RUN_TEST(test_telemetry_sensor_source_metadata);
    RUN_TEST(test_telemetry_sensor_retention_counters);
    RUN_TEST(test_telemetry_sensor_bucket_continuation);
    RUN_TEST(test_telemetry_series_two_pairs_are_coherent);
    RUN_TEST(test_telemetry_series_four_pairs_share_window_and_coverage);
    RUN_TEST(test_telemetry_series_bucket_continuation_keeps_pairs);
    RUN_TEST(test_telemetry_series_rejections_are_typed_and_atomic);
    RUN_TEST(test_telemetry_series_source_unavailable_is_503);
    RUN_TEST(test_telemetry_series_range_and_calendar_semantics);
    RUN_TEST(test_single_series_telemetry_unchanged_after_multi_series);
    RUN_TEST(test_update_flow);
    RUN_TEST(test_sse_resnapshot);

    RUN_TEST(test_status_degraded);
    RUN_TEST(test_telemetry_current);
    RUN_TEST(test_control_get);
    RUN_TEST(test_control_mode_roundtrip);
    RUN_TEST(test_control_mode_invalid);
    RUN_TEST(test_control_pump);
    RUN_TEST(test_control_valves);
    RUN_TEST(test_config_watering_roundtrip);
    RUN_TEST(test_config_watering_invalid);
    RUN_TEST(test_config_schedule_roundtrip);
    RUN_TEST(test_config_schedule_invalid);
    RUN_TEST(test_config_lanes_roundtrip);
    RUN_TEST(test_config_lanes_notfound);
    RUN_TEST(test_config_zones);
    RUN_TEST(test_config_vc_roundtrip);
    RUN_TEST(test_config_vc_invalid);
    RUN_TEST(test_config_settings_roundtrip);
    RUN_TEST(test_config_zones_watering);
    RUN_TEST(test_config_transactional_validation);
    RUN_TEST(test_config_network_provisioning);
    RUN_TEST(test_network_passphrase_preservation);
    RUN_TEST(test_watering_no_source);
    RUN_TEST(test_power_no_source);
    RUN_TEST(test_network_stub);
    RUN_TEST(test_devices_stub);
    RUN_TEST(test_telemetry_devices_stub);
    RUN_TEST(test_history_logs_pagination);
    RUN_TEST(test_history_logs_limit_zero);
    RUN_TEST(test_history_export_json);
    RUN_TEST(test_history_export_invalid_format);
    RUN_TEST(test_history_usage);
    RUN_TEST(test_maintenance_lifecycle);
    RUN_TEST(test_history_export_streams_pages);
    /* Reset/reload only after the other cases have used their seeded history. */
    RUN_TEST(test_network_revision_survives_saved_backing_reload);
    RUN_TEST(test_usage_strict_queries);
    RUN_TEST(test_usage_range_and_unknown_evidence);
    RUN_TEST(test_usage_empty_and_large_scalar_totals);
    RUN_TEST(test_usage_hot_only_wrap_and_recovered_gap);
    RUN_TEST(test_qualified_export_strict_range);
    RUN_TEST(test_qualified_export_evidence_and_boundaries);
    RUN_TEST(test_qualified_export_wrap_and_recovered_hole);
    RUN_TEST(test_qualified_export_stream_failure_and_source_change);
    RUN_TEST(test_history_pages_strict_queries);
    RUN_TEST(test_history_pages_exact_filtered_set);
    RUN_TEST(test_history_pages_content_pin_conflicts);
    RUN_TEST(test_history_pages_holes_and_unknown_evidence);
    RUN_TEST(test_history_pages_wrapped_max_pages);
    RUN_TEST(test_history_pages_output_is_already_pinned);
    RUN_TEST(test_update_begin_integer_ranges);
    RUN_TEST(test_update_owner_refusal_preserves_staging);
    RUN_TEST(test_fault_event_controller_time);
    RUN_TEST(test_fault_ack_api_unattached);
    RUN_TEST(test_fault_ack_api_ack_list_and_rejections);
    RUN_TEST(test_fault_ack_observation_qualifies_online_evidence);
    RUN_TEST(test_known_defect_network_get_false_clears_offline_presence);
    RUN_TEST(test_known_defect_network_get_capacity_overflow_and_replacement);
    RUN_TEST(test_known_defect_network_get_write_failure_and_recovery);
    RUN_TEST(test_known_defect_network_get_partial_transition_recovery);
    RUN_TEST(test_fault_ack_api_unready_is_503);
    RUN_TEST(test_soil_calibration_api_unattached_and_unready_are_503);
    RUN_TEST(test_soil_calibration_api_requires_known_sensor);
    RUN_TEST(test_soil_calibration_api_rejects_unknown_sensor_without_append);
    RUN_TEST(test_soil_calibration_api_strict_rejections);
    RUN_TEST(test_soil_calibration_api_success_unchanged_and_list);
    RUN_TEST(test_soil_calibration_api_full_is_503);
    RUN_TEST(test_owner_zone_soil_calibration_revision_json);
    RUN_TEST(test_owner_zone_campaign_max_elapsed_json);
    RUN_TEST(test_history_events_unattached_and_unready_are_503);
    RUN_TEST(test_history_events_strict_parsing_and_paging);
    RUN_TEST(test_history_events_observation_and_offline_exclusion);
    RUN_TEST(test_history_events_ack_emission);
    RUN_TEST(test_history_events_owner_links_and_source);
    RUN_TEST(test_history_usage_canonical_unattached_and_unready_are_503);
    RUN_TEST(test_history_usage_canonical_empty_and_strict_queries);
    RUN_TEST(test_history_usage_canonical_dedupe_range_and_classes);
    RUN_TEST(test_history_usage_canonical_overflow_is_500);
    RUN_TEST(test_history_usage_canonical_truncated_ring);
    RUN_TEST(test_telemetry_catalog_reports_ring_exhaustion);
    RUN_TEST(test_telemetry_calendar_day_offset_and_errors);
    RUN_TEST(test_telemetry_calendar_week_starts_monday);
    RUN_TEST(test_telemetry_calendar_month_year_leap_and_extremes);
    RUN_TEST(test_telemetry_calendar_empty_range_at_period_start);

    atomic_store(&server_stop, true);
    (void)shutdown(test_listener, SHUT_RDWR);
    TEST_ASSERT_EQUAL_INT(0, pthread_join(tid, NULL));
    irr_socket_close(test_listener);
    return UNITY_END();
}
