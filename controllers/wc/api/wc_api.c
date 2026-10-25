#include "controllers/wc/api/wc_api.h"

#include <stdio.h>
#include <string.h>

#include "controllers/wc/api/wc_api_util.h"
#include "controllers/wc/ccu/check_run_c_api.h"
#include "hal/host/file_media.h"
#include "shared/comm/json.h"
#include "shared/control/maintenance.h"
#include "shared/data/config_store.h"
#include "shared/data/history.h"
#include "shared/data/query.h"
#include "shared/data/update.h"

/* ---- host model ------------------------------------------------------- */

#define IRR_WC_MAX_LANES 8u

/* Bounded per-VC configuration store (calibration, valve resource counters,
 * tolerance/alarm/diagnostic thresholds). Keyed by serial; fixed size, no heap. */
#define IRR_WC_MAX_VC_CONFIG 32u

typedef struct {
    char serial[16];
    bool present;
    int32_t calib_gain;          /* flow calibration gain, per-mille (1000 = 1x) */
    int32_t calib_offset;        /* flow calibration offset */
    uint32_t valve_cycles;       /* valve activation count */
    int64_t valve_open_us;       /* cumulative open time (us) */
    int32_t tolerance_pct;       /* 0..100 */
    int32_t alarm_pct;           /* 0..100 */
    int32_t diag_pressure_low;   /* diagnostic pressure threshold (Pa) */
    int32_t diag_pressure_high;  /* diagnostic pressure threshold (Pa) */
} irr_wc_vc_config_t;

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
    int64_t capacity_ml;
    int64_t water_ml;

    uint8_t mode;       /* IRR_WC_MODE_* */
    bool pump_running;
    bool pump_available;
    wc_valves_t valves;

    uint8_t watering_mode; /* IRR_WC_WATERING_* */
    int32_t humidity_target_pct;
    int32_t portion_ml;
    bool moisture_enabled;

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

/* File-scope maintenance state (fill/blow-out/refill), host-only. */
static irr_maintenance_t g_maint;

/* Optional host-only world source (see wc_api.h). Kept file-scope so
 * irr_wc_api_init's memset(&g_wc, ...) never clears a registered source. */
static irr_wc_world_source_t g_world_src;

void irr_wc_api_set_world_source(const irr_wc_world_source_t *source)
{
    if (source == NULL) {
        memset(&g_world_src, 0, sizeof(g_world_src));
        return;
    }
    g_world_src = *source;
}

void irr_wc_api_get_watering_cfg(irr_wc_watering_cfg_t *out)
{
    memset(out, 0, sizeof(*out));
    out->period = g_wc.model.period;
    memcpy(out->start_time, g_wc.model.start_time, 6u);
    out->freq_times = g_wc.model.freq_times;
    out->freq_per_days = g_wc.model.freq_per_days;
    out->portion_ml = g_wc.model.portion_ml;
    out->moisture_enabled = g_wc.model.moisture_enabled;
    out->humidity_target_pct = g_wc.model.humidity_target_pct;
}

/* Project the registered world source into the host model's physical/observed
 * fields (capacity, pump, valves, degraded). A no-op without a source. */
static void wc_refresh_world(void)
{
    if (g_world_src.read == NULL) {
        return;
    }
    irr_wc_world_t w;
    memset(&w, 0, sizeof(w));
    g_world_src.read(&w);

    g_wc.model.capacity_pct = w.capacity_pct;
    g_wc.model.capacity_valid = w.capacity_valid;
    g_wc.model.capacity_ml = w.capacity_ml;
    g_wc.model.water_ml = w.water_ml;
    g_wc.model.pump_running = w.pump_running;
    g_wc.model.pump_available = w.pump_available;
    for (uint8_t i = 0; i < IRR_WC_MAX_VALVES; i++) {
        g_wc.model.valves.open[i] = w.valve_open[i];
        g_wc.model.valves.available[i] = w.valve_available[i];
    }
    g_wc.model.degraded = w.degraded;
}

/* Read the projected network/VC tree. Returns false (leaving *out zeroed) when
 * no topology source is registered. */
static bool wc_read_topology(irr_wc_topology_t *out)
{
    memset(out, 0, sizeof(*out));
    if (g_world_src.read_topology == NULL) {
        return false;
    }
    g_world_src.read_topology(out);
    return true;
}

