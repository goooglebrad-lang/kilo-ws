#include "controllers/wc/api/wc_api.h"

#include <stdio.h>
#include <string.h>

#include "controllers/wc/api/wc_api_util.h"
#include "controllers/wc/ccu/check_run_c_api.h"
#include "shared/comm/json.h"
#include "shared/data/config_store.h"
#include "shared/data/history.h"
#include "shared/data/query.h"
#include "shared/data/update.h"

/* ---- host model ------------------------------------------------------- */

#define IRR_WC_MAX_VALVES 4u
#define IRR_WC_MAX_LANES 8u

typedef struct {
    uint8_t valve_id[IRR_WC_MAX_VALVES];
    uint8_t open[IRR_WC_MAX_VALVES];
    uint8_t available[IRR_WC_MAX_VALVES];
    uint8_t valve_count;
} wc_valves_t;

typedef struct {
    uint32_t id;        /* 1-based */
    char valve[4];      /* "V01".."V08" */
    int32_t volume_ml;
    char time[6];       /* "HH:MM" */
    uint8_t status;     /* IRR_WC_LANE_STATUS_* */
} wc_lane_t;

typedef struct {
    int64_t uptime_s;
    int32_t battery_pct;
    bool battery_valid;
    int32_t flow_ml_min;
    bool flow_valid;
    int32_t capacity_pct;
    bool capacity_valid;

    uint8_t mode;       /* IRR_WC_MODE_* */
    bool pump_running;
    bool pump_available;
    wc_valves_t valves;

    uint8_t watering_mode; /* IRR_WC_WATERING_* */
    int32_t humidity_target_pct;
    int32_t portion_ml;

    uint8_t period;     /* IRR_WC_PERIOD_* */
    char start_time[6]; /* "HH:MM" */
    int32_t freq_times;
    int32_t freq_per_days;

    wc_lane_t lanes[IRR_WC_MAX_LANES];
    uint32_t lane_count;

    bool degraded;
} wc_host_model_t;

/* ---- singleton state -------------------------------------------------- */

typedef struct {
    uint8_t backing[IRR_WC_API_BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_history_t history;
    irr_update_t update;
    bool time_valid;
    wc_host_model_t model;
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

    /* Seed the in-memory host representation (not device reads). */
    wc_host_model_t *m = &g_wc.model;
    memset(m, 0, sizeof(*m));
    m->uptime_s = 1296000;
    m->battery_pct = 68;
    m->battery_valid = true;
    m->flow_ml_min = 750;
    m->flow_valid = true;
    m->capacity_pct = 92;
    m->capacity_valid = true;

    m->mode = IRR_WC_MODE_AUTO;
    m->pump_running = false;
    m->pump_available = true;

    m->valves.valve_count = IRR_WC_MAX_VALVES;
    for (uint8_t i = 0; i < IRR_WC_MAX_VALVES; i++) {
        m->valves.valve_id[i] = (uint8_t)(i + 1u);
        m->valves.open[i] = 0u;
        m->valves.available[i] = 1u;
    }

    m->watering_mode = IRR_WC_WATERING_PORTION;
    m->humidity_target_pct = 40;
    m->portion_ml = 50;

    m->period = IRR_WC_PERIOD_NIGHT;
    memcpy(m->start_time, "18:05", 6u);
    m->freq_times = 1;
    m->freq_per_days = 2;

    m->lane_count = 2u;
    m->lanes[0].id = 1u;
    memcpy(m->lanes[0].valve, "V01", 4u);
    m->lanes[0].volume_ml = 20;
    memcpy(m->lanes[0].time, "18:05", 6u);
    m->lanes[0].status = IRR_WC_LANE_STATUS_PARTIAL;
    m->lanes[1].id = 2u;
    memcpy(m->lanes[1].valve, "V02", 4u);
    m->lanes[1].volume_ml = 15;
    memcpy(m->lanes[1].time, "18:05", 6u);
    m->lanes[1].status = IRR_WC_LANE_STATUS_PARTIAL;

    m->degraded = false;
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

static void bad_request(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                          strlen("{\"error\":\"bad_request\"}"));
}

static void not_found(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 404, "{\"error\":\"not_found\"}",
                          strlen("{\"error\":\"not_found\"}"));
}

static void internal_error(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 500, "{\"error\":\"internal\"}",
                          strlen("{\"error\":\"internal\"}"));
}

