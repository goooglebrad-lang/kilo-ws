// Requirements: SYS-T-005, SYS-T-009
#include "unity.h"

#include <stdio.h>
#include <string.h>

#include "controllers/wc/api/control_run_api.h"
#include "shared/comm/json.h"

static char response[4096];
static size_t response_size;
static unsigned closes, opens, reads;
static bool state_available, received_enable;
static uint64_t received_revision;
static uint64_t received_token, received_highwater;
static unsigned recovers;
static irr_wc_clean_result_t result;
static irr_operation_store_run_state_t state;
static irr_ccu_readiness_t readiness;
static unsigned readiness_reads;
static int context;

static const char close_body[] =
    "{\"expected_revision\":\"7\",\"desired_enable_on_restart\":true}";
static const char open_body[] =
    "{\"expected_revision\":\"7\",\"explicit_enable\":true}";

static bool owner_state(void *ctx, irr_operation_store_run_state_t *out)
{
    TEST_ASSERT_EQUAL_PTR(&context, ctx);
    ++reads;
    *out = state;
    return state_available;
}

static irr_wc_clean_result_t owner_close(void *ctx, uint64_t revision, bool enable)
{
    TEST_ASSERT_EQUAL_PTR(&context, ctx);
    ++closes;
    received_revision = revision;
    received_enable = enable;
    return result;
}

static irr_wc_clean_result_t owner_open(void *ctx, uint64_t revision, bool enable)
{
    TEST_ASSERT_EQUAL_PTR(&context, ctx);
    ++opens;
    received_revision = revision;
    received_enable = enable;
    return result;
}

static bool owner_readiness(void *ctx, uint64_t zone_id, irr_ccu_readiness_t *out)
{
    TEST_ASSERT_EQUAL_PTR(&context, ctx);
    ++readiness_reads;
    *out = readiness;
    out->selected_zone.zone_id = zone_id;
    received_revision = zone_id;
    return state_available;
}

static irr_wc_clean_result_t owner_recover(void *ctx, uint64_t revision,
    uint64_t token, uint64_t highwater)
{
    TEST_ASSERT_EQUAL_PTR(&context, ctx);
    ++recovers;
    received_revision = revision;
    received_token = token;
    received_highwater = highwater;
    return result;
}

static void attach(bool durable)
{
    irr_wc_control_run_source_t port = {
        &context, durable, owner_state, owner_close, owner_open, owner_readiness, owner_recover
    };
    TEST_ASSERT_TRUE(irr_wc_control_run_set_source(&port));
    memset(&port, 0, sizeof(port));
}

void setUp(void)
{
    TEST_ASSERT_TRUE(irr_wc_control_run_set_source(NULL));
    memset(&state, 0, sizeof(state));
    memset(&readiness, 0, sizeof(readiness));
    readiness.readable = true;
    readiness_reads = 0;
    closes = opens = reads = 0;
    recovers = 0;
    received_revision = 0;
    received_enable = false;
    state_available = true;
    result = IRR_WC_CLEAN_OK;
}

void tearDown(void) { (void)irr_wc_control_run_set_source(NULL); }

static int write_response(void *ctx, const uint8_t *data, size_t size)
{
    (void)ctx;
    TEST_ASSERT_NULL(memchr(data, '\0', size));
    TEST_ASSERT_TRUE(size < sizeof(response) - response_size);
    memcpy(response + response_size, data, size);
    response_size += size;
    response[response_size] = '\0';
    return 0;
}

