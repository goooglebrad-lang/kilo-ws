// Requirements: SYS-T-003, SYS-T-005
#include "unity.h"
#include <stdio.h>
#include <string.h>
#include "controllers/wc/api/operation_api.h"
#include "controllers/wc/api/wc_api.h"

static char response[8192];
static size_t response_size;
static bool ready, duplicate, stopped;
static unsigned starts;
static unsigned aborts, stops;
static bool abort_available;
static irr_wc_operation_abort_result_t abort_result;
static irr_operation_store_status_t result;
static irr_operation_view_t view;
static irr_operation_key_t received_key;
static irr_operation_store_identity_t identity;
static bool identity_available;
static unsigned identities;
static irr_operation_page_t history_page;
static irr_operation_store_status_t history_status;
static unsigned history_reads;
static irr_operation_view_t history_entries[IRR_OPERATION_STORE_SLOTS];
static uint16_t history_entry_count;
static bool history_scan_mode;
static irr_ccu_queue_snapshot_t queue_snapshot;
static bool queue_available;
static unsigned queue_reads, queue_cancels;
static irr_ccu_cancel_queued_result_t cancel_result;

static bool owner_queue(void *ctx, irr_ccu_queue_snapshot_t *out)
{ (void)ctx; ++queue_reads; *out = queue_snapshot; return queue_available; }
static irr_ccu_cancel_queued_result_t owner_cancel_queued(void *ctx, const uint8_t authority[16], uint64_t id)
{
    (void)ctx; ++queue_cancels;
    TEST_ASSERT_EQUAL_MEMORY(identity.bytes, authority, 16);
    TEST_ASSERT_EQUAL_UINT64(UINT64_C(18446744073709551615), id);
    return cancel_result;
}

static int write_response(void *ctx, const uint8_t *data, size_t length)
{
    (void)ctx;
    if (length >= sizeof(response) - response_size) return -1;
    memcpy(response + response_size, data, length);
    response_size += length;
    response[response_size] = '\0';
    return 0;
}

static bool owner_ready(void *ctx) { (void)ctx; return ready; }
static bool owner_identity(void *ctx, irr_operation_store_identity_t *out)
{
    TEST_ASSERT_EQUAL_PTR(&identity, ctx);
    ++identities;
    *out = identity;
    return identity_available;
}
static irr_operation_store_status_t owner_start(void *ctx, uint64_t zone, uint64_t revision,
    const irr_operation_key_t *key, irr_operation_view_t *out, bool *is_duplicate)
{
    (void)ctx;
    ++starts;
    TEST_ASSERT_EQUAL_UINT64(17, zone);
    TEST_ASSERT_EQUAL_UINT64(4, revision);
    received_key = *key;
    *out = view;
    *is_duplicate = duplicate;
    return result;
}
static bool owner_get(void *ctx, irr_operation_id_t id, irr_operation_view_t *out)
{
    (void)ctx;
    if (id != view.id) return false;
    *out = view;
    return true;
}
static irr_operation_store_status_t lookup_status;
static unsigned lookup_calls;
static irr_operation_store_status_t owner_get_status(void *ctx, irr_operation_id_t id, irr_operation_view_t *out)
{
    (void)ctx; ++lookup_calls;
    if (lookup_status != IRR_OPERATION_STORE_OK) return lookup_status;
    if (id != view.id) return IRR_OPERATION_STORE_ERR_NOT_FOUND;
    *out = view; return IRR_OPERATION_STORE_OK;
}
static bool owner_stop(void *ctx, irr_operation_id_t id)
{
    (void)ctx;
    ++stops;
    stopped = id == view.id;
    return stopped;
}
static bool owner_abort(void *ctx, irr_wc_operation_abort_result_t *out)
{
    TEST_ASSERT_EQUAL_PTR(&abort_result, ctx);
    ++aborts;
    *out = abort_result;
    return abort_available;
}
static bool owner_budget(void *ctx, irr_budget_t *out,
                         irr_operation_budget_profile_t *profile, bool *is_ready)
{
    (void)ctx;
    memset(profile, 0, sizeof(*profile));
    profile->id = 7;
    profile->capacity_ul = UINT64_C(50000000);
    profile->reserve_ul = UINT64_C(1000000);
    profile->count = 1;
    (void)irr_budget_init(out, profile->capacity_ul, profile->reserve_ul);
    (void)irr_budget_reconcile_tank(out, UINT64_C(10000000));
    *is_ready = ready;
    if (!ready) { out->tank_known = false; out->uncertain = true; }
    return true;
}

static irr_operation_store_status_t owner_history(void *ctx, uint16_t offset,
    const uint8_t *generation, irr_operation_page_t *out)
{
    (void)ctx; (void)generation;
    ++history_reads;
    if (!history_scan_mode) { *out = history_page; return history_status; }
    if (history_status != IRR_OPERATION_STORE_OK) return history_status;
    if (offset > history_entry_count) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    memset(out, 0, sizeof(*out));
    out->identity = identity;
    memcpy(out->generation, history_page.generation, sizeof(out->generation));
    out->total = history_entry_count;
    out->offset = offset;
    out->retained_highwater_id = history_entry_count ? history_entries[0].id : 0;
    for (uint16_t i = offset; i < history_entry_count && out->count < IRR_OPERATION_PAGE_SIZE; ++i)
        out->entries[out->count++] = history_entries[i];
    out->has_more = (unsigned)offset + out->count < history_entry_count;
    return IRR_OPERATION_STORE_OK;
}

void setUp(void)
{
    (void)irr_wc_operation_set_source(NULL);
    memset(&view, 0, sizeof(view));
    view.id = UINT64_C(9007199254740993);
    view.zone_id = 17;
    view.effective_revision = 4;
    view.phase = IRR_OP_PHASE_QUEUED;
    view.requested_ul = UINT64_C(9007199254740995);
    view.common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    view.estimated_destination_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    view.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    ready = true; duplicate = false; stopped = false; starts = 0;
    aborts = 0; stops = 0; abort_available = true;
    memset(&abort_result, 0, sizeof(abort_result));
    abort_result.dispatched = true;
    abort_result.control_suspended = true;
    abort_result.durable_result = IRR_OPERATION_STORE_OK;
    result = IRR_OPERATION_STORE_OK;
    memset(&identity, 0, sizeof(identity));
    identity.bytes[0] = 0x01;
    identity.bytes[1] = 0xab;
    identity.bytes[15] = 0xff;
    identity_available = true; identities = 0;
    memset(&history_page, 0, sizeof(history_page));
    history_page.identity = identity;
    memset(history_page.generation, 0x11, sizeof(history_page.generation));
    history_page.total = history_page.count = 1;
    history_page.retained_highwater_id = view.id;
    history_page.entries[0] = view;
    history_page.entries[0].started_us = IRR_TIME_NEVER;
    history_page.entries[0].finished_us = IRR_TIME_NEVER;
    history_status = IRR_OPERATION_STORE_OK;
    history_reads = 0;
    history_scan_mode = false;
    history_entry_count = 0;
    memset(history_entries, 0, sizeof(history_entries));
    lookup_status = IRR_OPERATION_STORE_OK; lookup_calls = 0;
    memset(&queue_snapshot, 0, sizeof(queue_snapshot));
    memcpy(queue_snapshot.authority, identity.bytes, 16);
    queue_snapshot.store_ready = true;
    queue_available = true; queue_reads = queue_cancels = 0;
    cancel_result = IRR_CCU_CANCEL_QUEUED_COMMITTED;
}
void tearDown(void) { (void)irr_wc_operation_set_source(NULL); }