/* Emit an int reading, or null when the host cannot report it. */
static void w_int_or_null(irr_json_writer_t *w, int32_t value, bool valid)
{
    if (valid) {
        irr_json_w_int(w, value);
    } else {
        irr_json_w_null(w);
    }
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
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "degraded");
    irr_json_w_bool(&w, g_wc.model.degraded);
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
    char key[32];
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
    char key[32];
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
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "mode");
    irr_json_w_string(&w, wc_mode_str(g_wc.model.mode));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "watering_active");
    irr_json_w_bool(&w, g_wc.model.pump_running);
    irr_json_w_obj_end(&w);
    irr_http_sse_send(resp, "snapshot", w.buf);
    irr_http_sse_end(resp);
}

/* ---- telemetry / control / config / history handlers ------------------ */

static void handle_telemetry_current(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[512];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "uptime_s");
    irr_json_w_int(&w, g_wc.model.uptime_s);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "battery_pct");
    w_int_or_null(&w, g_wc.model.battery_pct, g_wc.model.battery_valid);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "flow_ml_min");
    w_int_or_null(&w, g_wc.model.flow_ml_min, g_wc.model.flow_valid);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "capacity_pct");
    w_int_or_null(&w, g_wc.model.capacity_pct, g_wc.model.capacity_valid);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "valid");
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "battery");
    irr_json_w_bool(&w, g_wc.model.battery_valid);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "flow");
    irr_json_w_bool(&w, g_wc.model.flow_valid);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "capacity");
    irr_json_w_bool(&w, g_wc.model.capacity_valid);
    irr_json_w_obj_end(&w);
    irr_json_w_obj_end(&w);
    if (w.overflow) {
        internal_error(resp);
        return;
    }
    respond_json_body(resp, 200, &w);
}

static void handle_control(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[1024];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "mode");
    irr_json_w_string(&w, wc_mode_str(g_wc.model.mode));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "pump");
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "running");
    irr_json_w_bool(&w, g_wc.model.pump_running);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "available");
    irr_json_w_bool(&w, g_wc.model.pump_available);
    irr_json_w_obj_end(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "valves");
    irr_json_w_array_begin(&w);
    for (uint8_t i = 0; i < g_wc.model.valves.valve_count; i++) {
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "id");
        irr_json_w_uint(&w, g_wc.model.valves.valve_id[i]);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "open");
        irr_json_w_bool(&w, g_wc.model.valves.open[i] != 0u);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "available");
        irr_json_w_bool(&w, g_wc.model.valves.available[i] != 0u);
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_obj_end(&w);
    if (w.overflow) {
        internal_error(resp);
        return;
    }
    respond_json_body(resp, 200, &w);
}

static void handle_control_mode(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    char mode[16];
    mode[0] = '\0';

    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "mode") == 0) {
            if (!irr_json_read_string(&r, mode, sizeof(mode))) {
                bad_request(resp);
                return;
            }
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    int m = wc_mode_from_str(mode);
    if (m < 0) {
        bad_request(resp);
        return;
    }
    g_wc.model.mode = (uint8_t)m;

    char buf[64];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "mode");
    irr_json_w_string(&w, wc_mode_str(g_wc.model.mode));
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_control_pump(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    bool run = false;
    bool have_run = false;

    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "run") == 0) {
            if (!irr_json_read_bool(&r, &run)) {
                bad_request(resp);
                return;
            }
            have_run = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }
    if (!have_run) {
        bad_request(resp);
        return;
    }

    g_wc.model.pump_running = run;

    char buf[64];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "running");
    irr_json_w_bool(&w, g_wc.model.pump_running);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_control_valves(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    bool have_id = false, have_open = false;
    int64_t id = 0;
    bool open = false;

    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "id") == 0) {
            if (!irr_json_read_int(&r, &id)) {
                bad_request(resp);
                return;
            }
            have_id = true;
        } else if (strcmp(key, "open") == 0) {
            if (!irr_json_read_bool(&r, &open)) {
                bad_request(resp);
                return;
            }
            have_open = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }
    if (!have_id || !have_open) {
        bad_request(resp);
        return;
    }

    int idx = -1;
    for (uint8_t i = 0; i < g_wc.model.valves.valve_count; i++) {
        if (g_wc.model.valves.valve_id[i] == (uint8_t)id) {
            idx = (int)i;
            break;
        }
    }
    if (idx < 0) {
        not_found(resp);
        return;
    }
    g_wc.model.valves.open[idx] = open ? 1u : 0u;

    char buf[64];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "id");
    irr_json_w_int(&w, id);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "open");
    irr_json_w_bool(&w, open);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_config_watering_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[256];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "mode");
    irr_json_w_string(&w, wc_watering_mode_str(g_wc.model.watering_mode));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "humidity_target_pct");
    irr_json_w_int(&w, g_wc.model.humidity_target_pct);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "portion_ml");
    irr_json_w_int(&w, g_wc.model.portion_ml);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_config_watering_post(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    char mode[16];
    mode[0] = '\0';
    bool have_mode = false, have_humidity = false, have_portion = false;
    int64_t humidity = 0, portion = 0;

    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "mode") == 0) {
            if (!irr_json_read_string(&r, mode, sizeof(mode))) {
                bad_request(resp);
                return;
            }
            have_mode = true;
        } else if (strcmp(key, "humidity_target_pct") == 0) {
            if (!irr_json_read_int(&r, &humidity)) {
                bad_request(resp);
                return;
            }
            have_humidity = true;
        } else if (strcmp(key, "portion_ml") == 0) {
            if (!irr_json_read_int(&r, &portion)) {
                bad_request(resp);
                return;
            }
            have_portion = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    if (have_mode) {
        int m = wc_watering_mode_from_str(mode);
        if (m < 0) {
            bad_request(resp);
            return;
        }
        g_wc.model.watering_mode = (uint8_t)m;
    }
    if (have_humidity) {
        if (humidity < 0 || humidity > 100) {
            bad_request(resp);
            return;
        }
        g_wc.model.humidity_target_pct = (int32_t)humidity;
    }
    if (have_portion) {
        if (portion <= 0) {
            bad_request(resp);
            return;
        }
        g_wc.model.portion_ml = (int32_t)portion;
    }

    handle_config_watering_get(req, resp);
}