static void invoke(irr_http_handler_t handler, irr_http_request_t *req)
{
    irr_http_stream_t stream = {NULL, NULL, write_response};
    irr_http_response_t resp = {0};
    resp.stream = &stream;
    response_size = 0;
    response[0] = '\0';
    handler(req, &resp);
    const char *body = strstr(response, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    body += 4;
    irr_json_reader_t reader;
    irr_json_reader_init(&reader, body, response_size - (size_t)(body - response));
    TEST_ASSERT_TRUE(irr_json_begin_object(&reader));
    char field[64];
    while (irr_json_next_key(&reader, field, sizeof(field))) irr_json_skip_value(&reader);
    TEST_ASSERT_TRUE(irr_json_end_object(&reader));
    char length[40];
    (void)snprintf(length, sizeof(length), "Content-Length: %zu\r\n", strlen(body));
    TEST_ASSERT_NOT_NULL(strstr(response, length));
    TEST_ASSERT_NULL(strstr(body, "\"mutated\""));
}

static void call(irr_http_handler_t handler, const char *body, const char *query)
{
    irr_http_request_t req = {0};
    memcpy(req.method, "GET", 4);
    if (handler == irr_wc_control_run_recover) memcpy(req.method, "POST", 5);
    if (body) {
        req.body_len = strlen(body);
        TEST_ASSERT_TRUE(req.body_len <= sizeof(req.body));
        memcpy(req.body, body, req.body_len);
    }
    if (query) (void)snprintf(req.query, sizeof(req.query), "%s", query);
    invoke(handler, &req);
}

static void contains(const char *text) { TEST_ASSERT_NOT_NULL_MESSAGE(strstr(response, text), text); }

static void test_source_lifecycle_is_copied_atomic_and_detachable(void)
{
    call(irr_wc_control_run_close, close_body, NULL);
    contains("HTTP/1.1 503 ");
    contains("\"reason\":\"not_attached\"");
    attach(true);
    irr_wc_control_run_source_t port = {
        &context, false, owner_state, owner_close, owner_open, NULL, NULL
    };
    port.state = NULL;
    TEST_ASSERT_FALSE(irr_wc_control_run_set_source(&port));
    port.state = owner_state; port.close = NULL;
    TEST_ASSERT_FALSE(irr_wc_control_run_set_source(&port));
    port.close = owner_close; port.open = NULL;
    TEST_ASSERT_FALSE(irr_wc_control_run_set_source(&port));
    call(irr_wc_control_run_close, close_body, NULL);
    contains("200 OK");
    contains("\"durable_acknowledged\":true");
    TEST_ASSERT_EQUAL_UINT(1, closes);
    TEST_ASSERT_TRUE(irr_wc_control_run_set_source(NULL));
    call(irr_wc_control_run_open, open_body, NULL);
    contains("HTTP/1.1 503 ");
    contains("\"durable\":false");
    call(irr_wc_control_run_get, NULL, NULL);
    contains("HTTP/1.1 503 ");
    TEST_ASSERT_EQUAL_UINT(0, opens);
}

static void test_false_flags_and_uint64_boundaries_reach_owner_losslessly(void)
{
    static const char *revisions[] = {
        "0", "1", "9007199254740993", "18446744073709551614", "18446744073709551615"
    };
    static const uint64_t values[] = {
        0, 1, UINT64_C(9007199254740993), UINT64_MAX - 1u, UINT64_MAX
    };
    attach(true);
    for (unsigned route = 0; route < 2; ++route) {
        for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i) {
            char body[160];
            (void)snprintf(body, sizeof(body), " { \"%s\" : false, \"expected_revision\" : \"%s\" } \r\n",
                route ? "explicit_enable" : "desired_enable_on_restart", revisions[i]);
            call(route ? irr_wc_control_run_open : irr_wc_control_run_close, body, NULL);
            contains("200 OK");
            TEST_ASSERT_EQUAL_UINT64(values[i], received_revision);
            TEST_ASSERT_FALSE(received_enable);
        }
    }
    call(irr_wc_control_run_close, close_body, NULL);
    TEST_ASSERT_TRUE(received_enable);
    call(irr_wc_control_run_open, open_body, NULL);
    TEST_ASSERT_TRUE(received_enable);
    TEST_ASSERT_EQUAL_UINT64(7, received_revision);
    irr_http_request_t req = {0};
    memset(req.body, ' ', sizeof(req.body));
    memcpy(req.body, close_body, sizeof(close_body) - 1u);
    req.body_len = sizeof(req.body);
    invoke(irr_wc_control_run_close, &req);
    contains("200 OK");
}

