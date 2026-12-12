/**
 * @file wc_api.c
 * @brief WC `/api/v1` HTTP route handlers and host-model implementation (S17).
 * @req WC-T-011
 * @req WC-T-012
 * @req WC-F-001
 * @req WC-F-002
 * @req WC-F-003
 * @req WC-F-004
 * @req WC-F-005
 * @req WC-F-006
 * @req UI-F-001
 * @req UI-F-002
 * @req UI-F-004
 *
 * Implements the fixed route table declared in wc_api.h: dashboard status and
 * devices, network/topology projection, telemetry and history queries, watering
 * and valve/pump control, check-runs, staged firmware updates, provisioning,
 * settings and the run-scoped SSE resnapshot. A single WC instance is modeled as
 * file-scope state.
 */

#include "controllers/wc/api/wc_api.h"
#include "controllers/wc/api/configuration_api.h"
#include "controllers/wc/api/operation_api.h"
#include "controllers/wc/api/control_run_api.h"

#include <stdio.h>
#include <inttypes.h>
#include <string.h>

#include "controllers/wc/api/wc_api_util.h"
#include "controllers/wc/ccu/check_run_c_api.h"
#include "hal/host/file_media.h"
#include "hal/host/sd_file_media.h"
#include "shared/comm/crc24.h"
#include "shared/comm/sha256.h"
#include "shared/comm/json.h"
#include "shared/control/maintenance.h"
#include "shared/control/provisioning.h"
#include "shared/control/scheduler.h"
#include "shared/data/config_store.h"
#include "shared/data/history.h"
#include "shared/data/query.h"
#include "shared/data/update.h"

/* ---- host model ------------------------------------------------------- */

/* Legacy stores are diagnostic compatibility state, never a second authority. */
static bool owner_attached(void)
{
    return irr_wc_configuration_attached() || irr_wc_operation_attached() ||
        irr_wc_control_run_attached();
}

static bool owner_reject_legacy(irr_http_response_t *resp)
{
    if (!owner_attached()) return false;
    const char *body = "{\"error\":\"unsupported_in_owner_mode\","
                       "\"configuration_endpoint\":\"/api/v1/config/owner\"}";
    irr_http_respond_json(resp, 409, body, strlen(body));
    return true;
}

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
    bool level_valid;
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
    wc_host_model_t model;
} wc_state_t;

static wc_state_t g_wc;

/* Long-term SD ring (S39). The host substitute is a logical byte-addressable
 * IRR_MEDIA_SD region; persistence to a file is explicit via sd_load/save. */
static uint8_t g_sd_backing[IRR_WC_API_SD_HISTORY_SLOTS * IRR_HISTORY_ENTRY_SIZE];
static irr_media_t g_sd_media;
static irr_history_t g_sd_history;
static bool g_sd_ready;

/* WiFi provisioning (S39). Credentials are persisted in the NET region; the
 * radio link itself is a hardware bring-up gate. */
static irr_provisioning_t g_prov;
static uint32_t g_net_commit;
static int g_net_active_slot = -1;
static bool g_net_write_fenced;
static irr_wc_network_commit_fn g_net_host_commit;
static void *g_net_host_commit_ctx;
static bool g_net_ephemeral;
static bool g_net_host_uncertain;

void irr_wc_api_set_network_persistence(irr_wc_network_commit_fn commit, void *ctx,
                                        bool ephemeral)
{
    g_net_host_commit = commit;
    g_net_host_commit_ctx = ctx;
    g_net_ephemeral = ephemeral && commit == NULL;
}

/** @brief Initialize the long-term SD history ring over the SD media. */
static void sd_history_init(void)
{
    memset(g_sd_backing, 0xFF, sizeof(g_sd_backing));
    irr_media_init(&g_sd_media, IRR_MEDIA_SD, g_sd_backing,
                   (uint32_t)sizeof(g_sd_backing), 1u);
    irr_history_init(&g_sd_history, &g_sd_media, 0, IRR_WC_API_SD_HISTORY_SLOTS);
    (void)irr_history_recover(&g_sd_history);
    g_sd_ready = true;
}

/* Every durable append writes the hot FRAM ring and the long-term SD ring. */
/** @brief Append a sample to the hot FRAM ring and the long-term SD ring. */
static void history_append(uint8_t channel, uint8_t flags, int64_t ts_epoch,
                           int32_t value)
{
    (void)irr_history_append(&g_wc.history, channel, flags, ts_epoch, value);
    if (g_sd_ready) {
        (void)irr_history_append(&g_sd_history, channel, flags, ts_epoch, value);
    }
}

/* D11: previous fault snapshot for pull-based event emission. */
static irr_wc_topology_t g_prev_topo;
static bool g_prev_topo_valid = false;

static bool wc_read_topology(irr_wc_topology_t *out);
static void respond_json_body(irr_http_response_t *resp, int status,
                              irr_json_writer_t *w);
static void bad_request(irr_http_response_t *resp);
static void internal_error(irr_http_response_t *resp);
static void wc_log_fault_events(const irr_wc_topology_t *cur);
static irr_history_t *hist(void);

/* File-scope maintenance state (fill/blow-out/refill), host-only. */
static irr_maintenance_t g_maint;

/* Optional host-only world source (see wc_api.h). Kept file-scope so
 * irr_wc_api_init's memset(&g_wc, ...) never clears a registered source. */
static irr_wc_world_source_t g_world_src;
static irr_wc_clock_source_t g_clock_src;

bool irr_wc_api_set_clock_source(const irr_wc_clock_source_t *source)
{
    if (source == NULL) {
        memset(&g_clock_src, 0, sizeof(g_clock_src));
        return true;
    }
    if (source->snapshot == NULL) return false;
    g_clock_src = *source;
    return true;
}

bool irr_wc_api_read_clock(irr_clock_snapshot_t *out)
{
    if (out == NULL) return false;
    memset(out, 0, sizeof(*out));
    irr_clock_snapshot_t snapshot = {0};
    if (g_clock_src.snapshot == NULL ||
        !g_clock_src.snapshot(g_clock_src.ctx, &snapshot)) return false;
    *out = snapshot;
    return true;
}

/**
 * @brief Register (or clear, with NULL) the world source.
 */
void irr_wc_api_set_world_source(const irr_wc_world_source_t *source)
{
    if (source == NULL) {
        memset(&g_world_src, 0, sizeof(g_world_src));
        return;
    }
    g_world_src = *source;
}

/**
 * @brief Copy the WC-local watering configuration for the sim's WateringLoop.
 */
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
    /* Per-zone delivery timeout (D11); the sim uses this as the moisture
     * timeout bound. Default 600 s. */
    out->max_duration_s = 600;
}

/* Project the registered world source into the host model's physical/observed
 * fields (capacity, pump, valves, degraded). A no-op without a source. */
/** @brief Project the registered world source into the host model fields. */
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
    g_wc.model.level_valid = w.level_valid;
    g_wc.model.capacity_ml = w.capacity_ml;
    g_wc.model.water_ml = w.water_ml;
    g_wc.model.pump_running = w.pump_running;
    g_wc.model.pump_available = w.pump_available;
    for (uint8_t i = 0; i < IRR_WC_MAX_VALVES; i++) {
        g_wc.model.valves.open[i] = w.valve_open[i];
        g_wc.model.valves.available[i] = w.valve_available[i];
    }
    g_wc.model.degraded = w.degraded;

    /* D11: runtime-derived faults (no-flow, pressure-diff, moisture-timeout)
     * also mark the device degraded. */
    irr_wc_topology_t topo;
    if (wc_read_topology(&topo)) {
        for (uint8_t i = 0; i < topo.pc_count; i++) {
            if (topo.pcs[i].fault_flow || topo.pcs[i].fault_pressure_diff) {
                g_wc.model.degraded = true;
            }
        }
        for (uint8_t i = 0; i < topo.net_vc_count; i++) {
            if (topo.net_vcs[i].fault_moisture_timeout) {
                g_wc.model.degraded = true;
            }
        }
        wc_log_fault_events(&topo);
    }
}

/* Read the projected network/VC tree. Returns false (leaving *out zeroed) when
 * no topology source is registered. */
/** @brief Read the projected network/VC tree; false when no source is registered. */
static bool wc_read_topology(irr_wc_topology_t *out)
{
    memset(out, 0, sizeof(*out));
    if (g_world_src.read_topology == NULL) {
        return false;
    }
    g_world_src.read_topology(out);
    return true;
}

/* D11: append an EVENT history entry for each fault that became active since
 * the previous observation (pull-based fault -> event-log emission). The value
 * encodes the fault kind (1xx WC, 2xx PC, 3xx VC). Only a valid controller
 * clock snapshot supplies UTC; uptime is never a civil timestamp. */
/** @brief Append an EVENT history entry for a newly active fault code. */
static void wc_append_fault_event(int32_t code)
{
    irr_clock_snapshot_t clock;
    uint8_t flags = IRR_HISTORY_FLAG_SAMPLE_VALID;
    int64_t ts_epoch = 0;
    if (irr_wc_api_read_clock(&clock) && clock.valid) {
        ts_epoch = irr_calendar_to_epoch(&clock.utc);
        flags |= IRR_HISTORY_FLAG_TIME_VALID;
    }
    history_append(IRR_HISTORY_CH_EVENT, flags, ts_epoch, code);
}

/** @brief Emit events for faults that became active since the previous snapshot. */
static void wc_log_fault_events(const irr_wc_topology_t *cur)
{
    if (!g_prev_topo_valid) {
        g_prev_topo = *cur;
        g_prev_topo_valid = true;
        return;
    }

    if (cur->wc_fault_rs485 && !g_prev_topo.wc_fault_rs485) wc_append_fault_event(101);
    if (cur->wc_fault_config_flash && !g_prev_topo.wc_fault_config_flash) wc_append_fault_event(102);
    if (cur->wc_fault_oled && !g_prev_topo.wc_fault_oled) wc_append_fault_event(103);
    if (cur->wc_fault_buzzer && !g_prev_topo.wc_fault_buzzer) wc_append_fault_event(104);

    for (uint8_t i = 0; i < cur->pc_count && i < g_prev_topo.pc_count; i++) {
        const irr_wc_pc_t *c = &cur->pcs[i];
        const irr_wc_pc_t *p = &g_prev_topo.pcs[i];
        if (c->fault_leak && !p->fault_leak) wc_append_fault_event(201);
        if (c->fault_config_storage && !p->fault_config_storage) wc_append_fault_event(202);
        if (c->fault_pump && !p->fault_pump) wc_append_fault_event(203);
        if (c->fault_valve && !p->fault_valve) wc_append_fault_event(204);
        if (c->fault_water_meter && !p->fault_water_meter) wc_append_fault_event(205);
        if (c->fault_rs485 && !p->fault_rs485) wc_append_fault_event(206);
        if (c->fault_flow && !p->fault_flow) wc_append_fault_event(207);
        if (c->fault_pressure_diff && !p->fault_pressure_diff) wc_append_fault_event(208);
    }
    for (uint8_t i = 0; i < cur->net_vc_count && i < g_prev_topo.net_vc_count; i++) {
        const irr_wc_net_vc_t *c = &cur->net_vcs[i];
        const irr_wc_net_vc_t *p = &g_prev_topo.net_vcs[i];
        if (c->fault_valve && !p->fault_valve) wc_append_fault_event(301);
        if (c->fault_pressure_sensor && !p->fault_pressure_sensor) wc_append_fault_event(302);
        if (c->fault_temp_sensor && !p->fault_temp_sensor) wc_append_fault_event(303);
        if (c->fault_light_sensor && !p->fault_light_sensor) wc_append_fault_event(304);
        if (c->fault_moisture_sensor && !p->fault_moisture_sensor) wc_append_fault_event(305);
        if (c->fault_moisture_timeout && !p->fault_moisture_timeout) wc_append_fault_event(306);
    }

    g_prev_topo = *cur;
}

/** @brief Return the hot FRAM history instance. */
static irr_history_t *hist(void)
{
    return &g_wc.history;
}

/* ---- per-VC configuration store (bounded, keyed by serial) ------------- */

static irr_wc_vc_config_t g_vc_config[IRR_WC_MAX_VC_CONFIG];

/** @brief Find a per-VC configuration entry by serial. */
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
/** @brief Find or create a per-VC configuration entry; NULL when the store is full. */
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
/** @brief Return true when the serial is among the discovered VCs. */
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

/* ---- per-zone irrigation model (D9/D10/D12) --------------------------- */

typedef struct {
    uint8_t kind;            /* IRR_WC_ZONE_KIND_* */
    char vc_serial[16];      /* kind=vc */
    uint8_t pc_id;           /* kind=line owner */
    uint8_t line_id;         /* kind=line id (also vc context, informational) */
    bool present;
    uint8_t irrigation_mode; /* IRR_WC_ZONE_VOLUME / IRR_WC_ZONE_MOISTURE */
    int32_t volume_ml;
    int32_t target_moisture_pct;
    int32_t max_duration_s;
    uint8_t period;          /* IRR_WC_SCHED_* */
    char start_time[6];      /* "HH:MM" (specific) */
    uint8_t weekday_mask;    /* bit0=Mon..bit6=Sun */
    uint8_t interval_days;   /* 1..4 */
    uint8_t interval_basis;  /* IRR_WC_BASIS_* */
    bool explicit_schedule;  /* set by POST /config/zones, not by zones_seed() */
    uint8_t network_type;    /* IRR_WC_NET_* (line zones; VC zones inherit) */
} irr_wc_zone_t;

static irr_wc_zone_t g_zones[IRR_WC_MAX_ZONES];
static bool g_zones_seeded = false;

/** @brief Map a zone schedule period to its string token. */
static const char *wc_zone_period_str(uint8_t p)
{
    switch (p) {
    case IRR_WC_SCHED_MORNING: return "morning";
    case IRR_WC_SCHED_DAY: return "day";
    case IRR_WC_SCHED_EVENING: return "evening";
    case IRR_WC_SCHED_NIGHT: return "night";
    case IRR_WC_SCHED_ALLDAY: return "allday";
    case IRR_WC_SCHED_SPECIFIC: return "specific";
    default: return "night";
    }
}

/** @brief Parse a zone schedule period token; -1 on unknown. */
static int wc_zone_period_from_str(const char *s)
{
    if (strcmp(s, "morning") == 0) return (int)IRR_WC_SCHED_MORNING;
    if (strcmp(s, "day") == 0) return (int)IRR_WC_SCHED_DAY;
    if (strcmp(s, "evening") == 0) return (int)IRR_WC_SCHED_EVENING;
    if (strcmp(s, "night") == 0) return (int)IRR_WC_SCHED_NIGHT;
    if (strcmp(s, "allday") == 0) return (int)IRR_WC_SCHED_ALLDAY;
    if (strcmp(s, "specific") == 0) return (int)IRR_WC_SCHED_SPECIFIC;
    return -1;
}

/** @brief Map a zone kind to its string token. */
static const char *wc_zone_kind_str(uint8_t k)
{
    return k == IRR_WC_ZONE_KIND_LINE ? "line" : "vc";
}

/** @brief Map a zone irrigation mode to its string token. */
static const char *wc_zone_mode_str(uint8_t m)
{
    return m == IRR_WC_ZONE_MOISTURE ? "moisture" : "volume";
}

/** @brief Map a zone interval basis to its string token. */
static const char *wc_zone_basis_str(uint8_t b)
{
    return b == IRR_WC_BASIS_MONTH ? "month" : "week";
}

/** @brief Map a network type to its string token. */
static const char *wc_net_type_str(uint8_t t)
{
    switch (t) {
    case IRR_WC_NET_LINE:
        return "line";
    case IRR_WC_NET_TRUNK:
        return "trunk";
    case IRR_WC_NET_PYRAMID:
    default:
        return "pyramid";
    }
}

/** @brief Find a VC zone by serial; writes NULL when absent. */
static void zone_find_vc(const char *serial, irr_wc_zone_t **out)
{
    for (uint8_t i = 0; i < IRR_WC_MAX_ZONES; i++) {
        if (g_zones[i].present && g_zones[i].kind == IRR_WC_ZONE_KIND_VC &&
            strcmp(g_zones[i].vc_serial, serial) == 0) {
            *out = &g_zones[i];
            return;
        }
    }
    *out = NULL;
}

/** @brief Find a line zone by PC/line id; writes NULL when absent. */
static void zone_find_line(uint8_t pc_id, uint8_t line_id, irr_wc_zone_t **out)
{
    for (uint8_t i = 0; i < IRR_WC_MAX_ZONES; i++) {
        if (g_zones[i].present && g_zones[i].kind == IRR_WC_ZONE_KIND_LINE &&
            g_zones[i].pc_id == pc_id && g_zones[i].line_id == line_id) {
            *out = &g_zones[i];
            return;
        }
    }
    *out = NULL;
}

/** @brief Find or create a VC zone; NULL when the zone store is full. */
static irr_wc_zone_t *zone_upsert_vc(const char *serial)
{
    irr_wc_zone_t *z = NULL;
    zone_find_vc(serial, &z);
    if (z != NULL) {
        return z;
    }
    for (uint8_t i = 0; i < IRR_WC_MAX_ZONES; i++) {
        if (!g_zones[i].present) {
            irr_wc_zone_t *n = &g_zones[i];
            memset(n, 0, sizeof(*n));
            n->kind = IRR_WC_ZONE_KIND_VC;
            n->network_type = IRR_WC_NET_PYRAMID;
            memcpy(n->vc_serial, serial, 15u);
            n->vc_serial[15] = '\0';
            n->present = true;
            return n;
        }
    }
    return NULL;
}

/** @brief Find or create a line zone; NULL when the zone store is full. */
static irr_wc_zone_t *zone_upsert_line(uint8_t pc_id, uint8_t line_id)
{
    irr_wc_zone_t *z = NULL;
    zone_find_line(pc_id, line_id, &z);
    if (z != NULL) {
        return z;
    }
    for (uint8_t i = 0; i < IRR_WC_MAX_ZONES; i++) {
        if (!g_zones[i].present) {
            irr_wc_zone_t *n = &g_zones[i];
            memset(n, 0, sizeof(*n));
            n->kind = IRR_WC_ZONE_KIND_LINE;
            n->pc_id = pc_id;
            n->line_id = line_id;
            n->network_type = IRR_WC_NET_PYRAMID;
            n->present = true;
            return n;
        }
    }
    return NULL;
}

/* Seed zones from the legacy global watering/schedule/lane config + the
 * discovered topology so the UI never shows an empty config (task #29).
 * Idempotent: existing zones are kept, only missing zones are seeded. */
/** @brief Seed missing zones from the legacy config or discovered topology. */
static void zones_seed(void)
{
    if (g_zones_seeded) {
        return;
    }
    g_zones_seeded = true;

    irr_wc_topology_t topo;
    if (wc_read_topology(&topo)) {
        for (uint8_t li = 0; li < topo.line_count; li++) {
            for (uint8_t vi = 0; vi < topo.lines[li].vc_count; vi++) {
                const char *serial = topo.lines[li].vcs[vi].serial;
                irr_wc_zone_t *z = NULL;
                zone_find_vc(serial, &z);
                if (z != NULL) {
                    continue;
                }
                z = zone_upsert_vc(serial);
                if (z == NULL) {
                    return;
                }
                z->irrigation_mode = g_wc.model.moisture_enabled
                    ? IRR_WC_ZONE_MOISTURE : IRR_WC_ZONE_VOLUME;
                z->volume_ml = g_wc.model.portion_ml;
                z->target_moisture_pct = g_wc.model.humidity_target_pct;
                z->max_duration_s = 600;
                z->period = g_wc.model.period == IRR_WC_PERIOD_ALLDAY
                    ? IRR_WC_SCHED_ALLDAY
                    : (g_wc.model.period == IRR_WC_PERIOD_DAY
                           ? IRR_WC_SCHED_DAY : IRR_WC_SCHED_NIGHT);
                memcpy(z->start_time, g_wc.model.start_time, 6u);
                z->weekday_mask = 0x7F;
                z->interval_days = (uint8_t)g_wc.model.freq_per_days;
                z->interval_basis = IRR_WC_BASIS_WEEK;
                z->network_type = topo.lines[li].network_type;
            }
            /* Seed a VC-less line zone. */
            irr_wc_zone_t *lz = NULL;
            zone_find_line(1u, topo.lines[li].id, &lz);
            if (lz != NULL) {
                continue;
            }
            lz = zone_upsert_line(1u, topo.lines[li].id);
            if (lz == NULL) {
                return;
            }
            lz->irrigation_mode = IRR_WC_ZONE_VOLUME;
            lz->volume_ml = 20;
            lz->target_moisture_pct = g_wc.model.humidity_target_pct;
            lz->max_duration_s = 600;
            lz->period = IRR_WC_SCHED_NIGHT;
            memcpy(lz->start_time, g_wc.model.start_time, 6u);
            lz->weekday_mask = 0x7F;
            lz->interval_days = (uint8_t)g_wc.model.freq_per_days;
            lz->interval_basis = IRR_WC_BASIS_WEEK;
            lz->network_type = topo.lines[li].network_type;
        }
        return;
    }

    /* No source: seed from the legacy lane list. */
    for (uint32_t i = 0; i < g_wc.model.lane_count; i++) {
        char serial[16];
        snprintf(serial, sizeof(serial), "VC-%04u", g_wc.model.lanes[i].id);
        irr_wc_zone_t *z = NULL;
        zone_find_vc(serial, &z);
        if (z != NULL) {
            continue;
        }
        z = zone_upsert_vc(serial);
        if (z == NULL) {
            return;
        }
        z->irrigation_mode = IRR_WC_ZONE_VOLUME;
        z->volume_ml = g_wc.model.lanes[i].volume_ml;
        z->target_moisture_pct = g_wc.model.humidity_target_pct;
        z->max_duration_s = 600;
        z->period = IRR_WC_SCHED_NIGHT;
        memcpy(z->start_time, g_wc.model.lanes[i].time, 6u);
        z->weekday_mask = 0x7F;
        z->interval_days = (uint8_t)g_wc.model.freq_per_days;
        z->interval_basis = IRR_WC_BASIS_WEEK;
    }
}

/* ---- per-zone durable persistence (S39) ------------------------------- */

static uint32_t g_zone_commit;
static int g_zone_active_slot = -1;
static bool g_zone_write_fenced;

/** @brief Store a 32-bit big-endian value. */
static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/** @brief Load a 32-bit big-endian value. */
static uint32_t get_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

/** @brief Store a 16-bit big-endian value. */
static void put_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

/** @brief Load a 16-bit big-endian value. */
static uint16_t get_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

/* Packed zone record: fixed little-endian field order, no struct padding. */
/** @brief Encode a zone into its packed durable record. */
static void zone_encode(const irr_wc_zone_t *z, uint8_t *out)
{
    memset(out, 0, IRR_WC_API_ZONE_RECORD_SIZE);
    out[0] = z->kind;
    out[1] = z->explicit_schedule ? 1u : 0u;
    out[2] = z->network_type;
    out[3] = z->pc_id;
    out[4] = z->line_id;
    out[5] = z->irrigation_mode;
    out[6] = z->period;
    out[7] = z->weekday_mask;
    out[8] = z->interval_days;
    out[9] = z->interval_basis;
    put_be32(&out[10], (uint32_t)z->volume_ml);
    put_be32(&out[14], (uint32_t)z->target_moisture_pct);
    put_be32(&out[18], (uint32_t)z->max_duration_s);
    memcpy(&out[22], z->start_time, 6u);
    memcpy(&out[28], z->vc_serial, 16u);
}

/** @brief Decode a packed durable record into a zone. */
static void zone_decode(const uint8_t *in, irr_wc_zone_t *z)
{
    memset(z, 0, sizeof(*z));
    z->present = true;
    z->kind = in[0];
    z->explicit_schedule = in[1] != 0u;
    z->network_type = in[2];
    z->pc_id = in[3];
    z->line_id = in[4];
    z->irrigation_mode = in[5];
    z->period = in[6];
    z->weekday_mask = in[7];
    z->interval_days = in[8];
    z->interval_basis = in[9];
    z->volume_ml = (int32_t)get_be32(&in[10]);
    z->target_moisture_pct = (int32_t)get_be32(&in[14]);
    z->max_duration_s = (int32_t)get_be32(&in[18]);
    memcpy(z->start_time, &in[22], 6u);
    memcpy(z->vc_serial, &in[28], 16u);
    z->vc_serial[15] = '\0';
}

/** @brief Return the byte offset of a zone slot. */
static uint32_t zone_slot_off(int slot)
{
    return IRR_WC_API_ZONES_OFF + (uint32_t)slot * IRR_WC_API_ZONE_SLOT_SIZE;
}

/** @brief Persist a zone array to the inactive slot and verify the write. */
static bool zones_persist_candidate(const irr_wc_zone_t *zones)
{
    if (g_zone_write_fenced || g_zone_commit >= UINT32_MAX - 1u) return false;
    g_zone_write_fenced = true;
    uint8_t slot[IRR_WC_API_ZONE_SLOT_SIZE];
    memset(slot, 0xFF, sizeof(slot));

    uint8_t count = 0;
    size_t off = 6u;
    for (uint8_t i = 0; i < IRR_WC_MAX_ZONES; i++) {
        if (!zones[i].present) {
            continue;
        }
        zone_encode(&zones[i], &slot[off]);
        off += IRR_WC_API_ZONE_RECORD_SIZE;
        count++;
    }
    uint32_t next = g_zone_commit + 1u;
    put_be32(&slot[0], next);
    put_be16(&slot[4], count);
    uint32_t crc = irr_crc24(slot, off);
    slot[off] = (uint8_t)(crc >> 16);
    slot[off + 1u] = (uint8_t)(crc >> 8);
    slot[off + 2u] = (uint8_t)crc;
    size_t used = off + 3u;

    int target = g_zone_active_slot == 0 ? 1 : 0;
    uint32_t o = zone_slot_off(target);
    if (irr_media_erase(&g_wc.media, o, (uint32_t)sizeof(slot)) != IRR_MEDIA_OK) {
        return false;
    }
    if (irr_media_write(&g_wc.media, o, slot, (uint32_t)used) != IRR_MEDIA_OK) {
        return false;
    }
    uint8_t verify[IRR_WC_API_ZONE_SLOT_SIZE];
    if (irr_media_sync(&g_wc.media) != IRR_MEDIA_OK ||
        irr_media_read(&g_wc.media, o, verify, (uint32_t)used) != IRR_MEDIA_OK ||
        memcmp(verify, slot, used) != 0) return false;
    g_zone_commit = next;
    g_zone_active_slot = target;
    g_zone_write_fenced = false;
    return true;
}

/** @brief Persist the current zone store. */
static void zones_persist(void)
{
    (void)zones_persist_candidate(g_zones);
}

/* Returns the number of zones loaded (>=0), or -1 when neither slot is valid. */
/** @brief Load the newest valid zone slot; -1 when neither slot is valid. */
static int zones_load(void)
{
    uint8_t slot[IRR_WC_API_ZONE_SLOT_SIZE];
    irr_wc_zone_t best[IRR_WC_MAX_ZONES];
    uint32_t best_commit = 0;
    int best_slot = -1;
    int best_count = -1;

    memset(best, 0, sizeof(best));
    for (int s = 0; s < 2; s++) {
        uint32_t o = zone_slot_off(s);
        if (irr_media_read(&g_wc.media, o, slot, (uint32_t)sizeof(slot)) !=
            IRR_MEDIA_OK) {
            continue;
        }
        uint16_t count = get_be16(&slot[4]);
        if (count > IRR_WC_MAX_ZONES) {
            continue;
        }
        size_t used = 6u + (size_t)count * IRR_WC_API_ZONE_RECORD_SIZE;
        uint32_t crc = irr_crc24(slot, used);
        uint32_t stored = ((uint32_t)slot[used] << 16) |
                          ((uint32_t)slot[used + 1u] << 8) |
                          (uint32_t)slot[used + 2u];
        if (stored != crc) {
            continue;
        }
        uint32_t commit = get_be32(&slot[0]);
        if (best_slot >= 0 && commit < best_commit) {
            continue;
        }
        irr_wc_zone_t parsed[IRR_WC_MAX_ZONES];
        memset(parsed, 0, sizeof(parsed));
        for (uint16_t i = 0; i < count; i++) {
            zone_decode(&slot[6u + (size_t)i * IRR_WC_API_ZONE_RECORD_SIZE],
                        &parsed[i]);
        }
        memcpy(best, parsed, sizeof(best));
        best_commit = commit;
        best_slot = s;
        best_count = (int)count;
    }
    if (best_slot < 0) {
        g_zone_commit = 0;
        g_zone_active_slot = -1;
        memset(g_zones, 0, sizeof(g_zones));
        return -1;
    }
    memcpy(g_zones, best, sizeof(g_zones));
    g_zone_commit = best_commit;
    g_zone_active_slot = best_slot;
    return best_count;
}

