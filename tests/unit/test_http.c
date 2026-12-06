// Requirements: COM-T-012
#include "unity.h"

#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "shared/net/http.h"

void setUp(void) {}
void tearDown(void) {}

static unsigned mutation_calls;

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

static void handle_mutation(const irr_http_request_t *req, irr_http_response_t *resp)
{
    mutation_calls++;
    handle_status(req, resp);
}

static void assert_mutation_response(const char *text, const char *status,
                                     unsigned expected_calls)
{
    uint8_t out[1024];
    script_t s = {(const uint8_t *)text, strlen(text), 0, out, sizeof(out) - 1u, 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_request_t req;
    const irr_http_route_t mutation_routes[] = {{"POST", "/mutate", handle_mutation}};
    mutation_calls = 0;
    (void)irr_http_serve(&stream, &req, mutation_routes, 1u);
    out[s.out_len] = '\0';
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, status), (char *)out);
    TEST_ASSERT_EQUAL_UINT(expected_calls, mutation_calls);
}

static void test_reject_cross_origin_mutation(void)
{
    assert_mutation_response("POST /mutate HTTP/1.1\r\nHost: localhost:8080\r\n"
        "Origin: http://evil.example\r\nContent-Type: application/json\r\n"
        "Content-Length: 2\r\n\r\n{}", "403 Forbidden", 0u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nHost: localhost:8080\r\n"
        "Origin: null\r\nContent-Type: application/json\r\n\r\n",
        "403 Forbidden", 0u);
}

static void test_reject_ambiguous_framing(void)
{
    assert_mutation_response("POST /mutate HTTP/1.1\r\nContent-Type: application/json\r\n"
        "Content-Length: 2\r\nContent-Length: 0\r\n\r\n{}", "400 Bad Request", 0u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nContent-Type: application/json\r\n"
        "Content-Length: 18446744073709551616\r\n\r\n", "400 Bad Request", 0u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nContent-Type: application/json\r\n"
        "Content-Length: 0junk\r\n\r\n", "400 Bad Request", 0u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nContent-Type: application/json\r\n"
        "Transfer-Encoding: chunked\r\n\r\n0\r\n\r\n", "400 Bad Request", 0u);
}

static void test_reject_simple_browser_post(void)
{
    assert_mutation_response("POST /mutate HTTP/1.1\r\nHost: localhost:8080\r\n"
        "Content-Type: text/plain\r\n\r\n", "415 Unsupported Media Type", 0u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nHost: localhost:8080\r\n"
        "Sec-Fetch-Site: cross-site\r\nContent-Type: application/json\r\n\r\n",
        "403 Forbidden", 0u);
}

static void test_same_origin_and_non_browser_clients_remain_supported(void)
{
    assert_mutation_response("POST /mutate HTTP/1.1\r\nHost: localhost:8080\r\n"
        "Origin: http://LOCALHOST:8080\r\nContent-Type: application/json; charset=utf-8\r\n"
        "Content-Length: 2\r\n\r\n{}", "200 OK", 1u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nHost: [::1]:8080\r\n"
        "Origin: http://[::1]:8080\r\nContent-Type: application/json\r\n\r\n",
        "200 OK", 1u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nContent-Type: application/octet-stream\r\n"
        "Content-Length: 2\r\n\r\nAB", "200 OK", 1u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nHost: localhost\r\n\r\n",
        "200 OK", 1u);
}

static void test_origin_requires_exact_authority(void)
{
    const char *origins[] = {"null", "http://localhost:8081", "http://localhost:8080.evil",
        "http://localhost:8080/", "http://localhost:8080@evil", "http://localhost:8080?x",
        "http://localhost:8080#x", "http://localhost:8080,http://evil", "file://localhost:8080",
        "https://localhost:8080"};
    for (unsigned i = 0; i < sizeof(origins) / sizeof(origins[0]); ++i) {
        char request[1024];
        (void)snprintf(request, sizeof(request), "POST /mutate HTTP/1.1\r\n"
            "Host: localhost:8080\r\nOrigin: %s\r\nContent-Type: application/json\r\n\r\n",
            origins[i]);
        assert_mutation_response(request, "403 Forbidden", 0u);
    }
    assert_mutation_response("POST /mutate HTTP/1.1\r\nOrigin: http://localhost:8080\r\n"
        "Content-Type: application/json\r\n\r\n", "403 Forbidden", 0u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nHost: localhost:8080\r\n"
        "Origin: https://localhost:8080\r\nSec-Fetch-Site: same-site\r\n\r\n",
        "403 Forbidden", 0u);
}