static void test_strict_syntax_and_every_truncated_prefix_never_transition(void)
{
    static const char *invalid[] = {
        "", "{}", "[]", "null", "true", "{", "{\"expected_revision\":\"7\"}",
        "{\"FLAG\":true}", "{\"expected_revision\":7,\"FLAG\":true}",
        "{\"expected_revision\":\"\",\"FLAG\":true}",
        "{\"expected_revision\":\"00\",\"FLAG\":true}",
        "{\"expected_revision\":\"07\",\"FLAG\":true}",
        "{\"expected_revision\":\"+7\",\"FLAG\":true}",
        "{\"expected_revision\":\"-7\",\"FLAG\":true}",
        "{\"expected_revision\":\" 7\",\"FLAG\":true}",
        "{\"expected_revision\":\"7 \",\"FLAG\":true}",
        "{\"expected_revision\":\"7.0\",\"FLAG\":true}",
        "{\"expected_revision\":\"7e0\",\"FLAG\":true}",
        "{\"expected_revision\":\"18446744073709551616\",\"FLAG\":true}",
        "{\"expected_revision\":\"999999999999999999999\",\"FLAG\":true}",
        "{\"expected_revision\":\"7\",\"FLAG\":null}",
        "{\"expected_revision\":\"7\",\"FLAG\":0}",
        "{\"expected_revision\":\"7\",\"FLAG\":\"false\"}",
        "{\"expected_revision\":\"7\",\"FLAG\":False}",
        "{\"expected_revision\":\"7\",\"FLAG\":truefalse}",
        "{\"expected_revision\":\"7\",\"FLAG\":true,}",
        "{\"expected_revision\":\"7\" \"FLAG\":true}",
        "{\"expected_revision\":\"7\",,\"FLAG\":true}",
        "{\"expected_revision\":\"7\",\"FLAG\":true}x",
        "{\"expected_revision\":\"7\",\"FLAG\":true}{}",
        "{\"expected_revision\":\"7\",\"FLAG\":true,\"other\":false}",
        "{\"expected_revision\":\"7\",\"FLAG\":true,\"this_field_is_longer_than_the_field_buffer\":false}",
        "{\"expected_revision\":\"7\",\"FLAG\":true,\"expected_revision\":\"7\"}",
        "{\"expected_revision\":\"7\",\"FLAG\":true,\"FLAG\":false}",
        "{\"expected_revision\":\"\\u0037\",\"FLAG\":true}",
        "{\"expected_revision\":\"7\\u0000\",\"FLAG\":true}",
        "{\"expected_\\u0072evision\":\"7\",\"FLAG\":true}",
        "{\"expected_revision\":\"7\",\"explicit_enable\":true,\"desired_enable_on_restart\":true}"
    };
    attach(true);
    for (unsigned route = 0; route < 2; ++route) {
        irr_http_handler_t handler = route ? irr_wc_control_run_open : irr_wc_control_run_close;
        const char *valid = route ? open_body : close_body;
        call(handler, route ? close_body : open_body, NULL);
        contains("400 Bad Request");
        for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
            char body[512];
            const char *p = invalid[i];
            size_t used = 0;
            while (*p) {
                if (!strncmp(p, "FLAG", 4)) {
                    const char *flag = route ? "explicit_enable" : "desired_enable_on_restart";
                    size_t n = strlen(flag);
                    memcpy(body + used, flag, n); used += n; p += 4;
                } else body[used++] = *p++;
            }
            body[used] = '\0';
            call(handler, body, NULL);
            contains("400 Bad Request");
        }
        for (size_t len = 0; len < strlen(valid); ++len) {
            irr_http_request_t req = {0};
            memcpy(req.body, valid, len); req.body_len = len;
            invoke(handler, &req);
            contains("400 Bad Request");
        }
        /* Declared lengths are authoritative, including embedded NUL and full buffers. */
        irr_http_request_t req = {0};
        memcpy(req.body, valid, strlen(valid)); req.body_len = strlen(valid) + 1;
        invoke(handler, &req); contains("400 Bad Request");
        memset(req.body, ' ', sizeof(req.body));
        memcpy(req.body, valid, strlen(valid)); req.body[3] = '\0'; req.body_len = sizeof(req.body);
        invoke(handler, &req); contains("400 Bad Request");
        memset(req.body, '9', sizeof(req.body));
        invoke(handler, &req); contains("400 Bad Request");
        memcpy(req.body, valid, strlen(valid)); req.body_len = strlen(valid);
        req.body[3] = 0x01;
        invoke(handler, &req); contains("400 Bad Request");
        req.body_len = sizeof(req.body) + 1u;
        invoke(handler, &req); contains("400 Bad Request");
        req.body_len = strlen(valid); memcpy(req.body, valid, req.body_len); req.body_too_large = true;
        invoke(handler, &req); contains("400 Bad Request");
    }
    TEST_ASSERT_EQUAL_UINT(0, closes);
    TEST_ASSERT_EQUAL_UINT(0, opens);
}

