/** @file control_run_api.c
 * @brief Pure HTTP adapter for owner-thread clean transitions, not STOP/ABORT.
 * @req SYS-T-005
 * @req SYS-T-009
 */
#include "controllers/wc/api/control_run_api.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#include "shared/comm/json.h"

static irr_wc_control_run_source_t source;

bool irr_wc_control_run_set_source(const irr_wc_control_run_source_t *candidate)
{
    if (candidate == NULL) {
        memset(&source, 0, sizeof(source));
        return true;
    }
    if (!candidate->state || !candidate->close || !candidate->open) return false;
    source = *candidate;
    return true;
}

static const char *boolean(bool value) { return value ? "true" : "false"; }

bool irr_wc_control_run_attached(void) { return source.state != NULL; }

bool irr_wc_control_run_read_state(irr_operation_store_run_state_t *out)
{
    if (!out) return false;
    irr_operation_store_run_state_t snapshot = {0};
    memset(out, 0, sizeof(*out));
    if (!source.state || !source.state(source.ctx, &snapshot)) return false;
    *out = snapshot;
    return true;
}

bool irr_wc_control_run_read_readiness(uint64_t zone_id, irr_ccu_readiness_t *out)
{
    if (!out) return false;
    irr_ccu_readiness_t snapshot = {0};
    memset(out, 0, sizeof(*out));
    if (!source.readiness || !source.readiness(source.ctx, zone_id, &snapshot) ||
        !snapshot.readable || snapshot.selected_zone.zone_id != zone_id) return false;
    *out = snapshot;
    return true;
}

static void digest_hex(const uint8_t *digest, char *out)
{
    /* Diagnostic metadata only; these bytes grant no authority or authentication. */
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < IRR_OPERATION_STORE_DIGEST_BYTES; ++i) {
        out[2u * i] = digits[digest[i] >> 4];
        out[2u * i + 1u] = digits[digest[i] & 15u];
    }
    out[2u * IRR_OPERATION_STORE_DIGEST_BYTES] = '\0';
}

static void respond(irr_http_response_t *resp, int status, const char *reason,
                    bool transitioned)
{
    irr_operation_store_run_state_t state = {0};
    bool available = source.state && source.state(source.ctx, &state);
    char run[1536] = "null";
    if (available) {
        char bound[65], config[65], policy[65];
        digest_hex(state.bound_config_digest, bound);
        digest_hex(state.close.config_digest, config);
        digest_hex(state.close.policy_digest, policy);
        const char *phase = state.revoked ? "revoked" : state.closed ? "closed" :
            state.owned ? "open" : state.run_token_highwater ? "suspended" : "bootstrap";
        int n = snprintf(run, sizeof(run),
            "{\"phase\":\"%s\",\"closed\":%s,\"owned\":%s,\"revoked\":%s,\"recovered\":%s,"
            "\"closed_eligibility\":%s,\"guard_version\":%u,"
            "\"run_token_highwater\":\"%" PRIu64 "\",\"operation_id_highwater\":\"%" PRIu64 "\",\"previous_closed_token\":\"%" PRIu64 "\","
            "\"config_revision\":\"%" PRIu64 "\",\"bound_config_digest\":\"%s\","
            "\"opened_us\":\"%" PRId64 "\",\"close\":{"
            "\"desired_enable_on_restart\":%s,\"run_token\":\"%" PRIu64 "\","
            "\"operation_id_highwater\":\"%" PRIu64 "\",\"config_revision\":\"%" PRIu64 "\","
            "\"budget_profile_id\":\"%" PRIu64 "\",\"now_us\":\"%" PRId64 "\","
            "\"quiescence_basis\":%u,\"quiescence_generation\":\"%" PRIu64 "\","
            "\"config_digest\":\"%s\",\"policy_digest\":\"%s\",\"policy_count\":%" PRIu32 "}}",
            phase, boolean(state.closed), boolean(state.owned), boolean(state.revoked), boolean(state.recovered),
            boolean(state.closed && !state.revoked), (unsigned)state.guard_version,
            state.run_token_highwater, state.operation_id_highwater, state.previous_closed_token, state.config_revision,
            bound, state.opened_us, boolean(state.close.desired_enable_on_restart),
            state.close.run_token, state.close.operation_id_highwater, state.close.config_revision,
            state.close.budget_profile_id, state.close.now_us, (unsigned)state.close.quiescence_basis,
            state.close.quiescence_generation, config, policy, state.close.policy_count);
        if (n < 0 || (size_t)n >= sizeof(run)) {
            available = false;
            memcpy(run, "null", 5);
        }
    }
    char body[2048];
    int n = snprintf(body, sizeof(body),
        "{\"reason\":\"%s\",\"recovery_supported\":%s,\"transition_acknowledged\":%s,\"durable\":%s,"
        "\"durable_acknowledged\":%s,\"state_unavailable\":%s,\"run\":%s}",
        reason, boolean(source.durable && source.recover != NULL), boolean(transitioned), boolean(source.durable),
        boolean(transitioned && source.durable), boolean(!available), run);
    if (n < 0 || (size_t)n >= sizeof(body)) {
        irr_http_respond_json(resp, 503, "{\"reason\":\"response_overflow\"}",
                              sizeof("{\"reason\":\"response_overflow\"}") - 1u);
        return;
    }
    irr_http_respond_json(resp, status, body, (size_t)n);
}

