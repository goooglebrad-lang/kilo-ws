#include "controllers/wc/api/wc_api.h"

#include <string.h>

#include "controllers/wc/ccu/check_run_c_api.h"
#include "shared/comm/json.h"
#include "shared/data/config_store.h"
#include "shared/data/history.h"
#include "shared/data/query.h"
#include "shared/data/update.h"

/* ---- singleton state -------------------------------------------------- */

typedef struct {
    uint8_t backing[IRR_WC_API_BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_history_t history;
    irr_update_t update;
    bool time_valid;
} wc_state_t;

static wc_state_t g_wc;

static irr_history_t *hist(void)
{
    return &g_wc.history;
}

void irr_wc_api_init(void)
{
    memset(&g_wc, 0, sizeof(g_wc));
    memset(g_wc.backing, 0xFF, sizeof(g_wc.backing));

    irr_media_init(&g_wc.media, IRR_MEDIA_FRAM, g_wc.backing, sizeof(g_wc.backing), 1u);
    irr_config_store_init(&g_wc.store, &g_wc.media, 0, IRR_CONFIG_SLOT_SIZE);

    uint32_t stage_off = 2u * IRR_CONFIG_SLOT_SIZE;
    uint32_t history_off = stage_off + IRR_WC_API_STAGE_SIZE;

    irr_history_init(&g_wc.history, &g_wc.media, history_off, IRR_WC_API_HISTORY_SLOTS);
    irr_history_recover(&g_wc.history);

    irr_update_init(&g_wc.update, &g_wc.store, &g_wc.media, stage_off,
                    IRR_WC_API_STAGE_SIZE, IRR_UPDATE_ROLE_WC_CCU, true);
    irr_update_set_maintenance(&g_wc.update, true);
    irr_update_recover(&g_wc.update);

    g_wc.time_valid = true;
}

void irr_wc_api_append_telemetry(int64_t ts_epoch, int32_t value, uint8_t flags)
{
    (void)irr_history_append(hist(), IRR_HISTORY_CH_TELEMETRY, flags, ts_epoch, value);
}

/* ---- small helpers ---------------------------------------------------- */

static void respond_json_body(irr_http_response_t *resp, int status, irr_json_writer_t *w)
{
    irr_http_respond_json(resp, status, w->buf, w->len);
}

/* Parse "k=v&k2=v2" for a named integer parameter. Returns false when absent. */
static bool query_int(const irr_http_request_t *req, const char *key, int64_t *out)
{
    const char *q = req->query;
    size_t klen = strlen(key);
    while (*q != '\0') {
        if (strncmp(q, key, klen) == 0 && q[klen] == '=') {
            const char *v = q + klen + 1;
            bool neg = false;
            if (*v == '-') {
                neg = true;
                v++;
            }
            if (*v < '0' || *v > '9') {
                return false;
            }
            int64_t val = 0;
            while (*v >= '0' && *v <= '9') {
                val = val * 10 + (int64_t)(*v - '0');
                v++;
            }
            *out = neg ? -val : val;
            return true;
        }
        const char *amp = strchr(q, '&');
        if (amp == NULL) {
            break;
        }
        q = amp + 1;
    }
    return false;
}

/* ---- route handlers --------------------------------------------------- */

static void handle_status(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[256];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "ok");
    irr_json_w_bool(&w, true);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "state");
    irr_json_w_string(&w, "ready");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "time_valid");
    irr_json_w_bool(&w, g_wc.time_valid);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_devices(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    static const char *devices[] = {"ccu", "pc", "vc", "psu"};
    char buf[256];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "devices");
    irr_json_w_array_begin(&w);
    for (size_t i = 0; i < sizeof(devices) / sizeof(devices[0]); i++) {
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "id");
        irr_json_w_string(&w, devices[i]);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "online");
        irr_json_w_bool(&w, true);
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static const char *run_status_str(int status)
{
    switch (status) {
    case IRR_CCU_RUN_RUNNING:
        return "running";
    case IRR_CCU_RUN_COMPLETE:
        return "completed";
    case IRR_CCU_RUN_INCOMPLETE:
        return "incomplete";
    case IRR_CCU_RUN_CANCELLED:
        return "cancelled";
    default:
        return "idle";
    }
}