static void attach(void)
{
    irr_wc_operation_source_t source = {0};
    source.ready = owner_ready; source.start = owner_start;
    source.get = owner_get; source.stop = owner_stop; source.durable = true;
    source.history = owner_history;
    source.get_status = owner_get_status;
    source.queue = owner_queue; source.cancel_queued = owner_cancel_queued;
    TEST_ASSERT_TRUE(irr_wc_operation_set_source(&source));
}

static void call(irr_http_handler_t handler, const char *body, const char *query)
{
    irr_http_request_t req;
    memset(&req, 0, sizeof(req));
    if (handler == irr_wc_operation_history || handler == irr_wc_operation_get || handler == irr_wc_operation_queue)
        memcpy(req.method, "GET", 4);
    if (handler == irr_wc_operation_cancel_queued) memcpy(req.method, "POST", 5);
    if (body) { req.body_len = strlen(body); memcpy(req.body, body, req.body_len); }
    if (query) snprintf(req.query, sizeof(req.query), "%s", query);
    irr_http_stream_t stream = {NULL, NULL, write_response};
    irr_http_response_t resp = {.stream = &stream};
    response_size = 0; response[0] = '\0';
    handler(&req, &resp);
}

static const char *valid = "{\"zone_id\":\"17\",\"expected_revision\":\"4\","
    "\"idempotency_key\":\"0123456789abcdef0123456789abcdef\"}";

static void test_keyed_start_and_duplicate_outcomes_are_lossless(void)
{
    attach();
    call(irr_wc_operation_start, valid, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"id\":\"9007199254740993\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"requested_ul\":\"9007199254740995\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"common_meter_ul\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"new_admission\":true"));
    TEST_ASSERT_EQUAL_HEX8(0x01, received_key.bytes[0]);
    TEST_ASSERT_EQUAL_HEX8(0xef, received_key.bytes[15]);
    duplicate = true;
    call(irr_wc_operation_start, valid, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "\"duplicate\":true"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"new_admission\":false"));
}

static void test_strict_start_rejects_invalid_input_before_owner(void)
{
    static const char *invalid[] = {
        "{}", "[]", "null", "{\"zone_id\":\"17\"}",
        "{\"zone_id\":17,\"expected_revision\":\"4\",\"idempotency_key\":\"0123456789abcdef0123456789abcdef\"}",
        "{\"zone_id\":\"017\",\"expected_revision\":\"4\",\"idempotency_key\":\"0123456789abcdef0123456789abcdef\"}",
        "{\"zone_id\":\"18446744073709551616\",\"expected_revision\":\"4\",\"idempotency_key\":\"0123456789abcdef0123456789abcdef\"}",
        "{\"zone_id\":\"17\",\"expected_revision\":\"4\",\"idempotency_key\":\"00000000000000000000000000000000\"}",
        "{\"zone_id\":\"17\",\"expected_revision\":\"4\",\"idempotency_key\":\"0123456789ABCDEF0123456789ABCDEF\"}",
        "{\"zone_id\":\"17\",\"zone_id\":\"17\",\"expected_revision\":\"4\",\"idempotency_key\":\"0123456789abcdef0123456789abcdef\"}",
        "{\"zone_id\":\"17\",\"expected_revision\":\"4\",\"idempotency_key\":\"0123456789abcdef0123456789abcdef\",\"pump\":1}",
        "{\"zone_id\":\"17\",\"expected_revision\":\"4\",\"idempotency_key\":\"0123456789abcdef0123456789abcdef\"}x"
    };
    attach();
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        call(irr_wc_operation_start, invalid[i], NULL);
        TEST_ASSERT_NOT_NULL(strstr(response, "400 Bad Request"));
    }
    TEST_ASSERT_EQUAL_UINT32(0, starts);
    char prefix[256];
    for (size_t length = 0; length < strlen(valid); ++length) {
        memcpy(prefix, valid, length); prefix[length] = '\0';
        call(irr_wc_operation_start, prefix, NULL);
        TEST_ASSERT_NOT_NULL(strstr(response, "400 Bad Request"));
    }
    TEST_ASSERT_EQUAL_UINT32(0, starts);
}

static void test_lifecycle_readback_and_failed_source_replacement(void)
{
    call(irr_wc_operation_start, valid, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "503"));
    attach();
    irr_wc_operation_source_t incomplete = {0};
    TEST_ASSERT_FALSE(irr_wc_operation_set_source(&incomplete));
    TEST_ASSERT_TRUE(irr_wc_operation_attached());
    call(irr_wc_operation_get, NULL, "id=9007199254740993");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"new_admission\":false"));
    call(irr_wc_operation_get, NULL, "id=9007199254740992");
    TEST_ASSERT_NOT_NULL(strstr(response, "404"));
    const char *bad[] = {"", "id=0", "id=01", "id=-1", "id=18446744073709551616", "id=1&id=2", "other=1"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        call(irr_wc_operation_get, NULL, bad[i]);
        TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    }
    ready = false;
    result = IRR_OPERATION_STORE_ERR_SUSPENDED;
    call(irr_wc_operation_start, valid, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "409"));
    TEST_ASSERT_EQUAL_UINT32(1, starts);
    TEST_ASSERT_NOT_NULL(strstr(response, "\"ready\":false"));
    result = IRR_OPERATION_STORE_OK;
    duplicate = true;
    view.phase = IRR_OP_PHASE_TERMINAL;
    view.outcome = IRR_OP_OUTCOME_UNCERTAIN;
    call(irr_wc_operation_start, valid, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"duplicate\":true"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"new_admission\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"ready\":false"));
    call(irr_wc_operation_get, NULL, "id=9007199254740993");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"ready\":false"));
}

static void test_owner_errors_do_not_claim_admission(void)
{
    const irr_operation_store_status_t errors[] = {
        IRR_OPERATION_STORE_ERR_CONFLICT, IRR_OPERATION_STORE_ERR_STORAGE,
        IRR_OPERATION_STORE_ERR_FULL, IRR_OPERATION_STORE_ERR_SUSPENDED,
        IRR_OPERATION_STORE_ERR_QUEUE_FULL
    };
    const char *statuses[] = {"409", "503", "507", "409", "409"};
    attach();
    for (size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i) {
        result = errors[i];
        call(irr_wc_operation_start, valid, NULL);
        TEST_ASSERT_NOT_NULL(strstr(response, statuses[i]));
        TEST_ASSERT_NULL(strstr(response, "\"new_admission\":true"));
    }
}