static void result_response(irr_http_response_t *resp, irr_wc_clean_result_t result)
{
    const char *reason;
    int status = 409;
    switch (result) {
    case IRR_WC_CLEAN_OK: reason = "ok"; status = 200; break;
    case IRR_WC_CLEAN_BUSY: reason = "busy"; break;
    case IRR_WC_CLEAN_NOT_OWNED: reason = "not_owned"; break;
    case IRR_WC_CLEAN_REVOKED: reason = "revoked"; break;
    case IRR_WC_CLEAN_STORAGE: reason = "storage_failure"; status = 503; break;
    case IRR_WC_CLEAN_CONFIGURATION: reason = "configuration"; break;
    case IRR_WC_CLEAN_QUALIFICATION: reason = "qualification"; break;
    case IRR_WC_CLEAN_CLOCK: reason = "clock"; break;
    case IRR_WC_CLEAN_BUDGET: reason = "budget"; break;
    case IRR_WC_CLEAN_RECOVERY: reason = "recovery"; break;
    case IRR_WC_CLEAN_HAZARD: reason = "hazard"; break;
    case IRR_WC_CLEAN_MISSING_SESSION: reason = "missing_session"; break;
    case IRR_WC_CLEAN_STALE_SESSION: reason = "stale_session"; break;
    case IRR_WC_CLEAN_QUIESCENCE: reason = "quiescence"; break;
    case IRR_WC_CLEAN_DESIRED_DISABLED: reason = "desired_disabled"; break;
    case IRR_WC_CLEAN_READINESS: reason = "readiness"; break;
    case IRR_WC_CLEAN_STALE_REVISION: reason = "stale_revision"; break;
    case IRR_WC_CLEAN_UNSUPPORTED: reason = "unsupported"; break;
    default: reason = "invalid_owner_result"; status = 503; break;
    }
    respond(resp, status, reason, result == IRR_WC_CLEAN_OK);
}

static bool read_revision(irr_json_reader_t *reader, uint64_t *revision)
{
    char text[21];
    if (!irr_json_read_string(reader, text, sizeof(text)) || !text[0] ||
        (text[0] == '0' && text[1])) return false;
    uint64_t value = 0;
    for (const char *p = text; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
        unsigned digit = (unsigned)(*p - '0');
        if (value > (UINT64_MAX - digit) / 10u) return false;
        value = value * 10u + digit;
    }
    *revision = value;
    return true;
}