static void handle_checkrun_start(const irr_http_request_t *req, irr_http_response_t *resp)
{
    /* Body: {"checks":[1,2,3]} */
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);

    uint32_t ids[32];
    uint32_t n = 0;

    if (!irr_json_begin_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}", 22);
        return;
    }
    char key[16];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "checks") == 0) {
            if (!irr_json_begin_array(&r)) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}", 22);
                return;
            }
            while (irr_json_array_next(&r)) {
                int64_t v = 0;
                if (!irr_json_read_int(&r, &v) || n >= 32u) {
                    irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}", 22);
                    return;
                }
                ids[n++] = (uint32_t)v;
            }
            if (!irr_json_end_array(&r)) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}", 22);
                return;
            }
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}", 22);
        return;
    }

    if (!irr_ccu_checkrun_start(ids, n)) {
        irr_http_respond_json(resp, 409, "{\"error\":\"busy\"}", 17);
        return;
    }

    char buf[128];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "run_id");
    irr_json_w_uint(&w, irr_ccu_checkrun_run_id());
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "status");
    irr_json_w_string(&w, "running");
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 201, &w);
}

static void handle_checkrun_list(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[512];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "run_id");
    irr_json_w_uint(&w, irr_ccu_checkrun_run_id());
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "status");
    irr_json_w_string(&w, run_status_str(irr_ccu_checkrun_status()));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "planned");
    irr_json_w_array_begin(&w);
    uint32_t pc = irr_ccu_checkrun_planned_count();
    for (uint32_t i = 0; i < pc; i++) {
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_uint(&w, irr_ccu_checkrun_planned(i));
    }
    irr_json_w_array_end(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "results");
    irr_json_w_array_begin(&w);
    uint32_t rc = irr_ccu_checkrun_result_count();
    for (uint32_t i = 0; i < rc; i++) {
        uint32_t cid;
        bool pass, skipped, supported;
        irr_ccu_checkrun_result(i, &cid, &pass, &skipped, &supported);
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "id");
        irr_json_w_uint(&w, cid);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "pass");
        irr_json_w_bool(&w, pass);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "skipped");
        irr_json_w_bool(&w, skipped);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "supported");
        irr_json_w_bool(&w, supported);
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_checkrun_cancel(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    if (!irr_ccu_checkrun_cancel()) {
        irr_http_respond_json(resp, 409, "{\"error\":\"busy\"}", 17);
        return;
    }
    irr_http_respond_json(resp, 200, "{\"status\":\"cancelled\"}", 22);
}

static void handle_telemetry(const irr_http_request_t *req, irr_http_response_t *resp)
{
    int64_t start = 0, end = 0, bucket = 100;
    if (!query_int(req, "start", &start) || !query_int(req, "end", &end)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}", 22);
        return;
    }
    (void)query_int(req, "bucket", &bucket);
    if (bucket <= 0 || end <= start) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}", 22);
        return;
    }

    irr_query_bucket_t buckets[16];
    uint32_t uncertain = 0;
    uint32_t n = irr_query_aggregate(hist(), IRR_QUERY_CHANNEL_ANY, start, end, bucket,
                                     buckets, 16u, &uncertain);

    char buf[2048];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "bucket_sec");
    irr_json_w_int(&w, bucket);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "uncertain");
    irr_json_w_uint(&w, uncertain);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "buckets");
    irr_json_w_array_begin(&w);
    for (uint32_t i = 0; i < n; i++) {
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "t");
        irr_json_w_int(&w, buckets[i].bucket_start_epoch);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "count");
        irr_json_w_uint(&w, buckets[i].count);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "gaps");
        irr_json_w_uint(&w, buckets[i].gaps);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "min");
        irr_json_w_int(&w, buckets[i].has_data ? buckets[i].min : 0);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "max");
        irr_json_w_int(&w, buckets[i].has_data ? buckets[i].max : 0);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "mean");
        irr_json_w_int(&w, irr_query_bucket_mean(&buckets[i]));
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_update_begin(const irr_http_request_t *req, irr_http_response_t *resp)
{
    /* Body: {"role":2,"version":3,"length":4,"hash":123} */
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    irr_manifest_t m;
    memset(&m, 0, sizeof(m));

    if (!irr_json_begin_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}", 22);
        return;
    }
    char key[16];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        int64_t v = 0;
        if (strcmp(key, "role") == 0 || strcmp(key, "version") == 0 ||
            strcmp(key, "length") == 0 || strcmp(key, "hash") == 0) {
            if (!irr_json_read_int(&r, &v)) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}", 22);
                return;
            }
            if (strcmp(key, "role") == 0) {
                m.role = (uint32_t)v;
            } else if (strcmp(key, "version") == 0) {
                m.version = (uint32_t)v;
            } else if (strcmp(key, "length") == 0) {
                m.length = (uint32_t)v;
            } else {
                m.hash = (uint32_t)v;
            }
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}", 22);
        return;
    }

    int rc = irr_update_begin(&g_wc.update, &m);
    if (rc == IRR_UPDATE_ERR_UNAVAILABLE) {
        irr_http_respond_json(resp, 409, "{\"error\":\"unavailable\"}", 23);
        return;
    }
    if (rc != IRR_UPDATE_OK) {
        irr_http_respond_json(resp, 400, "{\"error\":\"rejected\"}", 20);
        return;
    }
    irr_http_respond_json(resp, 200, "{\"status\":\"staging\"}", 21);
}