static void test_queries_and_get_bodies_never_mutate(void)
{
    attach(true);
    static const char *queries[] = {"explicit_enable=true", "expected_revision=7", "x", "a=1&b=2"};
    for (size_t i = 0; i < sizeof(queries) / sizeof(queries[0]); ++i) {
        call(irr_wc_control_run_get, NULL, queries[i]); contains("400 Bad Request");
        call(irr_wc_control_run_close, close_body, queries[i]); contains("400 Bad Request");
        call(irr_wc_control_run_open, open_body, queries[i]); contains("400 Bad Request");
    }
    call(irr_wc_control_run_get, close_body, NULL); contains("400 Bad Request");
    call(irr_wc_control_run_get, NULL, NULL); contains("200 OK");
    TEST_ASSERT_EQUAL_UINT(0, closes);
    TEST_ASSERT_EQUAL_UINT(0, opens);
}

static void test_all_reason_maps_and_unknown_results_are_bounded(void)
{
    static const char *reasons[] = {
        "ok", "busy", "not_owned", "revoked", "storage_failure", "configuration", "qualification",
        "clock", "budget", "recovery", "hazard", "missing_session", "stale_session", "quiescence",
        "desired_disabled", "readiness", "stale_revision", "unsupported"
    };
    attach(true);
    for (unsigned route = 0; route < 2; ++route) {
        for (int i = -1; i <= 19; ++i) {
            result = (irr_wc_clean_result_t)i;
            call(route ? irr_wc_control_run_open : irr_wc_control_run_close,
                 route ? open_body : close_body, NULL);
            contains(i == 0 ? "200 OK" : (i < 0 || i >= 18 || i == 4) ?
                "HTTP/1.1 503 " : "409 Conflict");
            char expected[80];
            (void)snprintf(expected, sizeof(expected), "\"reason\":\"%s\"",
                           i < 0 || i >= 18 ? "invalid_owner_result" : reasons[i]);
            contains(expected);
            contains(i == 0 ? "\"durable_acknowledged\":true" : "\"durable_acknowledged\":false");
        }
    }
    result = (irr_wc_clean_result_t)0x7fffffff;
    call(irr_wc_control_run_open, open_body, NULL);
    contains("HTTP/1.1 503 ");
    contains("invalid_owner_result");
}

static void test_readonly_phases_do_not_restore_ownership(void)
{
    attach(true);
    call(irr_wc_control_run_get, NULL, NULL); contains("\"phase\":\"bootstrap\"");
    state.run_token_highwater = 2;
    call(irr_wc_control_run_get, NULL, NULL); contains("\"phase\":\"suspended\"");
    state.closed = true;
    call(irr_wc_control_run_get, NULL, NULL);
    contains("\"phase\":\"closed\""); contains("\"closed_eligibility\":true"); contains("\"owned\":false");
    state.revoked = true;
    call(irr_wc_control_run_get, NULL, NULL);
    contains("\"phase\":\"revoked\""); contains("\"closed_eligibility\":false");
    state.revoked = state.closed = false; state.owned = true;
    call(irr_wc_control_run_get, NULL, NULL); contains("\"phase\":\"open\"");
    contains("\"durable_acknowledged\":false");
    TEST_ASSERT_EQUAL_UINT(0, closes);
    TEST_ASSERT_EQUAL_UINT(0, opens);
}