static void transition(const irr_http_request_t *req, irr_http_response_t *resp, bool close)
{
    if (req->query[0] || req->body_too_large || !req->body_len ||
        req->body_len > sizeof(req->body) || memchr(req->body, '\0', req->body_len) ||
        memchr(req->body, '\\', req->body_len)) {
        respond(resp, 400, "invalid_request", false);
        return;
    }
    irr_json_reader_t reader;
    irr_json_reader_init(&reader, (const char *)req->body, req->body_len);
    uint64_t revision = 0;
    bool enable = false;
    unsigned seen = 0;
    char field[32];
    bool valid = irr_json_begin_object(&reader);
    while (valid && irr_json_next_key(&reader, field, sizeof(field))) {
        unsigned bit;
        if (!strcmp(field, "expected_revision")) {
            bit = 1u;
            valid = read_revision(&reader, &revision);
        } else if (!strcmp(field, close ? "desired_enable_on_restart" : "explicit_enable")) {
            bit = 2u;
            valid = irr_json_read_bool(&reader, &enable);
        } else {
            valid = false;
            break;
        }
        valid = valid && !(seen & bit);
        seen |= bit;
    }
    if (!valid || seen != 3u || !irr_json_end_object(&reader)) {
        respond(resp, 400, "invalid_request", false);
        return;
    }
    if (!source.state) {
        respond(resp, 503, "not_attached", false);
        return;
    }
    /* The actor alone checks readiness, revision and qualification. */
    result_response(resp, close ? source.close(source.ctx, revision, enable) :
                                 source.open(source.ctx, revision, enable));
}

void irr_wc_control_run_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (req->query[0] || req->body_len || req->body_too_large) {
        respond(resp, 400, "invalid_request", false);
        return;
    }
    /* Readback failure is encoded separately, including for transition responses. */
    respond(resp, source.state ? 200 : 503, source.state ? "ok" : "not_attached", false);
}

static bool append(char *body, size_t cap, size_t *used, const char *format, ...)
{
    if (*used >= cap) return false;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(body + *used, cap - *used, format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= cap - *used) return false;
    *used += (size_t)n;
    return true;
}

static bool readiness_reasons(char *body, size_t cap, size_t *used,
                              uint32_t reasons, const char *scope)
{
    static const char *const codes[] = {
        "store_unavailable", "configuration_not_ready", "boot_checks_incomplete",
        "run_not_owned", "run_frozen", "run_revoked", "control_suspended",
        "budget_not_ready", "clock_invalid", "recovery_required", "recovery_commands_pending",
        "pending_hazard", "busy", "zone_not_found", "zone_uncommissioned", "zone_disabled",
        "zone_not_configured", "zone_disarmed", "zone_unreachable"
    };
    if (reasons >> (sizeof(codes) / sizeof(codes[0]))) return false;
    if (!append(body, cap, used, "[")) return false;
    bool first = true;
    for (size_t i = 0; i < sizeof(codes) / sizeof(codes[0]); ++i) {
        if (!(reasons & (1u << i))) continue;
        if (!append(body, cap, used, "%s{\"code\":\"%s\",\"scope\":\"%s\"}",
                    first ? "" : ",", codes[i], scope)) return false;
        first = false;
    }
    return append(body, cap, used, "]");
}