static void handle_config_schedule_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[256];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "period");
    irr_json_w_string(&w, wc_period_str(g_wc.model.period));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "start_time");
    irr_json_w_string(&w, g_wc.model.start_time);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "frequency_times");
    irr_json_w_int(&w, g_wc.model.freq_times);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "frequency_per_days");
    irr_json_w_int(&w, g_wc.model.freq_per_days);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_config_schedule_post(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    char period[16];
    period[0] = '\0';
    char start_time[16];
    start_time[0] = '\0';
    bool have_period = false, have_start = false, have_times = false, have_days = false;
    int64_t times = 0, days = 0;

    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "period") == 0) {
            if (!irr_json_read_string(&r, period, sizeof(period))) {
                bad_request(resp);
                return;
            }
            have_period = true;
        } else if (strcmp(key, "start_time") == 0) {
            if (!irr_json_read_string(&r, start_time, sizeof(start_time))) {
                bad_request(resp);
                return;
            }
            have_start = true;
        } else if (strcmp(key, "frequency_times") == 0) {
            if (!irr_json_read_int(&r, &times)) {
                bad_request(resp);
                return;
            }
            have_times = true;
        } else if (strcmp(key, "frequency_per_days") == 0) {
            if (!irr_json_read_int(&r, &days)) {
                bad_request(resp);
                return;
            }
            have_days = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    if (have_period) {
        int p = wc_period_from_str(period);
        if (p < 0) {
            bad_request(resp);
            return;
        }
        g_wc.model.period = (uint8_t)p;
    }
    if (have_start) {
        int hh = 0, mm = 0;
        if (!wc_parse_hhmm(start_time, &hh, &mm)) {
            bad_request(resp);
            return;
        }
        memcpy(g_wc.model.start_time, start_time, 6u);
    }
    if (have_times) {
        if (times < 1) {
            bad_request(resp);
            return;
        }
        g_wc.model.freq_times = (int32_t)times;
    }
    if (have_days) {
        if (days < 1) {
            bad_request(resp);
            return;
        }
        g_wc.model.freq_per_days = (int32_t)days;
    }

    handle_config_schedule_get(req, resp);
}

static void handle_config_lanes_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[2048];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "lanes");
    irr_json_w_array_begin(&w);
    for (uint32_t i = 0; i < g_wc.model.lane_count; i++) {
        const wc_lane_t *lane = &g_wc.model.lanes[i];
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "id");
        irr_json_w_uint(&w, lane->id);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "valve");
        irr_json_w_string(&w, lane->valve);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "volume_ml");
        irr_json_w_int(&w, lane->volume_ml);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "time");
        irr_json_w_string(&w, lane->time);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "status");
        irr_json_w_string(&w, wc_lane_status_str(lane->status));
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_obj_end(&w);
    if (w.overflow) {
        internal_error(resp);
        return;
    }
    respond_json_body(resp, 200, &w);
}