static void test_duplicate_security_headers_rejected(void)
{
    const char *headers[] = {
        "Host: localhost\r\nHost: evil\r\n",
        "Origin: http://localhost\r\nOrigin: http://evil\r\n",
        "Sec-Fetch-Site: same-origin\r\nSec-Fetch-Site: cross-site\r\n",
        "Content-Type: application/json\r\nContent-Type: text/plain\r\n"};
    for (unsigned i = 0; i < sizeof(headers) / sizeof(headers[0]); ++i) {
        char request[1024];
        (void)snprintf(request, sizeof(request), "POST /mutate HTTP/1.1\r\n%s\r\n", headers[i]);
        assert_mutation_response(request, "400 Bad Request", 0u);
    }
}

static void test_strict_content_length_and_request_line(void)
{
    assert_mutation_response("POST /mutate HTTP/1.1\r\nContent-Length: -1\r\n\r\n",
        "400 Bad Request", 0u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nContent-Length:\r\n\r\n",
        "400 Bad Request", 0u);
    assert_mutation_response("POST /mutate HTTP/1.1 EXTRA\r\n\r\n", "400 Bad Request", 0u);
    assert_mutation_response("POST /mutate\r\n\r\n", "400 Bad Request", 0u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nContent-Length : 0\r\n\r\n",
        "400 Bad Request", 0u);
    assert_mutation_response("POST /mutate HTTP/1.1\r\nContent-Type: application/json\r\n"
        "Content-Length: \t2 \t\r\n\r\n{}", "200 OK", 1u);
}

static void test_header_count_is_bounded(void)
{
    char request[1024] = "POST /mutate HTTP/1.1\r\n";
    for (unsigned i = 0; i <= IRR_HTTP_MAX_HEADERS; ++i) strcat(request, "X: y\r\n");
    strcat(request, "\r\n");
    assert_mutation_response(request, "431 Request Header Fields Too Large", 0u);
}

static void test_header_total_bytes_are_bounded(void)
{
    char request[IRR_HTTP_MAX_HEADER_BYTES + IRR_HTTP_MAX_HEADER_LINE];
    char header[901];
    memset(header, 'x', sizeof(header) - 1u);
    memcpy(header, "X: ", 3u);
    header[sizeof(header) - 1u] = '\0';
    strcpy(request, "POST /mutate HTTP/1.1\r\n");
    for (unsigned i = 0; i < 10u; ++i) {
        strcat(request, header);
        strcat(request, "\r\n");
    }
    strcat(request, "\r\n");
    assert_mutation_response(request, "431 Request Header Fields Too Large", 0u);
}

static void test_no_silent_path_or_header_truncation(void)
{
    char request[1024];
    char path[IRR_HTTP_MAX_PATH + 1u];
    memset(path, 'a', sizeof(path) - 1u);
    path[0] = '/';
    path[sizeof(path) - 1u] = '\0';
    (void)snprintf(request, sizeof(request), "POST %s HTTP/1.1\r\n\r\n", path);
    assert_mutation_response(request, "400 Bad Request", 0u);
    char host[IRR_HTTP_MAX_HOST + 1u];
    memset(host, 'a', sizeof(host) - 1u);
    host[sizeof(host) - 1u] = '\0';
    (void)snprintf(request, sizeof(request), "POST /mutate HTTP/1.1\r\nHost: %s\r\n\r\n", host);
    assert_mutation_response(request, "400 Bad Request", 0u);
}

/* Decode the actual wire chunks, not a substring that can pass with decimal
 * lengths or missing data. The decoder requires complete framing and no tail. */