/* ---- WiFi provisioning persistence (S39) ------------------------------- */

/** @brief Return the byte offset of a network-provisioning slot. */
static uint32_t net_slot_off(int slot)
{
    return IRR_WC_API_NET_OFF + (uint32_t)slot * IRR_WC_API_NET_SLOT_SIZE;
}

/** @brief Persist WiFi credentials to the inactive network slot. */
static bool network_persist_candidate(const irr_provisioning_t *candidate)
{
    if (candidate == NULL || g_net_write_fenced || g_net_host_uncertain ||
        (g_net_host_commit == NULL && !g_net_ephemeral) ||
        g_net_commit >= UINT32_MAX - 1u)
        return false;
    uint8_t slot[IRR_WC_API_NET_SLOT_SIZE];
    memset(slot, 0, sizeof(slot));
    uint32_t next = g_net_commit + 1u;
    put_be32(&slot[0], next);
    slot[4] = candidate->have_credentials ? 1u : 0u;
    memcpy(&slot[5], candidate->ssid, 32u);
    memcpy(&slot[37], candidate->passphrase, 64u);
    uint32_t crc = irr_crc24(slot, 101u);
    slot[101] = (uint8_t)(crc >> 16);
    slot[102] = (uint8_t)(crc >> 8);
    slot[103] = (uint8_t)crc;

    int target = g_net_active_slot == 0 ? 1 : 0;
    uint32_t off = net_slot_off(target);
    g_net_write_fenced = true;
    if (irr_media_erase(&g_wc.media, off, IRR_WC_API_NET_SLOT_SIZE) != IRR_MEDIA_OK) {
        return false;
    }
    if (irr_media_write(&g_wc.media, off, slot, IRR_WC_API_NET_SLOT_SIZE) != IRR_MEDIA_OK) {
        return false;
    }
    uint8_t verify[IRR_WC_API_NET_SLOT_SIZE];
    if (irr_media_sync(&g_wc.media) != IRR_MEDIA_OK ||
        irr_media_read(&g_wc.media, off, verify, sizeof(verify)) != IRR_MEDIA_OK ||
        memcmp(slot, verify, sizeof(slot)) != 0) return false;
    if (g_net_host_commit != NULL) {
        /* Even a failed barrier may have renamed the candidate into place. */
        g_net_host_uncertain = true;
        if (g_net_host_commit(g_net_host_commit_ctx, g_wc.backing,
                              (uint32_t)sizeof(g_wc.backing)) != 0) return false;
        g_net_host_uncertain = false;
    }
    g_net_commit = next;
    g_net_active_slot = target;
    g_net_write_fenced = false;
    return true;
}

/** @brief Load the newest valid network-provisioning slot. */
static void network_load(void)
{
    /* RAM readback is not recovery from an uncertain host publication. */
    if (g_net_host_uncertain) return;
    g_net_write_fenced = false;
    uint8_t slot[IRR_WC_API_NET_SLOT_SIZE];
    uint8_t best[IRR_WC_API_NET_SLOT_SIZE];
    uint32_t best_commit = 0;
    int best_slot = -1;
    for (int s = 0; s < 2; s++) {
        if (irr_media_read(&g_wc.media, net_slot_off(s), slot,
                           IRR_WC_API_NET_SLOT_SIZE) != IRR_MEDIA_OK) {
            continue;
        }
        uint32_t crc = irr_crc24(slot, 101u);
        uint32_t stored = ((uint32_t)slot[101] << 16) |
                          ((uint32_t)slot[102] << 8) | slot[103];
        if (crc != stored) {
            continue;
        }
        uint32_t commit = get_be32(&slot[0]);
        if (best_slot >= 0 && commit < best_commit) {
            continue;
        }
        best_commit = commit;
        best_slot = s;
        memcpy(best, slot, sizeof(best));
    }
    irr_provisioning_init(&g_prov);
    if (best_slot < 0) {
        g_net_commit = 0;
        g_net_active_slot = -1;
        return;
    }
    memcpy(slot, best, sizeof(slot));
    g_net_commit = best_commit;
    g_net_active_slot = best_slot;
    if (slot[4] != 0u) {
        char ssid[IRR_PROV_SSID_MAX + 1u];
        char pass[IRR_PROV_PASS_MAX + 1u];
        memcpy(ssid, &slot[5], 32u);
        ssid[32] = '\0';
        memcpy(pass, &slot[37], 64u);
        pass[64] = '\0';
        (void)irr_provisioning_set_credentials(&g_prov, ssid, pass);
    }
}


/* ---- WiFi provisioning + local UI status (S39) ------------------------- */

/** @brief Write the provisioning status JSON object. */
static void network_write_json(irr_json_writer_t *w)
{
    irr_json_w_obj_begin(w);
    irr_json_w_key(w, "revision");
    irr_json_w_uint(w, g_net_commit);
    irr_json_w_comma(w);
    irr_json_w_key(w, "persistence_scope");
    irr_json_w_string(w, g_net_host_commit != NULL ? "host_snapshot" :
                         g_net_ephemeral ? "ephemeral" : "unconfigured");
    irr_json_w_comma(w);
    irr_json_w_key(w, "write_fenced");
    irr_json_w_bool(w, g_net_write_fenced || g_net_host_uncertain ||
                       (g_net_host_commit == NULL && !g_net_ephemeral) ||
                       g_net_commit >= UINT32_MAX - 1u);
    irr_json_w_comma(w);
    irr_json_w_key(w, "ssid");
    irr_json_w_string(w, g_prov.ssid);
    irr_json_w_comma(w);
    irr_json_w_key(w, "passphrase_set");
    irr_json_w_bool(w, g_prov.have_credentials && g_prov.passphrase[0] != '\0');
    irr_json_w_comma(w);
    irr_json_w_key(w, "state");
    irr_json_w_string(w, irr_provisioning_state_str(&g_prov));
    irr_json_w_comma(w);
    irr_json_w_key(w, "status");
    irr_json_w_string(w, irr_provisioning_status_str(&g_prov));
    irr_json_w_comma(w);
    irr_json_w_key(w, "url");
    irr_json_w_string(w, irr_provisioning_display_url(&g_prov));
    irr_json_w_comma(w);
    irr_json_w_key(w, "system_fault");
    irr_json_w_bool(w, g_prov.system_fault);
    irr_json_w_obj_end(w);
}

/** @brief Handle GET /config/network. */
static void handle_config_network_get(const irr_http_request_t *req,
                                      irr_http_response_t *resp)
{
    (void)req;
    char buf[512];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    network_write_json(&w);
    respond_json_body(resp, 200, &w);
}

/* The shared signed reader cannot represent the full uint64 CAS domain. */
static bool network_read_revision(irr_json_reader_t *r, uint64_t *out)
{
    while (r->p < r->end && (*r->p == ' ' || *r->p == '\t' ||
           *r->p == '\r' || *r->p == '\n')) r->p++;
    if (r->p == r->end || *r->p < '0' || *r->p > '9') return false;
    bool zero = *r->p == '0';
    uint64_t value = 0;
    unsigned digits = 0;
    while (r->p < r->end && *r->p >= '0' && *r->p <= '9') {
        unsigned digit = (unsigned)(*r->p++ - '0');
        if ((zero && digits != 0u) || value > (UINT64_MAX - digit) / 10u)
            return false;
        value = value * 10u + digit;
        digits++;
    }
    *out = value;
    return true;
}

/* Validate string encoding and reject NULs that C strings cannot retain. */
static bool network_strings_valid(const uint8_t *body, size_t len)
{
    bool quoted = false;
    for (size_t i = 0; i < len; ++i) {
        if (body[i] == '"') quoted = !quoted;
        else if (quoted && body[i] < 0x20u) return false;
        else if (quoted && body[i] >= 0x80u) {
            unsigned lead = body[i], extra;
            uint32_t code;
            if (lead >= 0xc2u && lead <= 0xdfu) { extra = 1; code = lead & 0x1fu; }
            else if (lead >= 0xe0u && lead <= 0xefu) { extra = 2; code = lead & 0x0fu; }
            else if (lead >= 0xf0u && lead <= 0xf4u) { extra = 3; code = lead & 7u; }
            else return false;
            if (len - i <= extra) return false;
            for (unsigned j = 0; j < extra; ++j) {
                unsigned c = body[++i];
                if ((c & 0xc0u) != 0x80u) return false;
                code = (code << 6) | (c & 0x3fu);
            }
            if ((extra == 2u && code < 0x800u) ||
                (extra == 3u && code < 0x10000u) || code > 0x10ffffu ||
                (code >= 0xd800u && code <= 0xdfffu)) return false;
        }
        else if (quoted && body[i] == '\\') {
            if (++i == len) return false;
            if (body[i] != 'u') {
                if (strchr("\"\\/bfnrt", body[i]) == NULL || body[i] == 0u)
                    return false;
                continue;
            }
            for (unsigned unit = 0; unit < 2u; ++unit) {
                if (len - i < 5u) return false;
                unsigned code = 0;
                for (unsigned digit = 0; digit < 4u; ++digit) {
                    unsigned c = body[++i];
                    if (c >= '0' && c <= '9') c -= '0';
                    else if (c >= 'a' && c <= 'f') c = c - 'a' + 10u;
                    else if (c >= 'A' && c <= 'F') c = c - 'A' + 10u;
                    else return false;
                    code = code * 16u + c;
                }
                if (unit == 1u) {
                    if (code < 0xdc00u || code > 0xdfffu) return false;
                    break;
                }
                if (code == 0u || (code >= 0xdc00u && code <= 0xdfffu))
                    return false;
                if (code < 0xd800u || code > 0xdbffu) break;
                if (len - i < 7u || body[i + 1u] != '\\' || body[i + 2u] != 'u')
                    return false;
                i += 2u;
            }
        }
    }
    return !quoted;
}

/** @brief Handle POST /config/network. */
static void handle_config_network_post(const irr_http_request_t *req,
                                       irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    if (!network_strings_valid(req->body, req->body_len) || !irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char ssid[IRR_PROV_SSID_MAX + 1u];
    char pass[IRR_PROV_PASS_MAX + 1u];
    ssid[0] = '\0';
    /* Omission preserves the secret; an explicit empty string clears it. */
    memcpy(pass, g_prov.passphrase, sizeof(pass));
    bool have_ssid = false;
    bool have_pass = false;
    bool have_revision = false;
    uint64_t expected_revision = 0;
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "ssid") == 0) {
            if (have_ssid || !irr_json_read_string(&r, ssid, sizeof(ssid))) {
                bad_request(resp);
                return;
            }
            have_ssid = true;
        } else if (strcmp(key, "passphrase") == 0) {
            if (have_pass || !irr_json_read_string(&r, pass, sizeof(pass))) {
                bad_request(resp);
                return;
            }
            have_pass = true;
        } else if (strcmp(key, "expected_revision") == 0) {
            if (have_revision || !network_read_revision(&r, &expected_revision)) {
                bad_request(resp);
                return;
            }
            have_revision = true;
        } else {
            bad_request(resp);
            return;
        }
    }
    if (!irr_json_end_object(&r) || !have_ssid || !have_revision) {
        bad_request(resp);
        return;
    }
    if (expected_revision != g_net_commit) {
        const char *body = "{\"error\":\"stale_revision\"}";
        irr_http_respond_json(resp, 409, body, strlen(body));
        return;
    }
    irr_provisioning_t candidate = g_prov;
    if (!irr_provisioning_set_credentials(&candidate, ssid, pass)) {
        bad_request(resp);
        return;
    }
    if (!network_persist_candidate(&candidate)) {
        internal_error(resp);
        return;
    }
    g_prov = candidate;

    char buf[512];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    network_write_json(&w);
    respond_json_body(resp, 200, &w);
}

/* ---- controller settings (D6) ----------------------------------------- */

typedef struct {
    bool present;
    bool diagnostic_mode;
    /* WC CCU/PSU tolerance/alarm/calibration/diagnostic limits. */
    int32_t battery_alarm_pct;
    int32_t battery_warn_pct;
    int32_t pressure_tolerance_pct;
    int32_t pressure_alarm_pct;
    int32_t flow_tolerance_pct;
    int32_t temp_tolerance_mc;
    /* Timing characteristics (system.md §7). */
    int32_t poll_period_ms;
    int32_t timeout_ms;
    int32_t retry_delay_ms;
} irr_wc_settings_t;

static irr_wc_settings_t g_settings;
static irr_config_store_t g_settings_store;
static bool g_settings_write_fenced;

/** @brief Reset controller settings to their defaults. */
static void settings_defaults(void)
{
    g_settings.diagnostic_mode = false;
    g_settings.battery_alarm_pct = 10;
    g_settings.battery_warn_pct = 20;
    g_settings.pressure_tolerance_pct = 5;
    g_settings.pressure_alarm_pct = 10;
    g_settings.flow_tolerance_pct = 5;
    g_settings.temp_tolerance_mc = 2000;
    g_settings.poll_period_ms = 1000;
    g_settings.timeout_ms = 500;
    g_settings.retry_delay_ms = 100;
}

/** @brief Persist and verify controller settings. */
static bool settings_persist(const irr_wc_settings_t *settings)
{
    if (g_settings_write_fenced || g_settings_store.last_commit >= UINT32_MAX - 1u)
        return false;
    /* A failed verification is ambiguous. Never erase the last confirmed slot
     * on a retry just because the underlying store advanced its active slot. */
    g_settings_write_fenced = true;
    uint8_t data[IRR_CONFIG_MAX_SIZE];
    memset(data, 0, sizeof(data));
    data[0] = settings->diagnostic_mode ? 1u : 0u;
    /* Pack the int32 fields big-endian after the flags byte. */
    size_t off = 1;
    const int32_t fields[9] = {
        settings->battery_alarm_pct, settings->battery_warn_pct,
        settings->pressure_tolerance_pct, settings->pressure_alarm_pct,
        settings->flow_tolerance_pct, settings->temp_tolerance_mc,
        settings->poll_period_ms, settings->timeout_ms,
        settings->retry_delay_ms,
    };
    for (size_t i = 0; i < 9; i++) {
        uint32_t v = (uint32_t)fields[i];
        data[off] = (uint8_t)(v >> 24);
        data[off + 1] = (uint8_t)(v >> 16);
        data[off + 2] = (uint8_t)(v >> 8);
        data[off + 3] = (uint8_t)v;
        off += 4;
    }
    if (irr_config_store_commit(&g_settings_store, 1u, data, (uint16_t)off) != 0 ||
        irr_media_sync(&g_wc.media) != IRR_MEDIA_OK) return false;
    uint8_t verify[IRR_CONFIG_MAX_SIZE];
    uint16_t version = 0, len = 0;
    if (irr_config_store_load(&g_settings_store, &version, verify, sizeof(verify), &len) != 0 ||
        version != 1u || len != off || memcmp(verify, data, off) != 0) return false;
    g_settings_write_fenced = false;
    return true;
}

/** @brief Load controller settings, falling back to defaults. */
static void settings_load(void)
{
    settings_defaults();
    uint8_t data[IRR_CONFIG_MAX_SIZE];
    uint16_t len = 0;
    uint16_t version = 0;
    if (irr_config_store_load(&g_settings_store, &version, data, sizeof(data),
                              &len) != 0 || len < 37u) {
        return;
    }
    g_settings.diagnostic_mode = data[0] != 0u;
    size_t off = 1;
    int32_t *fields[9] = {
        &g_settings.battery_alarm_pct, &g_settings.battery_warn_pct,
        &g_settings.pressure_tolerance_pct, &g_settings.pressure_alarm_pct,
        &g_settings.flow_tolerance_pct, &g_settings.temp_tolerance_mc,
        &g_settings.poll_period_ms, &g_settings.timeout_ms,
        &g_settings.retry_delay_ms,
    };
    for (size_t i = 0; i < 9; i++) {
        uint32_t v = ((uint32_t)data[off] << 24) | ((uint32_t)data[off + 1] << 16) |
                     ((uint32_t)data[off + 2] << 8) | (uint32_t)data[off + 3];
        *fields[i] = (int32_t)v;
        off += 4;
    }
}

/**
 * @brief Initialize the WC API singleton (role WC_CCU).
 */
void irr_wc_api_init(void)
{
    irr_wc_api_set_network_persistence(NULL, NULL, false);
    g_net_host_uncertain = false;
    (void)irr_wc_api_set_clock_source(NULL);
    (void)irr_wc_configuration_set_source(NULL);
    (void)irr_wc_operation_set_source(NULL);
    (void)irr_wc_control_run_set_source(NULL);
    g_settings_write_fenced = false;
    g_zone_write_fenced = false;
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

    irr_config_store_init(&g_settings_store, &g_wc.media, IRR_WC_API_SETTINGS_OFF,
                          IRR_WC_API_SETTINGS_OFF + IRR_CONFIG_SLOT_SIZE);
    settings_load();

    /* A valid zone region (even with zero zones) suppresses the legacy seed. */
    g_zones_seeded = zones_load() >= 0;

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

    sd_history_init();
    network_load();
}

/**
 * @brief Load the long-term SD history from a backing file.
 */
int irr_wc_api_sd_load(const char *path)
{
    if (!g_sd_ready) {
        sd_history_init();
    }
    if (path == NULL) {
        return -1;
    }
    irr_sd_file_media_t fm;
    irr_sd_file_media_init(&fm, &g_sd_media, path);
    int rc = irr_sd_file_media_load(&fm);
    if (rc == 0 || rc == 1) {
        (void)irr_history_recover(&g_sd_history);
    }
    return rc;
}

/**
 * @brief Save the long-term SD history to a backing file.
 */
int irr_wc_api_sd_save(const char *path)
{
    if (!g_sd_ready) {
        sd_history_init();
    }
    if (path == NULL) {
        return -1;
    }
    irr_sd_file_media_t fm;
    irr_sd_file_media_init(&fm, &g_sd_media, path);
    return irr_sd_file_media_save(&fm);
}

/**
 * @brief Append a telemetry sample (host test/demo seeding).
 */
void irr_wc_api_append_telemetry(int64_t ts_epoch, int32_t value, uint8_t flags)
{
    history_append(IRR_HISTORY_CH_TELEMETRY, flags, ts_epoch, value);
}

/**
 * @brief Append a watering-operation record (measured volume in ml).
 */
void irr_wc_api_append_watering(int64_t ts_epoch, int32_t value_ml, uint8_t flags)
{
    history_append(IRR_HISTORY_CH_WATERING, flags, ts_epoch, value_ml);
}

/**
 * @brief Load the durable backing from a file.
 */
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
        g_net_host_uncertain = false;
        /* Rebuild the in-memory views from the freshly loaded backing. */
        (void)irr_config_store_recover(&g_wc.store);
        (void)irr_history_recover(&g_wc.history);
        irr_update_recover(&g_wc.update);
        (void)irr_config_store_recover(&g_settings_store);
        settings_load();
        g_zones_seeded = zones_load() >= 0;
        char sdpath[512];
        snprintf(sdpath, sizeof(sdpath), "%s.sd", path);
        (void)irr_wc_api_sd_load(sdpath);
        network_load();
    }
    return rc;
}

/**
 * @brief Save the durable backing to a file.
 */
int irr_wc_api_persist_save(const char *path)
{
    irr_file_media_t fm;

    if (path == NULL || g_net_host_uncertain || g_net_write_fenced) {
        return -1;
    }
    irr_file_media_init(&fm, &g_wc.media, path);
    int rc = irr_file_media_save(&fm);
    char sdpath[512];
    snprintf(sdpath, sizeof(sdpath), "%s.sd", path);
    int sdrc = irr_wc_api_sd_save(sdpath);
    if (sdrc != 0 && sdrc != 1) {
        return sdrc;
    }
    return rc;
}

/* ---- small helpers ---------------------------------------------------- */

/** @brief Respond with a JSON writer buffer. */
static void respond_json_body(irr_http_response_t *resp, int status, irr_json_writer_t *w)
{
    irr_http_respond_json(resp, status, w->buf, w->len);
}

/** @brief Respond 400 bad_request. */
static void bad_request(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                          strlen("{\"error\":\"bad_request\"}"));
}

/** @brief Respond 404 not_found. */
static void not_found(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 404, "{\"error\":\"not_found\"}",
                          strlen("{\"error\":\"not_found\"}"));
}

/** @brief Respond 500 internal. */
static void internal_error(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 500, "{\"error\":\"internal\"}",
                          strlen("{\"error\":\"internal\"}"));
}

/** @brief Respond 503 when the durable store is unattached, unready or busy. */
static void service_unavailable(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 503, "{\"error\":\"service_unavailable\"}",
                          strlen("{\"error\":\"service_unavailable\"}"));
}

/* Emit an int reading, or null when the host cannot report it. */
/** @brief Emit an int reading or null when invalid. */
static void w_int_or_null(irr_json_writer_t *w, int32_t value, bool valid)
{
    if (valid) {
        irr_json_w_int(w, value);
    } else {
        irr_json_w_null(w);
    }
}

/* Emit a wide int reading, or null when the host cannot report it. */
/** @brief Emit a wide int reading or null when invalid. */
static void w_int64_or_null(irr_json_writer_t *w, int64_t value, bool valid)
{
    if (valid) {
        irr_json_w_int(w, value);
    } else {
        irr_json_w_null(w);
    }
}

/* Parse "k=v&k2=v2" for a named integer parameter. Returns false when absent. */
/** @brief Parse a named integer query parameter; false when absent. */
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

/* Parse an exact unsigned decimal (digits only), rejecting signs, whitespace,
 * an empty value and uint64 overflow. */
/** @brief Parse an exact non-negative decimal parameter value. */
static bool query_decimal_u64(const char *s, size_t len, uint64_t *out)
{
    if (s == NULL || len == 0u) {
        return false;
    }
    uint64_t value = 0;
    for (size_t i = 0; i < len; i++) {
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
        uint64_t digit = (uint64_t)(s[i] - '0');
        if (value > (UINT64_MAX - digit) / 10u) {
            return false;
        }
        value = value * 10u + digit;
    }
    *out = value;
    return true;
}

/* Multi-series is bounded to four device/sensor pairs and reuses the scalar
 * page cap so every series shares one aligned, bounded bucket window. */
/** @brief Maximum device/sensor pairs in one multi-series query. */
#define WC_TELEMETRY_SERIES_MAX 4u
/** @brief Multi-series first-page bucket limit per series. */
#define WC_TELEMETRY_SERIES_BUCKETS 16u

/** @brief Telemetry query parameter validation outcome. */
typedef enum {
    WC_TELEMETRY_PARAMS_OK = 0,
    WC_TELEMETRY_PARAMS_UNKNOWN,
    WC_TELEMETRY_PARAMS_DUPLICATE,
    WC_TELEMETRY_PARAMS_BAD_OFFSET,
} wc_telemetry_params_t;

/* Strictly validate GET /history/telemetry parameters: only the documented
 * names are accepted, each may appear at most once, and bucket_offset must be
 * an exact non-negative decimal that fits in uint64. */
/** @brief Validate telemetry query names, duplicates and continuation offset. */
static wc_telemetry_params_t query_telemetry_params(
    const irr_http_request_t *req, bool *have_offset, uint64_t *offset)
{
    static const char *const allowed[] = {
        "start", "end", "bucket", "range", "device", "sensor", "bucket_offset",
    };
    enum { WC_TELEMETRY_PARAM_COUNT =
               sizeof(allowed) / sizeof(allowed[0]) };
    enum { WC_TELEMETRY_OFFSET_INDEX = 6 };
    bool seen[WC_TELEMETRY_PARAM_COUNT] = {false};
    *have_offset = false;
    *offset = 0u;

    const char *q = req->query;
    while (q != NULL && *q != '\0') {
        const char *amp = strchr(q, '&');
        size_t seg_len = amp != NULL ? (size_t)(amp - q) : strlen(q);
        if (seg_len > 0u) {
            const char *eq = memchr(q, '=', seg_len);
            size_t key_len = eq != NULL ? (size_t)(eq - q) : seg_len;
            size_t idx = WC_TELEMETRY_PARAM_COUNT;
            for (size_t i = 0; i < WC_TELEMETRY_PARAM_COUNT; i++) {
                if (strlen(allowed[i]) == key_len &&
                    memcmp(allowed[i], q, key_len) == 0) {
                    idx = i;
                    break;
                }
            }
            if (idx == WC_TELEMETRY_PARAM_COUNT) {
                return WC_TELEMETRY_PARAMS_UNKNOWN;
            }
            if (seen[idx]) {
                return WC_TELEMETRY_PARAMS_DUPLICATE;
            }
            seen[idx] = true;
            if (idx == WC_TELEMETRY_OFFSET_INDEX) {
                size_t value_len = eq != NULL ? seg_len - key_len - 1u : 0u;
                const char *value = eq != NULL ? eq + 1 : "";
                if (!query_decimal_u64(value, value_len, offset)) {
                    return WC_TELEMETRY_PARAMS_BAD_OFFSET;
                }
                *have_offset = true;
            }
        }
        if (amp == NULL) {
            break;
        }
        q = amp + 1;
    }
    return WC_TELEMETRY_PARAMS_OK;
}

/* Strictly validate GET /history/telemetry/series parameters: the same range
 * names as the scalar query plus one `series` value. Device/sensor pairs are
 * parsed separately so a malformed list never reaches the source. */
/** @brief Validate multi-series query names, duplicates, offset and series span. */
static wc_telemetry_params_t query_telemetry_series_params(
    const irr_http_request_t *req, bool *have_offset, uint64_t *offset,
    bool *have_series, const char **series, size_t *series_len)
{
    static const char *const allowed[] = {
        "start", "end", "bucket", "range", "bucket_offset", "series",
    };
    enum { WC_SERIES_PARAM_COUNT = sizeof(allowed) / sizeof(allowed[0]) };
    enum { WC_SERIES_OFFSET_INDEX = 4, WC_SERIES_LIST_INDEX = 5 };
    bool seen[WC_SERIES_PARAM_COUNT] = {false};
    *have_offset = false;
    *offset = 0u;
    *have_series = false;
    *series = NULL;
    *series_len = 0u;

    const char *q = req->query;
    while (q != NULL && *q != '\0') {
        const char *amp = strchr(q, '&');
        size_t seg_len = amp != NULL ? (size_t)(amp - q) : strlen(q);
        if (seg_len > 0u) {
            const char *eq = memchr(q, '=', seg_len);
            size_t key_len = eq != NULL ? (size_t)(eq - q) : seg_len;
            size_t idx = WC_SERIES_PARAM_COUNT;
            for (size_t i = 0; i < WC_SERIES_PARAM_COUNT; i++) {
                if (strlen(allowed[i]) == key_len &&
                    memcmp(allowed[i], q, key_len) == 0) {
                    idx = i;
                    break;
                }
            }
            if (idx == WC_SERIES_PARAM_COUNT) {
                return WC_TELEMETRY_PARAMS_UNKNOWN;
            }
            if (seen[idx]) {
                return WC_TELEMETRY_PARAMS_DUPLICATE;
            }
            seen[idx] = true;
            if (idx == WC_SERIES_OFFSET_INDEX) {
                size_t value_len = eq != NULL ? seg_len - key_len - 1u : 0u;
                const char *value = eq != NULL ? eq + 1 : "";
                if (!query_decimal_u64(value, value_len, offset)) {
                    return WC_TELEMETRY_PARAMS_BAD_OFFSET;
                }
                *have_offset = true;
            } else if (idx == WC_SERIES_LIST_INDEX) {
                *series = eq != NULL ? eq + 1 : "";
                *series_len = eq != NULL ? seg_len - key_len - 1u : 0u;
                *have_series = true;
            }
        }
        if (amp == NULL) {
            break;
        }
        q = amp + 1;
    }
    return WC_TELEMETRY_PARAMS_OK;
}