static void test_state_failure_never_changes_transition_outcome_or_durability(void)
{
    attach(true);
    state_available = false;
    call(irr_wc_control_run_close, close_body, NULL);
    contains("200 OK"); contains("\"transition_acknowledged\":true"); contains("\"durable_acknowledged\":true");
    contains("\"state_unavailable\":true"); contains("\"run\":null");
    TEST_ASSERT_EQUAL_UINT(1, closes);
    TEST_ASSERT_EQUAL_UINT(1, reads);
    call(irr_wc_control_run_get, NULL, NULL);
    contains("\"state_unavailable\":true"); contains("\"run\":null");
    result = IRR_WC_CLEAN_STORAGE;
    state_available = true;
    state.closed = true; // A failed barrier may still have published complete bytes.
    call(irr_wc_control_run_open, open_body, NULL);
    contains("HTTP/1.1 503 "); contains("\"durable_acknowledged\":false");
    contains("\"reason\":\"storage_failure\"");
    contains("\"transition_acknowledged\":false"); contains("\"closed\":true");
    TEST_ASSERT_NULL(strstr(response, "\"transitioned\":"));
    attach(false); result = IRR_WC_CLEAN_OK;
    call(irr_wc_control_run_open, open_body, NULL);
    contains("200 OK"); contains("\"transition_acknowledged\":true"); contains("\"durable\":false");
    contains("\"durable_acknowledged\":false");
}

static void test_wide_metadata_and_digest_bytes_are_lossless_json(void)
{
    attach(true);
    state.closed = true;
    state.guard_version = 2;
    state.run_token_highwater = UINT64_MAX;
    state.previous_closed_token = UINT64_MAX - 1;
    state.config_revision = UINT64_C(9007199254740993);
    state.opened_us = INT64_MAX;
    state.close.run_token = UINT64_MAX;
    state.close.operation_id_highwater = UINT64_MAX;
    state.close.config_revision = UINT64_MAX;
    state.close.budget_profile_id = UINT64_MAX;
    state.close.quiescence_generation = UINT64_MAX;
    state.close.now_us = INT64_MAX;
    state.close.policy_count = UINT32_MAX;
    state.close.desired_enable_on_restart = false;
    for (size_t i = 0; i < IRR_OPERATION_STORE_DIGEST_BYTES; ++i) {
        state.bound_config_digest[i] = (uint8_t)i;
        state.close.config_digest[i] = (uint8_t)(0xffu - i);
        state.close.policy_digest[i] = (uint8_t)(0x80u + i);
    }
    call(irr_wc_control_run_get, NULL, NULL);
    contains("\"run_token_highwater\":\"18446744073709551615\"");
    contains("\"previous_closed_token\":\"18446744073709551614\"");
    contains("\"config_revision\":\"9007199254740993\"");
    contains("\"budget_profile_id\":\"18446744073709551615\"");
    contains("\"quiescence_generation\":\"18446744073709551615\"");
    contains("\"operation_id_highwater\":\"18446744073709551615\"");
    contains("\"opened_us\":\"9223372036854775807\"");
    contains("\"desired_enable_on_restart\":false");
    contains("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
    contains("fffefdfcfbfaf9f8f7f6f5f4f3f2f1f0efeeedecebeae9e8e7e6e5e4e3e2e1e0");
    contains("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f");
    state.close.desired_enable_on_restart = true;
    result = IRR_WC_CLEAN_STORAGE;
    call(irr_wc_control_run_close, close_body, NULL);
    contains("HTTP/1.1 503 "); contains("\"desired_enable_on_restart\":true");
    contains("\"durable_acknowledged\":false");
}

static void test_readiness_diagnostics_are_scoped_lossless_and_never_permits(void)
{
    attach(true);
    readiness.reasons = IRR_CCU_READINESS_FROZEN | IRR_CCU_READINESS_CLOCK;
    readiness.selected_zone.reasons = IRR_CCU_READINESS_ZONE_DISARMED;
    readiness.effective_revision = UINT64_MAX;
    readiness.inventory_ul = UINT64_MAX;
    readiness.admission_eligible = true; /* Incomplete owner evidence cannot imply eligibility. */
    readiness.queued_count = 2; readiness.queue_capacity = 4;
    readiness.admitted_count = 3; readiness.admission_capacity = 4;
    readiness.queue_has_capacity = true;
    call(irr_wc_control_readiness_get, NULL, "zone_id=18446744073709551615");
    contains("200 OK");
    contains("\"effective_revision\":\"18446744073709551615\"");
    contains("\"inventory_ul\":\"18446744073709551615\"");
    contains("\"zone_id\":\"18446744073709551615\"");
    contains("{\"code\":\"run_frozen\",\"scope\":\"global\"}");
    contains("{\"code\":\"zone_disarmed\",\"scope\":\"zone\"}");
    contains("\"eligibility_complete\":false");
    contains("\"admission_eligible\":false");
    contains("\"queue\":{\"waiting\":2,\"capacity\":4,\"admitted\":3,\"admission_capacity\":4,\"has_capacity\":true,\"deadline_includes_wait\":true}");
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, received_revision);
    call(irr_wc_control_readiness_get, NULL, NULL);
    contains("200 OK"); contains("\"selected_zone\":null");
    TEST_ASSERT_EQUAL_UINT(2, readiness_reads);
    TEST_ASSERT_EQUAL_UINT(0, reads);
    TEST_ASSERT_EQUAL_UINT(0, closes);
    TEST_ASSERT_EQUAL_UINT(0, opens);
}

