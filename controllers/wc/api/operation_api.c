/** @file operation_api.c
 * @brief No admission state is retained here: all outcomes come from the owner.
 * @req SYS-T-003
 */
#include "controllers/wc/api/operation_api.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "shared/comm/json.h"

static irr_wc_operation_source_t source;

bool irr_wc_operation_set_source(const irr_wc_operation_source_t *candidate)
{
    if (candidate == NULL) {
        memset(&source, 0, sizeof(source));
        return true;
    }
    if (!candidate->ready || !candidate->start || !candidate->get) return false;
    source = *candidate;
    return true;
}

bool irr_wc_operation_attached(void) { return source.start != NULL; }

static void error_response(irr_http_response_t *resp, int status, const char *reason)
{
    char body[160];
    int length = snprintf(body, sizeof(body), "{\"error\":\"%s\",\"ready\":%s,\"durable\":%s}",
                          reason, source.ready && source.ready(source.ctx) ? "true" : "false",
                          source.durable ? "true" : "false");
    if (length < 0 || (size_t)length >= sizeof(body)) {
        irr_http_respond_json(resp, 500, "{}", 2);
        return;
    }
    irr_http_respond_json(resp, status, body, (size_t)length);
}

static void store_error(irr_http_response_t *resp, irr_operation_store_status_t status)
{
    switch (status) {
    case IRR_OPERATION_STORE_ERR_ARGUMENT: error_response(resp, 400, "invalid_request"); break;
    case IRR_OPERATION_STORE_ERR_NOT_FOUND:
    case IRR_OPERATION_STORE_ERR_KEY_NOT_RETAINED: error_response(resp, 404, "not_retained"); break;
    case IRR_OPERATION_STORE_ERR_FULL:
    case IRR_OPERATION_STORE_ERR_EXHAUSTED: error_response(resp, 507, "capacity_exhausted"); break;
    case IRR_OPERATION_STORE_ERR_CONFLICT: error_response(resp, 409, "idempotency_conflict"); break;
    case IRR_OPERATION_STORE_ERR_STATE: error_response(resp, 409, "invalid_state"); break;
    case IRR_OPERATION_STORE_ERR_EXPIRED: error_response(resp, 409, "expired"); break;
    case IRR_OPERATION_STORE_ERR_WINDOW: error_response(resp, 409, "outside_window"); break;
    case IRR_OPERATION_STORE_ERR_SUSPENDED: error_response(resp, 409, "suspended"); break;
    case IRR_OPERATION_STORE_ERR_IDENTITY: error_response(resp, 503, "identity_unavailable"); break;
    case IRR_OPERATION_STORE_ERR_STORAGE: error_response(resp, 503, "storage_failure"); break;
    case IRR_OPERATION_STORE_ERR_CORRUPT: error_response(resp, 503, "corrupt_storage"); break;
    case IRR_OPERATION_STORE_ERR_BUDGET_PROFILE: error_response(resp, 409, "budget_profile_unavailable"); break;
    case IRR_OPERATION_STORE_ERR_BUDGET_UNKNOWN: error_response(resp, 409, "water_inventory_unknown"); break;
    case IRR_OPERATION_STORE_ERR_BUDGET_WATER: error_response(resp, 409, "insufficient_water"); break;
    case IRR_OPERATION_STORE_ERR_BUDGET_CAP: error_response(resp, 409, "rolling_cap_exceeded"); break;
    case IRR_OPERATION_STORE_ERR_BUDGET_INTERVAL: error_response(resp, 409, "minimum_interval_pending"); break;
    case IRR_OPERATION_STORE_ERR_BUDGET_REBASE: error_response(resp, 503, "budget_recovery_pending"); break;
    default: error_response(resp, 503, "not_ready"); break;
    }
}

static bool decimal(const char *text, uint64_t *out)
{
    if (!text[0] || (text[0] == '0' && text[1])) return false;
    uint64_t value = 0;
    for (const char *p = text; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
        unsigned digit = (unsigned)(*p - '0');
        if (value > (UINT64_MAX - digit) / 10u) return false;
        value = value * 10u + digit;
    }
    *out = value;
    return true;
}

