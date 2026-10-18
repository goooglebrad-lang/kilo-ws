#define _DEFAULT_SOURCE 1

#include "unity.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "controllers/wc/api/wc_api.h"
#include "hal/host/socket.h"
#include "shared/comm/hash.h"
#include "shared/net/http.h"

void setUp(void) {}
void tearDown(void) {}

#define TEST_PORT 18080

static void *server_thread(void *arg)
{
    (void)arg;
    size_t route_count = 0;
    const irr_http_route_t *routes = irr_wc_api_routes(&route_count);
    int lfd = irr_socket_listen(TEST_PORT);
    if (lfd < 0) {
        return (void *)1;
    }
    for (;;) {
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
}

/* Send a request, read the full response (server closes after each). */
static size_t request(const char *text, uint8_t *out, size_t cap)
{
    int fd = irr_socket_connect(TEST_PORT);
    TEST_ASSERT_TRUE(fd >= 0);
    size_t tl = strlen(text);
    size_t off = 0;
    while (off < tl) {
        ssize_t n = send(fd, text + off, tl - off, 0);
        TEST_ASSERT_TRUE(n > 0);
        off += (size_t)n;
    }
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

static void test_status(void)
{
    uint8_t out[512];
    size_t n = request("GET /api/v1/status HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ok\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"state\":\"ready\""));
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

int main(void)
{
    UNITY_BEGIN();

    irr_wc_api_init();
    /* Seed telemetry for the aggregation test. */
    irr_wc_api_append_telemetry(1000, 10, (uint8_t)(0x01u | 0x02u));
    irr_wc_api_append_telemetry(1050, 20, (uint8_t)(0x01u | 0x02u));
    irr_wc_api_append_telemetry(1099, 30, (uint8_t)(0x01u | 0x02u));
    irr_wc_api_append_telemetry(1100, 40, (uint8_t)(0x01u | 0x02u));
    irr_wc_api_append_telemetry(1150, 60, (uint8_t)(0x01u | 0x02u));

    pthread_t tid;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&tid, NULL, server_thread, NULL));
    usleep(200000); /* let the listener bind */

    RUN_TEST(test_status);
    RUN_TEST(test_checkrun_lifecycle);
    RUN_TEST(test_bad_checkrun_rejected);
    RUN_TEST(test_telemetry_aggregation);
    RUN_TEST(test_update_flow);
    RUN_TEST(test_sse_resnapshot);

    return UNITY_END();
}
