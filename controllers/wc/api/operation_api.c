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
    if (!candidate->ready || !candidate->start || (!candidate->get && !candidate->get_status)) return false;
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
    case IRR_OPERATION_STORE_ERR_QUEUE_FULL: error_response(resp, 409, "queue_full"); break;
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

static bool decimal_span(const char *text, size_t length, uint64_t *out)
{
    if (!length || (text[0] == '0' && length != 1u)) return false;
    uint64_t value = 0;
    for (size_t i = 0; i < length; ++i) {
        if (text[i] < '0' || text[i] > '9') return false;
        unsigned digit = (unsigned)(text[i] - '0');
        if (value > (UINT64_MAX - digit) / 10u) return false;
        value = value * 10u + digit;
    }
    *out = value;
    return true;
}

static bool decimal(const char *text, uint64_t *out)
{
    return decimal_span(text, strlen(text), out);
}

static bool read_decimal(irr_json_reader_t *reader, uint64_t *out)
{
    char value[21];
    return irr_json_read_string(reader, value, sizeof(value)) && decimal(value, out);
}

static bool read_hex16(irr_json_reader_t *reader, irr_operation_key_t *key, bool require_nonzero)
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
    return nonzero || !require_nonzero;
}

static bool read_key(irr_json_reader_t *reader, irr_operation_key_t *key)
{
    return read_hex16(reader, key, true);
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
    char body[96];
    int length = snprintf(body, sizeof(body), "{\"identity\":\"%s\",\"retained_lookup\":%s}", identity,
                          source.get_status ? "true" : "false");
    if (length < 0 || (size_t)length >= sizeof(body)) {
        error_response(resp, 500, "response_overflow"); return;
    }
    irr_http_respond_json(resp, 200, body, (size_t)length);
}

static int view_json(char *body, size_t capacity, const irr_operation_view_t *view,
                     const char *authority, bool duplicate, bool admission, bool lifecycle)
{
    char common[24], estimated[24], uncertain[24];
    char client_key[33];
    char flags[128] = "";
    if (lifecycle) (void)snprintf(flags, sizeof(flags),
        ",\"duplicate\":%s,\"new_admission\":%s,\"ready\":%s,\"durable\":%s",
        duplicate ? "true" : "false", admission && !duplicate ? "true" : "false",
        source.ready && source.ready(source.ctx) ? "true" : "false", source.durable ? "true" : "false");
    hex16(view->client_key.bytes, client_key);
    volume_json(view->common_meter_ul, common);
    volume_json(view->estimated_destination_ul, estimated);
    volume_json(view->uncertain_ul, uncertain);
    return snprintf(body, capacity,
        "{\"id\":\"%" PRIu64 "\",\"zone_id\":\"%" PRIu64 "\","
        "\"client_key\":\"%s\",\"authority\":%s,"
        "\"phase\":%u,\"outcome\":%u,\"rejection\":%u,\"effective_revision\":\"%" PRIu32 "\","
        "\"requested_ul\":\"%" PRIu64 "\",\"reserved_ul\":\"%" PRIu64 "\","
        "\"common_meter_ul\":%s,\"estimated_destination_ul\":%s,"
        "\"uncertain_ul\":%s,\"isolation_quality\":%u,\"queue_position\":%u%s}",
        view->id, view->zone_id, client_key, authority, (unsigned)view->phase, (unsigned)view->outcome,
        (unsigned)view->rejection, view->effective_revision, view->requested_ul,
        view->reserved_ul, common, estimated, uncertain,
        (unsigned)view->isolation_quality, (unsigned)view->queue_position, flags);
}

static void time_json(irr_time_us when, char out[24])
{
    if (when == IRR_TIME_NEVER) memcpy(out, "null", 5);
    else (void)snprintf(out, 24, "\"%" PRId64 "\"", when);
}