static irr_history_t *hist(void)
{
    return &g_wc.history;
}

/* ---- per-VC configuration store (bounded, keyed by serial) ------------- */

static irr_wc_vc_config_t g_vc_config[IRR_WC_MAX_VC_CONFIG];

static irr_wc_vc_config_t *vc_config_find(const char *serial)
{
    for (uint8_t i = 0; i < IRR_WC_MAX_VC_CONFIG; i++) {
        if (g_vc_config[i].present && strcmp(g_vc_config[i].serial, serial) == 0) {
            return &g_vc_config[i];
        }
    }
    return NULL;
}

/* Find-or-create an entry. Returns NULL when the store is full. */
static irr_wc_vc_config_t *vc_config_upsert(const char *serial)
{
    irr_wc_vc_config_t *c = vc_config_find(serial);
    if (c != NULL) {
        return c;
    }
    for (uint8_t i = 0; i < IRR_WC_MAX_VC_CONFIG; i++) {
        if (!g_vc_config[i].present) {
            irr_wc_vc_config_t *n = &g_vc_config[i];
            memset(n, 0, sizeof(*n));
            memcpy(n->serial, serial, 15u);
            n->serial[15] = '\0';
            n->present = true;
            n->calib_gain = 1000;
            n->calib_offset = 0;
            n->valve_cycles = 0;
            n->valve_open_us = 0;
            n->tolerance_pct = 10;
            n->alarm_pct = 20;
            n->diag_pressure_low = 0;
            n->diag_pressure_high = 0;
            return n;
        }
    }
    return NULL;
}

/* True when `serial` is among the discovered VCs (source registered only). */
static bool vc_config_serial_known(const char *serial)
{
    irr_wc_topology_t topo;
    if (!wc_read_topology(&topo)) {
        return true; /* no source: do not constrain by discovery */
    }
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        if (strcmp(topo.net_vcs[i].serial, serial) == 0) {
            return true;
        }
    }
    return false;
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
    m->capacity_ml = 50000;
    m->water_ml = 46000;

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
    m->moisture_enabled = false;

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

    irr_maint_init(&g_maint, 50000000u); /* 50 L tank capacity */
}

void irr_wc_api_append_telemetry(int64_t ts_epoch, int32_t value, uint8_t flags)
{
    (void)irr_history_append(hist(), IRR_HISTORY_CH_TELEMETRY, flags, ts_epoch, value);
}

void irr_wc_api_append_watering(int64_t ts_epoch, int32_t value_ml, uint8_t flags)
{
    (void)irr_history_append(hist(), IRR_HISTORY_CH_WATERING, flags, ts_epoch, value_ml);
}

int irr_wc_api_persist_load(const char *path)
{
    irr_file_media_t fm;
    int rc;

    if (path == NULL) {
        return -1;
    }
    irr_file_media_init(&fm, &g_wc.media, path);
    rc = irr_file_media_load(&fm);
    if (rc == 0) {
        /* Rebuild the in-memory views from the freshly loaded backing. */
        (void)irr_config_store_recover(&g_wc.store);
        (void)irr_history_recover(&g_wc.history);
        irr_update_recover(&g_wc.update);
    }
    return rc;
}