/** @brief One validated device/sensor series pair (canonical decimal tokens). */
typedef struct {
    char device[21];    /**< canonical device decimal */
    char sensor[21];    /**< canonical sensor decimal */
    uint64_t device_value; /**< parsed device value */
    uint64_t sensor_value; /**< parsed sensor value */
} wc_telemetry_series_pair_t;

/** @brief Multi-series list parse outcome. */
typedef enum {
    WC_SERIES_PARSE_OK = 0,
    WC_SERIES_PARSE_TOO_MANY,
    WC_SERIES_PARSE_INVALID,
    WC_SERIES_PARSE_DUPLICATE,
} wc_series_parse_t;

/* Canonical nonzero decimal: digits only, no leading zero, fits uint64. */
/** @brief Parse one canonical nonzero unsigned decimal series token. */
static bool series_decimal(const char *s, size_t len, uint64_t *out)
{
    if (s == NULL || len == 0u || len > 20u || s[0] == '0') {
        return false;
    }
    return query_decimal_u64(s, len, out);
}

/** @brief Parse and validate `dev:sensor,dev:sensor...` (1..4 unique pairs). */
static wc_series_parse_t parse_series_list(const char *value, size_t len,
                                           wc_telemetry_series_pair_t *pairs,
                                           size_t *count)
{
    *count = 0u;
    if (value == NULL || len == 0u) {
        return WC_SERIES_PARSE_INVALID;
    }
    size_t pair_total = 1u;
    for (size_t i = 0u; i < len; i++) {
        if (value[i] == ',') {
            pair_total++;
        }
    }
    if (pair_total > WC_TELEMETRY_SERIES_MAX) {
        return WC_SERIES_PARSE_TOO_MANY;
    }

    size_t pos = 0u;
    while (pos <= len) {
        const char *seg = value + pos;
        const char *sep = memchr(seg, ',', len - pos);
        size_t seg_len = sep != NULL ? (size_t)(sep - seg) : len - pos;
        if (seg_len == 0u) {
            return WC_SERIES_PARSE_INVALID;
        }
        const char *colon = memchr(seg, ':', seg_len);
        if (colon == NULL) {
            return WC_SERIES_PARSE_INVALID;
        }
        size_t device_len = (size_t)(colon - seg);
        size_t sensor_len = seg_len - device_len - 1u;
        if (memchr(colon + 1, ':', sensor_len) != NULL) {
            return WC_SERIES_PARSE_INVALID;
        }
        uint64_t device_value = 0u, sensor_value = 0u;
        if (!series_decimal(seg, device_len, &device_value) ||
            !series_decimal(colon + 1, sensor_len, &sensor_value)) {
            return WC_SERIES_PARSE_INVALID;
        }
        for (size_t i = 0u; i < *count; i++) {
            if (pairs[i].device_value == device_value &&
                pairs[i].sensor_value == sensor_value) {
                return WC_SERIES_PARSE_DUPLICATE;
            }
        }
        if (*count >= WC_TELEMETRY_SERIES_MAX) {
            return WC_SERIES_PARSE_TOO_MANY;
        }
        wc_telemetry_series_pair_t *pair = &pairs[*count];
        memcpy(pair->device, seg, device_len);
        pair->device[device_len] = '\0';
        memcpy(pair->sensor, colon + 1, sensor_len);
        pair->sensor[sensor_len] = '\0';
        pair->device_value = device_value;
        pair->sensor_value = sensor_value;
        (*count)++;
        if (sep == NULL) {
            break;
        }
        pos = (size_t)(sep - value) + 1u;
    }
    return *count == 0u ? WC_SERIES_PARSE_INVALID : WC_SERIES_PARSE_OK;
}

/* ---- route handlers --------------------------------------------------- */

/** @brief Handle GET /status. */
static void handle_status(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    wc_refresh_world();
    irr_clock_snapshot_t clock;
    const bool have_clock = irr_wc_api_read_clock(&clock);
    char buf[512];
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
    irr_json_w_bool(&w, have_clock && clock.valid);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "time_source");
    const char *clock_source = "unsynced";
    if (have_clock) {
        switch (clock.source) {
        case IRR_CLOCK_SRC_RTC: clock_source = "rtc"; break;
        case IRR_CLOCK_SRC_NTP: clock_source = "ntp"; break;
        case IRR_CLOCK_SRC_MANUAL: clock_source = "manual"; break;
        default: break;
        }
    }
    irr_json_w_string(&w, clock_source);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "time_age_us");
    if (have_clock && clock.holdover_us != IRR_TIME_NEVER)
        irr_json_w_int(&w, clock.holdover_us);
    else irr_json_w_null(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "time_uncertainty_us");
    if (have_clock && clock.error_bound_us != UINT64_MAX)
        irr_json_w_uint(&w, clock.error_bound_us);
    else irr_json_w_null(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "time_epoch_s");
    if (have_clock && clock.valid)
        irr_json_w_int(&w, irr_calendar_to_epoch(&clock.utc));
    else irr_json_w_null(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "time_offset_min");
    if (have_clock)
        irr_json_w_int(&w, clock.fixed_offset_min);
    else irr_json_w_null(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "clock_generation");
    if (have_clock)
        irr_json_w_uint(&w, clock.generation);
    else irr_json_w_null(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "clock_boot_id");
    if (have_clock)
        irr_json_w_uint(&w, clock.boot_id);
    else irr_json_w_null(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "degraded");
    irr_json_w_bool(&w, g_wc.model.degraded);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

/** @brief Handle GET /devices. */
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

/** @brief Write an array of enabled string names. */
static void w_str_array(irr_json_writer_t *w, const char *const *names, const bool *flags, size_t n)
{
    irr_json_w_array_begin(w);
    bool first = true;
    for (size_t i = 0; i < n; i++) {
        if (!flags[i]) {
            continue;
        }
        if (!first) {
            irr_json_w_comma(w);
        }
        first = false;
        irr_json_w_string(w, names[i]);
    }
    irr_json_w_array_end(w);
}

/* Fault-code vocabulary shared by /network projection, observation and ack
 * validation. Code bytes are exact; ordering matches the JSON fault arrays. */
static const char *const g_wc_fault_names[] = {"rs485", "config_flash", "oled", "buzzer"};
static const char *const g_pc_fault_names[] = {
    "leak", "config_storage", "pump", "valve",
    "water_meter", "rs485", "flow", "pressure_diff",
};
static const char *const g_vc_fault_names[] = {
    "valve", "pressure_sensor", "temp_sensor",
    "light_sensor", "moisture_sensor", "moisture_timeout",
};
#define IRR_WC_FAULT_NAMES_WC 4u
#define IRR_WC_FAULT_NAMES_PC 8u
#define IRR_WC_FAULT_NAMES_VC 6u

/** @brief Parse a canonical nonzero decimal serial (no sign/leading zero). */
static bool wc_fault_serial(const char *text, uint32_t *out)
{
    if (text == NULL || out == NULL || text[0] == '\0' || text[0] == '0')
        return false;
    uint64_t value = 0u;
    for (const char *p = text; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return false;
        value = value * 10u + (uint64_t)(*p - '0');
        if (value > UINT32_MAX) return false;
    }
    if (value == 0u) return false;
    *out = (uint32_t)value;
    return true;
}

/** @brief Test a code against the exact vocabulary for one source. */
static bool wc_fault_code_known(uint8_t source, const char *code, size_t len)
{
    const char *const *names = NULL;
    size_t count = 0u;
    if (source == IRR_OPERATION_FAULT_SOURCE_WC) {
        names = g_wc_fault_names;
        count = IRR_WC_FAULT_NAMES_WC;
    } else if (source == IRR_OPERATION_FAULT_SOURCE_PC) {
        names = g_pc_fault_names;
        count = IRR_WC_FAULT_NAMES_PC;
    } else if (source == IRR_OPERATION_FAULT_SOURCE_VC) {
        names = g_vc_fault_names;
        count = IRR_WC_FAULT_NAMES_VC;
    } else {
        return false;
    }
    for (size_t i = 0u; i < count; ++i) {
        if (strlen(names[i]) == len && memcmp(names[i], code, len) == 0)
            return true;
    }
    return false;
}

/** @brief Append one observed key to a bounded caller-owned array. */
static size_t wc_fault_add_key(irr_operation_fault_key_t *keys, size_t count,
    size_t cap, uint8_t source, uint32_t serial, const char *code)
{
    if (keys == NULL || code == NULL || count >= cap) return count;
    irr_operation_fault_key_t *key = &keys[count];
    memset(key, 0, sizeof(*key));
    key->source = source;
    key->serial = serial;
    size_t len = strlen(code);
    if (len == 0u || len > IRR_OPERATION_STORE_FAULT_CODE_MAX) return count;
    key->code_len = (uint8_t)len;
    memcpy(key->code, code, len);
    return count + 1u;
}

/** @brief True only when a stored ack's device is proven online and parseable. */
static bool wc_fault_device_online(const irr_wc_topology_t *topo,
    uint8_t source, uint32_t serial)
{
    if (source == IRR_OPERATION_FAULT_SOURCE_WC) return true;
    if (source == IRR_OPERATION_FAULT_SOURCE_PC) {
        uint8_t count = topo->pc_count;
        if (count > IRR_WC_MAX_PCS) count = IRR_WC_MAX_PCS;
        for (uint8_t i = 0u; i < count; ++i) {
            uint32_t candidate = 0u;
            if (topo->pcs[i].online &&
                wc_fault_serial(topo->pcs[i].serial, &candidate) &&
                candidate == serial) return true;
        }
        return false;
    }
    if (source == IRR_OPERATION_FAULT_SOURCE_VC) {
        uint8_t count = topo->net_vc_count;
        if (count > IRR_WC_MAX_VCS) count = IRR_WC_MAX_VCS;
        for (uint8_t i = 0u; i < count; ++i) {
            uint32_t candidate = 0u;
            if (topo->net_vcs[i].online &&
                wc_fault_serial(topo->net_vcs[i].serial, &candidate) &&
                candidate == serial) return true;
        }
        return false;
    }
    return false;
}

/*
 * Post-projection acknowledgement observation (WUI-24). Only evidence proven
 * valid is reported: WC faults from wc_faults and fault keys from PCs/VCs that
 * are online with a parseable nonzero serial (an empty list is valid absence).
 * Offline/unknown/malformed devices are never reported; their stored acks are
 * retained because absence cannot be proven. Pruning failures are swallowed so
 * /network never fails or changes; a failed durable write fences the store.
 */
static void wc_fault_observe(const irr_wc_topology_t *topo)
{
    if (topo == NULL || g_world_src.fault_ack_prune == NULL ||
        g_world_src.fault_ack_list == NULL) return;

    enum {
        RETAIN_MAX = IRR_WC_FAULT_NAMES_WC +
            IRR_WC_MAX_PCS * IRR_WC_FAULT_NAMES_PC +
            IRR_WC_MAX_VCS * IRR_WC_FAULT_NAMES_VC +
            IRR_OPERATION_STORE_FAULT_ACK_CAPACITY
    };
    irr_operation_fault_key_t retain[RETAIN_MAX];
    size_t retain_count = 0u;

    irr_operation_fault_ack_t stored[IRR_OPERATION_STORE_FAULT_ACK_CAPACITY];
    size_t stored_count = 0u;
    if (g_world_src.fault_ack_list(stored, IRR_OPERATION_STORE_FAULT_ACK_CAPACITY,
            &stored_count) != IRR_OPERATION_STORE_OK) return;
    if (stored_count > IRR_OPERATION_STORE_FAULT_ACK_CAPACITY)
        stored_count = IRR_OPERATION_STORE_FAULT_ACK_CAPACITY;

    const bool wc_faults[IRR_WC_FAULT_NAMES_WC] = {
        topo->wc_fault_rs485, topo->wc_fault_config_flash,
        topo->wc_fault_oled, topo->wc_fault_buzzer,
    };
    for (size_t i = 0u; i < IRR_WC_FAULT_NAMES_WC; ++i) {
        if (wc_faults[i]) {
            retain_count = wc_fault_add_key(retain, retain_count, RETAIN_MAX,
                IRR_OPERATION_FAULT_SOURCE_WC, 0u, g_wc_fault_names[i]);
        }
    }

    uint8_t pc_count = topo->pc_count;
    if (pc_count > IRR_WC_MAX_PCS) pc_count = IRR_WC_MAX_PCS;
    for (uint8_t i = 0u; i < pc_count; ++i) {
        const irr_wc_pc_t *pc = &topo->pcs[i];
        uint32_t serial = 0u;
        if (!pc->online || !wc_fault_serial(pc->serial, &serial)) continue;
        const bool faults[IRR_WC_FAULT_NAMES_PC] = {
            pc->fault_leak, pc->fault_config_storage, pc->fault_pump,
            pc->fault_valve, pc->fault_water_meter, pc->fault_rs485,
            pc->fault_flow, pc->fault_pressure_diff,
        };
        for (size_t j = 0u; j < IRR_WC_FAULT_NAMES_PC; ++j) {
            if (faults[j]) {
                retain_count = wc_fault_add_key(retain, retain_count, RETAIN_MAX,
                    IRR_OPERATION_FAULT_SOURCE_PC, serial, g_pc_fault_names[j]);
            }
        }
    }

    uint8_t vc_count = topo->net_vc_count;
    if (vc_count > IRR_WC_MAX_VCS) vc_count = IRR_WC_MAX_VCS;
    for (uint8_t i = 0u; i < vc_count; ++i) {
        const irr_wc_net_vc_t *vc = &topo->net_vcs[i];
        uint32_t serial = 0u;
        if (!vc->online || !wc_fault_serial(vc->serial, &serial)) continue;
        const bool faults[IRR_WC_FAULT_NAMES_VC] = {
            vc->fault_valve, vc->fault_pressure_sensor, vc->fault_temp_sensor,
            vc->fault_light_sensor, vc->fault_moisture_sensor,
            vc->fault_moisture_timeout,
        };
        for (size_t j = 0u; j < IRR_WC_FAULT_NAMES_VC; ++j) {
            if (faults[j]) {
                retain_count = wc_fault_add_key(retain, retain_count, RETAIN_MAX,
                    IRR_OPERATION_FAULT_SOURCE_VC, serial, g_vc_fault_names[j]);
            }
        }
    }

    /* Only the entries built above are valid current observations. Keys added
     * below merely retain acks for unqualifiable devices and must never be
     * reported as observed fault transitions. */
    const size_t observed_count = retain_count;

    /* Keep acks whose device we cannot currently qualify; only proven-online
     * devices may have their absent faults cleared. */
    for (size_t i = 0u; i < stored_count && retain_count < RETAIN_MAX; ++i) {
        if (!wc_fault_device_online(topo, stored[i].source, stored[i].serial)) {
            irr_operation_fault_key_t *key = &retain[retain_count++];
            memset(key, 0, sizeof(*key));
            key->source = stored[i].source;
            key->serial = stored[i].serial;
            key->code_len = stored[i].code_len;
            memcpy(key->code, stored[i].code, stored[i].code_len);
        }
    }

    if (g_world_src.fault_events != NULL)
        (void)g_world_src.fault_events(retain, observed_count);
    (void)g_world_src.fault_ack_prune(retain, retain_count);
}

/** @brief Handle GET /network. */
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

    /* Observe acknowledgements after a successful projection. This never
     * alters or fails the response; unknown evidence is simply not pruned. */
    wc_fault_observe(&topo);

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

    const bool wc_faults[IRR_WC_FAULT_NAMES_WC] = {
        topo.wc_fault_rs485, topo.wc_fault_config_flash,
        topo.wc_fault_oled, topo.wc_fault_buzzer,
    };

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
    irr_json_w_key(&w, "wc_faults");
    w_str_array(&w, g_wc_fault_names, wc_faults, IRR_WC_FAULT_NAMES_WC);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "stats");
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "crc_errors");
    irr_json_w_uint(&w, topo.crc_errors);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "retries");
    irr_json_w_uint(&w, topo.retries);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "last_valid_response_age_us");
    if (topo.last_valid_response_age_us < 0) {
        irr_json_w_null(&w);
    } else {
        irr_json_w_int(&w, topo.last_valid_response_age_us);
    }
    irr_json_w_obj_end(&w);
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
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "fault_flags");
        {
            const bool f[IRR_WC_FAULT_NAMES_PC] = {
                topo.pcs[i].fault_leak, topo.pcs[i].fault_config_storage,
                topo.pcs[i].fault_pump, topo.pcs[i].fault_valve,
                topo.pcs[i].fault_water_meter, topo.pcs[i].fault_rs485,
                topo.pcs[i].fault_flow, topo.pcs[i].fault_pressure_diff,
            };
            w_str_array(&w, g_pc_fault_names, f, IRR_WC_FAULT_NAMES_PC);
        }
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "flow_ml_min");
        w_int_or_null(&w, topo.pcs[i].flow_ml_min, topo.pcs[i].flow_valid);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "delivered_ml");
        irr_json_w_int(&w, topo.pcs[i].delivered_ml);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "active_pump");
        irr_json_w_uint(&w, topo.pcs[i].active_pump);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "pump_cycles");
        irr_json_w_uint(&w, topo.pcs[i].pump_cycles);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "pump_runtime_s");
        irr_json_w_uint(&w, topo.pcs[i].pump_runtime_s);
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
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "fault_flags");
        {
            const bool f[IRR_WC_FAULT_NAMES_VC] = {
                topo.net_vcs[i].fault_valve, topo.net_vcs[i].fault_pressure_sensor,
                topo.net_vcs[i].fault_temp_sensor, topo.net_vcs[i].fault_light_sensor,
                topo.net_vcs[i].fault_moisture_sensor, topo.net_vcs[i].fault_moisture_timeout,
            };
            w_str_array(&w, g_vc_fault_names, f, IRR_WC_FAULT_NAMES_VC);
        }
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

/** @brief Wire token for an acknowledgement source. */
static const char *fault_ack_source_name(uint8_t source)
{
    switch (source) {
    case IRR_OPERATION_FAULT_SOURCE_WC: return "wc";
    case IRR_OPERATION_FAULT_SOURCE_PC: return "pc";
    case IRR_OPERATION_FAULT_SOURCE_VC: return "vc";
    case IRR_OPERATION_FAULT_SOURCE_OWNER: return "owner";
    default: return "";
    }
}

/** @brief Wire token for a canonical event type. */
static const char *event_type_name(uint8_t event_type)
{
    switch (event_type) {
    case IRR_OPERATION_EVENT_FAULT_RAISED: return "fault_raised";
    case IRR_OPERATION_EVENT_FAULT_CLEARED: return "fault_cleared";
    case IRR_OPERATION_EVENT_FAULT_ACKNOWLEDGED: return "fault_acknowledged";
    case IRR_OPERATION_EVENT_OPERATION_ADMITTED: return "operation_admitted";
    case IRR_OPERATION_EVENT_OPERATION_STARTED: return "operation_started";
    case IRR_OPERATION_EVENT_OPERATION_TERMINAL: return "operation_terminal";
    case IRR_OPERATION_EVENT_CONFIG_COMMITTED: return "config_committed";
    case IRR_OPERATION_EVENT_CONFIG_RESET: return "config_reset";
    default: return "";
    }
}

/** @brief Wire token describing what a present event link identifies. */
static const char *event_link_kind(uint8_t event_type)
{
    switch (event_type) {
    case IRR_OPERATION_EVENT_OPERATION_ADMITTED:
    case IRR_OPERATION_EVENT_OPERATION_STARTED:
    case IRR_OPERATION_EVENT_OPERATION_TERMINAL:
        return "operation";
    case IRR_OPERATION_EVENT_CONFIG_COMMITTED:
    case IRR_OPERATION_EVENT_CONFIG_RESET:
        return "revision";
    default:
        return NULL;
    }
}

/** @brief Wire token for a canonical severity. */
static const char *event_severity_name(uint8_t severity)
{
    switch (severity) {
    case IRR_OPERATION_EVENT_SEVERITY_UNKNOWN: return "unknown";
    case IRR_OPERATION_EVENT_SEVERITY_INFO: return "info";
    case IRR_OPERATION_EVENT_SEVERITY_WARNING: return "warning";
    case IRR_OPERATION_EVENT_SEVERITY_ERROR: return "error";
    case IRR_OPERATION_EVENT_SEVERITY_CRITICAL: return "critical";
    default: return "";
    }
}

/**
 * @brief Strictly parse GET /history/events query parameters.
 *
 * Only "limit" and "cursor" are accepted, each at most once. Values must be
 * non-empty unsigned decimals; limit must be 1..32. Signed, fractional,
 * overflow and duplicate/unknown parameters are rejected.
 */
static bool history_events_query(const irr_http_request_t *req, bool *have_limit,
                                 size_t *limit, bool *have_cursor,
                                 uint64_t *cursor)
{
    *have_limit = false;
    *limit = 32u;
    *have_cursor = false;
    *cursor = 0u;
    const char *q = req->query;
    bool seen_limit = false, seen_cursor = false;
    while (q != NULL && *q != '\0') {
        const char *amp = strchr(q, '&');
        size_t seg_len = amp != NULL ? (size_t)(amp - q) : strlen(q);
        if (seg_len == 0u) return false;
        const char *eq = memchr(q, '=', seg_len);
        size_t key_len = eq != NULL ? (size_t)(eq - q) : seg_len;
        size_t value_len = eq != NULL ? seg_len - key_len - 1u : 0u;
        const char *value = eq != NULL ? eq + 1 : "";
        if (key_len == 5u && memcmp(q, "limit", 5u) == 0) {
            if (seen_limit) return false;
            seen_limit = true;
            uint64_t parsed = 0u;
            if (!query_decimal_u64(value, value_len, &parsed) ||
                parsed < 1u || parsed > 32u) return false;
            *limit = (size_t)parsed;
            *have_limit = true;
        } else if (key_len == 6u && memcmp(q, "cursor", 6u) == 0) {
            if (seen_cursor) return false;
            seen_cursor = true;
            if (!query_decimal_u64(value, value_len, cursor)) return false;
            *have_cursor = true;
        } else {
            return false;
        }
        if (amp == NULL) break;
        q = amp + 1;
    }
    return true;
}

/** @brief Handle GET /history/events (bounded read-only canonical timeline). */
static void handle_history_events(const irr_http_request_t *req,
                                  irr_http_response_t *resp)
{
    if (g_world_src.fault_event_list == NULL) {
        service_unavailable(resp);
        return;
    }
    bool have_limit = false, have_cursor = false;
    size_t limit = 32u;
    uint64_t cursor = 0u;
    if (!history_events_query(req, &have_limit, &limit, &have_cursor, &cursor)) {
        bad_request(resp);
        return;
    }
    (void)have_limit;
    irr_operation_store_event_t events[32];
    size_t count = 0u, retained = 0u;
    uint64_t next_cursor = 0u;
    bool truncated = false;
    if (g_world_src.fault_event_list(have_cursor, cursor, limit, events,
            sizeof(events) / sizeof(events[0]), &count, &next_cursor, &retained,
            &truncated) != IRR_OPERATION_STORE_OK) {
        service_unavailable(resp);
        return;
    }
    if (count > sizeof(events) / sizeof(events[0]))
        count = sizeof(events) / sizeof(events[0]);

    char buf[16384];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "entries");
    irr_json_w_array_begin(&w);
    for (size_t i = 0u; i < count; ++i) {
        const irr_operation_store_event_t *event = &events[i];
        if (i != 0u) irr_json_w_comma(&w);
        char event_id[24];
        snprintf(event_id, sizeof(event_id), "%" PRIu64, event->event_id);
        char code[IRR_OPERATION_STORE_EVENT_CODE_MAX + 1u];
        memcpy(code, event->code, event->code_len);
        code[event->code_len] = '\0';
        char time_text[24];
        snprintf(time_text, sizeof(time_text), "%" PRId64, (int64_t)event->time_us);
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "event_id");
        irr_json_w_string(&w, event_id);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "event_type");
        irr_json_w_string(&w, event_type_name(event->event_type));
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "severity");
        irr_json_w_string(&w, event_severity_name(event->severity));
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "source");
        irr_json_w_string(&w, fault_ack_source_name(event->source));
        irr_json_w_comma(&w);
        if (event->source != IRR_OPERATION_FAULT_SOURCE_WC &&
            event->source != IRR_OPERATION_FAULT_SOURCE_OWNER) {
            char serial_text[16];
            snprintf(serial_text, sizeof(serial_text), "%" PRIu32, event->serial);
            irr_json_w_key(&w, "serial");
            irr_json_w_string(&w, serial_text);
            irr_json_w_comma(&w);
        }
        irr_json_w_key(&w, "code");
        irr_json_w_string(&w, code);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "time_us");
        irr_json_w_string(&w, time_text);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "link");
        if (event->link != 0u) {
            char link_text[24];
            snprintf(link_text, sizeof(link_text), "%" PRIu64, event->link);
            irr_json_w_string(&w, link_text);
        } else {
            irr_json_w_null(&w);
        }
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "link_kind");
        const char *link_kind = event->link != 0u ? event_link_kind(event->event_type) : NULL;
        if (link_kind != NULL) {
            irr_json_w_string(&w, link_kind);
        } else {
            irr_json_w_null(&w);
        }
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "volume_ul");
        if (event->volume_known) {
            char volume_text[24];
            snprintf(volume_text, sizeof(volume_text), "%" PRIu64,
                     event->volume_ul);
            irr_json_w_string(&w, volume_text);
        } else {
            irr_json_w_null(&w);
        }
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "volume_basis");
        if (event->volume_known) {
            irr_json_w_string(&w, "common_meter");
        } else {
            irr_json_w_null(&w);
        }
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "time_basis");
        irr_json_w_string(&w, "owner_monotonic_us_not_utc");
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "next_cursor");
    if (next_cursor != 0u) {
        char next_text[24];
        snprintf(next_text, sizeof(next_text), "%" PRIu64, next_cursor);
        irr_json_w_string(&w, next_text);
    } else {
        irr_json_w_null(&w);
    }
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "retained");
    irr_json_w_int(&w, (int64_t)retained);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "truncated");
    irr_json_w_bool(&w, truncated);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "complete");
    irr_json_w_bool(&w, false);
    irr_json_w_obj_end(&w);
    if (w.overflow) {
        internal_error(resp);
        return;
    }
    respond_json_body(resp, 200, &w);
}

/**
 * @brief Strict canonical non-negative owner-monotonic decimal.
 *
 * Rejects empty, sign, whitespace, leading zeroes and values above INT64_MAX.
 */
static bool canonical_owner_time(const char *s, size_t len, int64_t *out)
{
    if (s == NULL || out == NULL || len == 0u) return false;
    if (s[0] == '0') {
        if (len != 1u) return false;
        *out = 0;
        return true;
    }
    if (s[0] < '1' || s[0] > '9') return false;
    uint64_t value = 0u;
    for (size_t i = 0u; i < len; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        uint64_t digit = (uint64_t)(s[i] - '0');
        if (value > ((uint64_t)INT64_MAX - digit) / 10u) return false;
        value = value * 10u + digit;
    }
    *out = (int64_t)value;
    return true;
}