static bool read_decimal(irr_json_reader_t *reader, uint64_t *out)
{
    char value[21];
    return irr_json_read_string(reader, value, sizeof(value)) && decimal(value, out);
}

static bool read_key(irr_json_reader_t *reader, irr_operation_key_t *key)
{
    char text[33];
    if (!irr_json_read_string(reader, text, sizeof(text)) || strlen(text) != 32u) return false;
    bool nonzero = false;
    for (size_t i = 0; i < sizeof(key->bytes); ++i) {
        uint8_t byte = 0;
        for (unsigned j = 0; j < 2; ++j) {
            char c = text[2u * i + j];
            unsigned digit;
            if (c >= '0' && c <= '9') digit = (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') digit = (unsigned)(c - 'a') + 10u;
            else return false;
            byte = (uint8_t)(byte * 16u + digit);
        }
        key->bytes[i] = byte;
        nonzero = nonzero || byte != 0;
    }
    return nonzero;
}

static void volume_json(uint64_t value, char out[24])
{
    if (value == IRR_OPERATION_VOLUME_UNKNOWN) memcpy(out, "null", 5);
    else (void)snprintf(out, 24, "\"%" PRIu64 "\"", value);
}

static void hex16(const uint8_t bytes[16], char out[33])
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < 16u; ++i) {
        out[2u * i] = digits[bytes[i] >> 4];
        out[2u * i + 1u] = digits[bytes[i] & 15u];
    }
    out[32] = '\0';
}

static bool identity_hex(char out[33])
{
    irr_operation_store_identity_t identity = {{0}};
    if (!source.identity || !source.identity(source.ctx, &identity) ||
        !irr_operation_store_identity_valid(&identity)) return false;
    hex16(identity.bytes, out);
    return true;
}

void irr_wc_operation_authority(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (req->query[0]) { error_response(resp, 400, "unknown_query"); return; }
    char identity[33];
    if (!identity_hex(identity)) { error_response(resp, 503, "identity_unavailable"); return; }
    char body[48];
    int length = snprintf(body, sizeof(body), "{\"identity\":\"%s\"}", identity);
    if (length < 0 || (size_t)length >= sizeof(body)) {
        error_response(resp, 500, "response_overflow"); return;
    }
    irr_http_respond_json(resp, 200, body, (size_t)length);
}

static void view_response(irr_http_response_t *resp, const irr_operation_view_t *view,
                          bool duplicate, bool admission)
{
    char body[1024];
    char common[24], estimated[24], uncertain[24];
    char client_key[33], identity[33], authority[35] = "null";
    hex16(view->client_key.bytes, client_key);
    if (identity_hex(identity)) (void)snprintf(authority, sizeof(authority), "\"%s\"", identity);
    volume_json(view->common_meter_ul, common);
    volume_json(view->estimated_destination_ul, estimated);
    volume_json(view->uncertain_ul, uncertain);
    int length = snprintf(body, sizeof(body),
        "{\"id\":\"%" PRIu64 "\",\"zone_id\":\"%" PRIu64 "\","
        "\"client_key\":\"%s\",\"authority\":%s,"
        "\"phase\":%u,\"outcome\":%u,\"rejection\":%u,\"effective_revision\":\"%" PRIu32 "\","
        "\"requested_ul\":\"%" PRIu64 "\",\"reserved_ul\":\"%" PRIu64 "\","
        "\"common_meter_ul\":%s,\"estimated_destination_ul\":%s,"
        "\"uncertain_ul\":%s,\"isolation_quality\":%u,\"queue_position\":%u,"
        "\"duplicate\":%s,\"new_admission\":%s,\"ready\":%s,\"durable\":%s}",
        view->id, view->zone_id, client_key, authority, (unsigned)view->phase, (unsigned)view->outcome,
        (unsigned)view->rejection, view->effective_revision, view->requested_ul,
        view->reserved_ul, common, estimated, uncertain,
        (unsigned)view->isolation_quality, (unsigned)view->queue_position,
        duplicate ? "true" : "false", admission && !duplicate ? "true" : "false",
        source.ready && source.ready(source.ctx) ? "true" : "false",
        source.durable ? "true" : "false");
    if (length < 0 || (size_t)length >= sizeof(body)) {
        error_response(resp, 500, "response_overflow");
        return;
    }
    irr_http_respond_json(resp, 200, body, (size_t)length);
}