int irr_wc_api_persist_save(const char *path)
{
    irr_file_media_t fm;

    if (path == NULL) {
        return -1;
    }
    irr_file_media_init(&fm, &g_wc.media, path);
    return irr_file_media_save(&fm);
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

/* Emit a wide int reading, or null when the host cannot report it. */
static void w_int64_or_null(irr_json_writer_t *w, int64_t value, bool valid)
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
    wc_refresh_world();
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
    irr_wc_topology_t topo;
    const bool have_net = wc_read_topology(&topo);

    char buf[2048];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "devices");
    irr_json_w_array_begin(&w);

    if (have_net) {
        bool first = true;
        for (uint8_t i = 0; i < topo.pc_count; i++) {
            if (!first) {
                irr_json_w_comma(&w);
            }
            first = false;
            irr_json_w_obj_begin(&w);
            irr_json_w_key(&w, "id");
            irr_json_w_string(&w, "pc");
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "serial");
            irr_json_w_string(&w, topo.pcs[i].serial);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "online");
            irr_json_w_bool(&w, topo.pcs[i].online);
            irr_json_w_obj_end(&w);
        }
        for (uint8_t i = 0; i < topo.net_vc_count; i++) {
            if (!first) {
                irr_json_w_comma(&w);
            }
            first = false;
            irr_json_w_obj_begin(&w);
            irr_json_w_key(&w, "id");
            irr_json_w_string(&w, "vc");
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "serial");
            irr_json_w_string(&w, topo.net_vcs[i].serial);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "online");
            irr_json_w_bool(&w, topo.net_vcs[i].online);
            irr_json_w_obj_end(&w);
        }
        irr_json_w_array_end(&w);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "found");
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "pc");
        irr_json_w_uint(&w, topo.pc_count);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "vc");
        irr_json_w_uint(&w, topo.net_vc_count);
        irr_json_w_obj_end(&w);
    } else {
        static const char *devices[] = {"ccu", "pc", "vc", "psu"};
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
    }

    irr_json_w_obj_end(&w);
    if (w.overflow) {
        internal_error(resp);
        return;
    }
    respond_json_body(resp, 200, &w);
}

static void handle_network(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    irr_wc_topology_t topo;
    if (!wc_read_topology(&topo)) {
        irr_http_respond_json(
            resp, 200,
            "{\"bus\":\"fault\",\"pc_count\":0,\"vc_count\":0,\"pcs\":[],\"vcs\":[]}",
            strlen("{\"bus\":\"fault\",\"pc_count\":0,\"vc_count\":0,\"pcs\":[],\"vcs\":[]}"));
        return;
    }

    const char *bus = "ok";
    if (topo.wc_fault_rs485) {
        bus = "fault";
    } else {
        for (uint8_t i = 0; i < topo.pc_count; i++) {
            if (!topo.pcs[i].online) {
                bus = "degraded";
                break;
            }
        }
        if (bus[0] == 'o') {
            for (uint8_t i = 0; i < topo.net_vc_count; i++) {
                if (!topo.net_vcs[i].online) {
                    bus = "degraded";
                    break;
                }
            }
        }
    }

    char buf[8192];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "bus");
    irr_json_w_string(&w, bus);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "pc_count");
    irr_json_w_uint(&w, topo.pc_count);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "vc_count");
    irr_json_w_uint(&w, topo.net_vc_count);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "pcs");
    irr_json_w_array_begin(&w);
    for (uint8_t i = 0; i < topo.pc_count; i++) {
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "id");
        irr_json_w_uint(&w, topo.pcs[i].id);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "serial");
        irr_json_w_string(&w, topo.pcs[i].serial);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "online");
        irr_json_w_bool(&w, topo.pcs[i].online);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "address");
        irr_json_w_uint(&w, topo.pcs[i].address);
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "vcs");
    irr_json_w_array_begin(&w);
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "id");
        irr_json_w_uint(&w, topo.net_vcs[i].id);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "serial");
        irr_json_w_string(&w, topo.net_vcs[i].serial);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "line");
        irr_json_w_uint(&w, topo.net_vcs[i].line_id);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "online");
        irr_json_w_bool(&w, topo.net_vcs[i].online);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "open");
        irr_json_w_bool(&w, topo.net_vcs[i].open);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "address");
        irr_json_w_uint(&w, topo.net_vcs[i].address);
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
    wc_refresh_world();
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

static void handle_telemetry_devices(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    irr_wc_topology_t topo;
    if (!wc_read_topology(&topo)) {
        irr_http_respond_json(resp, 200, "{\"devices\":[]}",
                              strlen("{\"devices\":[]}"));
        return;
    }

    char buf[8192];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "devices");
    irr_json_w_array_begin(&w);
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        const irr_wc_net_vc_t *vc = &topo.net_vcs[i];
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "serial");
        irr_json_w_string(&w, vc->serial);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "pc");
        irr_json_w_uint(&w, vc->pc_id);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "line");
        irr_json_w_uint(&w, vc->line_id);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "online");
        irr_json_w_bool(&w, vc->online);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "light_lux");
        w_int64_or_null(&w, vc->light_lux, vc->light_valid);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "temp_mc");
        w_int64_or_null(&w, vc->temp_mc, vc->temp_valid);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "moisture_pct");
        w_int64_or_null(&w, vc->moisture_pct, vc->moisture_valid);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "pressure_pa");
        w_int64_or_null(&w, vc->pressure_pa, vc->pressure_valid);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "valid");
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "light");
        irr_json_w_bool(&w, vc->light_valid);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "temp");
        irr_json_w_bool(&w, vc->temp_valid);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "moisture");
        irr_json_w_bool(&w, vc->moisture_valid);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "pressure");
        irr_json_w_bool(&w, vc->pressure_valid);
        irr_json_w_obj_end(&w);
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