/**
 * @brief Strictly parse GET /history/usage/canonical query parameters.
 *
 * Only optional "start" and "end" are accepted, each at most once. Values are
 * canonical non-negative int64 owner-monotonic instants; start must not exceed
 * end. Unknown, duplicate, empty, signed, fractional, leading-zero and
 * overflowing values are rejected.
 */
static bool canonical_usage_query(const irr_http_request_t *req,
                                  bool *have_start, int64_t *start,
                                  bool *have_end, int64_t *end)
{
    *have_start = false;
    *have_end = false;
    *start = 0;
    *end = 0;
    if (req->body_len != 0u || req->body_too_large) return false;
    const char *q = req->query;
    while (*q != '\0') {
        const char *amp = strchr(q, '&');
        size_t seg_len = amp != NULL ? (size_t)(amp - q) : strlen(q);
        if (seg_len == 0u || (amp != NULL && amp[1] == '\0')) return false;
        const char *eq = memchr(q, '=', seg_len);
        size_t key_len = eq != NULL ? (size_t)(eq - q) : seg_len;
        size_t value_len = eq != NULL ? seg_len - key_len - 1u : 0u;
        const char *value = eq != NULL ? eq + 1 : "";
        if (key_len == 5u && memcmp(q, "start", 5u) == 0) {
            if (*have_start || !canonical_owner_time(value, value_len, start))
                return false;
            *have_start = true;
        } else if (key_len == 3u && memcmp(q, "end", 3u) == 0) {
            if (*have_end || !canonical_owner_time(value, value_len, end))
                return false;
            *have_end = true;
        } else {
            return false;
        }
        if (amp == NULL) break;
        q = amp + 1;
    }
    return !(*have_start && *have_end && *start > *end);
}

/**
 * @brief Handle GET /history/usage/canonical (retained terminal-event usage).
 *
 * Scans only the bounded retained canonical-event ring. Terminal events are
 * selected by their committed owner-monotonic finished instant in [start,end),
 * deduped by operation-id link (newest retained terminal wins), and their known
 * common-meter volumes are summed with overflow detection. Volume classes are
 * explicit: qualified counter includes known zeroes, zero_operations is the
 * known-zero subset, and unknown_operations is disjoint from qualified.
 * Never mixes scalar watering samples and never claims total consumption.
 */
static void handle_history_usage_canonical(const irr_http_request_t *req,
                                           irr_http_response_t *resp)
{
    if (g_world_src.fault_event_list == NULL) {
        service_unavailable(resp);
        return;
    }
    bool have_start = false, have_end = false;
    int64_t start = 0, end = 0;
    if (!canonical_usage_query(req, &have_start, &start, &have_end, &end)) {
        bad_request(resp);
        return;
    }

    irr_operation_store_event_t events[IRR_OPERATION_STORE_EVENT_CAPACITY];
    size_t count = 0u, retained = 0u;
    uint64_t next_cursor = 0u;
    bool truncated = false;
    if (g_world_src.fault_event_list(false, 0u,
            IRR_OPERATION_STORE_EVENT_CAPACITY, events,
            sizeof(events) / sizeof(events[0]), &count, &next_cursor, &retained,
            &truncated) != IRR_OPERATION_STORE_OK) {
        service_unavailable(resp);
        return;
    }
    if (count > sizeof(events) / sizeof(events[0]))
        count = sizeof(events) / sizeof(events[0]);

    uint64_t seen[IRR_OPERATION_STORE_EVENT_CAPACITY];
    size_t seen_count = 0u;
    uint64_t volume = 0u;
    uint32_t qualified = 0u, zero = 0u, unknown = 0u;
    for (size_t i = 0u; i < count; ++i) {
        const irr_operation_store_event_t *event = &events[i];
        if (event->event_type != IRR_OPERATION_EVENT_OPERATION_TERMINAL ||
            event->link == 0u)
            continue;
        if (have_start && event->time_us < start) continue;
        if (have_end && event->time_us >= end) continue;
        bool duplicate = false;
        for (size_t j = 0u; j < seen_count; ++j) {
            if (seen[j] == event->link) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        if (seen_count < sizeof(seen) / sizeof(seen[0]))
            seen[seen_count++] = event->link;
        if (!event->volume_known) {
            unknown++;
            continue;
        }
        qualified++;
        if (event->volume_ul == 0u) zero++;
        if (volume > UINT64_MAX - event->volume_ul) {
            internal_error(resp);
            return;
        }
        volume += event->volume_ul;
    }

    char buf[1024];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "volume_ul");
    char volume_text[24];
    snprintf(volume_text, sizeof(volume_text), "%" PRIu64, volume);
    irr_json_w_string(&w, volume_text);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "qualified_operations");
    irr_json_w_uint(&w, qualified);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "zero_operations");
    irr_json_w_uint(&w, zero);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "unknown_operations");
    irr_json_w_uint(&w, unknown);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "retained_events");
    irr_json_w_uint(&w, (uint32_t)retained);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "truncated");
    irr_json_w_bool(&w, truncated);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "complete");
    irr_json_w_bool(&w, false);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "time_basis");
    irr_json_w_string(&w, "owner_monotonic_us_not_utc");
    irr_json_w_obj_end(&w);
    if (w.overflow) {
        internal_error(resp);
        return;
    }
    respond_json_body(resp, 200, &w);
}

/** @brief Handle GET /diagnostics/fault-acks. */
static void handle_fault_acks_get(const irr_http_request_t *req,
                                  irr_http_response_t *resp)
{
    (void)req;
    if (g_world_src.fault_ack_list == NULL) {
        service_unavailable(resp);
        return;
    }
    irr_operation_fault_ack_t acks[IRR_OPERATION_STORE_FAULT_ACK_CAPACITY];
    size_t count = 0u;
    if (g_world_src.fault_ack_list(acks, IRR_OPERATION_STORE_FAULT_ACK_CAPACITY,
            &count) != IRR_OPERATION_STORE_OK) {
        service_unavailable(resp);
        return;
    }
    if (count > IRR_OPERATION_STORE_FAULT_ACK_CAPACITY)
        count = IRR_OPERATION_STORE_FAULT_ACK_CAPACITY;

    char buf[4096];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "acks");
    irr_json_w_array_begin(&w);
    for (size_t i = 0u; i < count; ++i) {
        if (i != 0u) irr_json_w_comma(&w);
        char code[IRR_OPERATION_STORE_FAULT_CODE_MAX + 1u];
        memcpy(code, acks[i].code, acks[i].code_len);
        code[acks[i].code_len] = '\0';
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "source");
        irr_json_w_string(&w, fault_ack_source_name(acks[i].source));
        irr_json_w_comma(&w);
        /* WC faults carry no device identity; omit serial rather than send 0. */
        if (acks[i].source != 0u) {
            char serial_text[16];
            snprintf(serial_text, sizeof(serial_text), "%" PRIu32, acks[i].serial);
            irr_json_w_key(&w, "serial");
            irr_json_w_string(&w, serial_text);
            irr_json_w_comma(&w);
        }
        irr_json_w_key(&w, "code");
        irr_json_w_string(&w, code);
        irr_json_w_comma(&w);
        { char acked_text[24];
          snprintf(acked_text, sizeof(acked_text), "%" PRId64, (int64_t)acks[i].acked_us);
          irr_json_w_key(&w, "acked_us");
          irr_json_w_string(&w, acked_text); }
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

/**
 * @brief Strictly parse {"source":...,"serial":...,"code":...}.
 *
 * Rejects unknown/duplicate/missing fields, escapes, non-ASCII bytes, leading
 * zeros, wrong serial presence and codes outside the exact source vocabulary.
 */
static bool parse_fault_ack_body(const irr_http_request_t *req, uint8_t *source,
                                 uint32_t *serial, char *code, size_t code_cap)
{
    if (req->body_len == 0u || req->body_len > 256u) return false;
    for (size_t i = 0u; i < req->body_len; ++i) {
        unsigned char c = req->body[i];
        if (c == '\\' || c >= 0x80u ||
            (c < 0x20u && c != '\t' && c != '\r' && c != '\n')) return false;
    }
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    char source_text[8] = {0};
    char serial_text[24] = {0};
    bool have_source = false, have_serial = false, have_code = false;
    unsigned seen = 0u;
    if (!irr_json_begin_object(&r)) return false;
    char key[16];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        unsigned bit;
        if (strcmp(key, "source") == 0) bit = 1u;
        else if (strcmp(key, "serial") == 0) bit = 2u;
        else if (strcmp(key, "code") == 0) bit = 4u;
        else return false;
        if ((seen & bit) != 0u) return false;
        seen |= bit;
        if (bit == 1u) {
            if (!irr_json_read_string(&r, source_text, sizeof(source_text)))
                return false;
            have_source = true;
        } else if (bit == 2u) {
            if (!irr_json_read_string(&r, serial_text, sizeof(serial_text)))
                return false;
            have_serial = true;
        } else {
            if (!irr_json_read_string(&r, code, code_cap)) return false;
            have_code = true;
        }
    }
    if (irr_json_reader_status(&r) != IRR_JSON_R_OK || !irr_json_end_object(&r) ||
        !have_source || !have_code) return false;
    if (strcmp(source_text, "wc") == 0) *source = IRR_OPERATION_FAULT_SOURCE_WC;
    else if (strcmp(source_text, "pc") == 0) *source = IRR_OPERATION_FAULT_SOURCE_PC;
    else if (strcmp(source_text, "vc") == 0) *source = IRR_OPERATION_FAULT_SOURCE_VC;
    else return false;
    size_t code_len = strlen(code);
    if (code_len == 0u || code_len > IRR_OPERATION_STORE_FAULT_CODE_MAX)
        return false;
    if (*source == IRR_OPERATION_FAULT_SOURCE_WC) {
        if (have_serial) return false;
        *serial = 0u;
    } else {
        if (!have_serial || !wc_fault_serial(serial_text, serial)) return false;
    }
    return wc_fault_code_known(*source, code, code_len);
}

/**
 * @brief Handle POST /diagnostics/fault-acks/ack.
 *
 * Informational acknowledgement only: a 200 means the exact key was durably
 * appended, not that any fault/readiness/safety state changed. Acknowledging a
 * fault that is not currently present is accepted; the next valid observation
 * prunes it. WC must omit serial; PC/VC must supply a nonzero canonical serial.
 */
static void handle_fault_acks_ack(const irr_http_request_t *req,
                                  irr_http_response_t *resp)
{
    if (g_world_src.fault_ack == NULL) {
        service_unavailable(resp);
        return;
    }
    uint8_t source = 0u;
    uint32_t serial = 0u;
    char code[IRR_OPERATION_STORE_FAULT_CODE_MAX + 1u];
    if (!parse_fault_ack_body(req, &source, &serial, code, sizeof(code))) {
        bad_request(resp);
        return;
    }
    irr_operation_store_status_t status = g_world_src.fault_ack(source, serial,
        code, strlen(code));
    if (status == IRR_OPERATION_STORE_OK) {
        /* Return the durable ack time when it can be read back; the ack itself
         * already succeeded, so a failed list read must not fail the request. */
        irr_operation_fault_ack_t acks[IRR_OPERATION_STORE_FAULT_ACK_CAPACITY];
        size_t count = 0u;
        char body[96];
        int n = -1;
        if (g_world_src.fault_ack_list != NULL &&
            g_world_src.fault_ack_list(acks, IRR_OPERATION_STORE_FAULT_ACK_CAPACITY,
                                       &count) == IRR_OPERATION_STORE_OK) {
            if (count > IRR_OPERATION_STORE_FAULT_ACK_CAPACITY)
                count = IRR_OPERATION_STORE_FAULT_ACK_CAPACITY;
            for (size_t i = 0u; i < count; ++i) {
                if (acks[i].source == source && acks[i].serial == serial &&
                    acks[i].code_len == strlen(code) &&
                    memcmp(acks[i].code, code, strlen(code)) == 0) {
                    n = snprintf(body, sizeof(body),
                                 "{\"ok\":true,\"acked_us\":\"%" PRId64 "\"}",
                                 (int64_t)acks[i].acked_us);
                    break;
                }
            }
        }
        if (n < 0 || (size_t)n >= sizeof(body)) {
            memcpy(body, "{\"ok\":true}", 11u);
            n = 11;
        }
        irr_http_respond_json(resp, 200, body, (size_t)n);
    } else if (status == IRR_OPERATION_STORE_ERR_ARGUMENT) {
        bad_request(resp);
    } else {
        service_unavailable(resp);
    }
}

/* ---- WUI-13 per-sensor soil calibration -------------------------------- */

/** @brief Parse a canonical unsigned decimal (no sign or leading zero). */
static bool soil_parse_u32(const char *text, uint32_t *out, bool allow_zero)
{
    if (text == NULL || out == NULL || text[0] == '\0') return false;
    if (text[0] == '0' && text[1] != '\0') return false;
    uint64_t value = 0u;
    for (const char *p = text; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return false;
        value = value * 10u + (uint64_t)(*p - '0');
        if (value > UINT32_MAX) return false;
    }
    if (!allow_zero && value == 0u) return false;
    *out = (uint32_t)value;
    return true;
}

/** @brief Parse a canonical signed decimal (optional '-', no leading zero). */
static bool soil_parse_i32(const char *text, int32_t *out)
{
    if (text == NULL || out == NULL || text[0] == '\0') return false;
    bool negative = false;
    const char *p = text;
    if (*p == '-') {
        negative = true;
        ++p;
    } else if (*p == '+') {
        return false;
    }
    if (*p == '\0') return false;
    if (*p == '0' && p[1] != '\0') return false;
    if (negative && p[0] == '0') return false; /* reject noncanonical "-0" */
    uint64_t value = 0u;
    for (; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return false;
        value = value * 10u + (uint64_t)(*p - '0');
        if (value > 2147483648ULL) return false;
    }
    if (negative)
        *out = value == 2147483648ULL ? INT32_MIN : -(int32_t)value;
    else {
        if (value > (uint64_t)INT32_MAX) return false;
        *out = (int32_t)value;
    }
    return true;
}

/**
 * @brief Strictly parse the soil-calibration POST body.
 *
 * All five fields are required, exactly once, as decimal strings. Unknown,
 * duplicate, missing, escaped, non-ASCII and non-string values are rejected.
 * Values are range-checked before they reach the durable store.
 */
static bool parse_soil_calibration_body(const irr_http_request_t *req,
    uint32_t *sensor_serial, uint16_t *dry_permille, uint16_t *wet_permille,
    uint16_t *gain_permille, int32_t *offset_permille)
{
    if (req->body_len == 0u || req->body_len > 256u) return false;
    for (size_t i = 0u; i < req->body_len; ++i) {
        unsigned char c = req->body[i];
        if (c == '\\' || c >= 0x80u ||
            (c < 0x20u && c != '\t' && c != '\r' && c != '\n')) return false;
    }
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    char sensor_text[16] = {0};
    char dry_text[16] = {0};
    char wet_text[16] = {0};
    char gain_text[16] = {0};
    char offset_text[16] = {0};
    unsigned seen = 0u;
    if (!irr_json_begin_object(&r)) return false;
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        unsigned bit;
        char *dst;
        if (strcmp(key, "sensor_serial") == 0) {
            bit = 1u; dst = sensor_text;
        } else if (strcmp(key, "dry_permille") == 0) {
            bit = 2u; dst = dry_text;
        } else if (strcmp(key, "wet_permille") == 0) {
            bit = 4u; dst = wet_text;
        } else if (strcmp(key, "gain_permille") == 0) {
            bit = 8u; dst = gain_text;
        } else if (strcmp(key, "offset_permille") == 0) {
            bit = 16u; dst = offset_text;
        } else {
            return false;
        }
        if ((seen & bit) != 0u) return false;
        seen |= bit;
        if (!irr_json_read_string(&r, dst, 16)) return false;
    }
    if (irr_json_reader_status(&r) != IRR_JSON_R_OK || !irr_json_end_object(&r) ||
        seen != 31u)
        return false;

    uint32_t sensor = 0u, dry = 0u, wet = 0u, gain = 0u;
    int32_t offset = 0;
    if (!soil_parse_u32(sensor_text, &sensor, false) ||
        !soil_parse_u32(dry_text, &dry, true) ||
        !soil_parse_u32(wet_text, &wet, true) ||
        !soil_parse_u32(gain_text, &gain, true) ||
        !soil_parse_i32(offset_text, &offset))
        return false;
    if (dry > IRR_OPERATION_CALIBRATION_PERMILLE_MAX ||
        wet > IRR_OPERATION_CALIBRATION_PERMILLE_MAX || dry >= wet ||
        gain < IRR_OPERATION_CALIBRATION_GAIN_MIN ||
        gain > IRR_OPERATION_CALIBRATION_GAIN_MAX ||
        offset < IRR_OPERATION_CALIBRATION_OFFSET_MIN ||
        offset > IRR_OPERATION_CALIBRATION_OFFSET_MAX)
        return false;
    *sensor_serial = sensor;
    *dry_permille = (uint16_t)dry;
    *wet_permille = (uint16_t)wet;
    *gain_permille = (uint16_t)gain;
    *offset_permille = offset;
    return true;
}

/**
 * @brief Handle POST /config/soil-calibrations.
 *
 * A 200 means the owner durably captured the record (or returned an existing
 * identical revision with no new append). The record is operator-entered
 * evidence, never a claim of device readback or moisture authority. The exact
 * serial must first be qualified by the world source as a known soil sensor;
 * unknown/foreign identities are rejected without an append.
 */
static void handle_soil_calibrations_post(const irr_http_request_t *req,
                                          irr_http_response_t *resp)
{
    uint32_t sensor_serial = 0u;
    uint16_t dry = 0u, wet = 0u, gain = 0u;
    int32_t offset = 0;
    if (!parse_soil_calibration_body(req, &sensor_serial, &dry, &wet, &gain,
                                     &offset)) {
        bad_request(resp);
        return;
    }
    if (g_world_src.soil_calibration_capture == NULL ||
        g_world_src.soil_sensor_known == NULL) {
        service_unavailable(resp);
        return;
    }
    /* Capture is an operator reference for an own-VC soil sensor, never an
     * unqualified serial claim. Reject unknown/foreign identities before any
     * durable append so the calibration table and revision stay untouched. */
    if (!g_world_src.soil_sensor_known(g_world_src.soil_sensor_ctx,
                                       sensor_serial)) {
        const char *body = "{\"error\":\"unknown_soil_sensor\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    irr_operation_calibration_t record;
    memset(&record, 0, sizeof(record));
    bool unchanged = false;
    irr_operation_store_status_t status = g_world_src.soil_calibration_capture(
        sensor_serial, dry, wet, gain, offset, &record, &unchanged);
    if (status == IRR_OPERATION_STORE_OK ||
        status == IRR_OPERATION_STORE_DUPLICATE) {
        char body[160];
        int n = snprintf(body, sizeof(body),
            "{\"sensor_serial\":\"%" PRIu32 "\",\"revision\":\"%" PRIu32 "\"%s}",
            record.sensor_serial, record.revision,
            unchanged ? ",\"unchanged\":true" : "");
        if (n < 0 || (size_t)n >= sizeof(body)) {
            internal_error(resp);
            return;
        }
        irr_http_respond_json(resp, 200, body, (size_t)n);
    } else if (status == IRR_OPERATION_STORE_ERR_ARGUMENT) {
        bad_request(resp);
    } else {
        service_unavailable(resp);
    }
}

/** @brief Handle GET /config/soil-calibrations (pure bounded listing). */
static void handle_soil_calibrations_get(const irr_http_request_t *req,
                                         irr_http_response_t *resp)
{
    (void)req;
    if (g_world_src.soil_calibration_list == NULL) {
        service_unavailable(resp);
        return;
    }
    irr_operation_calibration_t records[IRR_OPERATION_STORE_CALIBRATION_CAPACITY];
    size_t count = 0u;
    if (g_world_src.soil_calibration_list(records,
            IRR_OPERATION_STORE_CALIBRATION_CAPACITY, &count) !=
        IRR_OPERATION_STORE_OK) {
        service_unavailable(resp);
        return;
    }
    if (count > IRR_OPERATION_STORE_CALIBRATION_CAPACITY)
        count = IRR_OPERATION_STORE_CALIBRATION_CAPACITY;

    char buf[4096];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "calibrations");
    irr_json_w_array_begin(&w);
    for (size_t i = 0u; i < count; ++i) {
        char serial_text[16];
        char revision_text[16];
        char captured_text[24];
        if (i != 0u) irr_json_w_comma(&w);
        snprintf(serial_text, sizeof(serial_text), "%" PRIu32,
                 records[i].sensor_serial);
        snprintf(revision_text, sizeof(revision_text), "%" PRIu32,
                 records[i].revision);
        snprintf(captured_text, sizeof(captured_text), "%" PRId64,
                 (int64_t)records[i].captured_us);
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "sensor_serial");
        irr_json_w_string(&w, serial_text);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "dry_permille");
        irr_json_w_uint(&w, records[i].dry_permille);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "wet_permille");
        irr_json_w_uint(&w, records[i].wet_permille);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "gain_permille");
        irr_json_w_uint(&w, records[i].gain_permille);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "offset_permille");
        irr_json_w_int(&w, records[i].offset_permille);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "revision");
        irr_json_w_string(&w, revision_text);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "captured_us");
        irr_json_w_string(&w, captured_text);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "source");
        irr_json_w_string(&w, "operator");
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

/** @brief Map a coordinator run status to its string token. */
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

/** @brief Handle POST /check-runs. */
static void handle_checkrun_start(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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
    /* COMM_LOAD is evaluated from the real wire-budget model for the 32-VC /
     * 115200 8N1 worst case and recorded with its numeric evidence. */
    for (uint32_t i = 0; i < n; i++) {
        if (ids[i] == IRR_CCU_CHECK_COMM_LOAD) {
            (void)irr_ccu_checkrun_run_comm_load(115200u, 32u);
            break;
        }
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

/** @brief Handle GET /check-runs. */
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
        uint32_t poll_us = 0, lease_us = 0, util = 0;
        irr_ccu_checkrun_result_metrics(i, &poll_us, &lease_us, &util);
        if (poll_us != 0u || lease_us != 0u) {
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "poll_cycle_us");
            irr_json_w_uint(&w, poll_us);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "lease_us");
            irr_json_w_uint(&w, lease_us);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "utilization_permille");
            irr_json_w_uint(&w, util);
        }
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

/** @brief Handle POST /check-runs/cancel. */
static void handle_checkrun_cancel(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    if (!irr_ccu_checkrun_cancel()) {
        irr_http_respond_json(resp, 409, "{\"error\":\"busy\"}", 17);
        return;
    }
    irr_http_respond_json(resp, 200, "{\"status\":\"cancelled\"}", 22);
}

/* Declared telemetry ranges. Rolling ranges are computed from an end anchor;
 * calendar ranges are computed from the controller's valid local clock and a
 * fixed offset (no DST) and require that clock to be usable. */
typedef struct {
    const char *id;
    int64_t seconds;
    bool rolling;
    bool supported;
    const char *requires;
} wc_telemetry_range_t;

static const wc_telemetry_range_t g_telemetry_ranges[] = {
    {"rolling_300s", 300, true, true, NULL},
    {"rolling_3600s", 3600, true, true, NULL},
    {"rolling_86400s", 86400, true, true, NULL},
    {"rolling_604800s", 604800, true, true, NULL},
    {"calendar_day", 0, false, true, "valid_controller_clock"},
    {"calendar_week", 0, false, true, "valid_controller_clock"},
    {"calendar_month", 0, false, true, "valid_controller_clock"},
    {"calendar_year", 0, false, true, "valid_controller_clock"},
};
#define WC_TELEMETRY_RANGE_COUNT \
    (sizeof(g_telemetry_ranges) / sizeof(g_telemetry_ranges[0]))

/** @brief Find a declared telemetry range by token, or NULL. */
static const wc_telemetry_range_t *find_telemetry_range(const char *id)
{
    for (size_t i = 0; i < WC_TELEMETRY_RANGE_COUNT; i++) {
        if (strcmp(g_telemetry_ranges[i].id, id) == 0) {
            return &g_telemetry_ranges[i];
        }
    }
    return NULL;
}

/** @brief Bucket quality token derived from valid and gap counts. */
static const char *bucket_quality(uint32_t count, uint32_t gaps)
{
    if (count > 0u && gaps > 0u) {
        return "partial";
    }
    if (count > 0u) {
        return "measured";
    }
    if (gaps > 0u) {
        return "gap_only";
    }
    return "empty";
}

/** @brief Local civil boundaries for a calendar telemetry range. */
typedef struct {
    const char *range_id;  /**< Declared range token. */
    int64_t start_utc;     /**< Half-open UTC query start. */
    int64_t end_utc;       /**< Half-open UTC query end. */
    int64_t local_start;   /**< Civil epoch seconds in the fixed offset. */
    int64_t local_end;     /**< Civil epoch seconds in the fixed offset. */
    int16_t utc_offset_min; /**< Fixed controller local offset (no DST). */
} wc_calendar_bounds_t;

/** @brief Civil epoch seconds for a date at local midnight. */
static int64_t civil_midnight_epoch(int year, int month, int day)
{
    irr_calendar_t c = {0};
    c.year = (uint16_t)year;
    c.month = (uint8_t)month;
    c.day = (uint8_t)day;
    c.valid = true;
    return irr_calendar_to_epoch(&c);
}

/**
 * @brief Derive calendar range boundaries from a validated clock snapshot.
 *
 * Day is local today 00:00, week is local Monday 00:00 (day-count weekday,
 * not locale), month/year are the first local day. The end is the clock's
 * local civil time clamped to the next period boundary. Both civil boundaries
 * are shifted by the fixed offset to obtain UTC sample-query seconds.
 *
 * @return false when the snapshot lacks a usable local calendar.
 */
static bool calendar_range_bounds(const wc_telemetry_range_t *range,
                                  const irr_clock_snapshot_t *snap,
                                  wc_calendar_bounds_t *out)
{
    const irr_calendar_t *local = &snap->local;
    if (!snap->valid || !local->valid || local->month < 1u || local->month > 12u ||
        local->day < 1u || local->day > 31u) {
        return false;
    }

    const int year = (int)local->year;
    const int month = (int)local->month;
    const int day = (int)local->day;
    const int days_in_month = irr_days_in_month(year, month);
    if (days_in_month == 0 || day > days_in_month) {
        return false;
    }

    int64_t local_start = 0;
    int64_t next_start = 0;
    if (strcmp(range->id, "calendar_day") == 0) {
        local_start = civil_midnight_epoch(year, month, day);
        int ny = year;
        int nm = month;
        int nd = day + 1;
        if (nd > days_in_month) {
            nd = 1;
            nm++;
            if (nm > 12) {
                nm = 1;
                ny++;
            }
        }
        next_start = civil_midnight_epoch(ny, nm, nd);
    } else if (strcmp(range->id, "calendar_week") == 0) {
        const int64_t today = civil_midnight_epoch(year, month, day);
        const int weekday = irr_epoch_weekday(today); /* Monday == 0 */
        local_start = today - (int64_t)weekday * 86400;
        next_start = local_start + 7 * 86400;
    } else if (strcmp(range->id, "calendar_month") == 0) {
        local_start = civil_midnight_epoch(year, month, 1);
        int ny = year;
        int nm = month + 1;
        if (nm > 12) {
            nm = 1;
            ny++;
        }
        next_start = civil_midnight_epoch(ny, nm, 1);
    } else if (strcmp(range->id, "calendar_year") == 0) {
        local_start = civil_midnight_epoch(year, 1, 1);
        next_start = civil_midnight_epoch(year + 1, 1, 1);
    } else {
        return false;
    }

    const int64_t local_now = irr_calendar_to_epoch(local);
    const int64_t local_end = local_now < next_start ? local_now : next_start;
    const int64_t offset_sec = (int64_t)snap->fixed_offset_min * 60;

    out->range_id = range->id;
    out->start_utc = local_start - offset_sec;
    out->end_utc = local_end - offset_sec;
    out->local_start = local_start;
    out->local_end = local_end;
    out->utc_offset_min = snap->fixed_offset_min;
    return true;
}