void irr_wc_operation_start(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (req->body_len == 0 || req->body_len > sizeof(req->body) ||
        memchr(req->body, '\0', req->body_len) || memchr(req->body, '\\', req->body_len)) {
        error_response(resp, 400, "invalid_request"); return;
    }
    irr_json_reader_t reader;
    irr_json_reader_init(&reader, (const char *)req->body, req->body_len);
    uint64_t zone = 0, revision = 0;
    irr_operation_key_t key = {{0}};
    unsigned seen = 0;
    char field[32];
    if (!irr_json_begin_object(&reader)) { error_response(resp, 400, "invalid_request"); return; }
    while (irr_json_next_key(&reader, field, sizeof(field))) {
        unsigned bit;
        bool valid;
        if (strcmp(field, "zone_id") == 0) { bit = 1u; valid = read_decimal(&reader, &zone); }
        else if (strcmp(field, "expected_revision") == 0) { bit = 2u; valid = read_decimal(&reader, &revision); }
        else if (strcmp(field, "idempotency_key") == 0) { bit = 4u; valid = read_key(&reader, &key); }
        else { error_response(resp, 400, "unknown_field"); return; }
        if (!valid || (seen & bit)) { error_response(resp, 400, "invalid_request"); return; }
        seen |= bit;
    }
    if (!irr_json_end_object(&reader) || seen != 7u || zone == 0u) {
        error_response(resp, 400, "invalid_request"); return;
    }
    if (!irr_wc_operation_attached()) {
        error_response(resp, 503, "not_ready"); return;
    }
    irr_operation_view_t view = {0};
    bool duplicate = false;
    irr_operation_store_status_t status = source.start(source.ctx, zone, revision, &key, &view, &duplicate);
    if (status != IRR_OPERATION_STORE_OK) { store_error(resp, status); return; }
    if (view.id == 0u || view.zone_id != zone) { error_response(resp, 503, "invalid_owner_result"); return; }
    view_response(resp, &view, duplicate, true);
}

void irr_wc_operation_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    uint64_t id;
    if (strncmp(req->query, "id=", 3) || !decimal(req->query + 3, &id) || id == 0u) {
        error_response(resp, 400, "invalid_id"); return;
    }
    if (!irr_wc_operation_attached()) {
        error_response(resp, 503, "not_ready"); return;
    }
    irr_operation_view_t view = {0};
    if (!source.get(source.ctx, id, &view)) { error_response(resp, 404, "not_retained"); return; }
    if (view.id != id) { error_response(resp, 503, "invalid_owner_result"); return; }
    view_response(resp, &view, false, false);
}

void irr_wc_operation_stop(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (req->body_len == 0 || req->body_len > sizeof(req->body) ||
        memchr(req->body, '\0', req->body_len) || memchr(req->body, '\\', req->body_len)) {
        error_response(resp, 400, "invalid_request"); return;
    }
    irr_json_reader_t reader;
    irr_json_reader_init(&reader, (const char *)req->body, req->body_len);
    char field[8];
    uint64_t id = 0;
    if (!irr_json_begin_object(&reader) || !irr_json_next_key(&reader, field, sizeof(field)) ||
        strcmp(field, "id") || !read_decimal(&reader, &id) || id == 0 ||
        irr_json_next_key(&reader, field, sizeof(field)) ||
        !irr_json_end_object(&reader)) {
        error_response(resp, 400, "invalid_id"); return;
    }
    // A storage fault must not suppress the owner's safe STOP path.
    if (!source.stop) { error_response(resp, 503, "stop_unavailable"); return; }
    if (!source.stop(source.ctx, id)) { error_response(resp, 404, "not_active"); return; }
    char body[96];
    int length = snprintf(body, sizeof(body),
        "{\"id\":\"%" PRIu64 "\",\"stop_requested\":true,\"completion\":\"pending\"}", id);
    if (length < 0 || (size_t)length >= sizeof(body)) {
        error_response(resp, 500, "response_overflow"); return;
    }
    irr_http_respond_json(resp, 200, body, (size_t)length);
}