static void test_stop_remains_available_without_storage_readiness(void)
{
    attach(); ready = false;
    call(irr_wc_operation_stop, "{\"id\":\"9007199254740993\"}", NULL);
    TEST_ASSERT_TRUE(stopped);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"completion\":\"pending\""));
    call(irr_wc_operation_stop, "{\"id\":\"1\",\"id\":\"2\"}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    call(irr_wc_operation_stop, "{\"id\":\"1\"}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "404"));
}

static void test_budget_readback_never_invents_measured_inventory(void)
{
    call(irr_wc_budget_get, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "503"));
    irr_wc_operation_source_t input = {0};
    input.ready = owner_ready; input.start = owner_start; input.get = owner_get;
    input.stop = owner_stop; input.budget = owner_budget; input.durable = true;
    TEST_ASSERT_TRUE(irr_wc_operation_set_source(&input));
    call(irr_wc_budget_get, NULL, "unexpected=1");
    TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    call(irr_wc_budget_get, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"source\":\"durable_ledger\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"inventory_ul\":\"10000000\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"spendable_ul\":\"9000000\""));
    ready = false;
    call(irr_wc_budget_get, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "\"inventory_ul\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"uncertain\":true"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"spendable_ul\":\"0\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"ready\":false"));
}

static void attach_abort(void)
{
    irr_wc_operation_source_t input = {0};
    input.ctx = &abort_result;
    input.ready = owner_ready; input.start = owner_start; input.get = owner_get;
    input.stop = owner_stop; input.abort = owner_abort; input.durable = true;
    TEST_ASSERT_TRUE(irr_wc_operation_set_source(&input));
}

static void test_abort_requires_strict_empty_object_before_dispatch(void)
{
    const char *invalid[] = {
        "", "[]", "null", "{", "}", "{,}", "{}x", "{}{}", "{\"id\":\"1\"}",
        "{\"id\":\"1\",\"id\":\"1\"}", "{\"resume\":true}", "{\"force\":true}",
        "{\"\\u0069d\":\"1\"}", "{\"\":null}"
    };
    attach_abort();
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        call(irr_wc_operation_abort, invalid[i], NULL);
        TEST_ASSERT_NOT_NULL(strstr(response, "400 Bad Request"));
    }
    call(irr_wc_operation_abort, "{}", "id=1");
    TEST_ASSERT_NOT_NULL(strstr(response, "400 Bad Request"));
    TEST_ASSERT_EQUAL_UINT32(0, aborts);
    call(irr_wc_operation_abort, " \t{ \r\n } \n", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(1, aborts);
}

static void test_abort_optional_callback_and_atomic_source_replacement(void)
{
    call(irr_wc_operation_abort, "{}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "abort_unavailable"));
    attach();
    call(irr_wc_operation_abort, "{}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "503"));
    TEST_ASSERT_NOT_NULL(strstr(response, "abort_unavailable"));
    attach_abort();
    irr_wc_operation_source_t invalid = {0};
    invalid.abort = owner_abort;
    TEST_ASSERT_FALSE(irr_wc_operation_set_source(&invalid));
    call(irr_wc_operation_abort, "{}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    attach(); /* Complete replacement clears the optional callback too. */
    call(irr_wc_operation_abort, "{}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "abort_unavailable"));
    TEST_ASSERT_EQUAL_UINT32(1, aborts);
}

static void test_repeated_abort_reports_owner_diagnostics_not_completion(void)
{
    attach_abort(); ready = false;
    abort_result.recovery_required = true;
    abort_result.recovery_commands_pending = true;
    for (unsigned i = 0; i < 2; ++i) {
        call(irr_wc_operation_abort, "{}", NULL);
        TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
        TEST_ASSERT_NOT_NULL(strstr(response, "\"abort_requested\":true"));
        TEST_ASSERT_NOT_NULL(strstr(response, "\"completion\":\"pending\""));
        TEST_ASSERT_NOT_NULL(strstr(response, "\"control_suspended\":true"));
        TEST_ASSERT_NOT_NULL(strstr(response, "\"recovery_required\":true"));
        TEST_ASSERT_NOT_NULL(strstr(response, "\"recovery_commands_pending\":true"));
        TEST_ASSERT_NOT_NULL(strstr(response, "\"ready\":false"));
        TEST_ASSERT_NULL(strstr(response, "isolation"));
    }
    TEST_ASSERT_EQUAL_UINT32(2, aborts);
    TEST_ASSERT_EQUAL_UINT32(0, starts);
    TEST_ASSERT_EQUAL_UINT32(0, stops);
    abort_result.durable_result = IRR_OPERATION_STORE_ERR_STORAGE;
    call(irr_wc_operation_abort, "{}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "503"));
    TEST_ASSERT_NOT_NULL(strstr(response, "abort_incomplete"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"abort_requested\":true"));
    abort_result.dispatched = false;
    abort_result.control_suspended = false;
    abort_result.durable_result = IRR_OPERATION_STORE_OK;
    call(irr_wc_operation_abort, "{}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "503"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"abort_requested\":false"));
    abort_available = false;
    call(irr_wc_operation_abort, "{}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "abort_unavailable"));
    TEST_ASSERT_NULL(strstr(response, "\"abort_requested\":true"));
}

static void test_stop_ids_are_strict_and_independent_from_abort(void)
{
    const char *invalid[] = {
        "{}", "{\"id\":1}", "{\"id\":\"0\"}", "{\"id\":\"01\"}",
        "{\"id\":\"+1\"}", "{\"id\":\"-1\"}", "{\"id\":\"18446744073709551616\"}",
        "{\"id\":\"1\",\"id\":\"1\"}", "{\"id\":\"1\",\"all\":true}",
        "{\"operation_id\":\"1\"}", "{\"id\":\"1\"}x"
    };
    attach_abort();
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        call(irr_wc_operation_stop, invalid[i], NULL);
        TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    }
    TEST_ASSERT_EQUAL_UINT32(0, stops);
    view.id = UINT64_MAX;
    call(irr_wc_operation_stop, "{\"id\":\"18446744073709551615\"}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_TRUE(stopped);
    call(irr_wc_operation_stop, "{\"id\":\"18446744073709551614\"}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "404"));
    TEST_ASSERT_EQUAL_UINT32(0, aborts);
    call(irr_wc_operation_abort, "{}", NULL);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, view.id);
    TEST_ASSERT_EQUAL_UINT32(2, stops);
    call(irr_wc_operation_get, NULL, "id=18446744073709551615");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
}

static void test_routes_keep_typed_stop_and_abort_distinct(void)
{
    size_t count = 0;
    const irr_http_route_t *routes = irr_wc_api_routes(&count);
    unsigned matched = 0;
    attach_abort();
    for (size_t i = 0; i < count; ++i) {
        if (strcmp(routes[i].method, "POST")) continue;
        if (!strcmp(routes[i].path, "/api/v1/operations/abort")) {
            TEST_ASSERT_TRUE(routes[i].handler == irr_wc_operation_abort);
            ++matched;
        } else if (!strcmp(routes[i].path, "/api/v1/operations/stop")) {
            TEST_ASSERT_TRUE(routes[i].handler == irr_wc_operation_stop);
            ++matched;
        } else if (!strcmp(routes[i].path, "/api/v1/watering/stop")) {
            call(routes[i].handler, "{\"vc_serial\":\"VC-0001\"}", NULL);
            TEST_ASSERT_NOT_NULL(strstr(response, "409"));
            TEST_ASSERT_NOT_NULL(strstr(response, "operation_id_required"));
            TEST_ASSERT_NOT_NULL(strstr(response, "/api/v1/operations/stop"));
            ++matched;
        }
    }
    TEST_ASSERT_EQUAL_UINT32(3, matched);
    TEST_ASSERT_EQUAL_UINT32(0, aborts);
    TEST_ASSERT_EQUAL_UINT32(0, stops);
}

static void attach_identity(void)
{
    irr_wc_operation_source_t input = {0};
    input.ctx = &identity;
    input.ready = owner_ready; input.start = owner_start; input.get = owner_get;
    input.stop = owner_stop; input.identity = owner_identity; input.durable = true;
    TEST_ASSERT_TRUE(irr_wc_operation_set_source(&input));
}

static void test_authority_and_actual_view_key_are_lossless(void)
{
    attach_identity();
    call(irr_wc_operation_authority, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "{\"identity\":\"01ab00000000000000000000000000ff\",\"retained_lookup\":false}"));
    /* Deliberately differ from the request: only the returned owner view is evidence. */
    memset(view.client_key.bytes, 0xcd, sizeof(view.client_key.bytes));
    call(irr_wc_operation_start, valid, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "\"client_key\":\"cdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcd\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"authority\":\"01ab00000000000000000000000000ff\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"effective_revision\":\"4\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"zone_id\":\"17\""));
    duplicate = true;
    call(irr_wc_operation_start, valid, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "\"duplicate\":true"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"client_key\":\"cdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcd\""));
    call(irr_wc_operation_get, NULL, "id=9007199254740993");
    TEST_ASSERT_NOT_NULL(strstr(response, "\"client_key\":\"cdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcd\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"authority\":\"01ab00000000000000000000000000ff\""));
    TEST_ASSERT_EQUAL_UINT32(0, stops);
    TEST_ASSERT_EQUAL_UINT32(0, aborts);
}

static void test_authority_missing_failed_or_zero_is_never_fabricated(void)
{
    call(irr_wc_operation_authority, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "503"));
    TEST_ASSERT_NOT_NULL(strstr(response, "identity_unavailable"));
    attach();
    call(irr_wc_operation_get, NULL, "id=9007199254740993");
    TEST_ASSERT_NOT_NULL(strstr(response, "\"authority\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"client_key\":\"00000000000000000000000000000000\""));
    attach_identity();
    identity_available = false;
    call(irr_wc_operation_authority, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "503"));
    TEST_ASSERT_NULL(strstr(response, "\"identity\":"));
    call(irr_wc_operation_start, valid, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"authority\":null"));
    identity_available = true;
    memset(&identity, 0, sizeof(identity));
    call(irr_wc_operation_authority, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "identity_unavailable"));
    call(irr_wc_operation_get, NULL, "id=9007199254740993");
    TEST_ASSERT_NOT_NULL(strstr(response, "\"authority\":null"));
}