static int queue_entry_json(char *body, size_t capacity, const irr_ccu_queue_entry_t *e)
{
    char deadline[24], start[24], close[24], civil_open[24], civil_close[24], remaining[24];
    time_json(e->deadline_us, deadline); time_json(e->not_before_us, start);
    time_json(e->window_close_us, close);
    const bool civil_present = e->civil_close_epoch_s > e->civil_open_epoch_s;
    time_json(civil_present ? e->civil_open_epoch_s : IRR_TIME_NEVER, civil_open);
    time_json(civil_present ? e->civil_close_epoch_s : IRR_TIME_NEVER, civil_close);
    time_json(e->deadline_observation_valid ? e->remaining_at_observation_us : IRR_TIME_NEVER, remaining);
    return snprintf(body, capacity,
        "{\"id\":\"%" PRIu64 "\",\"zone_id\":\"%" PRIu64 "\",\"pc_serial\":%" PRIu32 ","
        "\"vc_serial\":%" PRIu32 ",\"outlet\":%u,\"trigger\":%u,\"requested_ul\":\"%" PRIu64 "\","
        "\"effective_revision\":\"%" PRIu32 "\",\"position\":%u,\"phase\":%u,"
        "\"deadline_us\":%s,\"not_before_us\":%s,\"window_close_us\":%s,"
        "\"civil_open_epoch_s\":%s,\"civil_close_epoch_s\":%s,"
        "\"deadline_reached\":%s,\"remaining_at_observation_us\":%s}",
        e->id, e->zone_id, e->pc_serial, e->vc_serial, e->outlet, e->trigger,
        e->requested_ul, e->effective_revision, e->position, e->phase,
        deadline, start, close, civil_open, civil_close,
        !e->deadline_observation_valid ? "null" : e->deadline_reached ? "true" : "false", remaining);
}

void irr_wc_operation_queue(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (strcmp(req->method, "GET") || req->query[0] || req->body_len || req->body_too_large) {
        error_response(resp, 400, "invalid_request"); return;
    }
    irr_ccu_queue_snapshot_t q = {0};
    if (!source.queue || !source.queue(source.ctx, &q) || q.waiting_count > IRR_CCU_QUEUE_CAPACITY) {
        error_response(resp, 503, "queue_unavailable"); return;
    }
    char authority[33], observed[24], body[6144];
    hex16(q.authority, authority);
    time_json(q.monotonic_valid ? q.observed_at_us : IRR_TIME_NEVER, observed);
    int n = snprintf(body, sizeof(body),
        "{\"source\":\"owner\",\"read_only\":true,\"permission\":false,\"authority\":\"%s\","
        "\"run_token\":\"%" PRIu64 "\",\"boot_id\":%" PRIu32 ",\"observed_at_us\":%s,"
        "\"effective_revision\":\"%" PRIu64 "\",\"clock_generation\":\"%" PRIu64 "\","
        "\"time_basis\":\"live_owner_run_monotonic_us_not_utc\","
        "\"civil_time_basis\":\"original_local_calendar_epoch_s_not_utc\","
        "\"observed_fixed_offset_min\":%d,\"clock_valid\":%s,\"monotonic_valid\":%s,"
        "\"waiting_capacity\":4,\"durable_live_capacity\":4,\"waiting_count\":%" PRIu32 ","
        "\"durable_live_count\":%" PRIu32 ",\"store_ready\":%s,\"store_fenced\":%s,"
        "\"run_owned\":%s,\"run_frozen\":%s,\"run_revoked\":%s,\"control_suspended\":%s,"
        "\"recovery_required\":%s,\"recovery_commands_pending\":%s,\"active\":",
        authority, q.run_token, q.boot_id, observed, q.effective_revision, q.clock_generation,
        q.fixed_offset_min, q.clock_valid ? "true" : "false", q.monotonic_valid ? "true" : "false",
        q.waiting_count, q.durable_live_count, q.store_ready ? "true" : "false", q.store_fenced ? "true" : "false",
        q.run_owned ? "true" : "false", q.run_frozen ? "true" : "false", q.run_revoked ? "true" : "false",
        q.control_suspended ? "true" : "false", q.recovery_required ? "true" : "false",
        q.recovery_commands_pending ? "true" : "false");
    if (n < 0 || (size_t)n >= sizeof(body)) goto overflow;
    size_t used = (size_t)n;
    if (q.active_present) n = queue_entry_json(body + used, sizeof(body) - used, &q.active);
    else n = snprintf(body + used, sizeof(body) - used, "null");
    if (n < 0 || (size_t)n >= sizeof(body) - used) goto overflow;
    used += (size_t)n;
    n = snprintf(body + used, sizeof(body) - used, ",\"waiting\":[");
    if (n < 0 || (size_t)n >= sizeof(body) - used) goto overflow;
    used += (size_t)n;
    for (uint32_t i = 0; i < q.waiting_count; ++i) {
        if (i) body[used++] = ',';
        n = queue_entry_json(body + used, sizeof(body) - used, &q.waiting[i]);
        if (n < 0 || (size_t)n >= sizeof(body) - used) goto overflow;
        used += (size_t)n;
    }
    if (sizeof(body) - used < 3u) goto overflow;
    memcpy(body + used, "]}", 3u);
    irr_http_respond_json(resp, 200, body, used + 2u);
    return;
overflow:
    error_response(resp, 500, "response_overflow");
}