static void handle_watering_status(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    irr_wc_watering_status_t s;
    memset(&s, 0, sizeof(s));
    if (g_world_src.read_watering_status != NULL) {
        g_world_src.read_watering_status(&s);
    }

    char buf[256];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "active");
    irr_json_w_bool(&w, s.active);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "accounted_ul");
    irr_json_w_uint(&w, s.accounted_ul);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "entries");
    irr_json_w_uint(&w, s.entries);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "schedules_claimed");
    irr_json_w_uint(&w, s.schedules_claimed);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "doses_released");
    irr_json_w_uint(&w, s.doses_released);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_telemetry_current(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    wc_refresh_world();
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
    irr_json_w_key(&w, "capacity_ml");
    w_int64_or_null(&w, g_wc.model.capacity_ml, g_wc.model.capacity_valid);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "water_ml");
    w_int64_or_null(&w, g_wc.model.water_ml, g_wc.model.capacity_valid);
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
    wc_refresh_world();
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

    if (g_world_src.set_pump != NULL) {
        (void)g_world_src.set_pump(run);
        wc_refresh_world();
    } else {
        g_wc.model.pump_running = run;
    }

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

    if (g_world_src.set_valve != NULL) {
        if (!g_world_src.set_valve((uint8_t)id, open)) {
            not_found(resp);
            return;
        }
        wc_refresh_world();
    } else {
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
    }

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
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "moisture_enabled");
    irr_json_w_bool(&w, g_wc.model.moisture_enabled);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

static void handle_config_watering_post(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    char mode[16];
    mode[0] = '\0';
    bool have_mode = false, have_humidity = false, have_portion = false,
         have_moisture = false;
    int64_t humidity = 0, portion = 0;
    bool moisture_enabled = false;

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
        } else if (strcmp(key, "moisture_enabled") == 0) {
            if (!irr_json_read_bool(&r, &moisture_enabled)) {
                bad_request(resp);
                return;
            }
            have_moisture = true;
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
    if (have_moisture) {
        g_wc.model.moisture_enabled = moisture_enabled;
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
    irr_wc_topology_t topo;
    const bool have_net = wc_read_topology(&topo);

    char buf[2048];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "lanes");
    irr_json_w_array_begin(&w);

    if (have_net) {
        /* One lane per discovered network (read-only derivation). */
        for (uint8_t li = 0; li < topo.line_count; li++) {
            if (li != 0u) {
                irr_json_w_comma(&w);
            }
            char valve[8];
            snprintf(valve, sizeof(valve), "V%02u", (unsigned)topo.lines[li].id);
            irr_json_w_obj_begin(&w);
            irr_json_w_key(&w, "id");
            irr_json_w_uint(&w, topo.lines[li].id);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "valve");
            irr_json_w_string(&w, valve);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "volume_ml");
            irr_json_w_int(&w, 20);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "time");
            irr_json_w_string(&w, "18:05");
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "status");
            irr_json_w_string(&w, wc_lane_status_str(IRR_WC_LANE_STATUS_PARTIAL));
            irr_json_w_obj_end(&w);
        }
    } else {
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

static void vc_config_write_entry(irr_json_writer_t *w, const irr_wc_vc_config_t *c)
{
    irr_json_w_obj_begin(w);
    irr_json_w_key(w, "serial");
    irr_json_w_string(w, c->serial);
    irr_json_w_comma(w);
    irr_json_w_key(w, "calib_gain");
    irr_json_w_int(w, c->calib_gain);
    irr_json_w_comma(w);
    irr_json_w_key(w, "calib_offset");
    irr_json_w_int(w, c->calib_offset);
    irr_json_w_comma(w);
    irr_json_w_key(w, "valve_cycles");
    irr_json_w_uint(w, c->valve_cycles);
    irr_json_w_comma(w);
    irr_json_w_key(w, "valve_open_us");
    irr_json_w_int(w, c->valve_open_us);
    irr_json_w_comma(w);
    irr_json_w_key(w, "tolerance_pct");
    irr_json_w_int(w, c->tolerance_pct);
    irr_json_w_comma(w);
    irr_json_w_key(w, "alarm_pct");
    irr_json_w_int(w, c->alarm_pct);
    irr_json_w_comma(w);
    irr_json_w_key(w, "diag_pressure_low");
    irr_json_w_int(w, c->diag_pressure_low);
    irr_json_w_comma(w);
    irr_json_w_key(w, "diag_pressure_high");
    irr_json_w_int(w, c->diag_pressure_high);
    irr_json_w_obj_end(w);
}

static void handle_config_vc_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[8192];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "vcs");
    irr_json_w_array_begin(&w);
    bool first = true;
    for (uint8_t i = 0; i < IRR_WC_MAX_VC_CONFIG; i++) {
        if (!g_vc_config[i].present) {
            continue;
        }
        if (!first) {
            irr_json_w_comma(&w);
        }
        first = false;
        vc_config_write_entry(&w, &g_vc_config[i]);
    }
    irr_json_w_array_end(&w);
    irr_json_w_obj_end(&w);
    if (w.overflow) {
        internal_error(resp);
        return;
    }
    respond_json_body(resp, 200, &w);
}