void irr_wc_operation_abort(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (req->query[0] || req->body_len == 0 || req->body_len > sizeof(req->body) ||
        memchr(req->body, '\0', req->body_len) || memchr(req->body, '\\', req->body_len)) {
        error_response(resp, 400, "invalid_request"); return;
    }
    irr_json_reader_t reader;
    irr_json_reader_init(&reader, (const char *)req->body, req->body_len);
    if (!irr_json_begin_object(&reader) || !irr_json_end_object(&reader)) {
        error_response(resp, 400, "invalid_request"); return;
    }
    /* Do not gate a protective request on admission/storage readiness. */
    if (!source.abort) { error_response(resp, 503, "abort_unavailable"); return; }
    irr_wc_operation_abort_result_t result = {0};
    result.durable_result = IRR_OPERATION_STORE_ERR_STORAGE;
    if (!source.abort(source.ctx, &result)) {
        error_response(resp, 503, "abort_unavailable"); return;
    }
    bool accepted = result.dispatched && result.durable_result == IRR_OPERATION_STORE_OK;
    char body[512];
    int length = snprintf(body, sizeof(body),
        "{%s\"abort_requested\":%s,\"completion\":\"pending\","
        "\"control_suspended\":%s,\"recovery_required\":%s,"
        "\"recovery_commands_pending\":%s,\"durable_result\":%u,"
        "\"ready\":%s,\"durable\":%s}",
        accepted ? "" : "\"error\":\"abort_incomplete\",",
        result.dispatched ? "true" : "false",
        result.control_suspended ? "true" : "false",
        result.recovery_required ? "true" : "false",
        result.recovery_commands_pending ? "true" : "false",
        (unsigned)result.durable_result,
        source.ready && source.ready(source.ctx) ? "true" : "false",
        source.durable ? "true" : "false");
    if (length < 0 || (size_t)length >= sizeof(body)) {
        error_response(resp, 500, "response_overflow"); return;
    }
    irr_http_respond_json(resp, accepted ? 200 : 503, body, (size_t)length);
}

void irr_wc_budget_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (req->query[0]) { error_response(resp, 400, "unknown_query"); return; }
    if (!source.budget) { error_response(resp, 503, "budget_unavailable"); return; }
    irr_budget_t budget = {0};
    irr_operation_budget_profile_t profile = {0};
    bool ready = false;
    if (!source.budget(source.ctx, &budget, &profile, &ready)) {
        error_response(resp, 503, "budget_unavailable"); return;
    }
    char inventory[24];
    if (budget.tank_known) volume_json(budget.available_ul, inventory);
    else memcpy(inventory, "null", 5);
    char body[768];
    int length = snprintf(body, sizeof(body),
        "{\"source\":\"durable_ledger\",\"profile_id\":\"%" PRIu64 "\","
        "\"ready\":%s,\"tank_known\":%s,\"uncertain\":%s,\"capacity_ul\":\"%" PRIu64 "\","
        "\"protected_reserve_ul\":\"%" PRIu64 "\",\"inventory_ul\":%s,"
        "\"conservative_inventory_ul\":\"%" PRIu64 "\",\"spendable_ul\":\"%" PRIu64 "\","
        "\"lifetime_conservative_charge_ul\":\"%" PRIu64 "\",\"lifetime_charge_saturated\":%s,"
        "\"high_water_id\":\"%" PRIu64 "\",\"configured_zones\":%u,\"durable\":%s}",
        profile.id, ready ? "true" : "false", budget.tank_known ? "true" : "false",
        budget.uncertain ? "true" : "false", budget.capacity_ul, budget.reserve_ul, inventory,
        budget.available_ul, irr_budget_spendable(&budget), budget.lifetime_consumed_ul,
        budget.lifetime_consumed_ul == UINT64_MAX ? "true" : "false",
        budget.high_water_id, (unsigned)profile.count, source.durable ? "true" : "false");
    if (length < 0 || (size_t)length >= sizeof(body)) {
        error_response(resp, 500, "response_overflow"); return;
    }
    irr_http_respond_json(resp, 200, body, (size_t)length);
}