/** @brief Emit the common half-open UTC query bounds and end anchor.
 *
 * Calendar ranges append their civil basis after the unchanged UTC fields;
 * rolling and caller metadata keep the original shape.
 */
static void w_telemetry_range(irr_json_writer_t *w, int64_t start, int64_t end,
                              const char *anchor,
                              const wc_calendar_bounds_t *calendar)
{
    irr_json_w_key(w, "range");
    irr_json_w_obj_begin(w);
    irr_json_w_key(w, "start");
    irr_json_w_int(w, start);
    irr_json_w_comma(w);
    irr_json_w_key(w, "end");
    irr_json_w_int(w, end);
    irr_json_w_comma(w);
    irr_json_w_key(w, "basis");
    irr_json_w_string(w, "utc_epoch_s");
    irr_json_w_comma(w);
    irr_json_w_key(w, "start_inclusive");
    irr_json_w_bool(w, true);
    irr_json_w_comma(w);
    irr_json_w_key(w, "end_exclusive");
    irr_json_w_bool(w, true);
    irr_json_w_comma(w);
    irr_json_w_key(w, "anchor");
    irr_json_w_string(w, anchor);
    if (calendar != NULL) {
        irr_json_w_comma(w);
        irr_json_w_key(w, "kind");
        irr_json_w_string(w, "calendar");
        irr_json_w_comma(w);
        irr_json_w_key(w, "range");
        irr_json_w_string(w, calendar->range_id);
        irr_json_w_comma(w);
        irr_json_w_key(w, "local_start");
        irr_json_w_int(w, calendar->local_start);
        irr_json_w_comma(w);
        irr_json_w_key(w, "local_end");
        irr_json_w_int(w, calendar->local_end);
        irr_json_w_comma(w);
        irr_json_w_key(w, "utc_offset_min");
        irr_json_w_int(w, (int64_t)calendar->utc_offset_min);
        irr_json_w_comma(w);
        irr_json_w_key(w, "time_basis");
        irr_json_w_string(w, "controller_local_fixed_offset_not_utc");
    }
    irr_json_w_obj_end(w);
}

/** @brief Fixed scalar first-page bucket limit used by bucket continuation. */
#define WC_TELEMETRY_SCALAR_BUCKETS 16u

/** @brief Emit bucket totals, returned entries and capacity truncation.
 *
 * The first page (no continuation) keeps the original shape: offset 0 is
 * implicit and truncation compares the whole range with the fixed page limit.
 * A continuation page reports its effective offset and the next offset (or
 * null at the end) so a client can request the following page unambiguously.
 */
static void w_telemetry_bucket_bounds(irr_json_writer_t *w, uint64_t total,
                                      uint32_t returned, uint64_t capacity,
                                      bool continued, uint64_t offset)
{
    const uint64_t remaining = total > offset ? total - offset : 0u;
    const bool truncated = remaining > capacity;
    irr_json_w_key(w, "bucket_bounds");
    irr_json_w_obj_begin(w);
    if (continued) {
        irr_json_w_key(w, "offset");
        irr_json_w_uint(w, offset);
        irr_json_w_comma(w);
    }
    irr_json_w_key(w, "total");
    irr_json_w_uint(w, total);
    irr_json_w_comma(w);
    irr_json_w_key(w, "returned");
    irr_json_w_uint(w, returned);
    irr_json_w_comma(w);
    irr_json_w_key(w, "truncated");
    irr_json_w_bool(w, truncated);
    if (continued) {
        irr_json_w_comma(w);
        irr_json_w_key(w, "next_offset");
        if (truncated) {
            irr_json_w_uint(w, offset + capacity);
        } else {
            irr_json_w_null(w);
        }
    }
    irr_json_w_obj_end(w);
}

/** @brief Emit typed coverage and always-false completeness. */
static void w_telemetry_coverage(irr_json_writer_t *w,
                                 const irr_query_coverage_t *c)
{
    irr_json_w_key(w, "coverage");
    irr_json_w_obj_begin(w);
    irr_json_w_key(w, "source");
    irr_json_w_string(w, "hot");
    irr_json_w_comma(w);
    irr_json_w_key(w, "retained");
    irr_json_w_uint(w, c->retained);
    irr_json_w_comma(w);
    irr_json_w_key(w, "capacity");
    irr_json_w_uint(w, c->capacity);
    irr_json_w_comma(w);
    irr_json_w_key(w, "matching");
    irr_json_w_uint(w, c->matching);
    irr_json_w_comma(w);
    irr_json_w_key(w, "evicted");
    irr_json_w_uint(w, c->evicted);
    irr_json_w_comma(w);
    irr_json_w_key(w, "gaps");
    irr_json_w_uint(w, c->gaps);
    irr_json_w_comma(w);
    irr_json_w_key(w, "wrapped");
    irr_json_w_bool(w, c->wrapped);
    irr_json_w_comma(w);
    irr_json_w_key(w, "ring_exhausted");
    irr_json_w_bool(w, c->ring_exhausted);
    irr_json_w_comma(w);
    irr_json_w_key(w, "unknown_time");
    irr_json_w_uint(w, c->unknown_time);
    irr_json_w_comma(w);
    irr_json_w_key(w, "invalid_samples");
    irr_json_w_uint(w, c->invalid_samples);
    irr_json_w_comma(w);
    irr_json_w_key(w, "unreadable_slots");
    irr_json_w_uint(w, c->unreadable);
    irr_json_w_comma(w);
    irr_json_w_key(w, "empty_slots");
    irr_json_w_uint(w, c->empty);
    irr_json_w_comma(w);
    irr_json_w_key(w, "complete");
    irr_json_w_bool(w, c->complete);
    irr_json_w_comma(w);
    irr_json_w_key(w, "qualification");
    irr_json_w_string(w, "retained_only_not_complete_history");
    irr_json_w_obj_end(w);
}

/** @brief Emit the scalar-channel series identity (unclassified by contract). */
static void w_scalar_series(irr_json_writer_t *w)
{
    irr_json_w_key(w, "series");
    irr_json_w_obj_begin(w);
    irr_json_w_key(w, "kind");
    irr_json_w_string(w, "history_channel");
    irr_json_w_comma(w);
    irr_json_w_key(w, "channel");
    irr_json_w_string(w, "any");
    irr_json_w_comma(w);
    irr_json_w_key(w, "quantity");
    irr_json_w_string(w, "unclassified_scalar");
    irr_json_w_comma(w);
    irr_json_w_key(w, "canonical_unit");
    irr_json_w_null(w);
    irr_json_w_comma(w);
    irr_json_w_key(w, "conversion");
    irr_json_w_string(w, "unsupported_no_canonical_unit");
    irr_json_w_comma(w);
    irr_json_w_key(w, "calibration");
    irr_json_w_string(w, "unsupported_no_calibration_revision");
    irr_json_w_comma(w);
    irr_json_w_key(w, "interchangeable");
    irr_json_w_bool(w, false);
    irr_json_w_obj_end(w);
}

/** @brief Map a sensor token to typed quantity/unit/measurement metadata. */
static void sensor_identity(const char *sensor, const char **quantity,
                            const char **unit, const char **measurement)
{
    *quantity = "unknown";
    *unit = NULL;
    *measurement = "unknown";
    if (strcmp(sensor, "light") == 0) {
        *quantity = "illuminance";
        *unit = "lux";
        *measurement = "supported";
    } else if (strcmp(sensor, "temp") == 0) {
        *quantity = "temperature";
        *unit = "millidegree_celsius";
        *measurement = "supported";
    } else if (strcmp(sensor, "moisture") == 0) {
        *quantity = "soil_moisture_fraction";
        *unit = "percent";
        *measurement = "supported";
    } else if (strcmp(sensor, "pressure") == 0) {
        *quantity = "pressure";
        *unit = "pascal";
        *measurement = "device_dependent";
    } else if (strcmp(sensor, "flow") == 0) {
        *quantity = "volume_flow";
        *unit = "millilitre_per_minute";
        *measurement = "supported";
    }
}

/** @brief Emit one rolling-sensor-ring coverage object (per series). */
static void w_sensor_coverage(irr_json_writer_t *w,
                              const irr_wc_sensor_history_t *h)
{
    irr_json_w_key(w, "coverage");
    irr_json_w_obj_begin(w);
    /* Only a consistent counter pair is evidence; otherwise keep the legacy
     * unknown shape instead of emitting garbage or retained > capacity. */
    const bool counters = h->capacity > 0u && h->retained <= h->capacity;
    irr_json_w_key(w, "source");
    irr_json_w_string(w, "rolling_sensor_ring");
    irr_json_w_comma(w);
    irr_json_w_key(w, "retained");
    if (counters) {
        irr_json_w_uint(w, h->retained);
    } else {
        irr_json_w_null(w);
    }
    irr_json_w_comma(w);
    irr_json_w_key(w, "capacity");
    if (counters) {
        irr_json_w_uint(w, h->capacity);
    } else {
        irr_json_w_null(w);
    }
    irr_json_w_comma(w);
    irr_json_w_key(w, "ring_exhausted");
    if (counters) {
        irr_json_w_bool(w, h->ring_exhausted);
    } else {
        irr_json_w_string(w, "unknown");
    }
    irr_json_w_comma(w);
    irr_json_w_key(w, "complete");
    irr_json_w_bool(w, false);
    irr_json_w_comma(w);
    irr_json_w_key(w, "qualification");
    irr_json_w_string(w, "rolling_window_only_not_full_history");
    irr_json_w_comma(w);
    irr_json_w_key(w, "retention_metadata");
    irr_json_w_string(w, counters ? "bounded_sensor_ring_source_counters"
                                  : "unsupported_sensor_source_exposes_no_counters");
    irr_json_w_obj_end(w);
}

/** @brief Emit typed sensor series identity and rolling-window qualification. */
static void w_sensor_series(irr_json_writer_t *w, const char *device,
                            const char *sensor, int64_t bucket,
                            const irr_wc_sensor_history_t *h)
{
    const char *quantity = NULL, *unit = NULL, *measurement = NULL;
    sensor_identity(sensor, &quantity, &unit, &measurement);
    irr_json_w_key(w, "series");
    irr_json_w_obj_begin(w);
    irr_json_w_key(w, "kind");
    irr_json_w_string(w, "device_sensor");
    irr_json_w_comma(w);
    irr_json_w_key(w, "device");
    irr_json_w_string(w, device);
    irr_json_w_comma(w);
    irr_json_w_key(w, "parameter");
    irr_json_w_string(w, sensor);
    irr_json_w_comma(w);
    irr_json_w_key(w, "quantity");
    irr_json_w_string(w, quantity);
    irr_json_w_comma(w);
    irr_json_w_key(w, "canonical_unit");
    if (unit != NULL) {
        irr_json_w_string(w, unit);
    } else {
        irr_json_w_null(w);
    }
    irr_json_w_comma(w);
    irr_json_w_key(w, "measurement");
    irr_json_w_string(w, measurement);
    irr_json_w_comma(w);
    irr_json_w_key(w, "conversion");
    irr_json_w_string(w, unit != NULL ? "identity" : "unsupported");
    irr_json_w_comma(w);
    irr_json_w_key(w, "calibration");
    irr_json_w_string(w, "unsupported_no_calibration_revision");
    irr_json_w_comma(w);
    irr_json_w_key(w, "interchangeable");
    irr_json_w_bool(w, false);
    irr_json_w_comma(w);
    irr_json_w_key(w, "bucket_sec");
    irr_json_w_int(w, bucket);
    irr_json_w_obj_end(w);

    irr_json_w_comma(w);
    w_sensor_coverage(w, h);
}

/** @brief Handle GET /history/telemetry. */
static void handle_telemetry(const irr_http_request_t *req, irr_http_response_t *resp)
{
    bool have_offset = false;
    uint64_t bucket_offset = 0u;
    switch (query_telemetry_params(req, &have_offset, &bucket_offset)) {
    case WC_TELEMETRY_PARAMS_UNKNOWN: {
        const char *body = "{\"error\":\"unknown_parameter\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    case WC_TELEMETRY_PARAMS_DUPLICATE: {
        const char *body = "{\"error\":\"duplicate_parameter\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    case WC_TELEMETRY_PARAMS_BAD_OFFSET: {
        const char *body = "{\"error\":\"bucket_offset_invalid\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    case WC_TELEMETRY_PARAMS_OK:
    default:
        break;
    }

    int64_t start = 0, end = 0, bucket = 100;
    const bool have_start = query_int(req, "start", &start);
    const bool have_end = query_int(req, "end", &end);
    char range_token[24];
    const bool have_range = wc_query_str(req, "range", range_token,
                                         sizeof(range_token));
    const wc_telemetry_range_t *range = NULL;
    const char *anchor = "caller_supplied";
    wc_calendar_bounds_t calendar = {0};
    bool is_calendar = false;
    if (have_range) {
        range = find_telemetry_range(range_token);
        if (range == NULL || !range->supported) {
            const char *body = "{\"error\":\"unsupported_range\"}";
            irr_http_respond_json(resp, 400, body, strlen(body));
            return;
        }
        if (range->rolling) {
            if (!have_end || have_start) {
                const char *body = "{\"error\":\"range_conflict\"}";
                irr_http_respond_json(resp, 400, body, strlen(body));
                return;
            }
            if (end < INT64_MIN + range->seconds) {
                bad_request(resp);
                return;
            }
            start = end - range->seconds;
            anchor = "rolling_end";
        } else {
            if (have_start || have_end) {
                const char *body = "{\"error\":\"range_conflict\"}";
                irr_http_respond_json(resp, 400, body, strlen(body));
                return;
            }
            irr_clock_snapshot_t clock;
            if (!irr_wc_api_read_clock(&clock) || !clock.valid ||
                !calendar_range_bounds(range, &clock, &calendar)) {
                const char *body = "{\"error\":\"clock_unavailable\"}";
                irr_http_respond_json(resp, 400, body, strlen(body));
                return;
            }
            start = calendar.start_utc;
            end = calendar.end_utc;
            anchor = "controller_local_fixed_offset";
            is_calendar = true;
        }
    } else if (!have_start || !have_end) {
        bad_request(resp);
        return;
    }
    (void)query_int(req, "bucket", &bucket);
    if (bucket <= 0 || end < start || (!is_calendar && end <= start)) {
        bad_request(resp);
        return;
    }
    const uint64_t span = (uint64_t)end - (uint64_t)start;
    const uint64_t bucket_total = span / (uint64_t)bucket +
        ((span % (uint64_t)bucket) != 0u ? 1u : 0u);

    if (have_offset && bucket_offset > bucket_total) {
        const char *body = "{\"error\":\"bucket_offset_out_of_range\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    int64_t page_start = start;
    if (have_offset) {
        if (bucket_offset < bucket_total) {
            /* The offset is bounded by bucket_total, so the shifted edge stays
             * inside (start, end) and cannot overflow the signed delta. */
            const uint64_t step = bucket_offset * (uint64_t)bucket;
            page_start = (int64_t)((uint64_t)start + step);
        } else {
            page_start = end; /* offset == total: empty final page */
        }
    }

    /* Per-device/sensor series (D7): forward to the sim's rolling sensor ring. */
    char device[16];
    char sensor[16];
    device[0] = '\0';
    sensor[0] = '\0';
    const bool have_device = wc_query_str(req, "device", device, sizeof(device));
    const bool have_sensor = wc_query_str(req, "sensor", sensor, sizeof(sensor));

    if (have_device != have_sensor) {
        const char *body = "{\"error\":\"device_sensor_pair_required\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    if (have_device && g_world_src.read_sensor_history == NULL) {
        /* Do not silently reinterpret a typed device/sensor request as the
         * unclassified scalar channel. */
        const char *body = "{\"error\":\"telemetry_source_unsupported\"}";
        irr_http_respond_json(resp, 501, body, strlen(body));
        return;
    }

    if (have_device && have_sensor && g_world_src.read_sensor_history != NULL) {
        irr_wc_sensor_history_t h = {0};
        g_world_src.read_sensor_history(device, sensor, page_start, end,
                                        (uint32_t)bucket, &h);
        uint32_t returned = 0;
        for (uint32_t i = 0; i < IRR_WC_SENSOR_BUCKETS; i++) {
            if (h.buckets[i].has_data) {
                returned++;
            }
        }
        char buf[12288];
        irr_json_writer_t w;
        irr_json_writer_init(&w, buf, sizeof(buf));
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "device");
        irr_json_w_string(&w, device);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "sensor");
        irr_json_w_string(&w, sensor);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "bucket_sec");
        irr_json_w_int(&w, bucket);
        irr_json_w_comma(&w);
        w_telemetry_range(&w, start, end, anchor, is_calendar ? &calendar : NULL);
        irr_json_w_comma(&w);
        w_telemetry_bucket_bounds(&w, bucket_total, returned,
                                  IRR_WC_SENSOR_BUCKETS, have_offset,
                                  have_offset ? bucket_offset : 0u);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "uncertain");
        irr_json_w_uint(&w, 0);
        irr_json_w_comma(&w);
        w_sensor_series(&w, device, sensor, bucket, &h);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "buckets");
        irr_json_w_array_begin(&w);
        bool first = true;
        for (uint32_t i = 0; i < IRR_WC_SENSOR_BUCKETS; i++) {
            const irr_wc_sensor_bucket_t *b = &h.buckets[i];
            if (!b->has_data) {
                continue;
            }
            if (!first) {
                irr_json_w_comma(&w);
            }
            first = false;
            irr_json_w_obj_begin(&w);
            irr_json_w_key(&w, "t");
            irr_json_w_int(&w, b->bucket_start_epoch);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "count");
            irr_json_w_uint(&w, b->count);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "gaps");
            irr_json_w_uint(&w, 0);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "quality");
            irr_json_w_string(&w, bucket_quality(b->count, 0u));
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "min");
            irr_json_w_int(&w, b->min);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "max");
            irr_json_w_int(&w, b->max);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "mean");
            irr_json_w_int(&w, b->mean);
            irr_json_w_obj_end(&w);
        }
        irr_json_w_array_end(&w);
        irr_json_w_obj_end(&w);
        if (w.overflow) {
            internal_error(resp);
            return;
        }
        respond_json_body(resp, 200, &w);
        return;
    }

    irr_query_bucket_t buckets[WC_TELEMETRY_SCALAR_BUCKETS];
    uint32_t uncertain = 0;
    uint32_t n = irr_query_aggregate(hist(), IRR_QUERY_CHANNEL_ANY, page_start,
                                     end, bucket, buckets,
                                     WC_TELEMETRY_SCALAR_BUCKETS, &uncertain);
    irr_query_coverage_t coverage;
    irr_query_coverage_fill(hist(), IRR_QUERY_CHANNEL_ANY, &coverage);

    char buf[4096];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "bucket_sec");
    irr_json_w_int(&w, bucket);
    irr_json_w_comma(&w);
    w_telemetry_range(&w, start, end, anchor, is_calendar ? &calendar : NULL);
    irr_json_w_comma(&w);
    w_telemetry_bucket_bounds(&w, bucket_total, n,
                              WC_TELEMETRY_SCALAR_BUCKETS, have_offset,
                              have_offset ? bucket_offset : 0u);
    irr_json_w_comma(&w);
    w_telemetry_coverage(&w, &coverage);
    irr_json_w_comma(&w);
    w_scalar_series(&w);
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
        irr_json_w_key(&w, "quality");
        irr_json_w_string(&w, bucket_quality(buckets[i].count, buckets[i].gaps));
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

/** @brief Handle GET /history/telemetry/series (bounded multi-series). */
static void handle_telemetry_series(const irr_http_request_t *req,
                                    irr_http_response_t *resp)
{
    bool have_offset = false;
    uint64_t bucket_offset = 0u;
    bool have_series = false;
    const char *series_value = NULL;
    size_t series_len = 0u;
    switch (query_telemetry_series_params(req, &have_offset, &bucket_offset,
                                          &have_series, &series_value,
                                          &series_len)) {
    case WC_TELEMETRY_PARAMS_UNKNOWN: {
        const char *body = "{\"error\":\"unknown_parameter\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    case WC_TELEMETRY_PARAMS_DUPLICATE: {
        const char *body = "{\"error\":\"duplicate_parameter\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    case WC_TELEMETRY_PARAMS_BAD_OFFSET: {
        const char *body = "{\"error\":\"bucket_offset_invalid\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    case WC_TELEMETRY_PARAMS_OK:
    default:
        break;
    }

    if (!have_series) {
        const char *body = "{\"error\":\"series_parameter_required\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    wc_telemetry_series_pair_t pairs[WC_TELEMETRY_SERIES_MAX];
    size_t pair_count = 0u;
    switch (parse_series_list(series_value, series_len, pairs, &pair_count)) {
    case WC_SERIES_PARSE_TOO_MANY: {
        const char *body = "{\"error\":\"series_too_many\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    case WC_SERIES_PARSE_DUPLICATE: {
        const char *body = "{\"error\":\"series_duplicate\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    case WC_SERIES_PARSE_INVALID: {
        const char *body = "{\"error\":\"series_invalid\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    case WC_SERIES_PARSE_OK:
    default:
        break;
    }

    int64_t start = 0, end = 0, bucket = 100;
    const bool have_start = query_int(req, "start", &start);
    const bool have_end = query_int(req, "end", &end);
    char range_token[24];
    const bool have_range = wc_query_str(req, "range", range_token,
                                         sizeof(range_token));
    const wc_telemetry_range_t *range = NULL;
    const char *anchor = "caller_supplied";
    wc_calendar_bounds_t calendar = {0};
    bool is_calendar = false;
    if (have_range) {
        range = find_telemetry_range(range_token);
        if (range == NULL || !range->supported) {
            const char *body = "{\"error\":\"unsupported_range\"}";
            irr_http_respond_json(resp, 400, body, strlen(body));
            return;
        }
        if (range->rolling) {
            if (!have_end || have_start) {
                const char *body = "{\"error\":\"range_conflict\"}";
                irr_http_respond_json(resp, 400, body, strlen(body));
                return;
            }
            if (end < INT64_MIN + range->seconds) {
                bad_request(resp);
                return;
            }
            start = end - range->seconds;
            anchor = "rolling_end";
        } else {
            if (have_start || have_end) {
                const char *body = "{\"error\":\"range_conflict\"}";
                irr_http_respond_json(resp, 400, body, strlen(body));
                return;
            }
            irr_clock_snapshot_t clock;
            if (!irr_wc_api_read_clock(&clock) || !clock.valid ||
                !calendar_range_bounds(range, &clock, &calendar)) {
                const char *body = "{\"error\":\"clock_unavailable\"}";
                irr_http_respond_json(resp, 400, body, strlen(body));
                return;
            }
            start = calendar.start_utc;
            end = calendar.end_utc;
            anchor = "controller_local_fixed_offset";
            is_calendar = true;
        }
    } else if (!have_start || !have_end) {
        bad_request(resp);
        return;
    }
    (void)query_int(req, "bucket", &bucket);
    if (bucket <= 0 || end < start || (!is_calendar && end <= start)) {
        bad_request(resp);
        return;
    }
    const uint64_t span = (uint64_t)end - (uint64_t)start;
    const uint64_t bucket_total = span / (uint64_t)bucket +
        ((span % (uint64_t)bucket) != 0u ? 1u : 0u);

    if (have_offset && bucket_offset > bucket_total) {
        const char *body = "{\"error\":\"bucket_offset_out_of_range\"}";
        irr_http_respond_json(resp, 400, body, strlen(body));
        return;
    }
    int64_t page_start = start;
    if (have_offset) {
        if (bucket_offset < bucket_total) {
            const uint64_t step = bucket_offset * (uint64_t)bucket;
            page_start = (int64_t)((uint64_t)start + step);
        } else {
            page_start = end;
        }
    }
    const uint64_t page_index = have_offset ? bucket_offset : 0u;
    const uint64_t remaining = bucket_total > page_index
        ? bucket_total - page_index : 0u;
    const uint32_t slots = remaining > WC_TELEMETRY_SERIES_BUCKETS
        ? WC_TELEMETRY_SERIES_BUCKETS : (uint32_t)remaining;

    if (g_world_src.read_sensor_history == NULL) {
        const char *body = "{\"error\":\"telemetry_source_unsupported\"}";
        irr_http_respond_json(resp, 503, body, strlen(body));
        return;
    }

    /* The JSON body is assembled completely before it is sent, so a source
     * that cannot supply any pair fails the whole request with no partial
     * series. */
    char buf[24576];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "series");
    irr_json_w_array_begin(&w);
    for (size_t p = 0u; p < pair_count; p++) {
        const wc_telemetry_series_pair_t *pair = &pairs[p];
        irr_wc_sensor_history_t h;
        memset(&h, 0, sizeof(h));
        g_world_src.read_sensor_history(pair->device, pair->sensor, page_start,
                                        end, (uint32_t)bucket, &h);
        if (h.count > IRR_WC_SENSOR_BUCKETS) {
            internal_error(resp);
            return;
        }
        if (p != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "device");
        irr_json_w_string(&w, pair->device);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "sensor");
        irr_json_w_string(&w, pair->sensor);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "parameter");
        if (h.parameter[0] != '\0') {
            irr_json_w_string(&w, h.parameter);
        } else {
            irr_json_w_null(&w);
        }
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "unit");
        if (h.unit[0] != '\0') {
            irr_json_w_string(&w, h.unit);
        } else {
            irr_json_w_null(&w);
        }
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "buckets");
        irr_json_w_array_begin(&w);
        for (uint32_t i = 0u; i < slots; i++) {
            const irr_wc_sensor_bucket_t *b = &h.buckets[i];
            const uint32_t count = b->has_data ? b->count : 0u;
            if (i != 0u) {
                irr_json_w_comma(&w);
            }
            irr_json_w_obj_begin(&w);
            irr_json_w_key(&w, "t");
            irr_json_w_int(&w, page_start + (int64_t)i * bucket);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "count");
            irr_json_w_uint(&w, count);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "gaps");
            irr_json_w_uint(&w, 0u);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "quality");
            irr_json_w_string(&w, bucket_quality(count, 0u));
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "min");
            irr_json_w_int(&w, b->has_data ? b->min : 0);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "max");
            irr_json_w_int(&w, b->has_data ? b->max : 0);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "mean");
            irr_json_w_int(&w, b->has_data ? b->mean : 0);
            irr_json_w_obj_end(&w);
        }
        irr_json_w_array_end(&w);
        irr_json_w_comma(&w);
        w_sensor_coverage(&w, &h);
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_comma(&w);
    w_telemetry_range(&w, start, end, anchor, is_calendar ? &calendar : NULL);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "bucket_sec");
    irr_json_w_int(&w, bucket);
    irr_json_w_comma(&w);
    w_telemetry_bucket_bounds(&w, bucket_total, slots,
                              WC_TELEMETRY_SERIES_BUCKETS, have_offset,
                              have_offset ? bucket_offset : 0u);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "complete");
    irr_json_w_bool(&w, false);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "time_basis");
    irr_json_w_string(&w, is_calendar
        ? "controller_local_fixed_offset_not_utc" : "utc_epoch_s");
    irr_json_w_obj_end(&w);
    if (w.overflow) {
        internal_error(resp);
        return;
    }
    respond_json_body(resp, 200, &w);
}