static void handle_config_vc_post(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    char serial[16];
    serial[0] = '\0';
    bool have_serial = false, have_gain = false, have_offset = false,
         have_cycles = false, have_open = false, have_tol = false,
         have_alarm = false, have_low = false, have_high = false;
    int64_t gain = 0, offset = 0, cycles = 0, open_us = 0, tol = 0, alarm = 0,
            low = 0, high = 0;

    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "serial") == 0) {
            if (!irr_json_read_string(&r, serial, sizeof(serial))) {
                bad_request(resp);
                return;
            }
            have_serial = true;
        } else if (strcmp(key, "calib_gain") == 0) {
            if (!irr_json_read_int(&r, &gain)) { bad_request(resp); return; }
            have_gain = true;
        } else if (strcmp(key, "calib_offset") == 0) {
            if (!irr_json_read_int(&r, &offset)) { bad_request(resp); return; }
            have_offset = true;
        } else if (strcmp(key, "valve_cycles") == 0) {
            if (!irr_json_read_int(&r, &cycles)) { bad_request(resp); return; }
            have_cycles = true;
        } else if (strcmp(key, "valve_open_us") == 0) {
            if (!irr_json_read_int(&r, &open_us)) { bad_request(resp); return; }
            have_open = true;
        } else if (strcmp(key, "tolerance_pct") == 0) {
            if (!irr_json_read_int(&r, &tol)) { bad_request(resp); return; }
            have_tol = true;
        } else if (strcmp(key, "alarm_pct") == 0) {
            if (!irr_json_read_int(&r, &alarm)) { bad_request(resp); return; }
            have_alarm = true;
        } else if (strcmp(key, "diag_pressure_low") == 0) {
            if (!irr_json_read_int(&r, &low)) { bad_request(resp); return; }
            have_low = true;
        } else if (strcmp(key, "diag_pressure_high") == 0) {
            if (!irr_json_read_int(&r, &high)) { bad_request(resp); return; }
            have_high = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    if (!have_serial || serial[0] == '\0') {
        bad_request(resp);
        return;
    }
    if (!vc_config_serial_known(serial)) {
        not_found(resp);
        return;
    }
    if (have_gain && gain <= 0) {
        bad_request(resp);
        return;
    }
    if (have_tol && (tol < 0 || tol > 100)) {
        bad_request(resp);
        return;
    }
    if (have_alarm && (alarm < 0 || alarm > 100)) {
        bad_request(resp);
        return;
    }
    if (have_cycles && cycles < 0) {
        bad_request(resp);
        return;
    }
    if (have_low && low < 0) {
        bad_request(resp);
        return;
    }
    if (have_high && high < 0) {
        bad_request(resp);
        return;
    }

    irr_wc_vc_config_t *existing = vc_config_find(serial);
    int32_t new_low = have_low ? (int32_t)low : (existing ? existing->diag_pressure_low : 0);
    int32_t new_high = have_high ? (int32_t)high : (existing ? existing->diag_pressure_high : 0);
    if (new_low > new_high) {
        bad_request(resp);
        return;
    }

    irr_wc_vc_config_t *c = vc_config_upsert(serial);
    if (c == NULL) {
        internal_error(resp);
        return;
    }
    if (have_gain) {
        c->calib_gain = (int32_t)gain;
    }
    if (have_offset) {
        c->calib_offset = (int32_t)offset;
    }
    if (have_cycles) {
        c->valve_cycles = (uint32_t)cycles;
    }
    if (have_open) {
        c->valve_open_us = open_us;
    }
    if (have_tol) {
        c->tolerance_pct = (int32_t)tol;
    }
    if (have_alarm) {
        c->alarm_pct = (int32_t)alarm;
    }
    if (have_low) {
        c->diag_pressure_low = (int32_t)low;
    }
    if (have_high) {
        c->diag_pressure_high = (int32_t)high;
    }

    char buf[1024];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    vc_config_write_entry(&w, c);
    respond_json_body(resp, 200, &w);
}

