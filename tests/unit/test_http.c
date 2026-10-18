#include "unity.h"

#include <string.h>

#include "shared/net/http.h"

void setUp(void) {}
void tearDown(void) {}

/* Scripted in-memory byte stream: feed a canned request, capture the response. */
typedef struct {
    const uint8_t *in;
    size_t in_len;
    size_t in_pos;
    uint8_t *out;
    size_t out_cap;
    size_t out_len;
} script_t;

static int script_read(void *ctx, uint8_t *buf, size_t cap, size_t *got)
{
    script_t *s = (script_t *)ctx;
    size_t avail = s->in_len - s->in_pos;
    size_t n = avail < cap ? avail : cap;
    memcpy(buf, s->in + s->in_pos, n);
    s->in_pos += n;
    *got = n;
    return 0;
}

static int script_write(void *ctx, const uint8_t *buf, size_t len)
{
    script_t *s = (script_t *)ctx;
    if (s->out_len + len <= s->out_cap) {
        memcpy(s->out + s->out_len, buf, len);
        s->out_len += len;
        return 0;
    }
    return -1;
}

static void handle_status(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    irr_http_respond_json(resp, 200, "{\"ok\":true}", strlen("{\"ok\":true}"));
}

static const irr_http_route_t routes[] = {
    {"GET", "/api/v1/status", handle_status},
};

static void test_get_status(void)
{
    const char *req_text =
        "GET /api/v1/status?x=1 HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "\r\n";
    uint8_t out[512];
    script_t s = {(const uint8_t *)req_text, strlen(req_text), 0, out, sizeof(out), 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_request_t req;
    int rc = irr_http_serve(&stream, &req, routes, 1);
    TEST_ASSERT_EQUAL_INT(0, rc);
    TEST_ASSERT_EQUAL_STRING("GET", req.method);
    TEST_ASSERT_EQUAL_STRING("/api/v1/status", req.path);
    TEST_ASSERT_EQUAL_STRING("x=1", req.query);

    out[s.out_len] = '\0';
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "{\"ok\":true}"));
}

static void test_post_body(void)
{
    const char *req_text =
        "POST /api/v1/check-runs HTTP/1.1\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: 15\r\n"
        "\r\n"
        "{\"profile\":\"x\"}";
    uint8_t out[512];
    script_t s = {(const uint8_t *)req_text, strlen(req_text), 0, out, sizeof(out), 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_request_t req;
    int rc = irr_http_serve(&stream, &req, routes, 1);
    TEST_ASSERT_EQUAL_INT(0, rc);
    TEST_ASSERT_EQUAL_STRING("POST", req.method);
    TEST_ASSERT_EQUAL_UINT16(15, req.body_len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY("{\"profile\":\"x\"}", req.body, 15);
}

static void test_unknown_route_404(void)
{
    const char *req_text =
        "GET /nope HTTP/1.1\r\n"
        "\r\n";
    uint8_t out[512];
    script_t s = {(const uint8_t *)req_text, strlen(req_text), 0, out, sizeof(out), 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_request_t req;
    int rc = irr_http_serve(&stream, &req, routes, 1);
    TEST_ASSERT_EQUAL_INT(0, rc);
    out[s.out_len] = '\0';
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404 Not Found"));
}

static void test_oversized_body_413(void)
{
    const char *req_text =
        "POST /api/v1/check-runs HTTP/1.1\r\n"
        "Content-Length: 999999\r\n"
        "\r\n";
    uint8_t out[512];
    script_t s = {(const uint8_t *)req_text, strlen(req_text), 0, out, sizeof(out), 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_request_t req;
    int rc = irr_http_serve(&stream, &req, routes, 1);
    TEST_ASSERT_EQUAL_INT(1, rc);
    out[s.out_len] = '\0';
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "413"));
}

static void handle_sse(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    irr_http_sse_begin(resp);
    irr_http_sse_send(resp, "snapshot", "{\"state\":\"ready\"}");
    irr_http_sse_end(resp);
}

static const irr_http_route_t sse_routes[] = {
    {"GET", "/api/v1/events", handle_sse},
};

static void test_sse_resnapshot(void)
{
    const char *req_text =
        "GET /api/v1/events HTTP/1.1\r\n"
        "Accept: text/event-stream\r\n"
        "\r\n";
    uint8_t out[512];
    script_t s = {(const uint8_t *)req_text, strlen(req_text), 0, out, sizeof(out), 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_request_t req;
    int rc = irr_http_serve(&stream, &req, sse_routes, 1);
    TEST_ASSERT_EQUAL_INT(0, rc);
    out[s.out_len] = '\0';
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "text/event-stream"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "event: snapshot"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "data: {\"state\":\"ready\"}"));
}

static void test_cors_headers_present(void)
{
    const char *req_text =
        "GET /api/v1/status HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "\r\n";
    uint8_t out[512];
    script_t s = {(const uint8_t *)req_text, strlen(req_text), 0, out, sizeof(out), 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_request_t req;
    int rc = irr_http_serve(&stream, &req, routes, 1);
    TEST_ASSERT_EQUAL_INT(0, rc);
    out[s.out_len] = '\0';
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "Access-Control-Allow-Origin: *"));
}

static void test_options_preflight(void)
{
    const char *req_text =
        "OPTIONS /api/v1/check-runs HTTP/1.1\r\n"
        "Origin: http://127.0.0.1\r\n"
        "Access-Control-Request-Method: POST\r\n"
        "Access-Control-Request-Headers: content-type\r\n"
        "\r\n";
    uint8_t out[512];
    script_t s = {(const uint8_t *)req_text, strlen(req_text), 0, out, sizeof(out), 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_request_t req;
    int rc = irr_http_serve(&stream, &req, routes, 1);
    TEST_ASSERT_EQUAL_INT(0, rc);
    out[s.out_len] = '\0';
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "204 No Content"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "Access-Control-Allow-Methods: GET, POST, OPTIONS"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "Access-Control-Allow-Headers: Content-Type"));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_get_status);
    RUN_TEST(test_post_body);
    RUN_TEST(test_unknown_route_404);
    RUN_TEST(test_oversized_body_413);
    RUN_TEST(test_sse_resnapshot);
    RUN_TEST(test_cors_headers_present);
    RUN_TEST(test_options_preflight);
    return UNITY_END();
}