static void test_authority_query_route_and_atomic_source_replacement(void)
{
    attach_identity();
    const char *queries[] = {"id=1", "identity=", "unknown=1", "id=1&id=1"};
    for (size_t i = 0; i < sizeof(queries) / sizeof(queries[0]); ++i) {
        call(irr_wc_operation_authority, NULL, queries[i]);
        TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    }
    TEST_ASSERT_EQUAL_UINT32(0, identities);
    irr_wc_operation_source_t invalid = {0};
    invalid.identity = owner_identity;
    TEST_ASSERT_FALSE(irr_wc_operation_set_source(&invalid));
    call(irr_wc_operation_authority, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    size_t count = 0;
    const irr_http_route_t *routes = irr_wc_api_routes(&count);
    unsigned matched = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!strcmp(routes[i].method, "GET") &&
            !strcmp(routes[i].path, "/api/v1/operations/authority")) {
            TEST_ASSERT_TRUE(routes[i].handler == irr_wc_operation_authority);
            ++matched;
        }
    }
    TEST_ASSERT_EQUAL_UINT32(1, matched);
    attach();
    call(irr_wc_operation_authority, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "identity_unavailable"));
    call(irr_wc_operation_get, NULL, "id=9007199254740993");
    TEST_ASSERT_NOT_NULL(strstr(response, "\"authority\":null"));
    TEST_ASSERT_EQUAL_UINT32(1, identities);
    TEST_ASSERT_EQUAL_UINT32(0, starts);
    TEST_ASSERT_EQUAL_UINT32(0, stops);
    TEST_ASSERT_EQUAL_UINT32(0, aborts);
}

static void test_history_exact_values_unknowns_and_read_only_scope(void)
{
    attach(); ready = false;
    call(irr_wc_operation_history, NULL, "offset=0");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"coverage\":\"recent_owner_projection\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"complete_history\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"requested_ul\":\"9007199254740995\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"common_meter_ul\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"started_us\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"next_offset\":null"));
    TEST_ASSERT_NULL(strstr(response, "\"new_admission\""));
    TEST_ASSERT_NULL(strstr(response, "\"ready\""));
    TEST_ASSERT_EQUAL_UINT(1, history_reads);
    TEST_ASSERT_EQUAL_UINT(0, starts + stops + aborts);
}
static void test_history_strict_queries_never_call_owner(void)
{
    attach();
    const char *bad[] = {"offset=01", "offset=-1", "offset=1", "limit=100", "offset=0&", "offset=0&offset=0",
        "generation=abcd", "generation=111111111111111111111111111111111111111111111111111111111111111G"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        call(irr_wc_operation_history, NULL, bad[i]);
        TEST_ASSERT_NOT_NULL(strstr(response, "400 Bad Request"));
    }
    call(irr_wc_operation_history, "{}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "400 Bad Request"));
    TEST_ASSERT_EQUAL_UINT(0, history_reads);
}
static void test_history_and_retained_lookup_preserve_all_recorded_classifications(void)
{
    attach(); ready = false;
    for (unsigned rejection = IRR_OP_REJECT_NONE; rejection <= IRR_OP_REJECT_SUSPENDED; ++rejection) {
        for (unsigned isolation = IRR_ISOLATION_NONE; isolation <= IRR_ISOLATION_MECHANICAL; ++isolation) {
            view.rejection = (irr_operation_rejection_t)rejection;
            view.isolation_quality = (uint8_t)isolation;
            view.effective_revision = rejection % 2u ? UINT32_MAX : 0;
            view.phase = IRR_OP_PHASE_TERMINAL;
            view.outcome = IRR_OP_OUTCOME_UNCERTAIN;
            view.reserved_ul = UINT64_MAX;
            view.uncertain_ul = 0;
            view.started_us = IRR_TIME_NEVER;
            history_page.entries[0] = view;
            char fields[128];
            snprintf(fields, sizeof(fields), "\"rejection\":%u,\"effective_revision\":\"%s\"",
                     rejection, rejection % 2u ? "4294967295" : "0");
            char isolation_field[32];
            snprintf(isolation_field, sizeof(isolation_field), "\"isolation_quality\":%u,", isolation);
            for (unsigned retained = 0; retained < 2; ++retained) {
                call(retained ? irr_wc_operation_get : irr_wc_operation_history, NULL,
                     retained ? "id=9007199254740993" : "offset=0");
                TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
                TEST_ASSERT_NOT_NULL(strstr(response, fields));
                TEST_ASSERT_NOT_NULL(strstr(response, isolation_field));
                TEST_ASSERT_NOT_NULL(strstr(response, "\"phase\":10,\"outcome\":4"));
                TEST_ASSERT_NOT_NULL(strstr(response, "\"requested_ul\":\"9007199254740995\""));
                TEST_ASSERT_NOT_NULL(strstr(response, "\"reserved_ul\":\"18446744073709551615\""));
                TEST_ASSERT_NOT_NULL(strstr(response, "\"common_meter_ul\":null"));
                TEST_ASSERT_NOT_NULL(strstr(response, "\"estimated_destination_ul\":null"));
                TEST_ASSERT_NOT_NULL(strstr(response, "\"uncertain_ul\":\"0\""));
                TEST_ASSERT_NOT_NULL(strstr(response, "\"started_us\":null"));
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT32(0, starts + stops + aborts);
}
static void test_history_stale_unavailable_and_invalid_projection(void)
{
    attach();
    call(irr_wc_operation_history, NULL,
        "generation=2222222222222222222222222222222222222222222222222222222222222222");
    TEST_ASSERT_NOT_NULL(strstr(response, "409 Conflict"));
    history_status = IRR_OPERATION_STORE_ERR_CONFLICT;
    call(irr_wc_operation_history, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "snapshot_changed"));
    history_status = IRR_OPERATION_STORE_ERR_STORAGE;
    call(irr_wc_operation_history, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "HTTP/1.1 503 "));
    TEST_ASSERT_NULL(strstr(response, "\"entries\""));
    history_status = IRR_OPERATION_STORE_OK;
    history_page.count = IRR_OPERATION_PAGE_SIZE + 1;
    call(irr_wc_operation_history, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "invalid_history_projection"));
    (void)irr_wc_operation_set_source(NULL);
    call(irr_wc_operation_history, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "history_unavailable"));
}
static const char *filter_generation =
    "1111111111111111111111111111111111111111111111111111111111111111";