static void handle_config_zones(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    irr_wc_topology_t topo;
    if (!wc_read_topology(&topo)) {
        irr_http_respond_json(resp, 200, "{\"configured\":false,\"zones\":[]}",
                              strlen("{\"configured\":false,\"zones\":[]}"));
        return;
    }

    char buf[8192];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "configured");
    irr_json_w_bool(&w, topo.configured);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "zones");
    irr_json_w_array_begin(&w);
    for (uint8_t li = 0; li < topo.line_count; li++) {
        if (li != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "id");
        irr_json_w_uint(&w, topo.lines[li].id);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "vcs");
        irr_json_w_array_begin(&w);
        for (uint8_t vi = 0; vi < topo.lines[li].vc_count; vi++) {
            if (vi != 0u) {
                irr_json_w_comma(&w);
            }
            irr_json_w_obj_begin(&w);
            irr_json_w_key(&w, "id");
            irr_json_w_uint(&w, topo.lines[li].vcs[vi].id);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "serial");
            irr_json_w_string(&w, topo.lines[li].vcs[vi].serial);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "online");
            irr_json_w_bool(&w, topo.lines[li].vcs[vi].online);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "open");
            irr_json_w_bool(&w, topo.lines[li].vcs[vi].open);
            irr_json_w_obj_end(&w);
        }
        irr_json_w_array_end(&w);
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

static void handle_history_usage(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    int64_t total_ml = 0;
    uint32_t count = 0;
    int32_t min_ml = 0, max_ml = 0;

    uint32_t n = irr_history_count(hist());
    for (uint32_t i = 0; i < n; i++) {
        irr_history_sample_t s;
        if (irr_history_sample(hist(), i, &s) != IRR_HISTORY_OK) {
            continue;
        }
        if (s.channel != IRR_HISTORY_CH_WATERING) {
            continue;
        }
        if ((s.flags & IRR_HISTORY_FLAG_SAMPLE_VALID) == 0u) {
            continue;
        }
        total_ml += s.value;
        if (count == 0u) {
            min_ml = s.value;
            max_ml = s.value;
        } else {
            if (s.value < min_ml) {
                min_ml = s.value;
            }
            if (s.value > max_ml) {
                max_ml = s.value;
            }
        }
        count++;
    }

    char buf[256];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "total_ml");
    irr_json_w_int(&w, total_ml);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "count");
    irr_json_w_uint(&w, count);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "min_ml");
    irr_json_w_int(&w, min_ml);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "max_ml");
    irr_json_w_int(&w, max_ml);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "mean_ml");
    irr_json_w_int(&w, count == 0u ? 0 : (total_ml / (int64_t)count));
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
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

/* ---- maintenance ------------------------------------------------------ */

static const char *maint_op_str(irr_maint_op_t op)
{
    switch (op) {
    case IRR_MAINT_OP_FILL:
        return "fill";
    case IRR_MAINT_OP_BLOWOUT:
        return "blowout";
    default:
        return "none";
    }
}