bool irr_wc_control_run_project(char *body, size_t capacity, size_t *length)
{
    if (!body || !length) return false;
    *length = 0;
    irr_operation_store_run_state_t run = {0};
    irr_ccu_readiness_t readiness = {0};
    bool run_ok = irr_wc_control_run_read_state(&run);
    bool ready_ok = irr_wc_control_run_read_readiness(0, &readiness);
    const char *phase = !run_ok ? NULL : run.revoked ? "revoked" :
        run.closed ? "closed" : ready_ok && readiness.control_suspended ? "suspended" :
        run.owned ? "open" : run.run_token_highwater ? "suspended" : "bootstrap";
    bool authority = run_ok && ready_ok && run.owned && !run.closed && !run.revoked &&
        readiness.run_owned && !readiness.run_frozen && !readiness.run_revoked &&
        !readiness.control_suspended;
    bool eligible = authority && readiness.global_ready && readiness.eligibility_complete &&
        readiness.admission_eligible && !readiness.reasons;
    const char *status = !run_ok || !ready_ok ? "unavailable" :
        !authority || !readiness.global_ready || readiness.reasons ? "inhibited" :
        !readiness.eligibility_complete ? "eligibility_unknown" : eligible ? "ready" : "inhibited";
    bool valid = append(body, capacity, length,
        "{\"source\":\"owner\",\"mode\":\"owner\",\"phase\":");
    valid = valid && (phase ? append(body, capacity, length, "\"%s\"", phase) :
        append(body, capacity, length, "null"));
    valid = valid && append(body, capacity, length,
        ",\"state\":\"%s\",\"run_available\":%s,\"readiness_available\":%s,"
        "\"authority\":%s,\"global_ready\":%s,\"eligibility_complete\":%s,"
        "\"admission_eligible\":%s,\"readiness_scope\":\"global\",\"selected_zone\":null,\"reasons\":",
        status,
        boolean(run_ok), boolean(ready_ok), boolean(authority),
        boolean(ready_ok && readiness.global_ready),
        boolean(ready_ok && readiness.eligibility_complete), boolean(eligible));
    valid = valid && (ready_ok ? readiness_reasons(body, capacity, length, readiness.reasons, "global") :
        append(body, capacity, length, "null"));
    return valid && append(body, capacity, length, "}");
}

void irr_wc_control_readiness_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    uint64_t zone_id = 0;
    bool valid = !strcmp(req->method, "GET") && !req->body_len && !req->body_too_large &&
        memchr(req->query, '\0', sizeof(req->query)) != NULL;
    if (valid && req->query[0]) {
        const char *p = req->query;
        valid = !strncmp(p, "zone_id=", 8);
        if (valid) {
            p += 8;
            valid = *p >= '1' && *p <= '9';
            for (; valid && *p; ++p) {
                unsigned digit = (unsigned)(*p - '0');
                if (*p < '0' || *p > '9' || zone_id > (UINT64_MAX - digit) / 10u)
                    valid = false;
                else zone_id = zone_id * 10u + digit;
            }
        }
    }
    if (!valid) {
        static const char error[] = "{\"reason\":\"invalid_request\"}";
        irr_http_respond_json(resp, 400, error, sizeof(error) - 1u);
        return;
    }
    irr_ccu_readiness_t s = {0};
    if (!irr_wc_control_run_read_readiness(zone_id, &s)) {
        static const char error[] = "{\"reason\":\"readiness_unavailable\"}";
        irr_http_respond_json(resp, 503, error, sizeof(error) - 1u);
        return;
    }
    char body[3072];
    size_t used = 0;
    valid = append(body, sizeof(body), &used, "{");
