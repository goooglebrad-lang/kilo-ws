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
#include "hal/host/socket.h"
#include "shared/comm/hash.h"
#include "shared/comm/json.h"
#include "shared/data/config_store.h"
#include "shared/data/history.h"
#include "shared/net/http.h"

void setUp(void) {}
void tearDown(void) {}

static uint16_t test_port;
static int test_listener;
static atomic_bool server_stop;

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
    char text[512];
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
    RUN_TEST(test_comm_load_check);
    RUN_TEST(test_bad_checkrun_rejected);
    RUN_TEST(test_telemetry_aggregation);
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

    atomic_store(&server_stop, true);
    (void)shutdown(test_listener, SHUT_RDWR);
    TEST_ASSERT_EQUAL_INT(0, pthread_join(tid, NULL));
    irr_socket_close(test_listener);
    return UNITY_END();
}