static void handle_maintenance_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[512];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "capacity_ul");
    irr_json_w_uint(&w, g_maint.capacity_ul);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "available_ul");
    irr_json_w_uint(&w, g_maint.available_ul);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "commissioned_ul");
    irr_json_w_uint(&w, g_maint.commissioned_ul);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "op");
    irr_json_w_string(&w, maint_op_str(g_maint.op));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "op_applied_ul");
    irr_json_w_uint(&w, g_maint.op_applied_ul);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "op_limit_ul");
    irr_json_w_uint(&w, g_maint.op_limit_ul);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "ready_for_power_off");
    irr_json_w_bool(&w, g_maint.ready_for_power_off);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "empty_tank_fault");
    irr_json_w_bool(&w, g_maint.empty_tank_fault);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

/* Read a required positive volume_ml from the JSON body; returns -1 on error. */
static int64_t maint_read_volume_ml(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    bool have = false;
    int64_t ml = 0;
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return -1;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "volume_ml") == 0) {
            if (!irr_json_read_int(&r, &ml)) {
                bad_request(resp);
                return -1;
            }
            have = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return -1;
    }
    if (!have || ml <= 0) {
        bad_request(resp);
        return -1;
    }
    return ml;
}

static void handle_maintenance_fill(const irr_http_request_t *req, irr_http_response_t *resp)
{
    int64_t ml = maint_read_volume_ml(req, resp);
    if (ml < 0) {
        return;
    }
    uint64_t ul = (uint64_t)ml * 1000u;
    if (!irr_maint_begin(&g_maint, IRR_MAINT_OP_FILL, ul)) {
        irr_http_respond_json(resp, 409, "{\"error\":\"busy\"}", 17);
        return;
    }
    (void)irr_maint_apply(&g_maint, ul);
    irr_maint_end(&g_maint);
    handle_maintenance_get(req, resp);
}

static void handle_maintenance_blowout(const irr_http_request_t *req, irr_http_response_t *resp)
{
    int64_t ml = maint_read_volume_ml(req, resp);
    if (ml < 0) {
        return;
    }
    uint64_t ul = (uint64_t)ml * 1000u;
    if (!irr_maint_begin(&g_maint, IRR_MAINT_OP_BLOWOUT, ul)) {
        irr_http_respond_json(resp, 409, "{\"error\":\"busy\"}", 17);
        return;
    }
    (void)irr_maint_apply(&g_maint, ul);
    irr_maint_end(&g_maint);
    handle_maintenance_get(req, resp);
}

static void handle_maintenance_load(const irr_http_request_t *req, irr_http_response_t *resp)
{
    int64_t ml = maint_read_volume_ml(req, resp);
    if (ml < 0) {
        return;
    }
    uint64_t ul = (uint64_t)ml * 1000u;
    if (!irr_tank_refill(&g_maint, ul)) {
        bad_request(resp);
        return;
    }
    handle_maintenance_get(req, resp);
}

/* ---- route table ------------------------------------------------------ */

static const irr_http_route_t g_routes[] = {
    {"GET", "/api/v1/status", handle_status},
    {"GET", "/api/v1/devices", handle_devices},
    {"GET", "/api/v1/network", handle_network},
    {"GET", "/api/v1/telemetry/current", handle_telemetry_current},
    {"GET", "/api/v1/telemetry/devices", handle_telemetry_devices},
    {"GET", "/api/v1/watering/status", handle_watering_status},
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
    {"GET", "/api/v1/config/vc", handle_config_vc_get},
    {"POST", "/api/v1/config/vc", handle_config_vc_post},
    {"GET", "/api/v1/config/zones", handle_config_zones},
    {"GET", "/api/v1/maintenance", handle_maintenance_get},
    {"POST", "/api/v1/maintenance/fill", handle_maintenance_fill},
    {"POST", "/api/v1/maintenance/blowout", handle_maintenance_blowout},
    {"POST", "/api/v1/maintenance/load", handle_maintenance_load},
    {"POST", "/api/v1/check-runs", handle_checkrun_start},
    {"GET", "/api/v1/check-runs", handle_checkrun_list},
    {"POST", "/api/v1/check-runs/cancel", handle_checkrun_cancel},
    {"GET", "/api/v1/history/telemetry", handle_telemetry},
    {"GET", "/api/v1/history/logs", handle_history_logs},
    {"GET", "/api/v1/history/export", handle_history_export},
    {"GET", "/api/v1/history/usage", handle_history_usage},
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