static void handle_config_lanes_post(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    bool have_id = false, have_volume = false, have_time = false;
    int64_t id = 0, volume = 0;
    char time[16];
    time[0] = '\0';

    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "id") == 0) {
            if (!irr_json_read_int(&r, &id)) {
                bad_request(resp);
                return;
            }
            have_id = true;
        } else if (strcmp(key, "volume_ml") == 0) {
            if (!irr_json_read_int(&r, &volume)) {
                bad_request(resp);
                return;
            }
            have_volume = true;
        } else if (strcmp(key, "time") == 0) {
            if (!irr_json_read_string(&r, time, sizeof(time))) {
                bad_request(resp);
                return;
            }
            have_time = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    if (!have_id) {
        bad_request(resp);
        return;
    }
    if (have_volume && volume <= 0) {
        bad_request(resp);
        return;
    }
    if (have_time) {
        int hh = 0, mm = 0;
        if (!wc_parse_hhmm(time, &hh, &mm)) {
            bad_request(resp);
            return;
        }
    }

    wc_lane_t *lane = NULL;
    for (uint32_t i = 0; i < g_wc.model.lane_count; i++) {
        if (g_wc.model.lanes[i].id == (uint32_t)id) {
            lane = &g_wc.model.lanes[i];
            break;
        }
    }
    if (lane == NULL) {
        not_found(resp);
        return;
    }
    if (have_volume) {
        lane->volume_ml = (int32_t)volume;
    }
    if (have_time) {
        memcpy(lane->time, time, 6u);
    }

    char buf[256];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "id");
    irr_json_w_uint(&w, lane->id);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "valve");
    irr_json_w_string(&w, lane->valve);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "volume_ml");
    irr_json_w_int(&w, lane->volume_ml);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "time");
    irr_json_w_string(&w, lane->time);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "status");
    irr_json_w_string(&w, wc_lane_status_str(lane->status));
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_config_zones(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    irr_http_respond_json(resp, 200, "{\"configured\":false,\"zones\":[]}",
                          strlen("{\"configured\":false,\"zones\":[]}"));
}

static void handle_history_logs(const irr_http_request_t *req, irr_http_response_t *resp)
{
    int64_t start = INT64_MIN, end = INT64_MAX;
    (void)query_int(req, "start", &start);
    (void)query_int(req, "end", &end);

    char channel_token[16];
    channel_token[0] = '\0';
    if (!wc_query_str(req, "channel", channel_token, sizeof(channel_token))) {
        memcpy(channel_token, "any", 4u);
    }
    uint8_t channel = wc_channel_from_str(channel_token);

    int64_t cursor = 0;
    bool have_cursor = query_int(req, "cursor", &cursor);
    if (have_cursor && cursor < 0) {
        bad_request(resp);
        return;
    }

    int64_t limit = 16;
    if (query_int(req, "limit", &limit)) {
        if (limit <= 0) {
            bad_request(resp);
            return;
        }
        if (limit > 64) {
            limit = 64;
        }
    }

    irr_history_sample_t samples[64];
    uint32_t next = 0;
    uint32_t n = irr_query_range(hist(), channel, start, end, (uint32_t)cursor,
                                 samples, (uint32_t)limit, &next);

    char buf[8192];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "entries");
    irr_json_w_array_begin(&w);
    for (uint32_t i = 0; i < n; i++) {
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        const irr_history_sample_t *s = &samples[i];
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "seq");
        irr_json_w_uint(&w, s->seq);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "channel");
        irr_json_w_string(&w, wc_channel_str(s->channel));
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "ts_epoch");
        irr_json_w_int(&w, s->ts_epoch);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "value");
        irr_json_w_int(&w, s->value);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "time_valid");
        irr_json_w_bool(&w, (s->flags & IRR_HISTORY_FLAG_TIME_VALID) != 0u);
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "next_cursor");
    if (n < (uint32_t)limit) {
        irr_json_w_null(&w);
    } else {
        irr_json_w_uint(&w, next);
    }
    irr_json_w_obj_end(&w);
    if (w.overflow) {
        internal_error(resp);
        return;
    }
    respond_json_body(resp, 200, &w);
}