static void test_readiness_query_is_strict_and_errors_do_not_call_owner(void)
{
    static const char *invalid[] = {
        "zone_id=", "zone_id=0", "zone_id=01", "zone_id=-1", "zone_id=+1",
        "zone_id=1.0", "zone_id=1e0", "zone_id= 1", "zone_id=1 ",
        "zone_id=18446744073709551616", "zone_id=99999999999999999999999999999999",
        "zone_id=1&zone_id=2", "zone_id=1&", "zone_id=1&other=2", "other=1",
        "zone_id=%31", "zone_id=1%00", "zone_id=1#", "?zone_id=1", "&zone_id=1",
        "zone_id=1=2", "ZONE_ID=1", "zone_id=1;zone_id=2"
    };
    attach(true);
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        call(irr_wc_control_readiness_get, NULL, invalid[i]); contains("400 Bad Request");
    }
    call(irr_wc_control_readiness_get, "{}", NULL); contains("400 Bad Request");
    irr_http_request_t req = {0};
    memcpy(req.method, "POST", 5);
    invoke(irr_wc_control_readiness_get, &req); contains("400 Bad Request");
    memcpy(req.method, "GET", 4); req.body_too_large = true;
    invoke(irr_wc_control_readiness_get, &req); contains("400 Bad Request");
    req.body_too_large = false; memset(req.query, '1', sizeof(req.query));
    invoke(irr_wc_control_readiness_get, &req); contains("400 Bad Request");
    TEST_ASSERT_EQUAL_UINT(0, readiness_reads);
    TEST_ASSERT_EQUAL_UINT(0, reads);
    TEST_ASSERT_EQUAL_UINT(0, closes);
    TEST_ASSERT_EQUAL_UINT(0, opens);
}