#define READINESS_BOOL(field) \
    valid = valid && append(body, sizeof(body), &used, "\"" #field "\":%s,", boolean(s.field))
    READINESS_BOOL(readable);
    READINESS_BOOL(store_ready);
    READINESS_BOOL(configuration_ready);
    READINESS_BOOL(boot_checks_passed);
    READINESS_BOOL(run_owned);
    READINESS_BOOL(run_frozen);
    READINESS_BOOL(run_revoked);
    READINESS_BOOL(control_suspended);
    READINESS_BOOL(budget_configured);
    READINESS_BOOL(budget_known);
    READINESS_BOOL(budget_uncertain);
    READINESS_BOOL(budget_ready);
    READINESS_BOOL(inventory_seen);
    READINESS_BOOL(clock_valid);
    READINESS_BOOL(recovery_required);
    READINESS_BOOL(recovery_commands_pending);
    READINESS_BOOL(pending_hazards);
    READINESS_BOOL(busy);
    READINESS_BOOL(global_ready);
#undef READINESS_BOOL
    valid = valid && append(body, sizeof(body), &used,
        "\"observed_at_us\":\"%" PRId64 "\",\"effective_revision\":\"%" PRIu64 "\",\"store_status\":%d,"
        "\"inventory_ul\":\"%" PRIu64 "\",\"eligibility_complete\":%s,"
        "\"admission_eligible\":%s,\"queue\":{\"waiting\":%" PRIu32 ",\"capacity\":%" PRIu32
        ",\"admitted\":%" PRIu32 ",\"admission_capacity\":%" PRIu32
        ",\"has_capacity\":%s,\"deadline_includes_wait\":true},\"reasons\":",
        s.observed_at_us, s.effective_revision, s.store_status, s.inventory_ul, boolean(s.eligibility_complete),
        boolean(s.eligibility_complete && s.admission_eligible), s.queued_count, s.queue_capacity,
        s.admitted_count, s.admission_capacity, boolean(s.queue_has_capacity));
    valid = valid && readiness_reasons(body, sizeof(body), &used, s.reasons, "global");
    valid = valid && append(body, sizeof(body), &used, ",\"selected_zone\":");
    if (zone_id == 0u) valid = valid && append(body, sizeof(body), &used, "null");
    else {
        const irr_ccu_zone_readiness_t *z = &s.selected_zone;
        valid = valid && append(body, sizeof(body), &used,
            "{\"zone_id\":\"%" PRIu64 "\",\"exists\":%s,\"commissioned\":%s,"
            "\"enabled\":%s,\"configured\":%s,\"armed\":%s,\"reachable\":%s,\"reasons\":",
            z->zone_id, boolean(z->exists), boolean(z->commissioned), boolean(z->enabled),
            boolean(z->configured), boolean(z->armed), boolean(z->reachable));
        valid = valid && readiness_reasons(body, sizeof(body), &used, z->reasons, "zone");
        valid = valid && append(body, sizeof(body), &used, "}");
    }
    valid = valid && append(body, sizeof(body), &used, "}");
    if (!valid) {
        static const char error[] = "{\"reason\":\"invalid_readiness_snapshot\"}";
        irr_http_respond_json(resp, 503, error, sizeof(error) - 1u);
        return;
    }
    irr_http_respond_json(resp, 200, body, used);
}

void irr_wc_control_run_close(const irr_http_request_t *req, irr_http_response_t *resp)
{
    transition(req, resp, true);
}

void irr_wc_control_run_open(const irr_http_request_t *req, irr_http_response_t *resp)
{
    transition(req, resp, false);
}

void irr_wc_control_run_recover(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (strcmp(req->method, "POST") || req->query[0] || req->body_too_large ||
        !req->body_len || req->body_len > sizeof(req->body) ||
        memchr(req->body, '\0', req->body_len) || memchr(req->body, '\\', req->body_len)) {
        respond(resp, 400, "invalid_request", false);
        return;
    }
    irr_json_reader_t reader;
    irr_json_reader_init(&reader, (const char *)req->body, req->body_len);
    uint64_t revision = 0, token = 0, highwater = 0;
    unsigned seen = 0;
    char field[40];
    bool valid = irr_json_begin_object(&reader);
    while (valid && irr_json_next_key(&reader, field, sizeof(field))) {
        unsigned bit;
        uint64_t *value;
        if (!strcmp(field, "expected_revision")) { bit = 1u; value = &revision; }
        else if (!strcmp(field, "expected_run_token")) { bit = 2u; value = &token; }
        else if (!strcmp(field, "expected_operation_highwater")) { bit = 4u; value = &highwater; }
        else { valid = false; break; }
        valid = !(seen & bit) && read_revision(&reader, value);
        seen |= bit;
    }
    if (!valid || seen != 7u || token == 0 || !irr_json_end_object(&reader)) {
        respond(resp, 400, "invalid_request", false);
        return;
    }
    if (!source.state || !source.recover || !source.durable) {
        respond(resp, 503, "recovery_not_attached", false);
        return;
    }
    result_response(resp, source.recover(source.ctx, revision, token, highwater));
}