void irr_wc_operation_cancel_queued(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (strcmp(req->method, "POST") || req->query[0] || !req->body_len || req->body_too_large ||
        req->body_len > sizeof(req->body) || memchr(req->body, 0, req->body_len) ||
        memchr(req->body, '\\', req->body_len)) {
        error_response(resp, 400, "invalid_request"); return;
    }
    irr_json_reader_t reader;
    irr_json_reader_init(&reader, (const char *)req->body, req->body_len);
    irr_operation_key_t authority = {{0}};
    uint64_t id = 0; unsigned seen = 0; char field[16];
    if (!irr_json_begin_object(&reader)) { error_response(resp, 400, "invalid_request"); return; }
    while (irr_json_next_key(&reader, field, sizeof(field))) {
        unsigned bit; bool valid;
        if (!strcmp(field, "authority")) { bit = 1u; valid = read_hex16(&reader, &authority, false); }
        else if (!strcmp(field, "id")) { bit = 2u; valid = read_decimal(&reader, &id) && id != 0; }
        else { error_response(resp, 400, "invalid_request"); return; }
        if (!valid || (seen & bit)) { error_response(resp, 400, "invalid_request"); return; }
        seen |= bit;
    }
    if (seen != 3u || !irr_json_end_object(&reader)) { error_response(resp, 400, "invalid_request"); return; }
    if (!source.cancel_queued) { error_response(resp, 503, "cancel_unavailable"); return; }
    irr_ccu_cancel_queued_result_t result = source.cancel_queued(source.ctx, authority.bytes, id);
    if (result != IRR_CCU_CANCEL_QUEUED_COMMITTED) {
        error_response(resp, result == IRR_CCU_CANCEL_QUEUED_NOT_QUEUED ||
            result == IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED ? 409 : 503,
            result == IRR_CCU_CANCEL_QUEUED_NOT_QUEUED ? "not_queued" :
            result == IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED ? "owner_changed" :
            result == IRR_CCU_CANCEL_QUEUED_COMMIT_UNKNOWN ? "cancel_commit_unknown" : "cancel_unavailable");
        return;
    }
    char hex[33], body[256]; hex16(authority.bytes, hex);
    int n = snprintf(body, sizeof(body), "{\"authority\":\"%s\",\"id\":\"%" PRIu64 "\","
        "\"queued_cancellation\":\"committed\",\"physical_isolation_confirmed\":false}", hex, id);
    if (n < 0 || (size_t)n >= sizeof(body)) { error_response(resp, 500, "response_overflow"); return; }
    irr_http_respond_json(resp, 200, body, (size_t)n);
}

static void view_response(irr_http_response_t *resp, const irr_operation_view_t *view,
                          bool duplicate, bool admission)
{
    char body[1024], identity[33], authority[35] = "null";
    if (identity_hex(identity)) (void)snprintf(authority, sizeof(authority), "\"%s\"", identity);
    int length = view_json(body, sizeof(body), view, authority, duplicate, admission, true);
    if (length < 0 || (size_t)length >= sizeof(body)) {
        error_response(resp, 500, "response_overflow");
        return;
    }
    if (!admission) {
        char accepted[24], started[24], finished[24];
        time_json(view->accepted_us, accepted); time_json(view->started_us, started); time_json(view->finished_us, finished);
        int extra = snprintf(body + length - 1, sizeof(body) - (size_t)length + 1u,
            ",\"read_only\":true,\"permission\":false,\"complete_history\":false,\"lookup_scope\":\"%s\",\"trigger\":%u,"
            "\"time_basis\":\"per_operation_monotonic_us_not_utc\",\"accepted_us\":%s,\"started_us\":%s,\"finished_us\":%s}",
            source.get_status ? "retained_journal" : "legacy_unspecified", (unsigned)view->trigger, accepted, started, finished);
        if (extra < 0 || (size_t)extra >= sizeof(body) - (size_t)length + 1u) {
            error_response(resp, 500, "response_overflow"); return;
        }
        length += extra - 1;
    }
    irr_http_respond_json(resp, 200, body, (size_t)length);
}