static void history_entry(unsigned index, uint64_t id, uint64_t zone, unsigned trigger,
                          unsigned outcome, int64_t accepted)
{
    irr_operation_view_t *v = &history_entries[index];
    memset(v, 0, sizeof(*v));
    v->id = id;
    v->zone_id = zone;
    v->trigger = (irr_operation_trigger_t)trigger;
    v->phase = IRR_OP_PHASE_TERMINAL;
    v->outcome = (irr_operation_outcome_t)outcome;
    v->accepted_us = accepted;
    v->started_us = accepted;
    v->finished_us = accepted;
    v->requested_ul = 100;
    v->reserved_ul = 100;
    v->common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    v->estimated_destination_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    v->uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    v->effective_revision = 4;
    v->client_key.bytes[0] = (uint8_t)index;
}

static void attach_scan(void)
{
    attach();
    history_scan_mode = true;
    history_entry_count = 6;
    history_entry(0, 600, 17, IRR_OP_TRIGGER_MANUAL, IRR_OP_OUTCOME_SUCCESS, 100);
    history_entry(1, 590, 17, IRR_OP_TRIGGER_SCHEDULED, IRR_OP_OUTCOME_FAILED, 200);
    history_entry(2, 580, 18, IRR_OP_TRIGGER_MANUAL, IRR_OP_OUTCOME_SUCCESS, 300);
    history_entry(3, 570, 17, IRR_OP_TRIGGER_MANUAL, IRR_OP_OUTCOME_SUCCESS, 400);
    history_entry(4, 560, 17, IRR_OP_TRIGGER_MOISTURE, IRR_OP_OUTCOME_CANCELLED, 500);
    history_entry(5, 550, 17, IRR_OP_TRIGGER_MANUAL, IRR_OP_OUTCOME_SUCCESS, 600);
}

static void test_history_filters_apply_to_bounded_scan_and_report_scope(void)
{
    attach_scan();
    call(irr_wc_operation_history, NULL, "zone_id=17");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"total_projected\":5"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"next_offset\":4"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"id\":\"600\""));
    TEST_ASSERT_NULL(strstr(response, "\"id\":\"580\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"filtered\":true"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"filters\":{\"zone_id\":\"17\",\"trigger\":null,\"outcome\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"complete_history\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"scan\":{\"scope\":\"bounded_recent_projection\",\"limit\":8,\"scanned\":6"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"truncated\":false,\"retained_gap\":true,\"complete\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"utc\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"time_basis\":\"per_operation_monotonic_us_not_utc\""));
    TEST_ASSERT_EQUAL_UINT(2, history_reads);
    TEST_ASSERT_EQUAL_UINT(0, starts + stops + aborts);

    call(irr_wc_operation_history, NULL, "zone_id=17&trigger=2&outcome=1");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"total_projected\":3"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"next_offset\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"trigger\":2,\"outcome\":1"));
    TEST_ASSERT_NULL(strstr(response, "\"id\":\"590\""));

    call(irr_wc_operation_history, NULL, "zone_id=18");
    TEST_ASSERT_NOT_NULL(strstr(response, "\"total_projected\":1"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"id\":\"580\""));

    call(irr_wc_operation_history, NULL, "outcome=3");
    TEST_ASSERT_NOT_NULL(strstr(response, "\"total_projected\":1"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"id\":\"590\""));

    call(irr_wc_operation_history, NULL, "trigger=1");
    TEST_ASSERT_NOT_NULL(strstr(response, "\"total_projected\":1"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"id\":\"560\""));

    call(irr_wc_operation_history, NULL, "zone_id=999");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"total_projected\":0"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"entries\":[]"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"next_offset\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"retained_highwater_id\":\"600\""));
    TEST_ASSERT_NULL(strstr(response, "history_unavailable"));
}

static void test_history_utc_range_is_half_open_and_explicitly_not_claimed(void)
{
    attach_scan();
    call(irr_wc_operation_history, NULL, "start=200&end=600");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"total_projected\":4"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"id\":\"590\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"id\":\"560\""));
    TEST_ASSERT_NULL(strstr(response, "\"id\":\"600\""));
    TEST_ASSERT_NULL(strstr(response, "\"id\":\"550\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"range\":{\"applied\":true,\"field\":\"accepted_us\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"semantics\":\"[start,end)\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"utc\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"start\":\"200\",\"end\":\"600\""));

    call(irr_wc_operation_history, NULL, "start=200&end=200");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"total_projected\":0"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"entries\":[]"));

    call(irr_wc_operation_history, NULL, "start=0");
    TEST_ASSERT_NOT_NULL(strstr(response, "\"total_projected\":6"));
}

static void test_history_filter_paging_requires_and_preserves_generation(void)
{
    attach_scan();
    call(irr_wc_operation_history, NULL, "zone_id=17");
    TEST_ASSERT_NOT_NULL(strstr(response, "\"next_offset\":4"));
    char query[256];
    (void)snprintf(query, sizeof(query), "offset=4&generation=%s&zone_id=17", filter_generation);
    call(irr_wc_operation_history, NULL, query);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"total_projected\":5"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"offset\":4"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"next_offset\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"id\":\"550\""));
    TEST_ASSERT_NULL(strstr(response, "\"id\":\"560\""));

    unsigned reads = history_reads;
    call(irr_wc_operation_history, NULL, "offset=4&zone_id=17");
    TEST_ASSERT_NOT_NULL(strstr(response, "400 Bad Request"));
    TEST_ASSERT_EQUAL_UINT(reads, history_reads);

    (void)snprintf(query, sizeof(query), "offset=6&generation=%s&zone_id=17", filter_generation);
    call(irr_wc_operation_history, NULL, query);
    TEST_ASSERT_NOT_NULL(strstr(response, "400 Bad Request"));

    (void)snprintf(query, sizeof(query), "offset=0&generation=%s&zone_id=17", filter_generation);
    call(irr_wc_operation_history, NULL, query);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    call(irr_wc_operation_history, NULL,
        "zone_id=17&generation=2222222222222222222222222222222222222222222222222222222222222222");
    TEST_ASSERT_NOT_NULL(strstr(response, "409 Conflict"));
    TEST_ASSERT_NOT_NULL(strstr(response, "snapshot_changed"));
}