/** @brief Handle POST /updates/begin. */
static void handle_update_begin(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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
            if (!irr_json_read_int(&r, &v) || v < 0 || v > UINT32_MAX) {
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
    static const char staging[] = "{\"status\":\"staging\"}";
    irr_http_respond_json(resp, 200, staging, sizeof(staging) - 1u);
}

/** @brief Handle POST /updates/chunk. */
static void handle_update_chunk(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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

/** @brief Handle POST /updates/activate. */
static void handle_update_activate(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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
    static const char active[] = "{\"status\":\"active\"}";
    irr_http_respond_json(resp, 200, active, sizeof(active) - 1u);
}

/** @brief Handle GET /events as an SSE resnapshot. */
static void handle_events(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    if (owner_attached()) {
        char body[2048];
        size_t length;
        if (!irr_wc_control_run_project(body, sizeof(body), &length)) {
            internal_error(resp);
            return;
        }
        irr_http_sse_begin(resp);
        (void)irr_http_sse_send(resp, "snapshot", sizeof("snapshot") - 1u, body, length);
        irr_http_sse_end(resp);
        return;
    }
    wc_refresh_world();
    /* Resnapshot: full current state on (re)connect. */
    char buf[256];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "source");
    irr_json_w_string(&w, "legacy");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "degraded");
    irr_json_w_bool(&w, g_wc.model.degraded);
    irr_json_w_comma(&w);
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
    if (w.overflow) {
        irr_http_respond_json(resp, 500, "{\"error\":\"overflow\"}",
                              sizeof("{\"error\":\"overflow\"}") - 1u);
        return;
    }
    irr_http_sse_begin(resp);
    (void)irr_http_sse_send(resp, "snapshot", sizeof("snapshot") - 1u, buf, w.len);
    irr_http_sse_end(resp);
}

/* ---- telemetry / control / config / history handlers ------------------ */

/** @brief Handle GET /telemetry/devices. */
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

/* Typed telemetry catalog parameters. Quantity kinds are deliberately distinct
 * for every percent-valued parameter: a shared unit never implies that battery,
 * moisture and tank capacity are interchangeable. Conversion and calibration
 * are reported as unsupported where the retained store has no such metadata. */
typedef struct {
    const char *id;
    const char *scope;
    const char *quantity;
    const char *unit; /**< NULL when no canonical unit is known. */
    const char *measurement;
    bool conversion_supported;
} wc_catalog_parameter_t;

static const wc_catalog_parameter_t g_catalog_parameters[] = {
    {"current.battery_pct", "current", "battery_state_of_charge", "percent", "supported", true},
    {"current.flow_ml_min", "current", "volume_flow", "millilitre_per_minute", "supported", true},
    {"current.capacity_pct", "current", "tank_fill_fraction", "percent", "supported", true},
    {"current.capacity_ml", "current", "volume", "millilitre", "supported", true},
    {"current.water_ml", "current", "volume", "millilitre", "supported", true},
    {"vc.light_lux", "vc", "illuminance", "lux", "supported", true},
    {"vc.temp_mc", "vc", "temperature", "millidegree_celsius", "supported", true},
    {"vc.moisture_pct", "vc", "soil_moisture_fraction", "percent", "supported", true},
    {"vc.pressure_pa", "vc", "pressure", "pascal", "model_only_not_measured", true},
    {"pc.flow_ml_min", "pc", "volume_flow", "millilitre_per_minute", "supported", true},
    {"pc.delivered_ml", "pc", "volume", "millilitre", "supported", true},
    {"pc.pressure_in_pa", "pc", "pressure", "pascal", "supported", true},
    {"pc.pressure_out_pa", "pc", "pressure", "pascal", "supported", true},
    {"history.telemetry.scalar", "history_channel", "unclassified_scalar", NULL, "unsupported", false},
};
#define WC_CATALOG_PARAMETER_COUNT \
    (sizeof(g_catalog_parameters) / sizeof(g_catalog_parameters[0]))

/** @brief Latest retained sample with a trusted epoch, or false when none. */
static bool latest_trusted_epoch(const irr_history_t *h, int64_t *out)
{
    bool found = false;
    int64_t best = 0;
    uint32_t cap = irr_history_capacity(h);
    for (uint32_t slot = 0; slot < cap; slot++) {
        irr_history_sample_t s;
        if (irr_history_read_physical(h, slot, &s) != IRR_HISTORY_OK) {
            continue;
        }
        if ((s.flags & IRR_HISTORY_FLAG_TIME_VALID) == 0u) {
            continue;
        }
        if (!found || s.ts_epoch > best) {
            found = true;
            best = s.ts_epoch;
        }
    }
    if (found && out != NULL) {
        *out = best;
    }
    return found;
}

/** @brief Handle GET /telemetry/catalog. */
static void handle_telemetry_catalog(const irr_http_request_t *req,
                                     irr_http_response_t *resp)
{
    int64_t anchor_epoch = 0;
    char end_token[24];
    const bool have_end_arg = wc_query_str(req, "end", end_token,
                                           sizeof(end_token));
    if (have_end_arg && !query_int(req, "end", &anchor_epoch)) {
        bad_request(resp);
        return;
    }
    const bool have_anchor = have_end_arg ||
        latest_trusted_epoch(hist(), &anchor_epoch);
    const char *anchor_kind = have_end_arg
        ? "caller_supplied"
        : (have_anchor ? "retained_latest" : "unknown");

    irr_wc_topology_t topo;
    const bool have_topology = wc_read_topology(&topo);
    irr_query_coverage_t coverage;
    irr_query_coverage_fill(hist(), IRR_QUERY_CHANNEL_ANY, &coverage);

    char buf[16384];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "schema");
    irr_json_w_int(&w, 1);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "value_model");
    irr_json_w_string(&w, "legacy_signed_scalar_with_typed_identity");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "qualification");
    irr_json_w_string(&w, "retained_catalog_not_complete_history");
    irr_json_w_comma(&w);

    irr_json_w_key(&w, "bounds");
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "basis");
    irr_json_w_string(&w, "utc_epoch_s");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "start_inclusive");
    irr_json_w_bool(&w, true);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "end_exclusive");
    irr_json_w_bool(&w, true);
    irr_json_w_obj_end(&w);
    irr_json_w_comma(&w);

    irr_json_w_key(&w, "end_anchor");
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "kind");
    irr_json_w_string(&w, anchor_kind);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "epoch");
    if (have_anchor) {
        irr_json_w_int(&w, anchor_epoch);
    } else {
        irr_json_w_null(&w);
    }
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "channel");
    irr_json_w_string(&w, "any");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "end_exclusive");
    irr_json_w_bool(&w, true);
    irr_json_w_obj_end(&w);
    irr_json_w_comma(&w);

    irr_json_w_key(&w, "ranges");
    irr_json_w_array_begin(&w);
    for (size_t i = 0; i < WC_TELEMETRY_RANGE_COUNT; i++) {
        const wc_telemetry_range_t *r = &g_telemetry_ranges[i];
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "id");
        irr_json_w_string(&w, r->id);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "kind");
        irr_json_w_string(&w, r->rolling ? "rolling" : "calendar");
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "seconds");
        if (r->rolling) {
            irr_json_w_int(&w, r->seconds);
        } else {
            irr_json_w_null(&w);
        }
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "supported");
        irr_json_w_bool(&w, r->supported);
        if (r->requires != NULL) {
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "requires");
            irr_json_w_string(&w, r->requires);
        }
        irr_json_w_comma(&w);
        if (r->rolling) {
            const bool start_ok = r->supported && have_anchor &&
                anchor_epoch >= INT64_MIN + r->seconds;
            irr_json_w_key(&w, "start");
            if (start_ok) {
                irr_json_w_int(&w, anchor_epoch - r->seconds);
            } else {
                irr_json_w_null(&w);
            }
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "end");
            if (r->supported && have_anchor) {
                irr_json_w_int(&w, anchor_epoch);
            } else {
                irr_json_w_null(&w);
            }
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "reason");
            irr_json_w_string(&w, start_ok ? "rolling_from_end_anchor"
                                          : "end_anchor_underflow");
        } else {
            irr_json_w_key(&w, "start");
            irr_json_w_null(&w);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "end");
            irr_json_w_null(&w);
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "reason");
            irr_json_w_string(&w, "requires_valid_controller_clock");
        }
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_comma(&w);

    irr_json_w_key(&w, "buckets");
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "bounded");
    irr_json_w_bool(&w, true);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "max_scalar_buckets");
    irr_json_w_uint(&w, 16u);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "max_sensor_buckets");
    irr_json_w_uint(&w, IRR_WC_SENSOR_BUCKETS);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "min_width_s");
    irr_json_w_int(&w, 1);
    irr_json_w_obj_end(&w);
    irr_json_w_comma(&w);

    irr_json_w_key(&w, "devices_status");
    irr_json_w_string(&w, have_topology ? "supported" : "unsupported");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "devices_reason");
    irr_json_w_string(&w, have_topology ? "topology_projection"
                                       : "no_topology_source");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "devices");
    irr_json_w_array_begin(&w);
    bool first_device = true;
    for (uint8_t i = 0; have_topology && i < topo.pc_count; i++) {
        const irr_wc_pc_t *pc = &topo.pcs[i];
        if (!first_device) {
            irr_json_w_comma(&w);
        }
        first_device = false;
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "kind");
        irr_json_w_string(&w, "pc");
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "serial");
        irr_json_w_string(&w, pc->serial);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "pc");
        irr_json_w_uint(&w, pc->id);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "online");
        irr_json_w_bool(&w, pc->online);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "lifecycle");
        irr_json_w_string(&w, pc->online ? "online" : "offline");
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "retired");
        irr_json_w_null(&w);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "identity_source");
        irr_json_w_string(&w, "topology_projection");
        irr_json_w_obj_end(&w);
    }
    for (uint8_t i = 0; have_topology && i < topo.net_vc_count; i++) {
        const irr_wc_net_vc_t *vc = &topo.net_vcs[i];
        if (!first_device) {
            irr_json_w_comma(&w);
        }
        first_device = false;
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "kind");
        irr_json_w_string(&w, "vc");
        irr_json_w_comma(&w);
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
        irr_json_w_key(&w, "lifecycle");
        irr_json_w_string(&w, vc->online ? "online" : "offline");
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "retired");
        irr_json_w_null(&w);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "identity_source");
        irr_json_w_string(&w, "topology_projection");
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_comma(&w);

    irr_json_w_key(&w, "parameters");
    irr_json_w_array_begin(&w);
    for (size_t i = 0; i < WC_CATALOG_PARAMETER_COUNT; i++) {
        const wc_catalog_parameter_t *p = &g_catalog_parameters[i];
        if (i != 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "id");
        irr_json_w_string(&w, p->id);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "scope");
        irr_json_w_string(&w, p->scope);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "quantity");
        irr_json_w_string(&w, p->quantity);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "canonical_unit");
        if (p->unit != NULL) {
            irr_json_w_string(&w, p->unit);
        } else {
            irr_json_w_null(&w);
        }
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "measurement");
        irr_json_w_string(&w, p->measurement);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "interchangeable");
        irr_json_w_bool(&w, false);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "compatible_with");
        irr_json_w_array_begin(&w);
        irr_json_w_array_end(&w);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "conversion");
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "status");
        irr_json_w_string(&w, p->conversion_supported
                                 ? "identity"
                                 : "unsupported_no_canonical_unit");
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "supported");
        irr_json_w_bool(&w, p->conversion_supported);
        irr_json_w_obj_end(&w);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "calibration");
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "status");
        irr_json_w_string(&w, "unsupported");
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "revision");
        irr_json_w_null(&w);
        irr_json_w_obj_end(&w);
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_comma(&w);

    w_telemetry_coverage(&w, &coverage);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "unsupported");
    irr_json_w_array_begin(&w);
    irr_json_w_string(&w, "retired_identity");
    irr_json_w_comma(&w);
    irr_json_w_string(&w, "calendar_ranges");
    irr_json_w_comma(&w);
    irr_json_w_string(&w, "calibration_revision");
    irr_json_w_comma(&w);
    irr_json_w_string(&w, "history_scalar_unit");
    irr_json_w_array_end(&w);
    irr_json_w_obj_end(&w);
    if (w.overflow) {
        internal_error(resp);
        return;
    }
    respond_json_body(resp, 200, &w);
}

/** @brief Handle GET /watering/status. */
static void handle_watering_status(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    irr_wc_watering_status_t s;
    memset(&s, 0, sizeof(s));
    if (g_world_src.read_watering_status != NULL) {
        g_world_src.read_watering_status(&s);
    }

    char buf[4096];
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
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "config_pending");
    irr_json_w_bool(&w, s.config_pending);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "config_unsupported");
    irr_json_w_bool(&w, s.config_unsupported);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "plan");
    irr_json_w_array_begin(&w);
    for (uint8_t i = 0; i < s.plan_count; i++) {
        if (i > 0u) {
            irr_json_w_comma(&w);
        }
        irr_json_w_obj_begin(&w);
        irr_json_w_key(&w, "destination");
        irr_json_w_int(&w, s.plan[i].destination);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "vc_serial");
        irr_json_w_uint(&w, s.plan[i].vc_serial);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "recur");
        irr_json_w_uint(&w, s.plan[i].recur_kind);
        irr_json_w_comma(&w);
        irr_json_w_key(&w, "day_of_month");
        irr_json_w_uint(&w, s.plan[i].day_of_month);
        irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

/** @brief Handle GET /telemetry/current. */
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
    irr_json_w_key(&w, "level_valid");
    irr_json_w_bool(&w, g_wc.model.level_valid);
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

/** @brief Handle GET /control. */
static void handle_control(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    if (owner_attached()) {
        char body[4096];
        size_t length;
        if (!irr_wc_control_run_project(body, sizeof(body), &length)) {
            internal_error(resp);
            return;
        }
        irr_wc_world_t observation = {0};
        bool known = g_world_src.read != NULL;
        if (known) g_world_src.read(&observation);
        /* Keep existing observations, never cached legacy authority or defaults. */
        int n = snprintf(body + length - 1u, sizeof(body) - length + 1u,
            ",\"pump\":{\"source\":%s,\"known\":%s,\"running\":%s,\"available\":%s},\"valves\":[",
            known ? "\"registered_world_observation\"" : "null", known ? "true" : "false",
            known ? observation.pump_running ? "true" : "false" : "null",
            known ? observation.pump_available ? "true" : "false" : "null");
        if (n < 0 || (size_t)n >= sizeof(body) - length + 1u) {
            internal_error(resp);
            return;
        }
        length = length - 1u + (size_t)n;
        for (unsigned i = 0; known && i < IRR_WC_MAX_VALVES; ++i) {
            n = snprintf(body + length, sizeof(body) - length,
                "%s{\"id\":%u,\"open\":%s,\"available\":%s,\"electrical_only\":true}",
                i ? "," : "", i + 1u, observation.valve_open[i] ? "true" : "false",
                observation.valve_available[i] ? "true" : "false");
            if (n < 0 || (size_t)n >= sizeof(body) - length) { internal_error(resp); return; }
            length += (size_t)n;
        }
        if (sizeof(body) - length < 3u) { internal_error(resp); return; }
        memcpy(body + length, "]}", 3u);
        length += 2u;
        irr_http_respond_json(resp, 200, body, length);
        return;
    }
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

/** @brief Handle POST /control/mode. */
static void handle_control_mode(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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

/** @brief Handle POST /control/pump. */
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
    if (run && owner_reject_legacy(resp)) return;

    if (g_world_src.set_pump != NULL) {
        if (!g_world_src.set_pump(run)) {
            not_found(resp);
            return;
        }
        wc_refresh_world();
    } else {
        if (owner_reject_legacy(resp)) return;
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

/** @brief Handle POST /control/valves. */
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

    /* Reject IDs outside the uint8 range before narrowing, so e.g. 257 cannot
     * alias valve 1 (F21). */
    if (id < 0 || id > 255) {
        bad_request(resp);
        return;
    }
    if (open && owner_reject_legacy(resp)) return;

    if (g_world_src.set_valve != NULL) {
        if (!g_world_src.set_valve((uint8_t)id, open)) {
            not_found(resp);
            return;
        }
        wc_refresh_world();
    } else {
        if (owner_reject_legacy(resp)) return;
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

/** @brief Handle GET /config/watering. */
static void handle_config_watering_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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

/** @brief Handle POST /config/watering. */
static void handle_config_watering_post(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
    wc_host_model_t candidate = g_wc.model;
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
            if (have_mode || !irr_json_read_string(&r, mode, sizeof(mode))) {
                bad_request(resp);
                return;
            }
            have_mode = true;
        } else if (strcmp(key, "humidity_target_pct") == 0) {
            if (have_humidity || !irr_json_read_int(&r, &humidity)) {
                bad_request(resp);
                return;
            }
            have_humidity = true;
        } else if (strcmp(key, "portion_ml") == 0) {
            if (have_portion || !irr_json_read_int(&r, &portion)) {
                bad_request(resp);
                return;
            }
            have_portion = true;
        } else if (strcmp(key, "moisture_enabled") == 0) {
            if (have_moisture || !irr_json_read_bool(&r, &moisture_enabled)) {
                bad_request(resp);
                return;
            }
            have_moisture = true;
        } else if (strcmp(key, "expected_revision") == 0) {
            bad_request(resp); return;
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
        candidate.watering_mode = (uint8_t)m;
    }
    if (have_humidity) {
        if (humidity < 0 || humidity > 100) {
            bad_request(resp);
            return;
        }
        candidate.humidity_target_pct = (int32_t)humidity;
    }
    if (have_portion) {
        if (portion <= 0 || portion > INT32_MAX) {
            bad_request(resp);
            return;
        }
        candidate.portion_ml = (int32_t)portion;
    }
    if (have_moisture) {
        candidate.moisture_enabled = moisture_enabled;
    }
    g_wc.model = candidate;
    handle_config_watering_get(req, resp);
}

/** @brief Handle GET /config/schedule. */
static void handle_config_schedule_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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

/** @brief Handle POST /config/schedule. */
static void handle_config_schedule_post(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
    wc_host_model_t candidate = g_wc.model;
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
            if (have_period || !irr_json_read_string(&r, period, sizeof(period))) {
                bad_request(resp);
                return;
            }
            have_period = true;
        } else if (strcmp(key, "start_time") == 0) {
            if (have_start || !irr_json_read_string(&r, start_time, sizeof(start_time))) {
                bad_request(resp);
                return;
            }
            have_start = true;
        } else if (strcmp(key, "frequency_times") == 0) {
            if (have_times || !irr_json_read_int(&r, &times)) {
                bad_request(resp);
                return;
            }
            have_times = true;
        } else if (strcmp(key, "frequency_per_days") == 0) {
            if (have_days || !irr_json_read_int(&r, &days)) {
                bad_request(resp);
                return;
            }
            have_days = true;
        } else if (strcmp(key, "expected_revision") == 0) {
            bad_request(resp); return;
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
        candidate.period = (uint8_t)p;
    }
    if (have_start) {
        int hh = 0, mm = 0;
        if (!wc_parse_hhmm(start_time, &hh, &mm)) {
            bad_request(resp);
            return;
        }
        memcpy(candidate.start_time, start_time, 6u);
    }
    if (have_times) {
        if (times < 1 || times > INT32_MAX) {
            bad_request(resp);
            return;
        }
        candidate.freq_times = (int32_t)times;
    }
    if (have_days) {
        if (days < 1 || days > INT32_MAX) {
            bad_request(resp);
            return;
        }
        candidate.freq_per_days = (int32_t)days;
    }
    g_wc.model = candidate;
    handle_config_schedule_get(req, resp);
}

/** @brief Handle GET /config/lanes. */
static void handle_config_lanes_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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

/** @brief Handle POST /config/lanes. */
static void handle_config_lanes_post(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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

    if (!have_id || id < 1 || id > UINT32_MAX) {
        bad_request(resp);
        return;
    }
    if (have_volume && (volume <= 0 || volume > INT32_MAX)) {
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

/** @brief Write one per-VC configuration entry as JSON. */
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

/** @brief Handle GET /config/vc. */
static void handle_config_vc_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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

/** @brief Handle POST /config/vc. */
static void handle_config_vc_post(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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
    if (have_gain && (gain <= 0 || gain > INT32_MAX)) {
        bad_request(resp);
        return;
    }
    if (have_offset && (offset < INT32_MIN || offset > INT32_MAX)) {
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
    if (have_cycles && (cycles < 0 || cycles > UINT32_MAX)) {
        bad_request(resp);
        return;
    }
    if (have_low && (low < 0 || low > INT32_MAX)) {
        bad_request(resp);
        return;
    }
    if (have_high && (high < 0 || high > INT32_MAX)) {
        bad_request(resp);
        return;
    }

    irr_wc_vc_config_t *existing = vc_config_find(serial);
    int64_t new_low = have_low ? low : (existing ? existing->diag_pressure_low : 0);
    int64_t new_high = have_high ? high : (existing ? existing->diag_pressure_high : 0);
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

/* Canonical signed UTC epoch seconds, without decoding aliases or accepting
 * strtoll's whitespace, plus signs, leading zeroes, or overflow. */
static bool usage_range(const irr_http_request_t *req, int64_t *start,
                        int64_t *end, bool *have_start, bool *have_end)
{
    if (req->body_len != 0u || req->body_too_large) {
        return false;
    }
    const char *q = req->query;
    while (*q != '\0') {
        int64_t *out;
        bool *have;
        if (strncmp(q, "start=", 6u) == 0) {
            out = start;
            have = have_start;
            q += 6;
        } else if (strncmp(q, "end=", 4u) == 0) {
            out = end;
            have = have_end;
            q += 4;
        } else {
            return false;
        }
        if (*have) {
            return false;
        }
        *have = true;
        bool negative = *q == '-';
        if (negative) {
            q++;
        }
        if (*q < '0' || *q > '9' ||
            (*q == '0' && (negative || (q[1] != '\0' && q[1] != '&')))) {
            return false;
        }
        uint64_t value = 0;
        uint64_t limit = negative ? (uint64_t)INT64_MAX + 1u : (uint64_t)INT64_MAX;
        do {
            uint64_t digit = (uint64_t)(*q - '0');
            if (value > (limit - digit) / 10u) {
                return false;
            }
            value = value * 10u + digit;
            q++;
        } while (*q >= '0' && *q <= '9');
        *out = negative ? (value == (uint64_t)INT64_MAX + 1u ? INT64_MIN :
                          -(int64_t)value) : (int64_t)value;
        if (*q == '\0') {
            break;
        }
        if (*q++ != '&' || *q == '\0') {
            return false;
        }
    }
    return !(*have_start && *have_end && *start > *end);
}

/** @brief Retained hot-ring scalar usage, not an owner ledger or zone total. */
static void handle_history_usage(const irr_http_request_t *req, irr_http_response_t *resp)
{
    int64_t start = 0, end = 0;
    bool have_start = false, have_end = false;
    if (!usage_range(req, &start, &end, &have_start, &have_end)) {
        bad_request(resp);
        return;
    }
    bool ranged = have_start || have_end;
    int64_t total_ml = 0;
    uint32_t count = 0;
    int32_t min_ml = 0, max_ml = 0;
    uint32_t unknown_time = 0, invalid = 0, watering = 0, unreadable = 0;

    /* Preserve the shipped hot-only source even when SD export is available.
     * Inspect every physical slot: count-based iteration can miss valid records
     * after recovered corrupt slots. Never merge rings without record identity. */
    uint32_t n = irr_history_capacity(hist());
    for (uint32_t i = 0; i < n; i++) {
        irr_history_sample_t s;
        int rc = irr_history_read_physical(hist(), i, &s);
        if (rc != IRR_HISTORY_OK) {
            if (rc != IRR_HISTORY_ERR_RANGE) {
                unreadable++;
            }
            continue;
        }
        if (s.channel != IRR_HISTORY_CH_WATERING) {
            continue;
        }
        watering++;
        bool time_valid = (s.flags & IRR_HISTORY_FLAG_TIME_VALID) != 0u;
        if (!time_valid) {
            unknown_time++;
        }
        if ((s.flags & IRR_HISTORY_FLAG_SAMPLE_VALID) == 0u) {
            invalid++;
            continue;
        }
        /* No-range compatibility includes valid scalars with unknown time.
         * A range must never assign those records a fabricated timestamp. */
        if (ranged && (!time_valid || (have_start && s.ts_epoch < start) ||
                       (have_end && s.ts_epoch >= end))) {
            continue;
        }
        if ((s.value > 0 && total_ml > INT64_MAX - s.value) ||
            (s.value < 0 && total_ml < INT64_MIN - s.value)) {
            internal_error(resp);
            return;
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

    char buf[1536];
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
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "range");
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "start");
    if (have_start) { irr_json_w_int(&w, start); } else { irr_json_w_null(&w); }
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "end");
    if (have_end) { irr_json_w_int(&w, end); } else { irr_json_w_null(&w); }
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "semantics");
    irr_json_w_string(&w, "[start,end)");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "applied");
    irr_json_w_bool(&w, ranged);
    irr_json_w_obj_end(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "coverage");
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "source");
    irr_json_w_string(&w, "hot");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "source_policy");
    irr_json_w_string(&w, "hot_only");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "retained_count");
    irr_json_w_uint(&w, irr_history_count(hist()));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "capacity");
    irr_json_w_uint(&w, n);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "evictions");
    irr_json_w_uint(&w, irr_history_evicted(hist()));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "gaps");
    irr_json_w_uint(&w, irr_history_gaps(hist()));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "unreadable_count");
    irr_json_w_uint(&w, unreadable);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "watering_count");
    irr_json_w_uint(&w, watering);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "unknown_time_count");
    irr_json_w_uint(&w, unknown_time);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "unknown_time_policy");
    irr_json_w_string(&w, ranged ? "excluded" : "included_legacy_no_range");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "invalid_sample_count");
    irr_json_w_uint(&w, invalid);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "complete");
    irr_json_w_bool(&w, false);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "qualification");
    irr_json_w_string(&w, "retained_only");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "aggregation");
    irr_json_w_string(&w, "legacy_watering_scalar");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "owner_ledger");
    irr_json_w_bool(&w, false);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "per_zone");
    irr_json_w_bool(&w, false);
    irr_json_w_obj_end(&w);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

/** @brief Handle GET /history/logs. */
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

/** @brief Qualified retained scalar export; never a complete merged history.
 * @req FLS-T-007
 * @req UI-T-001
 */