static size_t decode_chunks(uint8_t *wire, size_t wire_len, char *payload, size_t cap)
{
    wire[wire_len] = '\0';
    char *p = strstr((char *)wire, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(p);
    p += 4;
    char *end = (char *)wire + wire_len;
    size_t used = 0;
    for (;;) {
        char *chunk_start;
        unsigned long n = strtoul(p, &chunk_start, 16);
        TEST_ASSERT_TRUE(chunk_start > p);
        TEST_ASSERT_EQUAL_MEMORY("\r\n", chunk_start, 2u);
        p = chunk_start + 2;
        TEST_ASSERT_TRUE((size_t)(end - p) >= (size_t)n + 2u);
        if (n == 0u) {
            TEST_ASSERT_EQUAL_PTR(end, p + 2);
            TEST_ASSERT_EQUAL_MEMORY("\r\n", p, 2u);
            break;
        }
        TEST_ASSERT_TRUE(used + (size_t)n < cap);
        memcpy(payload + used, p, (size_t)n);
        used += (size_t)n;
        p += n;
        TEST_ASSERT_EQUAL_MEMORY("\r\n", p, 2u);
        p += 2;
    }
    payload[used] = '\0';
    return used;
}

static void test_sse_explicit_spans_and_multiline_wire_content(void)
{
    uint8_t wire[1024];
    script_t s = {NULL, 0, 0, wire, sizeof(wire) - 1u, 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_response_t resp = {.stream = &stream};
    const char event[] = {'x', 'y'};
    const char data[] = {'a', '\r', '\n', 'b', '\n'};
    irr_http_sse_begin(&resp);
    TEST_ASSERT_TRUE(irr_http_sse_send(&resp, event, sizeof(event), data, sizeof(data)));
    irr_http_sse_end(&resp);
    char payload[128];
    (void)decode_chunks(wire, s.out_len, payload, sizeof(payload));
    TEST_ASSERT_EQUAL_STRING("event: xy\ndata: a\ndata: b\ndata: \n\n", payload);
}

static void test_sse_max_payload_is_not_omitted(void)
{
    uint8_t wire[8192];
    char data[IRR_HTTP_MAX_SSE_DATA];
    memset(data, 'z', sizeof(data));
    script_t s = {NULL, 0, 0, wire, sizeof(wire) - 1u, 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_response_t resp = {.stream = &stream};
    irr_http_sse_begin(&resp);
    TEST_ASSERT_TRUE(irr_http_sse_send(&resp, NULL, 0u, data, sizeof(data)));
    irr_http_sse_end(&resp);
    char payload[IRR_HTTP_MAX_SSE_DATA + 16u];
    TEST_ASSERT_EQUAL_size_t(sizeof(data) + 8u,
        decode_chunks(wire, s.out_len, payload, sizeof(payload)));
    TEST_ASSERT_EQUAL_MEMORY("data: ", payload, 6u);
    TEST_ASSERT_EQUAL_MEMORY(data, payload + 6u, sizeof(data));
    TEST_ASSERT_EQUAL_STRING("\n\n", payload + 6u + sizeof(data));
}

static void test_sse_invalid_spans_do_not_write_or_read(void)
{
    uint8_t wire[512];
    script_t s = {NULL, 0, 0, wire, sizeof(wire) - 1u, 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_response_t resp = {.stream = &stream};
    irr_http_sse_begin(&resp);
    size_t before = s.out_len;
    TEST_ASSERT_FALSE(irr_http_sse_send(&resp, "x\ny", 3u, "ok", 2u));
    TEST_ASSERT_FALSE(irr_http_sse_send(&resp, "x\ry", 3u, "ok", 2u));
    TEST_ASSERT_FALSE(irr_http_sse_send(&resp, NULL, 1u, "ok", 2u));
    TEST_ASSERT_FALSE(irr_http_sse_send(&resp, NULL, 0u, NULL, 1u));
    TEST_ASSERT_FALSE(irr_http_sse_send(&resp, NULL, 0u, "x", SIZE_MAX));
    TEST_ASSERT_FALSE(irr_http_sse_send(&resp, "x", SIZE_MAX, "ok", 2u));
    TEST_ASSERT_FALSE(irr_http_sse_send(&resp, NULL, 0u, "a\0b", 3u));
    TEST_ASSERT_EQUAL_size_t(before, s.out_len);
    TEST_ASSERT_FALSE(resp.write_failed);
    TEST_ASSERT_TRUE(irr_http_sse_send(&resp, NULL, 0u, NULL, 0u));
    s.out_cap = s.out_len;
    TEST_ASSERT_FALSE(irr_http_sse_send(&resp, "x", 1u, "ok", 2u));
}

/* A failed write may have sent a prefix. The next callback would recover, so
 * any continuation is observable rather than hidden by permanent failure. */
typedef struct {
    script_t script;
    size_t cut;
    bool failed;
    unsigned calls_after_failure;
} failing_script_t;

static int fail_once_write(void *ctx, const uint8_t *buf, size_t len)
{
    failing_script_t *s = ctx;
    if (s->failed) {
        ++s->calls_after_failure;
        return script_write(&s->script, buf, len);
    }
    size_t left = s->cut - s->script.out_len;
    if (len <= left) return script_write(&s->script, buf, len);
    if (left != 0u) (void)script_write(&s->script, buf, left);
    s->failed = true;
    return 1; /* All nonzero callback results are transport failures. */
}

static bool emit_response(irr_http_response_t *resp, unsigned kind)
{
    if (kind == 0u) {
        irr_http_respond_encoded(resp, 200, "text/plain", "gzip",
            (const uint8_t *)"body", 4u);
    } else if (kind == 1u) {
        irr_http_respond_begin(resp, 200, "text/plain", NULL, 4u);
        irr_http_respond_body(resp, (const uint8_t *)"bo", 2u);
        irr_http_respond_body(resp, (const uint8_t *)"dy", 2u);
    } else if (kind == 2u) {
        irr_http_chunked_begin(resp, 200, "text/plain");
        irr_http_send_chunk(resp, (const uint8_t *)"body", 4u);
        irr_http_chunked_end(resp);
    } else {
        irr_http_sse_begin(resp);
        bool sent = irr_http_sse_send(resp, "xy", 2u, "a\r\nb\n", 5u);
        irr_http_sse_end(resp);
        return sent;
    }
    return !resp->write_failed;
}

static void test_every_response_byte_cut_is_sticky(void)
{
    for (unsigned kind = 0; kind < 4u; ++kind) {
        uint8_t expected[1024], wire[1024];
        script_t baseline = {NULL, 0, 0, expected, sizeof(expected), 0};
        irr_http_stream_t good = {&baseline, script_read, script_write};
        irr_http_response_t healthy = {.stream = &good};
        TEST_ASSERT_TRUE(emit_response(&healthy, kind));
        TEST_ASSERT_FALSE(healthy.write_failed);
        for (size_t cut = 0; cut < baseline.out_len; ++cut) {
            failing_script_t s = {{NULL, 0, 0, wire, sizeof(wire), 0}, cut, false, 0};
            irr_http_stream_t stream = {&s, script_read, fail_once_write};
            irr_http_response_t resp = {.stream = &stream};
            bool sent = emit_response(&resp, kind);
            if (kind == 3u) {
                /* Only a failure in the later terminal chunk can follow a
                 * successful event send. Header/event cuts must report false. */
                TEST_ASSERT_EQUAL_INT(cut >= baseline.out_len - 5u, sent);
            } else {
                TEST_ASSERT_FALSE(sent);
            }
            TEST_ASSERT_TRUE(s.failed);
            TEST_ASSERT_TRUE(resp.write_failed);
            TEST_ASSERT_EQUAL_size_t(cut, s.script.out_len);
            if (cut != 0u) TEST_ASSERT_EQUAL_MEMORY(expected, wire, cut);
            TEST_ASSERT_FALSE(irr_http_sse_send(&resp, "later", 5u, "ok", 2u));
            /* Exercise every public writer after the first failure. */
            for (unsigned next = 0; next < 4u; ++next) (void)emit_response(&resp, next);
            irr_http_respond(&resp, 200, "text/plain", (const uint8_t *)"later", 5u);
            irr_http_respond_json(&resp, 200, "{}", 2u);
            TEST_ASSERT_EQUAL_UINT(0u, s.calls_after_failure);
            TEST_ASSERT_EQUAL_size_t(cut, s.script.out_len);
        }
    }
}

static const irr_http_route_t routes[] = {
    {"GET", "/api/v1/status", handle_status},
};

static void handle_failing_sse(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    (void)emit_response(resp, 3u);
    if (resp->write_failed)
        TEST_ASSERT_FALSE(irr_http_sse_send(resp, "retry", 5u, "ok", 2u));
}

static bool response_guard(void *ctx, const irr_http_request_t *req,
                            irr_http_response_t *resp)
{
    unsigned mode = *(unsigned *)ctx;
    if (mode != 0u) handle_status(req, resp);
    return mode == 2u;
}

static void test_serve_reports_transport_failures_at_every_byte(void)
{
    const irr_http_route_t handlers[] = {
        {"GET", "/status", handle_status}, {"GET", "/events", handle_failing_sse}};
    const char *requests[] = {
        "GET /status HTTP/1.1\r\n\r\n", /* matched handler */
        "GET /events HTTP/1.1\r\n\r\n", /* SSE handler */
        "GET /missing HTTP/1.1\r\n\r\n", /* built-in 404 */
        "GET /missing HTTP/1.1\r\n\r\n", /* fallback */
        "OPTIONS /status HTTP/1.1\r\n\r\n",
        "GET /status HTTP/1.1\r\n\r\n", /* default guard denial */
        "GET /status HTTP/1.1\r\n\r\n", /* guard response */
        "GET /status HTTP/1.1\r\n\r\n", /* allowing guard writes */
        "GET /bad HTTP/9.9\r\n\r\n", /* early close may remain 1 */
        "POST /status HTTP/1.1\r\nContent-Length: 999999\r\n\r\n"};
    for (unsigned i = 0; i < sizeof(requests) / sizeof(requests[0]); ++i) {
        uint8_t expected[1024], wire[1024];
        script_t baseline = {(const uint8_t *)requests[i], strlen(requests[i]), 0,
            expected, sizeof(expected), 0};
        irr_http_stream_t good = {&baseline, script_read, script_write};
        irr_http_request_t req;
        unsigned mode = i >= 5u ? i - 5u : 0u;
        irr_http_guard_t guard = i >= 5u && i <= 7u ? response_guard : NULL;
        irr_http_handler_t fallback = i == 3u ? handle_status : NULL;
        int rc = irr_http_serve_guarded(&good, &req, handlers, 2u, fallback, guard, &mode);
        TEST_ASSERT_EQUAL_INT(i == 5u || i >= 8u ? 1 : 0, rc);
        for (size_t cut = 0; cut < baseline.out_len; ++cut) {
            failing_script_t s = {{(const uint8_t *)requests[i], strlen(requests[i]),
                0, wire, sizeof(wire), 0}, cut, false, 0};
            irr_http_stream_t stream = {&s, script_read, fail_once_write};
            rc = irr_http_serve_guarded(&stream, &req, handlers, 2u, fallback, guard, &mode);
            if (i < 8u) TEST_ASSERT_EQUAL_INT(-1, rc);
            else TEST_ASSERT_NOT_EQUAL(0, rc);
            TEST_ASSERT_TRUE(s.failed);
            TEST_ASSERT_EQUAL_UINT(0u, s.calls_after_failure);
            TEST_ASSERT_EQUAL_size_t(cut, s.script.out_len);
            if (cut != 0u) TEST_ASSERT_EQUAL_MEMORY(expected, wire, cut);
        }
    }
}

static void test_service_unavailable_reason_and_status_line(void)
{
    TEST_ASSERT_EQUAL_STRING("Service Unavailable", irr_http_reason(503));
    TEST_ASSERT_EQUAL_STRING("Unknown", irr_http_reason(599));
    uint8_t out[512];
    script_t s = {NULL, 0, 0, out, sizeof(out) - 1u, 0};
    irr_http_stream_t stream = {&s, script_read, script_write};
    irr_http_response_t resp = {.stream = &stream};
    irr_http_respond_json(&resp, 503, "{\"error\":\"owner_unavailable\"}",
        sizeof("{\"error\":\"owner_unavailable\"}") - 1u);
    out[s.out_len] = '\0';
    TEST_ASSERT_FALSE(resp.write_failed);
    TEST_ASSERT_EQUAL_MEMORY("HTTP/1.1 503 Service Unavailable\r\n", out,
        sizeof("HTTP/1.1 503 Service Unavailable\r\n") - 1u);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\r\n\r\n{\"error\":\"owner_unavailable\"}"));
}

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
    TEST_ASSERT_TRUE(irr_http_sse_send(resp, "snapshot", 8u,
        "{\"state\":\"ready\"}", sizeof("{\"state\":\"ready\"}") - 1u));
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

static void test_no_wildcard_cors_headers(void)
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
    TEST_ASSERT_NULL(strstr((char *)out, "Access-Control-Allow-Origin:"));
}

static void test_options_preflight(void)
{
    const char *req_text =
        "OPTIONS /api/v1/check-runs HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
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
    TEST_ASSERT_NULL(strstr((char *)out, "Access-Control-Allow-Origin:"));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_service_unavailable_reason_and_status_line);
    RUN_TEST(test_get_status);
    RUN_TEST(test_post_body);
    RUN_TEST(test_unknown_route_404);
    RUN_TEST(test_oversized_body_413);
    RUN_TEST(test_sse_resnapshot);
    RUN_TEST(test_no_wildcard_cors_headers);
    RUN_TEST(test_options_preflight);
    RUN_TEST(test_reject_cross_origin_mutation);
    RUN_TEST(test_reject_ambiguous_framing);
    RUN_TEST(test_reject_simple_browser_post);
    RUN_TEST(test_same_origin_and_non_browser_clients_remain_supported);
    RUN_TEST(test_origin_requires_exact_authority);
    RUN_TEST(test_duplicate_security_headers_rejected);
    RUN_TEST(test_strict_content_length_and_request_line);
    RUN_TEST(test_header_count_is_bounded);
    RUN_TEST(test_header_total_bytes_are_bounded);
    RUN_TEST(test_no_silent_path_or_header_truncation);
    RUN_TEST(test_sse_explicit_spans_and_multiline_wire_content);
    RUN_TEST(test_sse_max_payload_is_not_omitted);
    RUN_TEST(test_sse_invalid_spans_do_not_write_or_read);
    RUN_TEST(test_every_response_byte_cut_is_sticky);
    RUN_TEST(test_serve_reports_transport_failures_at_every_byte);
    return UNITY_END();
}