static void test_readiness_all_reasons_fit_without_truncation(void)
{
    attach(true);
    readiness.reasons = (IRR_CCU_READINESS_ZONE_UNREACHABLE << 1u) - 1u;
    readiness.selected_zone.reasons = readiness.reasons;
    readiness.observed_at_us = INT64_MAX;
    readiness.effective_revision = UINT64_MAX;
    readiness.inventory_ul = UINT64_MAX;
    call(irr_wc_control_readiness_get, NULL, "zone_id=18446744073709551615");
    contains("200 OK");
    contains("\"observed_at_us\":\"9223372036854775807\"");
    contains("\"effective_revision\":\"18446744073709551615\"");
    contains("{\"code\":\"store_unavailable\",\"scope\":\"global\"}");
    contains("{\"code\":\"zone_unreachable\",\"scope\":\"global\"}");
    contains("{\"code\":\"store_unavailable\",\"scope\":\"zone\"}");
    contains("{\"code\":\"zone_unreachable\",\"scope\":\"zone\"}");
    TEST_ASSERT_EQUAL_UINT(1, readiness_reads);
    TEST_ASSERT_EQUAL_UINT(0, opens);
    TEST_ASSERT_EQUAL_UINT(0, closes);
}

static void test_readiness_missing_or_failed_callback_is_unavailable_not_inhibited(void)
{
    call(irr_wc_control_readiness_get, NULL, NULL); contains("HTTP/1.1 503 ");
    attach(true);
    state_available = false;
    call(irr_wc_control_readiness_get, NULL, NULL); contains("HTTP/1.1 503 ");
    contains("readiness_unavailable");
    irr_wc_control_run_source_t port = {
        &context, false, owner_state, owner_close, owner_open, NULL, NULL
    };
    TEST_ASSERT_TRUE(irr_wc_control_run_set_source(&port));
    call(irr_wc_control_readiness_get, NULL, NULL); contains("HTTP/1.1 503 ");
    TEST_ASSERT_EQUAL_UINT(1, readiness_reads);
    TEST_ASSERT_EQUAL_UINT(0, reads);
}

static void test_shared_projection_is_pure_and_conservative(void)
{
    char body[2048];
    size_t length = 0;
    attach(true);
    TEST_ASSERT_TRUE(irr_wc_control_run_attached());
    state.owned = true;
    readiness.run_owned = true;
    readiness.global_ready = true;
    readiness.admission_eligible = true;
    TEST_ASSERT_TRUE(irr_wc_control_run_project(body, sizeof(body), &length));
    TEST_ASSERT_EQUAL_size_t(strlen(body), length);
    TEST_ASSERT_NOT_NULL(strstr(body, "\"phase\":\"open\""));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"state\":\"eligibility_unknown\""));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"admission_eligible\":false"));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"readiness_scope\":\"global\""));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"selected_zone\":null"));
    readiness.eligibility_complete = true;
    TEST_ASSERT_TRUE(irr_wc_control_run_project(body, sizeof(body), &length));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"state\":\"ready\""));
    readiness.reasons = IRR_CCU_READINESS_CLOCK | IRR_CCU_READINESS_BUDGET;
    TEST_ASSERT_TRUE(irr_wc_control_run_project(body, sizeof(body), &length));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"state\":\"inhibited\""));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"code\":\"clock_invalid\""));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"code\":\"budget_not_ready\""));
    readiness.control_suspended = true;
    TEST_ASSERT_TRUE(irr_wc_control_run_project(body, sizeof(body), &length));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"phase\":\"suspended\""));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"authority\":false"));
    state.closed = true;
    TEST_ASSERT_TRUE(irr_wc_control_run_project(body, sizeof(body), &length));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"phase\":\"closed\""));
    state.revoked = true;
    TEST_ASSERT_TRUE(irr_wc_control_run_project(body, sizeof(body), &length));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"phase\":\"revoked\""));
    state_available = false;
    TEST_ASSERT_TRUE(irr_wc_control_run_project(body, sizeof(body), &length));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"phase\":null"));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"state\":\"unavailable\""));
    TEST_ASSERT_NULL(strstr(body, "opened_us"));
    TEST_ASSERT_NULL(strstr(body, "policy_digest"));
    irr_operation_store_run_state_t partial = state;
    TEST_ASSERT_FALSE(irr_wc_control_run_read_state(&partial));
    TEST_ASSERT_FALSE(partial.owned);
    TEST_ASSERT_FALSE(partial.revoked);
    TEST_ASSERT_FALSE(irr_wc_control_run_read_state(NULL));
    TEST_ASSERT_FALSE(irr_wc_control_run_read_readiness(0, NULL));
    TEST_ASSERT_FALSE(irr_wc_control_run_project(body, 1, &length));
    TEST_ASSERT_EQUAL_UINT(0, closes);
    TEST_ASSERT_EQUAL_UINT(0, opens);
}