typedef struct {
    bool zone, trigger, outcome, start, end;
    uint64_t zone_id;
    unsigned trigger_value;
    unsigned outcome_value;
    uint64_t start_us;
    uint64_t end_us;
} history_filter_t;

static bool history_filter_any(const history_filter_t *filter)
{
    return filter->zone || filter->trigger || filter->outcome || filter->start || filter->end;
}

static bool generation_hex(const char *text, size_t length, uint8_t out[32])
{
    if (length != 64u) return false;
    for (unsigned i = 0; i < 32u; ++i) {
        unsigned value = 0;
        for (unsigned j = 0; j < 2u; ++j) {
            char c = text[2u * i + j];
            if (c >= '0' && c <= '9') value = value * 16u + (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') value = value * 16u + (unsigned)(c - 'a') + 10u;
            else return false;
        }
        out[i] = (uint8_t)value;
    }
    return true;
}

static bool history_query(const char *query, uint16_t *offset, uint8_t generation[32],
                          bool *pinned, history_filter_t *filter)
{
    bool seen_offset = false;
    *offset = 0; *pinned = false;
    memset(filter, 0, sizeof(*filter));
    for (const char *p = query; *p;) {
        const char *end = strchr(p, '&');
        size_t length = end ? (size_t)(end - p) : strlen(p);
        const char *equals = memchr(p, '=', length);
        if (!equals || equals == p || equals + 1 == p + length) return false;
        size_t key_length = (size_t)(equals - p);
        const char *value = equals + 1;
        size_t value_length = length - key_length - 1u;
        uint64_t parsed = 0;
        if (key_length == 6u && !memcmp(p, "offset", 6u)) {
            if (seen_offset || !decimal_span(value, value_length, &parsed) ||
                parsed > IRR_OPERATION_STORE_SLOTS) return false;
            *offset = (uint16_t)parsed; seen_offset = true;
        } else if (key_length == 10u && !memcmp(p, "generation", 10u)) {
            if (*pinned || !generation_hex(value, value_length, generation)) return false;
            *pinned = true;
        } else if (key_length == 7u && !memcmp(p, "zone_id", 7u)) {
            if (filter->zone || !decimal_span(value, value_length, &parsed) ||
                parsed == 0u) return false;
            filter->zone = true; filter->zone_id = parsed;
        } else if (key_length == 7u && !memcmp(p, "trigger", 7u)) {
            if (filter->trigger || !decimal_span(value, value_length, &parsed) ||
                parsed > (uint64_t)IRR_OP_TRIGGER_UPDATE) return false;
            filter->trigger = true; filter->trigger_value = (unsigned)parsed;
        } else if (key_length == 7u && !memcmp(p, "outcome", 7u)) {
            if (filter->outcome || !decimal_span(value, value_length, &parsed) ||
                parsed > (uint64_t)IRR_OP_OUTCOME_UNCERTAIN) return false;
            filter->outcome = true; filter->outcome_value = (unsigned)parsed;
        } else if (key_length == 5u && !memcmp(p, "start", 5u)) {
            if (filter->start || !decimal_span(value, value_length, &parsed) ||
                parsed >= (uint64_t)IRR_TIME_NEVER) return false;
            filter->start = true; filter->start_us = parsed;
        } else if (key_length == 3u && !memcmp(p, "end", 3u)) {
            if (filter->end || !decimal_span(value, value_length, &parsed) ||
                parsed >= (uint64_t)IRR_TIME_NEVER) return false;
            filter->end = true; filter->end_us = parsed;
        } else return false;
        if (!end) break;
        p = end + 1;
        if (!*p) return false;
    }
    if (filter->start && filter->end && filter->start_us > filter->end_us) return false;
    return !*offset || *pinned;
}

static bool history_page_shape(const irr_operation_page_t *page, uint16_t offset)
{
    unsigned remaining = page->total >= offset ? (unsigned)page->total - offset : 0u;
    return irr_operation_store_identity_valid(&page->identity) &&
        page->total <= IRR_OPERATION_STORE_SLOTS && page->offset == offset &&
        offset <= page->total && page->count <= IRR_OPERATION_PAGE_SIZE &&
        page->count == (remaining < IRR_OPERATION_PAGE_SIZE ? remaining : IRR_OPERATION_PAGE_SIZE) &&
        page->has_more == ((unsigned)offset + page->count < page->total) &&
        (page->total == 0) == (page->retained_highwater_id == 0);
}

static bool history_match(const irr_operation_view_t *view, const history_filter_t *filter)
{
    if (filter->zone && view->zone_id != filter->zone_id) return false;
    if (filter->trigger && (unsigned)view->trigger != filter->trigger_value) return false;
    if (filter->outcome && (unsigned)view->outcome != filter->outcome_value) return false;
    if (filter->start || filter->end) {
        if (view->accepted_us < 0 || view->accepted_us == IRR_TIME_NEVER) return false;
        if (filter->start && (uint64_t)view->accepted_us < filter->start_us) return false;
        if (filter->end && (uint64_t)view->accepted_us >= filter->end_us) return false;
    }
    return true;
}

static int history_entry_json(char *body, size_t capacity, const irr_operation_view_t *view,
                              const char *authority)
{
    int length = view_json(body, capacity, view, authority, false, false, false);
    if (length < 0 || (size_t)length >= capacity) return -1;
    size_t used = (size_t)length - 1u;
    char accepted[24], started[24], finished[24];
    time_json(view->accepted_us, accepted); time_json(view->started_us, started);
    time_json(view->finished_us, finished);
    int extra = snprintf(body + used, capacity - used,
        ",\"trigger\":%u,\"accepted_us\":%s,\"started_us\":%s,\"finished_us\":%s}",
        (unsigned)view->trigger, accepted, started, finished);
    if (extra < 0 || (size_t)extra >= capacity - used) return -1;
    return (int)(used + (size_t)extra);
}

/* Scan the same bounded owner projection the unfiltered page uses, then filter
 * locally. The response states the scan limit and that older retained journal
 * records may still exist, so a filtered empty page is not complete absence. */
static void history_filtered_response(irr_http_response_t *resp, uint16_t offset,
    const uint8_t expected[32], bool pinned, const history_filter_t *filter)
{
    irr_operation_view_t scanned[IRR_OPERATION_STORE_SLOTS];
    uint16_t scanned_count = 0, owner_total = 0;
    irr_operation_store_identity_t scan_identity = {{0}};
    uint8_t scan_generation[IRR_OPERATION_GENERATION_BYTES];
    irr_operation_id_t highwater = 0;
    bool have_meta = false, done = false;
    uint16_t read_offset = 0;
    uint8_t expected_generation[IRR_OPERATION_GENERATION_BYTES];
    const uint8_t *pin = NULL;
    if (pinned) {
        memcpy(expected_generation, expected, sizeof(expected_generation));
        pin = expected_generation;
    }
    for (unsigned guard = 0; guard <= IRR_OPERATION_STORE_SLOTS && !done; ++guard) {
        irr_operation_page_t page = {0};
        irr_operation_store_status_t status = source.history(source.ctx, read_offset, pin, &page);
        if (status != IRR_OPERATION_STORE_OK) {
            error_response(resp, status == IRR_OPERATION_STORE_ERR_CONFLICT ? 409 :
                status == IRR_OPERATION_STORE_ERR_ARGUMENT ? 400 : 503,
                status == IRR_OPERATION_STORE_ERR_CONFLICT ? "snapshot_changed" :
                status == IRR_OPERATION_STORE_ERR_ARGUMENT ? "invalid_query" : "history_unavailable");
            return;
        }
        if (pinned && !have_meta && memcmp(expected, page.generation, sizeof(scan_generation))) {
            error_response(resp, 409, "snapshot_changed"); return;
        }
        if (!history_page_shape(&page, read_offset) ||
            (have_meta && (memcmp(scan_identity.bytes, page.identity.bytes, sizeof(scan_identity.bytes)) ||
                memcmp(scan_generation, page.generation, sizeof(scan_generation)) ||
                page.total != owner_total || page.retained_highwater_id != highwater))) {
            error_response(resp, 503, "invalid_history_projection"); return;
        }
        if (!have_meta) {
            scan_identity = page.identity;
            memcpy(scan_generation, page.generation, sizeof(scan_generation));
            owner_total = page.total;
            highwater = page.retained_highwater_id;
            have_meta = true;
        }
        for (uint16_t i = 0; i < page.count; ++i) {
            const irr_operation_view_t *view = &page.entries[i];
            if (!view->id || view->id > highwater ||
                (scanned_count && view->id >= scanned[scanned_count - 1u].id) ||
                scanned_count >= IRR_OPERATION_STORE_SLOTS) {
                error_response(resp, 503, "invalid_history_projection"); return;
            }
            scanned[scanned_count++] = *view;
        }
        if (!page.has_more) { done = true; break; }
        read_offset = (uint16_t)(page.offset + page.count);
        pin = scan_generation;
    }
    if (!done || !have_meta || scanned_count != owner_total) {
        error_response(resp, 503, "invalid_history_projection"); return;
    }
    uint16_t matched = 0;
    for (uint16_t i = 0; i < scanned_count; ++i) {
        if (history_match(&scanned[i], filter)) ++matched;
    }
    if (offset > matched) { error_response(resp, 400, "invalid_query"); return; }
    uint16_t page_count = (uint16_t)(matched - offset);
    if (page_count > IRR_OPERATION_PAGE_SIZE) page_count = IRR_OPERATION_PAGE_SIZE;

    char identity[33], authority[35], generation[65], body[4096], next[8];
    char zone_value[24] = "null", start_value[24] = "null", end_value[24] = "null";
    char trigger_value[8] = "null", outcome_value[8] = "null";
    hex16(scan_identity.bytes, identity);
    (void)snprintf(authority, sizeof(authority), "\"%s\"", identity);
    hex16(scan_generation, generation); hex16(scan_generation + 16, generation + 32);
    if (filter->zone) (void)snprintf(zone_value, sizeof(zone_value), "\"%" PRIu64 "\"", filter->zone_id);
    if (filter->start) (void)snprintf(start_value, sizeof(start_value), "\"%" PRIu64 "\"", filter->start_us);
    if (filter->end) (void)snprintf(end_value, sizeof(end_value), "\"%" PRIu64 "\"", filter->end_us);
    if (filter->trigger) (void)snprintf(trigger_value, sizeof(trigger_value), "%u", filter->trigger_value);
    if (filter->outcome) (void)snprintf(outcome_value, sizeof(outcome_value), "%u", filter->outcome_value);
    if ((unsigned)offset + page_count < matched)
        (void)snprintf(next, sizeof(next), "%u", (unsigned)offset + page_count);
    else memcpy(next, "null", 5u);
    bool ranged = filter->start || filter->end;
    int n = snprintf(body, sizeof(body),
        "{\"source\":\"owner\",\"read_only\":true,\"coverage\":\"recent_owner_projection\","
        "\"complete_history\":false,\"authority\":%s,\"generation\":\"%s\","
        "\"total_projected\":%u,\"offset\":%u,\"next_offset\":%s,"
        "\"retained_highwater_id\":\"%" PRIu64 "\",\"filtered\":true,"
        "\"filters\":{\"zone_id\":%s,\"trigger\":%s,\"outcome\":%s,\"applied\":true},"
        "\"range\":{\"applied\":%s,\"field\":\"accepted_us\",\"start\":%s,\"end\":%s,"
        "\"semantics\":\"[start,end)\",\"time_basis\":\"per_operation_monotonic_us_not_utc\","
        "\"utc\":false},"
        "\"scan\":{\"scope\":\"bounded_recent_projection\",\"limit\":%u,\"scanned\":%u,"
        "\"matched\":%u,\"truncated\":false,\"retained_gap\":true,\"complete\":false},"
        "\"entries\":[",
        authority, generation, (unsigned)matched, (unsigned)offset, next, highwater,
        zone_value, trigger_value, outcome_value, ranged ? "true" : "false",
        start_value, end_value, (unsigned)IRR_OPERATION_STORE_SLOTS,
        (unsigned)scanned_count, (unsigned)matched);
    if (n < 0 || (size_t)n >= sizeof(body)) { error_response(resp, 500, "response_overflow"); return; }
    size_t used = (size_t)n;
    uint16_t seen = 0, emitted = 0;
    for (uint16_t i = 0; i < scanned_count && emitted < page_count; ++i) {
        if (!history_match(&scanned[i], filter)) continue;
        if (seen++ < offset) continue;
        if (emitted) body[used++] = ',';
        n = history_entry_json(body + used, sizeof(body) - used, &scanned[i], authority);
        if (n < 0 || (size_t)n >= sizeof(body) - used) {
            error_response(resp, 500, "response_overflow"); return;
        }
        used += (size_t)n;
        ++emitted;
    }
    if (sizeof(body) - used < 3u) { error_response(resp, 500, "response_overflow"); return; }
    memcpy(body + used, "]}", 3u); used += 2u;
    irr_http_respond_json(resp, 200, body, used);
}

void irr_wc_operation_history(const irr_http_request_t *req, irr_http_response_t *resp)
{
    uint16_t offset; uint8_t expected[32]; bool pinned; history_filter_t filter;
    if (strcmp(req->method, "GET") || req->body_len ||
        !history_query(req->query, &offset, expected, &pinned, &filter)) {
        error_response(resp, 400, "invalid_query"); return;
    }
    if (!source.history) { error_response(resp, 503, "history_unavailable"); return; }
    if (history_filter_any(&filter)) {
        history_filtered_response(resp, offset, expected, pinned, &filter);
        return;
    }
    irr_operation_page_t page = {0};
    irr_operation_store_status_t status = source.history(source.ctx, offset, pinned ? expected : NULL, &page);
    if (status != IRR_OPERATION_STORE_OK) {
        error_response(resp, status == IRR_OPERATION_STORE_ERR_CONFLICT ? 409 :
            status == IRR_OPERATION_STORE_ERR_ARGUMENT ? 400 : 503,
            status == IRR_OPERATION_STORE_ERR_CONFLICT ? "snapshot_changed" : "history_unavailable");
        return;
    }
    if (pinned && memcmp(expected, page.generation, sizeof(expected))) {
        error_response(resp, 409, "snapshot_changed"); return;
    }
    if (!history_page_shape(&page, offset)) {
        error_response(resp, 503, "invalid_history_projection"); return;
    }
    char identity[33], authority[35], generation[65], body[4096], next[8];
    hex16(page.identity.bytes, identity);
    (void)snprintf(authority, sizeof(authority), "\"%s\"", identity);
    hex16(page.generation, generation); hex16(page.generation + 16, generation + 32);
    if (page.has_more) (void)snprintf(next, sizeof(next), "%u", (unsigned)offset + page.count);
    else memcpy(next, "null", 5u);
    int n = snprintf(body, sizeof(body),
        "{\"source\":\"owner\",\"read_only\":true,\"coverage\":\"recent_owner_projection\","
        "\"complete_history\":false,\"authority\":%s,\"generation\":\"%s\","
        "\"total_projected\":%u,\"offset\":%u,\"next_offset\":%s,"
        "\"retained_highwater_id\":\"%" PRIu64 "\",\"entries\":[",
        authority, generation, (unsigned)page.total, (unsigned)offset, next, page.retained_highwater_id);
    if (n < 0 || (size_t)n >= sizeof(body)) { error_response(resp, 500, "response_overflow"); return; }
    size_t used = (size_t)n;
    for (unsigned i = 0; i < page.count; ++i) {
        const irr_operation_view_t *v = &page.entries[i];
        if (!v->id || v->id > page.retained_highwater_id || (i && v->id >= page.entries[i - 1u].id)) {
            error_response(resp, 503, "invalid_history_projection"); return;
        }
        if (i) body[used++] = ',';
        n = history_entry_json(body + used, sizeof(body) - used, v, authority);
        if (n < 0 || (size_t)n >= sizeof(body) - used) { error_response(resp, 500, "response_overflow"); return; }
        used += (size_t)n;
    }
    if (sizeof(body) - used < 3u) { error_response(resp, 500, "response_overflow"); return; }
    memcpy(body + used, "]}", 3u); used += 2u;
    irr_http_respond_json(resp, 200, body, used);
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
    if (strcmp(req->method, "GET") || req->body_len || strncmp(req->query, "id=", 3) ||
        !decimal(req->query + 3, &id) || id == 0u) {
        error_response(resp, 400, "invalid_id"); return;
    }
    if (!irr_wc_operation_attached()) {
        error_response(resp, 503, "not_ready"); return;
    }
    irr_operation_view_t view = {0};
    if (source.get_status) {
        irr_operation_store_status_t status = source.get_status(source.ctx, id, &view);
        if (status != IRR_OPERATION_STORE_OK) {
            const char *reason = status == IRR_OPERATION_STORE_ERR_NOT_FOUND ? "not_retained" :
                status == IRR_OPERATION_STORE_ERR_STORAGE ? "storage_failure" :
                status == IRR_OPERATION_STORE_ERR_CORRUPT ? "corrupt_storage" :
                status == IRR_OPERATION_STORE_ERR_IDENTITY ? "identity_unavailable" : "lookup_unavailable";
            error_response(resp, status == IRR_OPERATION_STORE_ERR_NOT_FOUND ? 404 : 503, reason);
            return;
        }
    } else if (!source.get(source.ctx, id, &view)) {
        error_response(resp, 503, "lookup_unavailable"); return;
    }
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

bool irr_wc_operation_read_budget(irr_budget_t *budget,
    irr_operation_budget_profile_t *profile, bool *ready, bool *durable)
{
    if (!budget || !profile || !ready || !durable) return false;
    memset(budget, 0, sizeof(*budget));
    memset(profile, 0, sizeof(*profile));
    *ready = *durable = false;
    irr_budget_t snapshot = {0};
    irr_operation_budget_profile_t qualification = {0};
    bool available = false;
    if (!source.budget || !source.budget(source.ctx, &snapshot, &qualification, &available))
        return false;
    *budget = snapshot;
    *profile = qualification;
    *ready = available;
    *durable = source.durable;
    return true;
}

void irr_wc_budget_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (req->query[0]) { error_response(resp, 400, "unknown_query"); return; }
    irr_budget_t budget = {0};
    irr_operation_budget_profile_t profile = {0};
    bool ready = false, durable = false;
    if (!irr_wc_operation_read_budget(&budget, &profile, &ready, &durable)) {
        error_response(resp, 503, "budget_unavailable"); return;
    }
    char inventory[24];
    if (budget.tank_known) volume_json(budget.available_ul, inventory);
    else memcpy(inventory, "null", 5);
    char body[1024], identity[33], authority[35] = "null";
    if (identity_hex(identity)) (void)snprintf(authority, sizeof(authority), "\"%s\"", identity);
    int length = snprintf(body, sizeof(body),
        "{\"source\":\"durable_ledger\",\"authority\":%s,\"profile_id\":\"%" PRIu64 "\","
        "\"ready\":%s,\"tank_known\":%s,\"uncertain\":%s,\"capacity_ul\":\"%" PRIu64 "\","
        "\"protected_reserve_ul\":\"%" PRIu64 "\",\"inventory_ul\":%s,"
        "\"conservative_inventory_ul\":\"%" PRIu64 "\",\"spendable_ul\":\"%" PRIu64 "\","
        "\"lifetime_conservative_charge_ul\":\"%" PRIu64 "\",\"lifetime_charge_saturated\":%s,"
        "\"high_water_id\":\"%" PRIu64 "\",\"configured_zones\":%u,\"durable\":%s}",
        authority, profile.id, ready ? "true" : "false", budget.tank_known ? "true" : "false",
        budget.uncertain ? "true" : "false", budget.capacity_ul, budget.reserve_ul, inventory,
        budget.available_ul, irr_budget_spendable(&budget), budget.lifetime_consumed_ul,
        budget.lifetime_consumed_ul == UINT64_MAX ? "true" : "false",
        budget.high_water_id, (unsigned)profile.count, durable ? "true" : "false");
    if (length < 0 || (size_t)length >= sizeof(body)) {
        error_response(resp, 500, "response_overflow"); return;
    }
    irr_http_respond_json(resp, 200, body, (size_t)length);
}