static void handle_update_chunk(const irr_http_request_t *req, irr_http_response_t *resp)
{
    /* Body: {"data":"<base64 or raw?>"} -- host model uses raw body bytes. */
    if (req->body_len == 0u) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}", 22);
        return;
    }
    int rc = irr_update_chunk(&g_wc.update, req->body, (uint32_t)req->body_len);
    if (rc != IRR_UPDATE_OK) {
        irr_http_respond_json(resp, 400, "{\"error\":\"rejected\"}", 20);
        return;
    }
    char buf[64];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "received");
    irr_json_w_uint(&w, irr_update_received(&g_wc.update));
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_update_activate(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    int rc = irr_update_finalize(&g_wc.update);
    if (rc == IRR_UPDATE_ERR_HASH) {
        irr_http_respond_json(resp, 400, "{\"error\":\"hash_mismatch\"}", 26);
        return;
    }
    if (rc != IRR_UPDATE_OK) {
        irr_http_respond_json(resp, 400, "{\"error\":\"incomplete\"}", 22);
        return;
    }
    if (irr_update_activate(&g_wc.update) != IRR_UPDATE_OK) {
        irr_http_respond_json(resp, 500, "{\"error\":\"activate_failed\"}", 27);
        return;
    }
    irr_http_respond_json(resp, 200, "{\"status\":\"active\"}", 20);
}

static void handle_events(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    irr_http_sse_begin(resp);
    /* Resnapshot: full current state on (re)connect. */
    char buf[256];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "state");
    irr_json_w_string(&w, "ready");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "run_status");
    irr_json_w_string(&w, run_status_str(irr_ccu_checkrun_status()));
    irr_json_w_obj_end(&w);
    irr_http_sse_send(resp, "snapshot", w.buf);
    irr_http_sse_end(resp);
}

/* ---- route table ------------------------------------------------------ */

static const irr_http_route_t g_routes[] = {
    {"GET", "/api/v1/status", handle_status},
    {"GET", "/api/v1/devices", handle_devices},
    {"POST", "/api/v1/check-runs", handle_checkrun_start},
    {"GET", "/api/v1/check-runs", handle_checkrun_list},
    {"POST", "/api/v1/check-runs/cancel", handle_checkrun_cancel},
    {"GET", "/api/v1/history/telemetry", handle_telemetry},
    {"POST", "/api/v1/updates/begin", handle_update_begin},
    {"POST", "/api/v1/updates/chunk", handle_update_chunk},
    {"POST", "/api/v1/updates/activate", handle_update_activate},
    {"GET", "/api/v1/events", handle_events},
};

const irr_http_route_t *irr_wc_api_routes(size_t *count)
{
    *count = sizeof(g_routes) / sizeof(g_routes[0]);
    return g_routes;
}