static void handle_history_export_qualified(const irr_http_request_t *req,
                                          irr_http_response_t *resp)
{
    int64_t start = 0, end = 0;
    bool have_start = false, have_end = false;
    if (!usage_range(req, &start, &end, &have_start, &have_end)) {
        bad_request(resp);
        return;
    }
    const bool sd = g_sd_ready;
    const irr_history_t *src = sd ? &g_sd_history : hist();
    const irr_history_t before = *src;
    if (before.media == NULL || before.slot_count == 0u) {
        const char *error = "{\"error\":\"history_unavailable\"}";
        irr_http_respond_json(resp, 503, error, strlen(error));
        return;
    }
    char start_text[32] = "null", end_text[32] = "null";
    if (have_start) (void)snprintf(start_text, sizeof(start_text), "\"%" PRId64 "\"", start);
    if (have_end) (void)snprintf(end_text, sizeof(end_text), "\"%" PRId64 "\"", end);
    char page[4096];
    int length = snprintf(page, sizeof(page),
        "{\"schema\":1,\"read_only\":true,\"source\":\"%s\","
        "\"source_policy\":\"sd_else_hot_not_merged\",\"value_kind\":\"legacy_signed_scalar\","
        "\"unit\":null,\"owner_ledger\":false,\"per_zone\":false,"
        "\"ordering\":\"retained_physical_ring_order\","
        "\"range\":{\"start\":%s,\"end\":%s,\"basis\":\"utc_epoch_s\",\"end_exclusive\":true},"
        "\"entries\":[", sd ? "sd" : "hot", start_text, end_text);
    if (length < 0 || (size_t)length >= sizeof(page)) {
        internal_error(resp);
        return;
    }
    irr_http_chunked_begin(resp, 200, "application/json; charset=utf-8");
    irr_http_send_chunk(resp, (const uint8_t *)page, (size_t)length);
    if (resp->write_failed) return;

    uint32_t readable = 0, unreadable = 0, empty = 0, unknown_time = 0;
    uint32_t invalid = 0, outside = 0, returned = 0;
    size_t used = 0;
    const uint32_t oldest = irr_history_oldest_slot(&before);
    /* Physical-slot traversal preserves later records after recovered holes.
     * The owner serializes normal writers; counters also detect reentrant changes.
     * This is not a byte-pinned media snapshot or a hot/SD reconciliation. */
    for (uint32_t i = 0; i < before.slot_count; ++i) {
        irr_history_sample_t sample;
        int rc = irr_history_read_physical(&before, (oldest + i) % before.slot_count, &sample);
        if (rc != IRR_HISTORY_OK) {
            if (rc == IRR_HISTORY_ERR_RANGE) ++empty;
            else ++unreadable;
            continue;
        }
        ++readable;
        bool valid = (sample.flags & IRR_HISTORY_FLAG_SAMPLE_VALID) != 0u;
        if (!valid) ++invalid;
        if ((sample.flags & IRR_HISTORY_FLAG_TIME_VALID) == 0u) {
            ++unknown_time;
            continue;
        }
        if ((have_start && sample.ts_epoch < start) || (have_end && sample.ts_epoch >= end)) {
            ++outside;
            continue;
        }
        char row[256];
        length = snprintf(row, sizeof(row),
            "%s{\"seq\":%u,\"channel\":\"%s\",\"channel_id\":%u,"
            "\"ts_epoch\":\"%" PRId64 "\",\"value\":%d,\"time_valid\":true,\"sample_valid\":%s}",
            returned == 0u ? "" : ",", sample.seq, wc_channel_str(sample.channel),
            (unsigned)sample.channel, sample.ts_epoch, (int)sample.value, valid ? "true" : "false");
        if (length < 0 || (size_t)length >= sizeof(row)) return;
        if (used + (size_t)length > sizeof(page)) {
            irr_http_send_chunk(resp, (const uint8_t *)page, used);
            if (resp->write_failed) return;
            used = 0;
        }
        memcpy(page + used, row, (size_t)length);
        used += (size_t)length;
        ++returned;
    }
    if (used != 0u) {
        irr_http_send_chunk(resp, (const uint8_t *)page, used);
        if (resp->write_failed) return;
    }
    bool unchanged = sd == g_sd_ready && src->media == before.media &&
        src->base_off == before.base_off && src->slot_count == before.slot_count &&
        src->head == before.head && src->next_seq == before.next_seq &&
        src->count == before.count && src->evicted == before.evicted &&
        src->gaps == before.gaps && src->wrapped == before.wrapped;
    length = snprintf(page, sizeof(page),
        "],\"coverage\":{\"reported_retained_count\":%u,\"capacity\":%u,"
        "\"evictions\":%u,\"recorded_gaps\":%u,\"readable_count\":%u,"
        "\"unreadable_count\":%u,\"empty_slots\":%u,\"unknown_time_count\":%u,"
        "\"unknown_time_policy\":\"excluded\",\"invalid_sample_count\":%u,"
        "\"outside_range_count\":%u,\"returned_count\":%u,"
        "\"source_counters_unchanged\":%s,\"scan_complete\":%s,"
        "\"complete\":false,\"qualification\":\"retained_only_not_media_snapshot\"}}",
        before.count, before.slot_count, before.evicted, before.gaps, readable,
        unreadable, empty, unknown_time, invalid, outside, returned,
        unchanged ? "true" : "false", unchanged ? "true" : "false");
    if (length < 0 || (size_t)length >= sizeof(page)) return;
    irr_http_send_chunk(resp, (const uint8_t *)page, (size_t)length);
    if (!resp->write_failed) irr_http_chunked_end(resp);
}

/* Strict paging is local to this route; legacy query/export semantics stay intact. */
typedef struct {
    bool sd, have_start, have_end, pinned;
    uint8_t channel;
    int64_t start, end;
    uint32_t cursor, limit;
    char snapshot[65];
} history_page_query_t;

static bool history_page_decimal(const char *s, bool signed_value, int64_t *out)
{
    bool negative = *s == '-';
    if (negative) {
        if (!signed_value) return false;
        ++s;
    }
    if (*s < '0' || *s > '9' || (*s == '0' && (s[1] != '\0' || negative)))
        return false;
    uint64_t value = 0;
    uint64_t max = negative ? (uint64_t)INT64_MAX + 1u : (uint64_t)INT64_MAX;
    for (; *s != '\0'; ++s) {
        if (*s < '0' || *s > '9') return false;
        unsigned digit = (unsigned)(*s - '0');
        if (value > (max - digit) / 10u) return false;
        value = value * 10u + digit;
    }
    *out = negative ? (value == (uint64_t)INT64_MAX + 1u ? INT64_MIN : -(int64_t)value)
                    : (int64_t)value;
    return true;
}

static bool history_page_query(const irr_http_request_t *req, history_page_query_t *q)
{
    memset(q, 0, sizeof(*q));
    q->sd = g_sd_ready;
    q->channel = IRR_QUERY_CHANNEL_ANY;
    q->limit = 16u;
    const char *names[] = {"source", "channel", "start", "end", "limit", "cursor", "snapshot"};
    unsigned seen = 0;
    const char *p = req->query;
    while (*p != '\0') {
        const char *end = strchr(p, '&');
        if (end == NULL) end = p + strlen(p);
        const char *eq = memchr(p, '=', (size_t)(end - p));
        if (eq == NULL || eq == p || eq + 1 == end) return false;
        unsigned key;
        for (key = 0; key < 7u; ++key)
            if (strlen(names[key]) == (size_t)(eq - p) &&
                memcmp(p, names[key], (size_t)(eq - p)) == 0) break;
        if (key == 7u || (seen & (1u << key)) != 0u) return false;
        seen |= 1u << key;
        char value[65];
        size_t length = (size_t)(end - eq - 1);
        if (length >= sizeof(value)) return false;
        memcpy(value, eq + 1, length);
        value[length] = '\0';
        int64_t number;
        switch (key) {
        case 0:
            if (strcmp(value, "sd") == 0) q->sd = true;
            else if (strcmp(value, "hot") == 0) q->sd = false;
            else return false;
            break;
        case 1:
            if (strcmp(value, "any") == 0) q->channel = IRR_QUERY_CHANNEL_ANY;
            else if (strcmp(value, "telemetry") == 0) q->channel = IRR_HISTORY_CH_TELEMETRY;
            else if (strcmp(value, "event") == 0) q->channel = IRR_HISTORY_CH_EVENT;
            else if (strcmp(value, "checkrun") == 0) q->channel = IRR_HISTORY_CH_CHECKRUN;
            else if (strcmp(value, "watering") == 0) q->channel = IRR_HISTORY_CH_WATERING;
            else return false;
            break;
        case 2: case 3:
            if (!history_page_decimal(value, true, &number)) return false;
            if (key == 2u) { q->have_start = true; q->start = number; }
            else { q->have_end = true; q->end = number; }
            break;
        case 4: case 5:
            if (!history_page_decimal(value, false, &number) || number > UINT32_MAX)
                return false;
            if (key == 4u) {
                if (number < 1 || number > 32) return false;
                q->limit = (uint32_t)number;
            } else q->cursor = (uint32_t)number;
            break;
        case 6:
            if (length != 64u) return false;
            for (size_t i = 0; i < length; ++i)
                if (!((value[i] >= '0' && value[i] <= '9') ||
                      (value[i] >= 'a' && value[i] <= 'f'))) return false;
            memcpy(q->snapshot, value, sizeof(q->snapshot));
            q->pinned = true;
            break;
        }
        if (*end == '\0') break;
        p = end + 1;
        if (*p == '\0') return false;
    }
    return ((seen & (1u << 5)) != 0u) == q->pinned &&
        !(q->have_start && q->have_end && q->start >= q->end);
}

typedef struct {
    irr_history_sample_t entries[32];
    uint32_t returned, matched, readable, unreadable, empty, unknown, invalid;
    char snapshot[65];
} history_page_scan_t;

/* Canonical fixed-width hash fields avoid struct padding, endianness and pointers. */
static void history_page_hash_u64(irr_sha256_ctx_t *hash, uint64_t value)
{
    uint8_t bytes[8];
    for (unsigned i = 0; i < 8u; ++i) bytes[i] = (uint8_t)(value >> (56u - 8u * i));
    (void)irr_sha256_update(hash, bytes, sizeof(bytes));
}

static void history_page_scan(const irr_history_t *src, const history_page_query_t *q,
                              history_page_scan_t *scan)
{
    memset(scan, 0, sizeof(*scan));
    irr_sha256_ctx_t hash;
    (void)irr_sha256_init(&hash);
    static const char domain[] = "wc-scalar-pages-schema1";
    (void)irr_sha256_update(&hash, domain, sizeof(domain));
    const uint64_t fields[] = {q->sd, q->channel, q->have_start, (uint64_t)q->start,
        q->have_end, (uint64_t)q->end, src->base_off, src->slot_count, src->head,
        src->next_seq, src->count, src->evicted, src->gaps, src->wrapped};
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i)
        history_page_hash_u64(&hash, fields[i]);
    uint32_t oldest = irr_history_oldest_slot(src);
    /* O(capacity) per scan, including the legacy ~3.4 MB SD region. This is a
     * host contract, not low-latency target qualification or media authenticity.
     * The owner serializes writers; verify again before any response is emitted. */
    for (uint32_t i = 0; i < src->slot_count; ++i) {
        irr_history_sample_t s;
        int rc = irr_history_read_physical(src, (oldest + i) % src->slot_count, &s);
        history_page_hash_u64(&hash, (uint64_t)(int64_t)rc);
        if (rc != IRR_HISTORY_OK) {
            if (rc == IRR_HISTORY_ERR_RANGE) ++scan->empty;
            else ++scan->unreadable;
            continue;
        }
        history_page_hash_u64(&hash, s.seq);
        history_page_hash_u64(&hash, s.channel);
        history_page_hash_u64(&hash, s.flags);
        history_page_hash_u64(&hash, (uint64_t)s.ts_epoch);
        history_page_hash_u64(&hash, (uint64_t)(int64_t)s.value);
        ++scan->readable;
        bool time_valid = (s.flags & IRR_HISTORY_FLAG_TIME_VALID) != 0u;
        if (!time_valid) ++scan->unknown;
        if ((s.flags & IRR_HISTORY_FLAG_SAMPLE_VALID) == 0u) ++scan->invalid;
        if (q->channel != IRR_QUERY_CHANNEL_ANY && s.channel != q->channel) continue;
        if ((q->have_start || q->have_end) && !time_valid) continue;
        if ((q->have_start && s.ts_epoch < q->start) ||
            (q->have_end && s.ts_epoch >= q->end)) continue;
        if (scan->matched >= q->cursor && scan->returned < q->limit)
            scan->entries[scan->returned++] = s;
        ++scan->matched;
    }
    uint8_t digest[IRR_SHA256_BYTES];
    (void)irr_sha256_final(&hash, digest);
    static const char hex[] = "0123456789abcdef";
    for (unsigned i = 0; i < IRR_SHA256_BYTES; ++i) {
        scan->snapshot[2u * i] = hex[digest[i] >> 4];
        scan->snapshot[2u * i + 1u] = hex[digest[i] & 15u];
    }
    scan->snapshot[64] = '\0';
}

/** @brief Strict read-only retained scalar pages. @req FLS-T-007 @req UI-T-001 */
static void handle_history_pages(const irr_http_request_t *req, irr_http_response_t *resp)
{
    history_page_query_t q;
    if (!history_page_query(req, &q)) { bad_request(resp); return; }
    const irr_history_t *src = q.sd ? &g_sd_history : hist();
    if ((q.sd && !g_sd_ready) || src->media == NULL || src->slot_count == 0u) {
        const char *error = "{\"error\":\"history_unavailable\"}";
        irr_http_respond_json(resp, 503, error, strlen(error));
        return;
    }
    const irr_history_t before = *src;
    history_page_scan_t scan, verify;
    history_page_scan(&before, &q, &scan);
    history_page_scan(src, &q, &verify);
    if (strcmp(scan.snapshot, verify.snapshot) != 0 ||
        (q.pinned && strcmp(q.snapshot, scan.snapshot) != 0)) {
        const char *error = "{\"error\":\"snapshot_changed\"}";
        irr_http_respond_json(resp, 409, error, strlen(error));
        return;
    }
    if (q.cursor > scan.matched) {
        const char *error = "{\"error\":\"invalid_cursor\"}";
        irr_http_respond_json(resp, 400, error, strlen(error));
        return;
    }
    char buf[12288], start[32] = "null", end[32] = "null", next[32] = "null";
    if (q.have_start) (void)snprintf(start, sizeof(start), "\"%" PRId64 "\"", q.start);
    if (q.have_end) (void)snprintf(end, sizeof(end), "\"%" PRId64 "\"", q.end);
    bool complete = q.cursor + scan.returned == scan.matched;
    if (!complete) (void)snprintf(next, sizeof(next), "\"%u\"", q.cursor + scan.returned);
    int n = snprintf(buf, sizeof(buf),
        "{\"schema\":1,\"read_only\":true,\"source\":\"%s\","
        "\"source_policy\":\"selected_source_not_merged\",\"snapshot\":\"%s\","
        "\"snapshot_basis\":\"sha256_logical_projection_not_media_authentication\","
        "\"cursor\":\"%u\",\"next_cursor\":%s,\"limit\":%u,\"page_complete\":%s,"
        "\"channel\":\"%s\",\"range\":{\"start\":%s,\"end\":%s,\"basis\":\"utc_epoch_s\",\"end_exclusive\":true},"
        "\"ordering\":\"retained_physical_ring_order\",\"value_kind\":\"legacy_signed_scalar\","
        "\"unit\":null,\"owner_ledger\":false,\"per_zone\":false,\"entries\":[",
        q.sd ? "sd" : "hot", scan.snapshot, q.cursor, next, q.limit,
        complete ? "true" : "false", q.channel == IRR_QUERY_CHANNEL_ANY ? "any" : wc_channel_str(q.channel), start, end);
    if (n < 0 || (size_t)n >= sizeof(buf)) { internal_error(resp); return; }
    size_t used = (size_t)n;
    for (uint32_t i = 0; i < scan.returned; ++i) {
        const irr_history_sample_t *s = &scan.entries[i];
        n = snprintf(buf + used, sizeof(buf) - used,
            "%s{\"seq\":%u,\"channel\":\"%s\",\"channel_id\":%u,\"ts_epoch\":\"%" PRId64 "\","
            "\"value\":%d,\"flags\":%u,\"time_valid\":%s,\"sample_valid\":%s}",
            i == 0u ? "" : ",", s->seq, wc_channel_str(s->channel), (unsigned)s->channel,
            s->ts_epoch, (int)s->value, (unsigned)s->flags,
            (s->flags & IRR_HISTORY_FLAG_TIME_VALID) != 0u ? "true" : "false",
            (s->flags & IRR_HISTORY_FLAG_SAMPLE_VALID) != 0u ? "true" : "false");
        if (n < 0 || (size_t)n >= sizeof(buf) - used) { internal_error(resp); return; }
        used += (size_t)n;
    }
    n = snprintf(buf + used, sizeof(buf) - used,
        "],\"coverage\":{\"complete\":false,\"qualification\":\"retained_only\","
        "\"scan_complete\":true,\"reported_retained_count\":%u,\"capacity\":%u,"
        "\"evictions\":%u,\"recorded_gaps\":%u,\"readable_count\":%u,\"unreadable_count\":%u,"
        "\"empty_slots\":%u,\"unknown_time_count\":%u,\"invalid_sample_count\":%u,"
        "\"unknown_time_policy\":\"%s\",\"matching_count\":%u,\"returned_count\":%u}}",
        before.count, before.slot_count, before.evicted, before.gaps, scan.readable,
        scan.unreadable, scan.empty, scan.unknown, scan.invalid,
        q.have_start || q.have_end ? "excluded" : "included_without_range", scan.matched, scan.returned);
    if (n < 0 || (size_t)n >= sizeof(buf) - used) { internal_error(resp); return; }
    irr_http_respond_json(resp, 200, buf, used + (size_t)n);
}

/** @brief Handle GET /history/export with chunked output. */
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

    /* Long-term ring when attached; the hot ring is the smaller fallback.
     * Pages are emitted as HTTP chunks so RAM stays bounded regardless of the
     * number of retained samples. */
    const irr_history_t *src = g_sd_ready ? &g_sd_history : hist();
    const uint32_t total = irr_history_count(src);

    irr_http_chunked_begin(resp, 200,
                           as_json ? "application/json; charset=utf-8" : "text/csv");
    if (as_json) {
        (void)irr_http_send_chunk(resp, (const uint8_t *)"[", 1u);
    } else {
        static const char header[] = "seq,channel,ts,value,valid\n";
        (void)irr_http_send_chunk(resp, (const uint8_t *)header, sizeof(header) - 1u);
    }

    char page[4096];
    size_t plen = 0;
    bool first = true;
    for (uint32_t i = 0; i < total; i++) {
        irr_history_sample_t s;
        if (irr_history_sample(src, i, &s) != IRR_HISTORY_OK) {
            continue;
        }
        if ((s.flags & IRR_HISTORY_FLAG_TIME_VALID) == 0u ||
            s.ts_epoch < start || s.ts_epoch >= end) {
            continue;
        }
        char row[192];
        int rn;
        if (as_json) {
            rn = snprintf(row, sizeof(row),
                          "%s{\"seq\":%u,\"channel\":\"%s\",\"ts_epoch\":%lld,"
                          "\"value\":%d,\"time_valid\":true}",
                          first ? "" : ",", s.seq, wc_channel_str(s.channel),
                          (long long)s.ts_epoch, (int)s.value);
        } else {
            rn = snprintf(row, sizeof(row), "%u,%s,%lld,%d,%u\n",
                          s.seq, wc_channel_str(s.channel),
                          (long long)s.ts_epoch, (int)s.value,
                          (s.flags & IRR_HISTORY_FLAG_TIME_VALID) != 0u ? 1u : 0u);
        }
        if (rn <= 0 || (size_t)rn >= sizeof(row)) {
            continue;
        }
        if (plen + (size_t)rn > sizeof(page)) {
            (void)irr_http_send_chunk(resp, (const uint8_t *)page, plen);
            plen = 0;
        }
        memcpy(&page[plen], row, (size_t)rn);
        plen += (size_t)rn;
        first = false;
        if (plen >= sizeof(page) - sizeof(row)) {
            (void)irr_http_send_chunk(resp, (const uint8_t *)page, plen);
            plen = 0;
        }
    }
    if (plen != 0u) {
        (void)irr_http_send_chunk(resp, (const uint8_t *)page, plen);
    }
    if (as_json) {
        (void)irr_http_send_chunk(resp, (const uint8_t *)"]", 1u);
    }
    irr_http_chunked_end(resp);
}

/* ---- maintenance ------------------------------------------------------ */

/** @brief Map a maintenance operation to its string token. */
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

/** @brief Handle GET /maintenance. */
static void handle_maintenance_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    if (owner_attached()) {
        irr_budget_t budget = {0};
        irr_operation_budget_profile_t profile = {0};
        bool ready = false, durable = false;
        bool available = irr_wc_operation_read_budget(&budget, &profile, &ready, &durable);
        char ledger[1024] = "null";
        if (available) {
            char inventory[24] = "null";
            if (budget.tank_known)
                (void)snprintf(inventory, sizeof(inventory), "\"%" PRIu64 "\"", budget.available_ul);
            int n = snprintf(ledger, sizeof(ledger),
                "{\"profile_id\":\"%" PRIu64 "\",\"profile_known\":%s,\"ready\":%s,"
                "\"tank_known\":%s,\"uncertain\":%s,\"capacity_ul\":\"%" PRIu64 "\","
                "\"protected_reserve_ul\":\"%" PRIu64 "\",\"inventory_ul\":%s,"
                "\"conservative_inventory_ul\":\"%" PRIu64 "\",\"spendable_ul\":\"%" PRIu64 "\","
                "\"lifetime_conservative_charge_ul\":\"%" PRIu64 "\",\"lifetime_charge_saturated\":%s,"
                "\"high_water_id\":\"%" PRIu64 "\",\"configured_zones\":%u}",
                profile.id, profile.id ? "true" : "false", ready ? "true" : "false",
                budget.tank_known ? "true" : "false", budget.uncertain ? "true" : "false",
                budget.capacity_ul, budget.reserve_ul, inventory, budget.available_ul,
                irr_budget_spendable(&budget), budget.lifetime_consumed_ul,
                budget.lifetime_consumed_ul == UINT64_MAX ? "true" : "false",
                budget.high_water_id, (unsigned)profile.count);
            if (n < 0 || (size_t)n >= sizeof(ledger)) {
                internal_error(resp);
                return;
            }
        }
        char body[1536];
        int n = snprintf(body, sizeof(body),
            "{\"source\":\"owner\",\"read_only\":true,\"readable\":%s,\"available\":%s,"
            "\"durable\":%s,\"budget\":%s,\"capabilities\":{\"fill\":false,\"prime\":false,"
            "\"blowout\":false,\"load\":false,\"reconcile\":false}}",
            available ? "true" : "false", available ? "true" : "false",
            available ? durable ? "true" : "false" : "null", ledger);
        if (n < 0 || (size_t)n >= sizeof(body)) {
            internal_error(resp);
            return;
        }
        irr_http_respond_json(resp, 200, body, (size_t)n);
        return;
    }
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
/** @brief Read a required positive volume_ml; -1 on error. */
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

/** @brief Handle POST /maintenance/fill. */
static void handle_maintenance_fill(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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

/** @brief Handle POST /maintenance/blowout. */
static void handle_maintenance_blowout(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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

/** @brief Handle POST /maintenance/load. */
static void handle_maintenance_load(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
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

/* ---- per-zone irrigation + settings + control/watering handlers --------- */

/**
 * @brief Copy the present zone records.
 */
size_t irr_wc_api_get_zones(irr_wc_zone_cfg_t *out, size_t cap)
{
    zones_seed();
    size_t n = 0;
    for (uint8_t i = 0; i < IRR_WC_MAX_ZONES; i++) {
        const irr_wc_zone_t *z = &g_zones[i];
        if (!z->present) {
            continue;
        }
        if (out != NULL && n < cap) {
            irr_wc_zone_cfg_t *o = &out[n];
            memset(o, 0, sizeof(*o));
            o->kind = z->kind;
            memcpy(o->vc_serial, z->vc_serial, sizeof(o->vc_serial));
            o->pc_id = z->pc_id;
            o->line_id = z->line_id;
            o->irrigation_mode = z->irrigation_mode;
            o->volume_ml = z->volume_ml;
            o->target_moisture_pct = z->target_moisture_pct;
            o->max_duration_s = z->max_duration_s;
            o->period = z->period;
            memcpy(o->start_time, z->start_time, sizeof(o->start_time));
            o->weekday_mask = z->weekday_mask;
            o->interval_days = z->interval_days;
            o->interval_basis = z->interval_basis;
            o->explicit_schedule = z->explicit_schedule;
            o->network_type = z->network_type;
        }
        n++;
    }
    return n;
}

/** @brief Write one zone configuration as JSON. */
static void zone_write(irr_json_writer_t *w, const irr_wc_zone_t *z)
{
    irr_json_w_obj_begin(w);
    irr_json_w_key(w, "kind");
    irr_json_w_string(w, wc_zone_kind_str(z->kind));
    irr_json_w_comma(w);
    if (z->kind == IRR_WC_ZONE_KIND_VC) {
        irr_json_w_key(w, "vc_serial");
        irr_json_w_string(w, z->vc_serial);
    } else {
        irr_json_w_key(w, "pc_id");
        irr_json_w_uint(w, z->pc_id);
        irr_json_w_comma(w);
        irr_json_w_key(w, "line_id");
        irr_json_w_uint(w, z->line_id);
    }
    irr_json_w_comma(w);
    irr_json_w_key(w, "irrigation_mode");
    irr_json_w_string(w, wc_zone_mode_str(z->irrigation_mode));
    irr_json_w_comma(w);
    irr_json_w_key(w, "volume_ml");
    irr_json_w_int(w, z->volume_ml);
    irr_json_w_comma(w);
    irr_json_w_key(w, "target_moisture_pct");
    irr_json_w_int(w, z->target_moisture_pct);
    irr_json_w_comma(w);
    irr_json_w_key(w, "max_duration_s");
    irr_json_w_int(w, z->max_duration_s);
    irr_json_w_comma(w);
    irr_json_w_key(w, "network_type");
    irr_json_w_string(w, wc_net_type_str(z->network_type));
    irr_json_w_comma(w);
    irr_json_w_key(w, "schedule");
    irr_json_w_obj_begin(w);
    irr_json_w_key(w, "period");
    irr_json_w_string(w, wc_zone_period_str(z->period));
    irr_json_w_comma(w);
    irr_json_w_key(w, "start_time");
    irr_json_w_string(w, z->start_time);
    irr_json_w_comma(w);
    irr_json_w_key(w, "weekday_mask");
    irr_json_w_uint(w, z->weekday_mask);
    irr_json_w_comma(w);
    irr_json_w_key(w, "interval_days");
    irr_json_w_uint(w, z->interval_days);
    irr_json_w_comma(w);
    irr_json_w_key(w, "interval_basis");
    irr_json_w_string(w, wc_zone_basis_str(z->interval_basis));
    irr_json_w_obj_end(w);
    irr_json_w_obj_end(w);
}

/* GET /config/zones: topology tree (backward-compatible) + per-zone irrigation. */
/** @brief Handle GET /config/zones. */
static void handle_config_zones(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (irr_wc_configuration_attached()) {
        irr_wc_configuration_zones(req, resp);
        return;
    }
    (void)req;
    irr_wc_topology_t topo;
    const bool have_net = wc_read_topology(&topo);
    zones_seed();
    if (have_net) {
        for (uint8_t li = 0; li < topo.line_count; li++) {
            for (uint8_t zi = 0; zi < IRR_WC_MAX_ZONES; zi++) {
                if (g_zones[zi].present && g_zones[zi].kind == IRR_WC_ZONE_KIND_LINE &&
                    g_zones[zi].line_id == topo.lines[li].id) {
                    g_zones[zi].network_type = topo.lines[li].network_type;
                }
            }
        }
    }

    char buf[16384];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "write_fenced");
    irr_json_w_bool(&w, g_zone_write_fenced);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "configured");
    irr_json_w_bool(&w, have_net && topo.configured);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "zones");
    irr_json_w_array_begin(&w);
    if (have_net) {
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
            irr_json_w_comma(&w);
            irr_json_w_key(&w, "network_type");
            irr_json_w_string(&w, wc_net_type_str(topo.lines[li].network_type));
            irr_json_w_obj_end(&w);
        }
    }
    irr_json_w_array_end(&w);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "irrigation");
    irr_json_w_array_begin(&w);
    bool first = true;
    for (uint8_t i = 0; i < IRR_WC_MAX_ZONES; i++) {
        if (!g_zones[i].present) {
            continue;
        }
        if (!first) {
            irr_json_w_comma(&w);
        }
        first = false;
        zone_write(&w, &g_zones[i]);
    }
    irr_json_w_array_end(&w);
    irr_json_w_obj_end(&w);
    if (w.overflow) {
        internal_error(resp);
        return;
    }
    respond_json_body(resp, 200, &w);
}