static void test_recover_strict_typed_cas_and_lost_response_readback(void)
{
    const char *body = "{\"expected_revision\":\"7\",\"expected_run_token\":\"9007199254740993\","
        "\"expected_operation_highwater\":\"18446744073709551614\"}";
    attach(true);
    state.closed = state.recovered = true;
    call(irr_wc_control_run_recover, body, NULL);
    contains("200 OK"); contains("\"durable_acknowledged\":true");
    contains("\"recovery_supported\":true");
    contains("\"recovered\":true"); contains("\"owned\":false");
    TEST_ASSERT_EQUAL_UINT64(7, received_revision);
    TEST_ASSERT_EQUAL_UINT64(UINT64_C(9007199254740993), received_token);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX - 1, received_highwater);
    call(irr_wc_control_run_recover, body, NULL);
    contains("200 OK");
    TEST_ASSERT_EQUAL_UINT(2, recovers);
    result = IRR_WC_CLEAN_STORAGE;
    call(irr_wc_control_run_recover, body, NULL);
    contains("503 "); contains("\"durable_acknowledged\":false");
    static const char *invalid[] = {
        "{}", "{\"expected_revision\":7}",
        "{\"expected_revision\":\"7\",\"expected_run_token\":\"0\",\"expected_operation_highwater\":\"0\"}",
        "{\"expected_revision\":\"7\",\"expected_run_token\":\"1\",\"expected_operation_highwater\":\"0\",\"enable\":true}",
        "{\"expected_revision\":\"7\",\"expected_run_token\":\"1\",\"expected_run_token\":\"1\",\"expected_operation_highwater\":\"0\"}",
        "{\"expected_revision\":\"7\",\"expected_run_token\":\"01\",\"expected_operation_highwater\":\"0\"}"
    };
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        call(irr_wc_control_run_recover, invalid[i], NULL);
        contains("400 ");
    }
    for (size_t n = 0; n < strlen(body); ++n) {
        char truncated[192]; memcpy(truncated, body, n); truncated[n] = '\0';
        call(irr_wc_control_run_recover, truncated, NULL); contains("400 ");
    }
    TEST_ASSERT_EQUAL_UINT(3, recovers);
    TEST_ASSERT_EQUAL_UINT(0, opens); TEST_ASSERT_EQUAL_UINT(0, closes);
    attach(false);
    call(irr_wc_control_run_recover, body, NULL);
    contains("503 "); contains("\"recovery_supported\":false");
    TEST_ASSERT_EQUAL_UINT(3, recovers);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_recover_strict_typed_cas_and_lost_response_readback);
    RUN_TEST(test_shared_projection_is_pure_and_conservative);
    RUN_TEST(test_readiness_diagnostics_are_scoped_lossless_and_never_permits);
    RUN_TEST(test_readiness_query_is_strict_and_errors_do_not_call_owner);
    RUN_TEST(test_readiness_all_reasons_fit_without_truncation);
    RUN_TEST(test_readiness_missing_or_failed_callback_is_unavailable_not_inhibited);
    RUN_TEST(test_source_lifecycle_is_copied_atomic_and_detachable);
    RUN_TEST(test_false_flags_and_uint64_boundaries_reach_owner_losslessly);
    RUN_TEST(test_strict_syntax_and_every_truncated_prefix_never_transition);
    RUN_TEST(test_queries_and_get_bodies_never_mutate);
    RUN_TEST(test_all_reason_maps_and_unknown_results_are_bounded);
    RUN_TEST(test_readonly_phases_do_not_restore_ownership);
    RUN_TEST(test_state_failure_never_changes_transition_outcome_or_durability);
    RUN_TEST(test_wide_metadata_and_digest_bytes_are_lossless_json);
    return UNITY_END();
}