static void test_history_filter_queries_are_strict_and_never_call_owner(void)
{
    attach_scan();
    const char *bad[] = {
        "zone=17", "filter=1", "limit=4", "zone_id=", "trigger=", "outcome=", "start=", "end=",
        "zone_id", "start", "=17", "zone_id=-17", "zone_id=+17", "trigger=-1", "outcome=-1",
        "start=-1", "end=-1", "offset=-1", "zone_id=17.0", "trigger=1.0", "start=1e3",
        "zone_id=017", "trigger=01", "outcome=00", "start=0100", "end=00",
        "zone_id=0", "trigger=6", "outcome=5", "zone_id=18446744073709551616",
        "start=18446744073709551616", "end=18446744073709551616",
        "start=9223372036854775807", "end=9223372036854775807",
        "start=200&end=100", "zone_id=17&zone_id=17", "trigger=1&trigger=1",
        "outcome=1&outcome=1", "start=1&start=2", "end=1&end=2",
        "zone_id=17&unknown=1"
    };
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        call(irr_wc_operation_history, NULL, bad[i]);
        TEST_ASSERT_NOT_NULL(strstr(response, "400 Bad Request"));
    }
    call(irr_wc_operation_history, "{}", "zone_id=17");
    TEST_ASSERT_NOT_NULL(strstr(response, "400 Bad Request"));
    TEST_ASSERT_EQUAL_UINT(0, history_reads);
    TEST_ASSERT_EQUAL_UINT(0, starts + stops + aborts);
}

static void test_history_filter_errors_differ_from_empty_results(void)
{
    attach_scan();
    history_status = IRR_OPERATION_STORE_ERR_STORAGE;
    call(irr_wc_operation_history, NULL, "zone_id=17");
    TEST_ASSERT_NOT_NULL(strstr(response, "503"));
    TEST_ASSERT_NOT_NULL(strstr(response, "history_unavailable"));
    TEST_ASSERT_NULL(strstr(response, "\"entries\""));

    history_status = IRR_OPERATION_STORE_ERR_CONFLICT;
    call(irr_wc_operation_history, NULL, "zone_id=17");
    TEST_ASSERT_NOT_NULL(strstr(response, "409"));
    TEST_ASSERT_NOT_NULL(strstr(response, "snapshot_changed"));

    history_status = IRR_OPERATION_STORE_ERR_ARGUMENT;
    call(irr_wc_operation_history, NULL, "zone_id=17");
    TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    TEST_ASSERT_NOT_NULL(strstr(response, "invalid_query"));

    history_status = IRR_OPERATION_STORE_OK;
    history_entries[3].id = 0;
    call(irr_wc_operation_history, NULL, "zone_id=17");
    TEST_ASSERT_NOT_NULL(strstr(response, "503"));
    TEST_ASSERT_NOT_NULL(strstr(response, "invalid_history_projection"));
    TEST_ASSERT_NULL(strstr(response, "\"entries\""));
}

static void test_history_unfiltered_query_keeps_single_page_behavior(void)
{
    attach_scan();
    call(irr_wc_operation_history, NULL, "offset=0");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"total_projected\":6"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"next_offset\":4"));
    TEST_ASSERT_NULL(strstr(response, "\"filtered\""));
    TEST_ASSERT_EQUAL_UINT(1, history_reads);
}

static void test_history_maximum_width_full_page_fits(void)
{
    attach();
    history_page.total = history_page.count = IRR_OPERATION_PAGE_SIZE;
    history_page.retained_highwater_id = UINT64_MAX;
    for (unsigned i = 0; i < IRR_OPERATION_PAGE_SIZE; ++i) {
        history_page.entries[i] = view;
        history_page.entries[i].id = UINT64_MAX - i;
        history_page.entries[i].zone_id = UINT64_MAX;
        history_page.entries[i].requested_ul = UINT64_MAX;
        history_page.entries[i].reserved_ul = UINT64_MAX;
        history_page.entries[i].accepted_us = INT64_MAX - 1;
        history_page.entries[i].started_us = INT64_MAX - 1;
        history_page.entries[i].finished_us = INT64_MAX - 1;
        history_page.entries[i].effective_revision = UINT32_MAX;
        history_page.entries[i].rejection = IRR_OP_REJECT_SUSPENDED;
        history_page.entries[i].isolation_quality = IRR_ISOLATION_MECHANICAL;
    }
    call(irr_wc_operation_history, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "18446744073709551612"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"finished_us\":\"9223372036854775806\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"rejection\":12,\"effective_revision\":\"4294967295\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"isolation_quality\":3"));
}

static void test_typed_lookup_distinguishes_absence_from_unavailable_evidence(void)
{
    attach();
    const irr_operation_store_status_t statuses[] = {IRR_OPERATION_STORE_ERR_NOT_FOUND,
        IRR_OPERATION_STORE_ERR_STORAGE, IRR_OPERATION_STORE_ERR_CORRUPT, IRR_OPERATION_STORE_ERR_IDENTITY,
        IRR_OPERATION_STORE_ERR_STATE, IRR_OPERATION_STORE_ERR_SUSPENDED,
        IRR_OPERATION_STORE_ERR_KEY_NOT_RETAINED, IRR_OPERATION_STORE_ERR_ARGUMENT};
    const char *reasons[] = {"not_retained", "storage_failure", "corrupt_storage", "identity_unavailable",
        "lookup_unavailable", "lookup_unavailable", "lookup_unavailable", "lookup_unavailable"};
    for (unsigned i = 0; i < sizeof(statuses) / sizeof(statuses[0]); ++i) {
        lookup_status = statuses[i];
        call(irr_wc_operation_get, NULL, "id=9007199254740993");
        TEST_ASSERT_NOT_NULL(strstr(response, i == 0 ? "404" : "503"));
        TEST_ASSERT_NOT_NULL(strstr(response, reasons[i]));
        TEST_ASSERT_NULL(strstr(response, "\"id\":"));
    }
    TEST_ASSERT_EQUAL_UINT32(8, lookup_calls);
    TEST_ASSERT_EQUAL_UINT32(0, starts);
}

static void test_typed_lookup_is_readable_while_new_admission_is_inhibited(void)
{
    attach(); ready = false; view.phase = IRR_OP_PHASE_TERMINAL; view.outcome = IRR_OP_OUTCOME_CANCELLED;
    view.started_us = IRR_TIME_NEVER;
    call(irr_wc_operation_get, NULL, "id=9007199254740993");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"read_only\":true"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"permission\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"complete_history\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"lookup_scope\":\"retained_journal\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"time_basis\":\"per_operation_monotonic_us_not_utc\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"started_us\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"ready\":false"));
    TEST_ASSERT_EQUAL_UINT32(0, starts); TEST_ASSERT_EQUAL_UINT32(0, stops);
}