static void handle_history_export(const irr_http_request_t *req, irr_http_response_t *resp)
{
    int64_t start = INT64_MIN, end = INT64_MAX;
    (void)query_int(req, "start", &start);
    (void)query_int(req, "end", &end);

    char format[16];
    format[0] = '\0';
    if (!wc_query_str(req, "format", format, sizeof(format))) {
        memcpy(format, "csv", 4u);
    }
    bool as_json = strcmp(format, "json") == 0;
    if (!as_json && strcmp(format, "csv") != 0) {
        bad_request(resp);
        return;
    }

    char buf[8192];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));

    irr_history_sample_t samples[64];
    if (as_json) {
        irr_json_w_array_begin(&w);
        uint32_t cursor = 0;
        bool first = true;
        for (;;) {
            uint32_t next = 0;
            uint32_t n = irr_query_range(hist(), IRR_QUERY_CHANNEL_ANY, start, end,
                                         cursor, samples, 64u, &next);
            for (uint32_t i = 0; i < n; i++) {
                const irr_history_sample_t *s = &samples[i];
                if (!first) {
                    irr_json_w_comma(&w);
                }
                first = false;
                irr_json_w_obj_begin(&w);
                irr_json_w_key(&w, "seq");
                irr_json_w_uint(&w, s->seq);
                irr_json_w_comma(&w);
                irr_json_w_key(&w, "channel");
                irr_json_w_string(&w, wc_channel_str(s->channel));
                irr_json_w_comma(&w);
                irr_json_w_key(&w, "ts_epoch");
                irr_json_w_int(&w, s->ts_epoch);
                irr_json_w_comma(&w);
                irr_json_w_key(&w, "value");
                irr_json_w_int(&w, s->value);
                irr_json_w_comma(&w);
                irr_json_w_key(&w, "time_valid");
                irr_json_w_bool(&w, (s->flags & IRR_HISTORY_FLAG_TIME_VALID) != 0u);
                irr_json_w_obj_end(&w);
            }
            if (n < 64u) {
                break;
            }
            cursor = next;
        }
        irr_json_w_array_end(&w);
    } else {
        irr_json_w_raw(&w, "seq,channel,ts,value,valid\n");
        uint32_t cursor = 0;
        for (;;) {
            uint32_t next = 0;
            uint32_t n = irr_query_range(hist(), IRR_QUERY_CHANNEL_ANY, start, end,
                                         cursor, samples, 64u, &next);
            for (uint32_t i = 0; i < n; i++) {
                const irr_history_sample_t *s = &samples[i];
                char row[128];
                int rn = snprintf(row, sizeof(row), "%u,%s,%lld,%d,%u\n",
                                  s->seq, wc_channel_str(s->channel),
                                  (long long)s->ts_epoch, (int)s->value,
                                  (s->flags & IRR_HISTORY_FLAG_TIME_VALID) != 0u ? 1u : 0u);
                if (rn > 0 && (size_t)rn < sizeof(row)) {
                    irr_json_w_raw(&w, row);
                }
            }
            if (n < 64u) {
                break;
            }
            cursor = next;
        }
    }

    if (w.overflow) {
        internal_error(resp);
        return;
    }
    irr_http_respond(resp, 200, as_json ? "application/json; charset=utf-8" : "text/csv",
                     (const uint8_t *)w.buf, w.len);
}

/* ---- route table ------------------------------------------------------ */

static const irr_http_route_t g_routes[] = {
    {"GET", "/api/v1/status", handle_status},
    {"GET", "/api/v1/devices", handle_devices},
    {"GET", "/api/v1/telemetry/current", handle_telemetry_current},
    {"GET", "/api/v1/control", handle_control},
    {"POST", "/api/v1/control/mode", handle_control_mode},
    {"POST", "/api/v1/control/pump", handle_control_pump},
    {"POST", "/api/v1/control/valves", handle_control_valves},
    {"GET", "/api/v1/config/watering", handle_config_watering_get},
    {"POST", "/api/v1/config/watering", handle_config_watering_post},
    {"GET", "/api/v1/config/schedule", handle_config_schedule_get},
    {"POST", "/api/v1/config/schedule", handle_config_schedule_post},
    {"GET", "/api/v1/config/lanes", handle_config_lanes_get},
    {"POST", "/api/v1/config/lanes", handle_config_lanes_post},
    {"GET", "/api/v1/config/zones", handle_config_zones},
    {"POST", "/api/v1/check-runs", handle_checkrun_start},
    {"GET", "/api/v1/check-runs", handle_checkrun_list},
    {"POST", "/api/v1/check-runs/cancel", handle_checkrun_cancel},
    {"GET", "/api/v1/history/telemetry", handle_telemetry},
    {"GET", "/api/v1/history/logs", handle_history_logs},
    {"GET", "/api/v1/history/export", handle_history_export},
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