/* POST /config/zones: update one zone's irrigation config (subset patch). */
/** @brief Handle POST /config/zones. */
static void handle_config_zones_post(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);

    uint8_t kind = IRR_WC_ZONE_KIND_VC;
    char serial[16];
    serial[0] = '\0';
    int64_t pc_id = 0, line_id = 0;
    bool have_kind = false, have_serial = false, have_pc = false, have_line = false;
    bool have_mode = false, have_volume = false, have_target = false, have_maxdur = false;
    int64_t mode = 0, volume = 0, target = 0, maxdur = 0;
    /* schedule sub-object */
    bool have_sched = false;
    bool have_wd = false, have_days = false, have_period = false, have_basis = false;
    int64_t sched_period = -1, sched_wd = -1, sched_days = -1, sched_basis = -1;
    char sched_start[16];
    sched_start[0] = '\0';
    bool have_start = false;

    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "kind") == 0) {
            char k[16];
            if (have_kind || !irr_json_read_string(&r, k, sizeof(k))) { bad_request(resp); return; }
            if (strcmp(k, "line") == 0) {
                kind = IRR_WC_ZONE_KIND_LINE;
            } else if (strcmp(k, "vc") == 0) {
                kind = IRR_WC_ZONE_KIND_VC;
            } else {
                bad_request(resp);
                return;
            }
            have_kind = true;
        } else if (strcmp(key, "vc_serial") == 0) {
            if (have_serial || !irr_json_read_string(&r, serial, sizeof(serial))) { bad_request(resp); return; }
            have_serial = true;
        } else if (strcmp(key, "pc_id") == 0) {
            if (have_pc || !irr_json_read_int(&r, &pc_id)) { bad_request(resp); return; }
            have_pc = true;
        } else if (strcmp(key, "line_id") == 0) {
            if (have_line || !irr_json_read_int(&r, &line_id)) { bad_request(resp); return; }
            have_line = true;
        } else if (strcmp(key, "irrigation_mode") == 0) {
            char m[16];
            if (have_mode || !irr_json_read_string(&r, m, sizeof(m))) { bad_request(resp); return; }
            if (strcmp(m, "moisture") == 0) {
                mode = IRR_WC_ZONE_MOISTURE;
            } else if (strcmp(m, "volume") == 0) {
                mode = IRR_WC_ZONE_VOLUME;
            } else {
                bad_request(resp);
                return;
            }
            have_mode = true;
        } else if (strcmp(key, "volume_ml") == 0) {
            if (have_volume || !irr_json_read_int(&r, &volume)) { bad_request(resp); return; }
            have_volume = true;
        } else if (strcmp(key, "target_moisture_pct") == 0) {
            if (have_target || !irr_json_read_int(&r, &target)) { bad_request(resp); return; }
            have_target = true;
        } else if (strcmp(key, "max_duration_s") == 0) {
            if (have_maxdur || !irr_json_read_int(&r, &maxdur)) { bad_request(resp); return; }
            have_maxdur = true;
        } else if (strcmp(key, "schedule") == 0) {
            if (have_sched || !irr_json_begin_object(&r)) { bad_request(resp); return; }
            char sk[32];
            while (irr_json_next_key(&r, sk, sizeof(sk))) {
                if (strcmp(sk, "period") == 0) {
                    char p[16];
                    if (have_period || !irr_json_read_string(&r, p, sizeof(p))) { bad_request(resp); return; }
                    have_period = true;
                    int v = wc_zone_period_from_str(p);
                    if (v < 0) { bad_request(resp); return; }
                    sched_period = v;
                } else if (strcmp(sk, "start_time") == 0) {
                    if (have_start || !irr_json_read_string(&r, sched_start, sizeof(sched_start))) { bad_request(resp); return; }
                    have_start = true;
                } else if (strcmp(sk, "weekday_mask") == 0) {
                    if (have_wd || !irr_json_read_int(&r, &sched_wd)) { bad_request(resp); return; }
                    have_wd = true;
                } else if (strcmp(sk, "interval_days") == 0) {
                    if (have_days || !irr_json_read_int(&r, &sched_days)) { bad_request(resp); return; }
                    have_days = true;
                } else if (strcmp(sk, "interval_basis") == 0) {
                    char b[16];
                    if (have_basis || !irr_json_read_string(&r, b, sizeof(b))) { bad_request(resp); return; }
                    have_basis = true;
                    if (strcmp(b, "month") == 0) {
                        sched_basis = IRR_WC_BASIS_MONTH;
                    } else if (strcmp(b, "week") == 0) {
                        sched_basis = IRR_WC_BASIS_WEEK;
                    } else {
                        bad_request(resp);
                        return;
                    }
                } else {
                    irr_json_skip_value(&r);
                }
            }
            if (!irr_json_end_object_value(&r)) { bad_request(resp); return; }
            have_sched = true;
        } else if (strcmp(key, "expected_revision") == 0) {
            bad_request(resp); return;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    if (have_volume && volume <= 0) { bad_request(resp); return; }
    if (have_target && (target < 0 || target > 100)) { bad_request(resp); return; }
    if (have_maxdur && maxdur <= 0) { bad_request(resp); return; }
    /* Reject values that would overflow/narrow on assignment (F21). */
    if (have_pc && (pc_id < 0 || pc_id > 255)) { bad_request(resp); return; }
    if (have_line && (line_id < 0 || line_id > 255)) { bad_request(resp); return; }
    if (have_volume && volume > INT32_MAX) { bad_request(resp); return; }
    if (have_maxdur && maxdur > INT32_MAX) { bad_request(resp); return; }
    if (have_sched) {
        if (have_wd && (sched_wd < 0 || sched_wd > 127)) { bad_request(resp); return; }
        if (have_days && (sched_days < 1 || sched_days > 255)) { bad_request(resp); return; }
    }
    if (have_sched && have_start) {
        int hh = 0, mm = 0;
        if (!wc_parse_hhmm(sched_start, &hh, &mm)) { bad_request(resp); return; }
    }

    zones_seed();
    irr_wc_zone_t *z = NULL;
    if (!have_kind || kind == IRR_WC_ZONE_KIND_VC) {
        if (!have_serial || serial[0] == '\0') { bad_request(resp); return; }
        zone_find_vc(serial, &z);
    } else {
        if (!have_pc || !have_line) { bad_request(resp); return; }
        zone_find_line((uint8_t)pc_id, (uint8_t)line_id, &z);
    }
    if (z == NULL) {
        not_found(resp);
        return;
    }
    irr_wc_zone_t candidate[IRR_WC_MAX_ZONES];
    memcpy(candidate, g_zones, sizeof(candidate));
    size_t zone_index = (size_t)(z - g_zones);
    z = &candidate[zone_index];
    if (have_period || have_start || have_wd || have_days || have_basis) {
        z->explicit_schedule = true;
    }
    if (have_mode) {
        z->irrigation_mode = (uint8_t)mode;
    }
    if (have_volume) {
        z->volume_ml = (int32_t)volume;
    }
    if (have_target) {
        z->target_moisture_pct = (int32_t)target;
    }
    if (have_maxdur) {
        z->max_duration_s = (int32_t)maxdur;
    }
    if (have_sched) {
        if (sched_period >= 0) {
            z->period = (uint8_t)sched_period;
        }
        if (have_start) {
            memcpy(z->start_time, sched_start, 6u);
        }
        if (sched_wd >= 0) {
            z->weekday_mask = (uint8_t)sched_wd;
        }
        if (sched_days >= 0) {
            z->interval_days = (uint8_t)sched_days;
        }
        if (sched_basis >= 0) {
            z->interval_basis = (uint8_t)sched_basis;
        }
    }

    if (memcmp(candidate, g_zones, sizeof(candidate)) != 0) {
        if (!zones_persist_candidate(candidate)) { internal_error(resp); return; }
        memcpy(g_zones, candidate, sizeof(candidate));
    }
    z = &g_zones[zone_index];

    char buf[512];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    zone_write(&w, z);
    respond_json_body(resp, 200, &w);
}

/* Zone editing (D4): forward the mutation to the world model (resync there). */
/** @brief Forward a zone mutation to the world model. */
static void handle_config_zones_edit(const irr_http_request_t *req, irr_http_response_t *resp,
                                     uint8_t op)
{
    if (owner_reject_legacy(resp)) return;
    if (g_world_src.zone_cmd == NULL) {
        not_found(resp);
        return;
    }
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    irr_wc_zone_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.op = op;
    bool have_pc = false, have_line = false, have_vc = false;
    int64_t pc = 0, line = 0, vc = 0;

    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "pc") == 0 || strcmp(key, "pc_id") == 0) {
            if (!irr_json_read_int(&r, &pc)) { bad_request(resp); return; }
            have_pc = true;
        } else if (strcmp(key, "line") == 0 || strcmp(key, "line_id") == 0) {
            if (!irr_json_read_int(&r, &line)) { bad_request(resp); return; }
            have_line = true;
        } else if (strcmp(key, "vc") == 0 || strcmp(key, "vc_id") == 0) {
            if (!irr_json_read_int(&r, &vc)) { bad_request(resp); return; }
            have_vc = true;
        } else if (strcmp(key, "serial") == 0) {
            if (!irr_json_read_string(&r, cmd.serial, sizeof(cmd.serial))) { bad_request(resp); return; }
        } else if (strcmp(key, "kind") == 0) {
            int64_t k = 0;
            if (!irr_json_read_int(&r, &k)) { bad_request(resp); return; }
            cmd.kind = (uint8_t)k;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }
    if (have_pc) {
        if (pc < 0 || pc > 255) { bad_request(resp); return; }
        cmd.pc_id = (uint8_t)pc;
    }
    if (have_line) {
        if (line < 0 || line > 255) { bad_request(resp); return; }
        cmd.line_id = (uint8_t)line;
    }
    if (have_vc) {
        if (vc < 0 || vc > 255) { bad_request(resp); return; }
        cmd.vc_id = (uint8_t)vc;
    }
    if (!g_world_src.zone_cmd(&cmd)) {
        not_found(resp);
        return;
    }
    zones_seed();
    if (op == IRR_WC_ZONE_RETYPE) {
        irr_wc_zone_t *z = NULL;
        zone_find_line(cmd.pc_id, cmd.line_id, &z);
        if (z != NULL) {
            z->network_type = cmd.kind;
        }
    }
    zones_persist();
    irr_http_respond_json(resp, 200, "{\"ok\":true}", 11);
}

/** @brief Handle POST /config/zones/add. */
static void handle_config_zones_add(const irr_http_request_t *req, irr_http_response_t *resp)
{
    handle_config_zones_edit(req, resp, IRR_WC_ZONE_ADD);
}

/** @brief Handle POST /config/zones/remove. */
static void handle_config_zones_remove(const irr_http_request_t *req, irr_http_response_t *resp)
{
    handle_config_zones_edit(req, resp, IRR_WC_ZONE_REMOVE);
}

/** @brief Handle POST /config/zones/retype. */
static void handle_config_zones_retype(const irr_http_request_t *req, irr_http_response_t *resp)
{
    handle_config_zones_edit(req, resp, IRR_WC_ZONE_RETYPE);
}

/** @brief Handle POST /config/zones/vc/replace. */
static void handle_config_zones_vc_replace(const irr_http_request_t *req, irr_http_response_t *resp)
{
    handle_config_zones_edit(req, resp, IRR_WC_ZONE_VC_REPLACE);
}

/** @brief Handle POST /config/zones/vc/reassign. */
static void handle_config_zones_vc_reassign(const irr_http_request_t *req, irr_http_response_t *resp)
{
    handle_config_zones_edit(req, resp, IRR_WC_ZONE_VC_REASSIGN);
}

/* ---- controller settings (D6) ------------------------------------------ */

/** @brief Handle GET /config/settings. */
static void handle_config_settings_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
    (void)req;
    char buf[1024];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "write_fenced");
    irr_json_w_bool(&w, g_settings_write_fenced);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "diagnostic_mode");
    irr_json_w_bool(&w, g_settings.diagnostic_mode);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "battery_alarm_pct");
    irr_json_w_int(&w, g_settings.battery_alarm_pct);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "battery_warn_pct");
    irr_json_w_int(&w, g_settings.battery_warn_pct);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "pressure_tolerance_pct");
    irr_json_w_int(&w, g_settings.pressure_tolerance_pct);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "pressure_alarm_pct");
    irr_json_w_int(&w, g_settings.pressure_alarm_pct);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "flow_tolerance_pct");
    irr_json_w_int(&w, g_settings.flow_tolerance_pct);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "temp_tolerance_mc");
    irr_json_w_int(&w, g_settings.temp_tolerance_mc);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "poll_period_ms");
    irr_json_w_int(&w, g_settings.poll_period_ms);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "timeout_ms");
    irr_json_w_int(&w, g_settings.timeout_ms);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "retry_delay_ms");
    irr_json_w_int(&w, g_settings.retry_delay_ms);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

/** @brief Handle POST /config/settings. */
static void handle_config_settings_post(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
    irr_wc_settings_t candidate = g_settings;
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    bool have[10] = {0};
    int64_t vals[10] = {0};
    bool have_diag = false, diag = false;

    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        int idx = -1;
        if (strcmp(key, "battery_alarm_pct") == 0) idx = 0;
        else if (strcmp(key, "battery_warn_pct") == 0) idx = 1;
        else if (strcmp(key, "pressure_tolerance_pct") == 0) idx = 2;
        else if (strcmp(key, "pressure_alarm_pct") == 0) idx = 3;
        else if (strcmp(key, "flow_tolerance_pct") == 0) idx = 4;
        else if (strcmp(key, "temp_tolerance_mc") == 0) idx = 5;
        else if (strcmp(key, "poll_period_ms") == 0) idx = 6;
        else if (strcmp(key, "timeout_ms") == 0) idx = 7;
        else if (strcmp(key, "retry_delay_ms") == 0) idx = 8;
        else if (strcmp(key, "diagnostic_mode") == 0) {
            if (have_diag || !irr_json_read_bool(&r, &diag)) { bad_request(resp); return; }
            have_diag = true;
            continue;
        }
        if (strcmp(key, "expected_revision") == 0) { bad_request(resp); return; }
        if (idx < 0) {
            irr_json_skip_value(&r);
            continue;
        }
        if (have[idx] || !irr_json_read_int(&r, &vals[idx])) { bad_request(resp); return; }
        have[idx] = true;
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    for (int i = 0; i < 10; i++) {
        if (have[i] && (vals[i] < 0 || vals[i] > INT32_MAX)) {
            bad_request(resp);
            return;
        }
    }

    if (have[0]) candidate.battery_alarm_pct = (int32_t)vals[0];
    if (have[1]) candidate.battery_warn_pct = (int32_t)vals[1];
    if (have[2]) candidate.pressure_tolerance_pct = (int32_t)vals[2];
    if (have[3]) candidate.pressure_alarm_pct = (int32_t)vals[3];
    if (have[4]) candidate.flow_tolerance_pct = (int32_t)vals[4];
    if (have[5]) candidate.temp_tolerance_mc = (int32_t)vals[5];
    if (have[6]) candidate.poll_period_ms = (int32_t)vals[6];
    if (have[7]) candidate.timeout_ms = (int32_t)vals[7];
    if (have[8]) candidate.retry_delay_ms = (int32_t)vals[8];
    if (have_diag) {
        candidate.diagnostic_mode = diag;
    }
    if (memcmp(&candidate, &g_settings, sizeof(candidate)) != 0) {
        if (!settings_persist(&candidate)) { internal_error(resp); return; }
        g_settings = candidate;
    }
    handle_config_settings_get(req, resp);
}

/* ---- manual watering (D3) ---------------------------------------------- */

/** @brief Resolve a manual-watering target serial from the request. */
static bool watering_resolve_target(const irr_http_request_t *req, irr_http_response_t *resp,
                                    uint32_t *serial)
{
    (void)resp;
    char vc_serial[16];
    vc_serial[0] = '\0';
    int64_t line_id = 0;
    bool have_line = false;

    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    if (!irr_json_begin_object(&r)) {
        return false;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "vc_serial") == 0) {
            if (!irr_json_read_string(&r, vc_serial, sizeof(vc_serial))) {
                return false;
            }
        } else if (strcmp(key, "line_id") == 0) {
            if (!irr_json_read_int(&r, &line_id)) {
                return false;
            }
            have_line = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        return false;
    }

    if (vc_serial[0] != '\0') {
        unsigned int v = 0;
        if (sscanf(vc_serial, "VC-%u", &v) == 1) {
            *serial = (uint32_t)v;
            return true;
        }
        return false;
    }
    if (have_line) {
        irr_wc_topology_t topo;
        if (!wc_read_topology(&topo)) {
            return false;
        }
        for (uint8_t i = 0; i < topo.net_vc_count; i++) {
            if (topo.net_vcs[i].line_id == (uint8_t)line_id) {
                unsigned int v = 0;
                if (sscanf(topo.net_vcs[i].serial, "VC-%u", &v) == 1) {
                    *serial = (uint32_t)v;
                    return true;
                }
            }
        }
        return false;
    }
    /* No target: the first discovered VC. */
    irr_wc_topology_t topo;
    if (!wc_read_topology(&topo) || topo.net_vc_count == 0u) {
        return false;
    }
    unsigned int v = 0;
    if (sscanf(topo.net_vcs[0].serial, "VC-%u", &v) == 1) {
        *serial = (uint32_t)v;
        return true;
    }
    return false;
}

/** @brief Handle POST /watering/start. */
static void handle_watering_start(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (irr_wc_operation_attached()) {
        const char *body = "{\"error\":\"idempotency_key_required\",\"endpoint\":\"/api/v1/operations/start\"}";
        irr_http_respond_json(resp, 409, body, strlen(body));
        return;
    }
    if (g_world_src.watering_cmd == NULL) {
        not_found(resp);
        return;
    }
    uint32_t serial = 0;
    if (!watering_resolve_target(req, resp, &serial)) {
        bad_request(resp);
        return;
    }
    uint64_t volume_ul = irr_wc_configuration_attached() ? 0u :
        (uint64_t)(uint32_t)g_wc.model.portion_ml * 1000u;
    if (!g_world_src.watering_cmd(IRR_WC_WATER_START, serial, volume_ul)) {
        not_found(resp);
        return;
    }
    irr_http_respond_json(resp, 200, "{\"active\":true}", sizeof("{\"active\":true}") - 1u);
}

/** @brief Handle POST /watering/stop. */
static void handle_watering_stop(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (irr_wc_operation_attached()) {
        const char *body = "{\"error\":\"operation_id_required\",\"endpoint\":\"/api/v1/operations/stop\"}";
        irr_http_respond_json(resp, 409, body, strlen(body));
        return;
    }
    if (g_world_src.watering_cmd == NULL) {
        not_found(resp);
        return;
    }
    uint32_t serial = 0;
    if (!watering_resolve_target(req, resp, &serial)) {
        bad_request(resp);
        return;
    }
    if (!g_world_src.watering_cmd(IRR_WC_WATER_STOP, serial, 0u)) {
        not_found(resp);
        return;
    }
    const char *body = "{\"stop_requested\":true,\"completion\":\"pending\"}";
    irr_http_respond_json(resp, 200, body, strlen(body));
}

/** @brief Handle POST /watering/abort. */
static void handle_watering_abort(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    if (g_world_src.watering_cmd == NULL) {
        not_found(resp);
        return;
    }
    if (!g_world_src.watering_cmd(IRR_WC_WATER_ABORT, 0u, 0u)) {
        not_found(resp);
        return;
    }
    const char *body = "{\"abort_requested\":true,\"completion\":\"pending\"}";
    irr_http_respond_json(resp, 200, body, strlen(body));
}

/* ---- pump selection / power / stats ------------------------------------ */

/** @brief Handle POST /control/pump/select. */
static void handle_control_pump_select(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
    if (g_world_src.set_pump_select == NULL) {
        not_found(resp);
        return;
    }
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    uint8_t select = 0;
    bool have = false;
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "pump") == 0) {
            char p[16];
            if (!irr_json_read_string(&r, p, sizeof(p))) { bad_request(resp); return; }
            if (strcmp(p, "main") == 0) select = 1;
            else if (strcmp(p, "reserve") == 0) select = 2;
            else if (strcmp(p, "auto") == 0) select = 0;
            else { bad_request(resp); return; }
            have = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r) || !have) {
        bad_request(resp);
        return;
    }
    if (!g_world_src.set_pump_select(select)) {
        not_found(resp);
        return;
    }
    char buf[64];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "active_pump");
    irr_json_w_uint(&w, select);
    irr_json_w_obj_end(&w);
    respond_json_body(resp, 200, &w);
}

/** @brief Handle POST /control/power. */
static void handle_control_power(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
    if (g_world_src.set_power == NULL) {
        not_found(resp);
        return;
    }
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    uint8_t line = 0;
    bool on = false;
    bool have_line = false, have_on = false;
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "line") == 0) {
            char l[16];
            if (!irr_json_read_string(&r, l, sizeof(l))) { bad_request(resp); return; }
            if (strcmp(l, "pwr1") == 0) line = 0;
            else if (strcmp(l, "pwr2") == 0) line = 1;
            else { bad_request(resp); return; }
            have_line = true;
        } else if (strcmp(key, "on") == 0) {
            if (!irr_json_read_bool(&r, &on)) { bad_request(resp); return; }
            have_on = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r) || !have_line || !have_on) {
        bad_request(resp);
        return;
    }
    if (!g_world_src.set_power(line, on)) {
        not_found(resp);
        return;
    }
    irr_http_respond_json(resp, 200, "{\"ok\":true}", 11);
}

/** @brief Handle POST /control/poweroff. */
static void handle_control_poweroff(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (owner_reject_legacy(resp)) return;
    (void)req;
    if (g_world_src.poweroff == NULL) {
        not_found(resp);
        return;
    }
    if (!g_world_src.poweroff()) {
        not_found(resp);
        return;
    }
    irr_http_respond_json(resp, 200, "{\"ready_for_power_off\":true}", 29);
}

/** @brief Handle POST /stats/reset. */
static void handle_stats_reset(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (g_world_src.reset_stats == NULL) {
        not_found(resp);
        return;
    }
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    uint32_t scope = 3;
    bool have = false;
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "scope") == 0) {
            char s[16];
            if (!irr_json_read_string(&r, s, sizeof(s))) { bad_request(resp); return; }
            if (strcmp(s, "pumps") == 0) scope = 0;
            else if (strcmp(s, "valves") == 0) scope = 1;
            else if (strcmp(s, "diagnostics") == 0) scope = 2;
            else if (strcmp(s, "all") == 0) scope = 3;
            else { bad_request(resp); return; }
            have = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r) || !have) {
        bad_request(resp);
        return;
    }
    if (!g_world_src.reset_stats(scope)) {
        not_found(resp);
        return;
    }
    irr_http_respond_json(resp, 200, "{\"ok\":true}", 11);
}

/* ---- route table ------------------------------------------------------ */

static const irr_http_route_t g_routes[] = {
    {"GET", "/api/v1/control/run", irr_wc_control_run_get},
    {"GET", "/api/v1/control/readiness", irr_wc_control_readiness_get},
    {"POST", "/api/v1/control/clean-close", irr_wc_control_run_close},
    {"POST", "/api/v1/control/clean-open", irr_wc_control_run_open},
    {"POST", "/api/v1/control/recover", irr_wc_control_run_recover},
    {"GET", "/api/v1/budget", irr_wc_budget_get},
    {"POST", "/api/v1/operations/start", irr_wc_operation_start},
    {"GET", "/api/v1/operations/authority", irr_wc_operation_authority},
    {"GET", "/api/v1/operations", irr_wc_operation_get},
    {"GET", "/api/v1/operations/history", irr_wc_operation_history},
    {"GET", "/api/v1/operations/queue", irr_wc_operation_queue},
    {"POST", "/api/v1/operations/cancel-queued", irr_wc_operation_cancel_queued},
    {"POST", "/api/v1/operations/stop", irr_wc_operation_stop},
    {"POST", "/api/v1/operations/abort", irr_wc_operation_abort},
    {"POST", "/api/v1/control/arm", irr_wc_configuration_arm},
    {"GET", "/api/v1/config/owner", irr_wc_configuration_status},
    {"GET", "/api/v1/config/owner/zones", irr_wc_configuration_zones},
    {"GET", "/api/v1/config/owner/export", irr_wc_configuration_export},
    {"GET", "/api/v1/config/owner/preview", irr_wc_configuration_preview},
    {"POST", "/api/v1/config/owner/validate", irr_wc_configuration_validate},
    {"POST", "/api/v1/config/owner/import/validate", irr_wc_configuration_import_validate},
    {"POST", "/api/v1/config/owner/import/apply", irr_wc_configuration_import_apply},
    {"POST", "/api/v1/config/owner/import/reset", irr_wc_configuration_import_reset},
    {"GET", "/api/v1/config/owner/explain", irr_wc_configuration_explain},
    {"POST", "/api/v1/config/owner/zones", irr_wc_configuration_upsert},
    {"POST", "/api/v1/config/owner/zones/delete", irr_wc_configuration_delete},
    {"GET", "/api/v1/status", handle_status},
    {"GET", "/api/v1/devices", handle_devices},
    {"GET", "/api/v1/network", handle_network},
    {"GET", "/api/v1/diagnostics/fault-acks", handle_fault_acks_get},
    {"POST", "/api/v1/diagnostics/fault-acks/ack", handle_fault_acks_ack},
    {"GET", "/api/v1/telemetry/current", handle_telemetry_current},
    {"GET", "/api/v1/telemetry/devices", handle_telemetry_devices},
    {"GET", "/api/v1/telemetry/catalog", handle_telemetry_catalog},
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
    {"POST", "/api/v1/config/zones", handle_config_zones_post},
    {"POST", "/api/v1/config/zones/add", handle_config_zones_add},
    {"POST", "/api/v1/config/zones/remove", handle_config_zones_remove},
    {"POST", "/api/v1/config/zones/retype", handle_config_zones_retype},
    {"POST", "/api/v1/config/zones/vc/replace", handle_config_zones_vc_replace},
    {"POST", "/api/v1/config/zones/vc/reassign", handle_config_zones_vc_reassign},
    {"GET", "/api/v1/config/network", handle_config_network_get},
    {"POST", "/api/v1/config/network", handle_config_network_post},
    {"GET", "/api/v1/config/soil-calibrations", handle_soil_calibrations_get},
    {"POST", "/api/v1/config/soil-calibrations", handle_soil_calibrations_post},
    {"GET", "/api/v1/config/settings", handle_config_settings_get},
    {"POST", "/api/v1/config/settings", handle_config_settings_post},
    {"POST", "/api/v1/watering/start", handle_watering_start},
    {"POST", "/api/v1/watering/stop", handle_watering_stop},
    {"POST", "/api/v1/watering/abort", handle_watering_abort},
    {"POST", "/api/v1/control/pump/select", handle_control_pump_select},
    {"POST", "/api/v1/control/power", handle_control_power},
    {"POST", "/api/v1/control/poweroff", handle_control_poweroff},
    {"POST", "/api/v1/stats/reset", handle_stats_reset},
    {"GET", "/api/v1/maintenance", handle_maintenance_get},
    {"POST", "/api/v1/maintenance/fill", handle_maintenance_fill},
    {"POST", "/api/v1/maintenance/blowout", handle_maintenance_blowout},
    {"POST", "/api/v1/maintenance/load", handle_maintenance_load},
    {"POST", "/api/v1/check-runs", handle_checkrun_start},
    {"GET", "/api/v1/check-runs", handle_checkrun_list},
    {"POST", "/api/v1/check-runs/cancel", handle_checkrun_cancel},
    {"GET", "/api/v1/history/events", handle_history_events},
    {"GET", "/api/v1/history/telemetry/series", handle_telemetry_series},
    {"GET", "/api/v1/history/telemetry", handle_telemetry},
    {"GET", "/api/v1/history/logs", handle_history_logs},
    {"GET", "/api/v1/history/pages", handle_history_pages},
    {"GET", "/api/v1/history/export", handle_history_export},
    {"GET", "/api/v1/history/export/qualified", handle_history_export_qualified},
    {"GET", "/api/v1/history/usage", handle_history_usage},
    {"GET", "/api/v1/history/usage/canonical", handle_history_usage_canonical},
    {"POST", "/api/v1/updates/begin", handle_update_begin},
    {"POST", "/api/v1/updates/chunk", handle_update_chunk},
    {"POST", "/api/v1/updates/activate", handle_update_activate},
    {"GET", "/api/v1/events", handle_events},
};

/**
 * @brief Get the fixed route table for the WC HTTP service.
 */
const irr_http_route_t *irr_wc_api_routes(size_t *count)
{
    *count = sizeof(g_routes) / sizeof(g_routes[0]);
    return g_routes;
}