static void test_legacy_boolean_failure_cannot_claim_verified_absence(void)
{
    irr_wc_operation_source_t input = {0};
    input.ctx = &identity; input.ready = owner_ready; input.start = owner_start; input.get = owner_get;
    input.identity = owner_identity;
    TEST_ASSERT_TRUE(irr_wc_operation_set_source(&input));
    call(irr_wc_operation_authority, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "\"retained_lookup\":false"));
    call(irr_wc_operation_get, NULL, "id=42");
    TEST_ASSERT_NOT_NULL(strstr(response, "503")); TEST_ASSERT_NOT_NULL(strstr(response, "lookup_unavailable"));
    call(irr_wc_operation_get, NULL, "id=9007199254740993");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"lookup_scope\":\"legacy_unspecified\""));
}

static void test_typed_only_lookup_source_and_authority_capability(void)
{
    irr_wc_operation_source_t input = {0};
    input.ctx = &identity; input.ready = owner_ready; input.start = owner_start;
    input.get_status = owner_get_status; input.identity = owner_identity;
    TEST_ASSERT_TRUE(irr_wc_operation_set_source(&input));
    call(irr_wc_operation_authority, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "\"retained_lookup\":true"));
    call(irr_wc_operation_get, NULL, "id=9007199254740993");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_EQUAL_UINT32(1, lookup_calls);
}

static void test_lookup_strict_query_and_body_do_not_call_owner(void)
{
    attach();
    const char *queries[] = {"", "id=", "id=0", "id=01", "id=-1", "id=1e2", "id=+1", "id=1&x=2",
        "id=1&id=1", "id=18446744073709551616"};
    for (unsigned i = 0; i < sizeof(queries) / sizeof(queries[0]); ++i) {
        call(irr_wc_operation_get, NULL, queries[i]);
        TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    }
    call(irr_wc_operation_get, "{}", "id=9007199254740993");
    TEST_ASSERT_NOT_NULL(strstr(response, "400")); TEST_ASSERT_EQUAL_UINT32(0, lookup_calls);
}

static void test_maximum_width_lookup_metadata_fits_without_precision_loss(void)
{
    attach(); view.id = UINT64_MAX; view.zone_id = UINT64_MAX;
    view.effective_revision = UINT32_MAX; view.requested_ul = UINT64_MAX; view.reserved_ul = UINT64_MAX;
    view.common_meter_ul = UINT64_MAX - 1; view.estimated_destination_ul = UINT64_MAX - 1;
    view.uncertain_ul = UINT64_MAX - 1;
    view.accepted_us = view.started_us = view.finished_us = INT64_MAX - 1;
    call(irr_wc_operation_get, NULL, "id=18446744073709551615");
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"id\":\"18446744073709551615\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"finished_us\":\"9223372036854775806\""));
}

static void test_queue_fixed_snapshot_lossless_order_and_nullable_evidence(void)
{
    attach();
    queue_snapshot.monotonic_valid = true;
    queue_snapshot.observed_at_us = INT64_MAX - 1;
    queue_snapshot.waiting_count = 4; queue_snapshot.durable_live_count = 4;
    queue_snapshot.run_token = UINT64_MAX;
    queue_snapshot.fixed_offset_min = -120;
    for (unsigned i = 0; i < 4; ++i) {
        irr_ccu_queue_entry_t *e = &queue_snapshot.waiting[i];
        e->id = UINT64_MAX - i; e->zone_id = UINT64_MAX;
        e->pc_serial = e->vc_serial = UINT32_MAX;
        e->requested_ul = UINT64_MAX - 1; e->effective_revision = UINT32_MAX;
        e->position = (uint8_t)(i + 1);
        e->deadline_us = e->not_before_us = e->window_close_us = INT64_MAX - 1;
        e->civil_open_epoch_s = e->civil_close_epoch_s = INT64_MAX - 1;
        e->deadline_observation_valid = true; e->deadline_reached = true;
    }
    call(irr_wc_operation_queue, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"read_only\":true,\"permission\":false"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"active\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"observed_at_us\":\"9223372036854775806\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"id\":\"18446744073709551615\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"remaining_at_observation_us\":\"0\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "original_local_calendar_epoch_s_not_utc"));
    TEST_ASSERT_TRUE(strstr(response, "18446744073709551615") < strstr(response, "18446744073709551614"));
    TEST_ASSERT_NULL(strstr(response, "pc_permit"));
    TEST_ASSERT_NULL(strstr(response, "isolation_quality"));
    queue_snapshot.active_present = true; queue_snapshot.active = queue_snapshot.waiting[0];
    queue_snapshot.waiting_count = 0;
    queue_snapshot.active.not_before_us = queue_snapshot.active.window_close_us = IRR_TIME_NEVER;
    queue_snapshot.active.civil_open_epoch_s = queue_snapshot.active.civil_close_epoch_s = 0;
    queue_snapshot.active.deadline_observation_valid = false;
    call(irr_wc_operation_queue, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "\"not_before_us\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"civil_open_epoch_s\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"deadline_reached\":null"));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"remaining_at_observation_us\":null"));
    queue_snapshot.active.civil_open_epoch_s = 0;
    queue_snapshot.active.civil_close_epoch_s = 1;
    call(irr_wc_operation_queue, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "\"civil_open_epoch_s\":\"0\""));
    TEST_ASSERT_NOT_NULL(strstr(response, "\"civil_close_epoch_s\":\"1\""));
    queue_snapshot.active.civil_open_epoch_s = -1;
    queue_snapshot.active.civil_close_epoch_s = 0;
    call(irr_wc_operation_queue, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "\"civil_close_epoch_s\":\"0\""));
    TEST_ASSERT_EQUAL_UINT32(0, stops); TEST_ASSERT_EQUAL_UINT32(0, starts);
}

static void test_queue_strict_read_and_unavailable_never_mean_empty(void)
{
    attach();
    call(irr_wc_operation_queue, "{}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    call(irr_wc_operation_queue, NULL, "id=1");
    TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    TEST_ASSERT_EQUAL_UINT32(0, queue_reads);
    queue_available = false;
    call(irr_wc_operation_queue, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "503"));
    TEST_ASSERT_NULL(strstr(response, "\"waiting\":[]"));
    irr_wc_operation_set_source(NULL);
    call(irr_wc_operation_queue, NULL, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "queue_unavailable"));
}

static const char *valid_cancel = "{\"authority\":\"01ab00000000000000000000000000ff\",\"id\":\"18446744073709551615\"}";
static void test_cancel_queued_classified_results_and_no_stop_fallback(void)
{
    attach(); ready = false; /* Do not replace owner atomic predicate with admission readiness. */
    const irr_ccu_cancel_queued_result_t results[] = {IRR_CCU_CANCEL_QUEUED_COMMITTED,
        IRR_CCU_CANCEL_QUEUED_NOT_QUEUED, IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED,
        IRR_CCU_CANCEL_QUEUED_UNAVAILABLE, IRR_CCU_CANCEL_QUEUED_COMMIT_UNKNOWN};
    const char *tokens[] = {"\"queued_cancellation\":\"committed\"", "not_queued", "owner_changed", "cancel_unavailable", "cancel_commit_unknown"};
    for (unsigned i = 0; i < 5; ++i) {
        cancel_result = results[i]; call(irr_wc_operation_cancel_queued, valid_cancel, NULL);
        TEST_ASSERT_NOT_NULL(strstr(response, i == 0 ? "200 OK" : i < 3 ? "409" : "503"));
        TEST_ASSERT_NOT_NULL(strstr(response, tokens[i]));
        TEST_ASSERT_NULL(strstr(response, "stop_requested"));
        if (i == 0) TEST_ASSERT_NOT_NULL(strstr(response, "\"physical_isolation_confirmed\":false"));
    }
    TEST_ASSERT_EQUAL_UINT32(5, queue_cancels);
    memset(&identity, 0, sizeof(identity));
    cancel_result = IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED;
    call(irr_wc_operation_cancel_queued,
        "{\"authority\":\"00000000000000000000000000000000\",\"id\":\"18446744073709551615\"}", NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "409"));
    TEST_ASSERT_NOT_NULL(strstr(response, "owner_changed"));
    TEST_ASSERT_EQUAL_UINT32(0, stops); TEST_ASSERT_EQUAL_UINT32(0, starts);
    TEST_ASSERT_EQUAL_UINT32(0, lookup_calls); TEST_ASSERT_EQUAL_UINT32(0, identities);
    irr_wc_operation_source_t legacy = {0};
    legacy.ready = owner_ready; legacy.start = owner_start; legacy.get = owner_get;
    legacy.stop = owner_stop;
    TEST_ASSERT_TRUE(irr_wc_operation_set_source(&legacy));
    call(irr_wc_operation_cancel_queued, valid_cancel, NULL);
    TEST_ASSERT_NOT_NULL(strstr(response, "503"));
    TEST_ASSERT_NOT_NULL(strstr(response, "cancel_unavailable"));
    TEST_ASSERT_EQUAL_UINT32(0, stops);
}

static void test_cancel_queued_exact_schema_rejects_before_owner(void)
{
    attach();
    const char *bad[] = {"{}", "{\"id\":\"1\"}", "{\"authority\":\"01ab00000000000000000000000000ff\",\"id\":1}",
        "{\"authority\":\"01ab00000000000000000000000000FF\",\"id\":\"1\"}",
        "{\"authority\":\"01ab00000000000000000000000000ff\",\"id\":\"01\"}",
        "{\"authority\":\"01ab00000000000000000000000000ff\",\"id\":\"0\"}",
        "{\"authority\":\"01ab00000000000000000000000000ff\",\"id\":\"18446744073709551616\"}",
        "{\"authority\":\"01ab00000000000000000000000000ff\",\"id\":\"1\",\"id\":\"2\"}",
        "{\"authority\":\"01ab00000000000000000000000000ff\",\"id\":\"1\",\"stop\":true}"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        call(irr_wc_operation_cancel_queued, bad[i], NULL);
        TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    }
    call(irr_wc_operation_cancel_queued, valid_cancel, "x=1");
    TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    TEST_ASSERT_EQUAL_UINT32(0, queue_cancels); TEST_ASSERT_EQUAL_UINT32(0, stops);
}

static void test_queue_and_cancel_reject_oversized_transport_body(void)
{
    attach();
    irr_http_request_t req = {0};
    irr_http_stream_t stream = {NULL, NULL, write_response};
    irr_http_response_t resp = {.stream = &stream};
    memcpy(req.method, "GET", 4); req.body_too_large = true;
    response_size = 0;
    irr_wc_operation_queue(&req, &resp);
    TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    memcpy(req.method, "POST", 5);
    memcpy(req.body, valid_cancel, strlen(valid_cancel)); req.body_len = strlen(valid_cancel);
    response_size = 0;
    irr_wc_operation_cancel_queued(&req, &resp);
    TEST_ASSERT_NOT_NULL(strstr(response, "400"));
    TEST_ASSERT_EQUAL_UINT32(0, queue_reads); TEST_ASSERT_EQUAL_UINT32(0, queue_cancels);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_queue_fixed_snapshot_lossless_order_and_nullable_evidence);
    RUN_TEST(test_queue_strict_read_and_unavailable_never_mean_empty);
    RUN_TEST(test_cancel_queued_classified_results_and_no_stop_fallback);
    RUN_TEST(test_cancel_queued_exact_schema_rejects_before_owner);
    RUN_TEST(test_queue_and_cancel_reject_oversized_transport_body);
    RUN_TEST(test_typed_lookup_distinguishes_absence_from_unavailable_evidence);
    RUN_TEST(test_typed_lookup_is_readable_while_new_admission_is_inhibited);
    RUN_TEST(test_legacy_boolean_failure_cannot_claim_verified_absence);
    RUN_TEST(test_typed_only_lookup_source_and_authority_capability);
    RUN_TEST(test_lookup_strict_query_and_body_do_not_call_owner);
    RUN_TEST(test_maximum_width_lookup_metadata_fits_without_precision_loss);
    RUN_TEST(test_history_exact_values_unknowns_and_read_only_scope);
    RUN_TEST(test_history_and_retained_lookup_preserve_all_recorded_classifications);
    RUN_TEST(test_history_strict_queries_never_call_owner);
    RUN_TEST(test_history_stale_unavailable_and_invalid_projection);
    RUN_TEST(test_history_maximum_width_full_page_fits);
    RUN_TEST(test_history_filters_apply_to_bounded_scan_and_report_scope);
    RUN_TEST(test_history_utc_range_is_half_open_and_explicitly_not_claimed);
    RUN_TEST(test_history_filter_paging_requires_and_preserves_generation);
    RUN_TEST(test_history_filter_queries_are_strict_and_never_call_owner);
    RUN_TEST(test_history_filter_errors_differ_from_empty_results);
    RUN_TEST(test_history_unfiltered_query_keeps_single_page_behavior);
    RUN_TEST(test_keyed_start_and_duplicate_outcomes_are_lossless);
    RUN_TEST(test_strict_start_rejects_invalid_input_before_owner);
    RUN_TEST(test_lifecycle_readback_and_failed_source_replacement);
    RUN_TEST(test_owner_errors_do_not_claim_admission);
    RUN_TEST(test_stop_remains_available_without_storage_readiness);
    RUN_TEST(test_budget_readback_never_invents_measured_inventory);
    RUN_TEST(test_abort_requires_strict_empty_object_before_dispatch);
    RUN_TEST(test_abort_optional_callback_and_atomic_source_replacement);
    RUN_TEST(test_repeated_abort_reports_owner_diagnostics_not_completion);
    RUN_TEST(test_stop_ids_are_strict_and_independent_from_abort);
    RUN_TEST(test_routes_keep_typed_stop_and_abort_distinct);
    RUN_TEST(test_authority_and_actual_view_key_are_lossless);
    RUN_TEST(test_authority_missing_failed_or_zero_is_never_fabricated);
    RUN_TEST(test_authority_query_route_and_atomic_source_replacement);
    return UNITY_END();
}
