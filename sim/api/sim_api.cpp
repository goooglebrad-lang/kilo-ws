#include "sim/api/sim_api.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "controllers/wc/api/wc_api_util.h"
#include "controllers/wc/ccu/watering_loop.h"
#include "hal/host/hal_host.h"
#include "shared/comm/json.h"
#include "sim/scenario/runner.h"
#include "sim/world/environment.h"
#include "sim/world/fault.h"
#include "sim/world/system.h"
#include "sim/world/topology.h"
#include "sim/world/topology_io.h"
#include "sim/world/wc_projection.h"
#include "sim/world/rs485_network.h"

using irr::FaultInjector;
using irr::FaultScope;
using irr::HydraulicSystem;
using irr::SimTopology;

namespace {

struct SimState {
    HydraulicSystem hydraulic;
    FaultInjector faults;
    int64_t now_us = 0;
    int64_t step_dt_us = 10000; /* 10 ms base step */
    double speed = 1.0;
    bool paused = false;
    uint64_t generation = 0;
    uint64_t step_count = 0;
};

SimState g_sim;

/* Configurable device topology + its persistence fixture path. */
SimTopology g_topo;
std::string g_fixture_path = "configs/simui_topology.json";

/* RS-485 network: the WC master + one real VC core per topology VC. */
irr::Rs485Network g_network;

/* Host-only watering loop runtime (T11): ties the WC-local watering/schedule
 * configuration to the live WateringLoop over the RS-485 network. */
struct WateringRuntime {
    irr::wc::CommissioningCoordinator cc;
    irr::wc::DeviceSupervisor sup{cc};
    irr::wc::WateringCoordinator wc{cc, sup};
    std::unique_ptr<irr::wc::WateringLoop> loop;
};
std::unique_ptr<WateringRuntime> g_watering;
uint64_t g_watering_fingerprint = 0;
irr_sim_watering_cfg_fn g_watering_cfg_fn = nullptr;

uint32_t net_serial(const char *s)
{
    unsigned int v = 0;
    if (std::sscanf(s, "VC-%u", &v) == 1) {
        return (uint32_t)v;
    }
    if (std::sscanf(s, "PC-%u", &v) == 1) {
        return (uint32_t)v | 0x80000000u; /* role-qualified, no PC/VC collision */
    }
    return 0;
}

irr_recurrence_t translate_schedule(const irr_wc_watering_cfg_t &cfg)
{
    irr_recurrence_t r;
    std::memset(&r, 0, sizeof(r));
    r.kind = IRR_RECUR_DAILY;
    r.n_days = 1;
    r.weekday_mask = 0x7F;
    r.anchor_epoch = 0;

    int hh = 0, mm = 0;
    if (std::sscanf(cfg.start_time, "%d:%d", &hh, &mm) != 2) {
        hh = 0;
        mm = 0;
    }
    if (hh < 0) hh = 0;
    if (hh > 23) hh = 23;
    if (mm < 0) mm = 0;
    if (mm > 59) mm = 59;
    r.hour = (uint8_t)hh;
    r.minute = (uint8_t)mm;

    switch (cfg.period) {
    case IRR_WC_PERIOD_NIGHT:
        r.window_minutes = 8u * 60u;
        break;
    case IRR_WC_PERIOD_DAY:
        r.window_minutes = 16u * 60u;
        break;
    case IRR_WC_PERIOD_ALLDAY:
    default:
        r.window_minutes = 24u * 60u;
        break;
    }
    return r;
}

void syncWatering()
{
    irr_wc_topology_t topo;
    if (!g_network.snapshot(&topo)) {
        return;
    }
    irr_wc_watering_cfg_t cfg;
    if (g_watering_cfg_fn != nullptr) {
        g_watering_cfg_fn(&cfg);
    } else {
        std::memset(&cfg, 0, sizeof(cfg));
    }

    uint64_t fp = (uint64_t)topo.net_vc_count * 1000003u + (uint64_t)topo.pc_count * 10007u;
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        fp = fp * 31u + (uint64_t)net_serial(topo.net_vcs[i].serial);
    }
    fp = fp * 33u + (uint64_t)cfg.period;
    fp = fp * 33u + (uint64_t)cfg.start_time[0] + ((uint64_t)cfg.start_time[1] << 8);
    fp = fp * 33u + (uint64_t)cfg.freq_times;
    fp = fp * 33u + (uint64_t)cfg.freq_per_days;
    fp = fp * 33u + (uint64_t)(uint32_t)cfg.portion_ml;
    fp = fp * 33u + (cfg.moisture_enabled ? 1u : 0u);
    fp = fp * 33u + (uint64_t)(uint32_t)cfg.humidity_target_pct;

    if (fp == g_watering_fingerprint && g_watering != nullptr) {
        return;
    }
    g_watering_fingerprint = fp;

    auto rt = std::make_unique<WateringRuntime>();

    /* Commission discovered PCs and VCs; bind each VC's destination to its
     * global (pc, line) index and arm everything. */
    for (uint8_t i = 0; i < topo.pc_count; i++) {
        (void)rt->cc.addDevice(net_serial(topo.pcs[i].serial),
                               irr::wc::DeviceRole::Pc, topo.pcs[i].address);
    }
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        (void)rt->cc.addDevice(net_serial(topo.net_vcs[i].serial),
                               irr::wc::DeviceRole::Vc, topo.net_vcs[i].address);
        int dest = ((int)topo.net_vcs[i].pc_id - 1) * IRR_WC_MAX_LINES +
                   (int)topo.net_vcs[i].line_id;
        (void)rt->cc.bindDestination(net_serial(topo.net_vcs[i].serial), dest);
    }
    for (size_t i = 0; i < rt->cc.count(); i++) {
        irr::wc::DeviceRecord *d = rt->cc.at(i);
        (void)rt->cc.arm(d->serial);
        rt->sup.noteLink(d->serial, true, 0);
    }

    rt->loop = std::make_unique<irr::wc::WateringLoop>(rt->cc, rt->sup, rt->wc);

    /* One entry per line (the first VC on the line) with the WC schedule. */
    irr_recurrence_t sched = translate_schedule(cfg);
    int next_dest = 1;
    for (uint8_t li = 0; li < topo.line_count; li++) {
        if (topo.lines[li].vc_count == 0u) {
            continue;
        }
        const irr_wc_vc_t &vc = topo.lines[li].vcs[0];
        uint32_t vc_serial = net_serial(vc.serial);
        irr::wc::WateringEntry e;
        e.destination = (int)topo.lines[li].id;
        e.vc_serial = vc_serial;
        /* PC serial is the owning PC; default single PC -> pcs[0]. */
        e.pc_serial = topo.pc_count > 0 ? net_serial(topo.pcs[0].serial) : 0;
        e.volume_ul = (uint64_t)(uint32_t)cfg.portion_ml * 1000u;
        e.deadline_us = 60000000;
        e.permit_us = 30000000;
        e.schedule = sched;
        e.schedule_enabled = true;
        if (cfg.moisture_enabled) {
            e.moisture_enabled = true;
            e.moisture.dose_ul = (uint64_t)(uint32_t)cfg.portion_ml * 1000u;
            e.moisture.daily_cap_ul = e.moisture.dose_ul * 4u;
            int32_t target = cfg.humidity_target_pct;
            if (target < 0) target = 0;
            if (target > 100) target = 100;
            int32_t dry = target - 10;
            if (dry < 0) dry = 0;
            e.moisture.dry_threshold_permille = dry * 10;
            e.moisture.wet_threshold_permille = target * 10;
            e.moisture.soak_minutes = 30;
        } else {
            e.moisture_enabled = false;
        }
        if (rt->loop->addEntry(e)) {
            (void)next_dest;
        }
    }

    g_watering = std::move(rt);
}

void stepWatering(int64_t now_us)
{
    if (g_watering == nullptr || g_watering->loop == nullptr) {
        return;
    }
    int64_t epoch_s = now_us / 1000000;

    irr::wc::WateringCoordinator::Feedback fb;
    irr_wc_topology_t topo;
    bool have_topo = g_network.snapshot(&topo);

    const irr::wc::DeliveryRequest &r = g_watering->wc.current();
    if (have_topo) {
        for (uint8_t i = 0; i < topo.net_vc_count; i++) {
            if (net_serial(topo.net_vcs[i].serial) == r.vc_serial) {
                fb.vc_open_ack = topo.net_vcs[i].open;
                fb.vc_closed_ack = !topo.net_vcs[i].open;
                break;
            }
        }
    }

    /* PC delivery state -> coordinator feedback (dose complete / terminal). */
    if (r.pc_serial != 0) {
        bool terminal = false;
        bool dose_complete = false;
        uint64_t dose_ul = 0;
        if (g_network.pcFeedback(r.pc_serial, &terminal, &dose_complete,
                                 &dose_ul)) {
            fb.pc_terminal = terminal;
            fb.pc_dose_complete = dose_complete;
            fb.pc_dose_ul = dose_ul;
        }
    }

    /* Soil-moisture telemetry for the moisture campaign. When a delivery is
     * active, use its destination VC; otherwise fall back to the first
     * discovered VC so the campaign can still trigger a dose while idle. The
     * loop API takes a single reading, so multi-VC campaigns share it (a
     * documented simplification). */
    irr_telemetry_t moisture;
    const irr_telemetry_t *moisture_ptr = nullptr;
    uint32_t moisture_serial = r.vc_serial;
    if (moisture_serial == 0 && have_topo && topo.net_vc_count > 0) {
        moisture_serial = net_serial(topo.net_vcs[0].serial);
    }
    int64_t pct = 0;
    if (moisture_serial != 0 &&
        g_network.vcMoisturePct(moisture_serial, now_us, &pct)) {
        std::memset(&moisture, 0, sizeof(moisture));
        moisture.value = pct * 10; /* percent -> permille */
        moisture.scale = 0;
        moisture.timestamp_us = now_us;
        moisture.quality = IRR_QUALITY_VALID;
        moisture_ptr = &moisture;
    }

    int32_t day_index = (int32_t)(epoch_s / 86400);

    irr::wc::WcCommand cmd = g_watering->loop->step((irr_time_us)now_us, epoch_s,
                                                     fb, moisture_ptr, day_index);

    switch (cmd.kind) {
    case irr::wc::WcCmdKind::VcOpen:
        (void)g_network.applyOpen(cmd.serial, now_us);
        break;
    case irr::wc::WcCmdKind::VcRenew:
        /* Re-assert the valve open; the lease is a CCU-local bound. */
        (void)g_network.applyOpen(cmd.serial, now_us);
        break;
    case irr::wc::WcCmdKind::VcClose:
        (void)g_network.applyClose(cmd.serial, now_us);
        break;
    case irr::wc::WcCmdKind::PcStart: {
        uint8_t valve_index =
            (uint8_t)(r.destination > 0 ? r.destination - 1 : 0);
        (void)g_network.applyPcStart(cmd.serial, valve_index, r.volume_ul,
                                     r.deadline, now_us + r.pc_permit_us,
                                     now_us);
        break;
    }
    case irr::wc::WcCmdKind::PcStop:
        (void)g_network.applyPcStop(cmd.serial, now_us);
        break;
    case irr::wc::WcCmdKind::PcRenew:
        (void)g_network.applyPcRenew(cmd.serial, now_us + r.pc_permit_us,
                                     now_us);
        break;
    default:
        break;
    }
}

void write_json_body(irr_http_response_t *resp, int status, irr_json_writer_t *w)
{
    irr_http_respond_json(resp, status, w->buf, w->len);
}

void bad_request(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                          sizeof("{\"error\":\"bad_request\"}") - 1u);
}

void not_found(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 404, "{\"error\":\"not_found\"}",
                          sizeof("{\"error\":\"not_found\"}") - 1u);
}

void server_error(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 500, "{\"error\":\"internal\"}",
                          sizeof("{\"error\":\"internal\"}") - 1u);
}

/* ---- topology patch parsing (subset-of-props, strict) ----------------- */

bool read_wc_faults_obj(irr_json_reader_t *r, irr::WcState *wc)
{
    if (!irr_json_begin_object(r)) {
        return false;
    }
    bool s1 = false, s2 = false, s3 = false, s4 = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "rs485") == 0) {
            if (s1 || !irr_json_read_bool(r, &wc->fault_rs485)) return false;
            s1 = true;
        } else if (strcmp(key, "config_flash") == 0) {
            if (s2 || !irr_json_read_bool(r, &wc->fault_config_flash)) return false;
            s2 = true;
        } else if (strcmp(key, "oled") == 0) {
            if (s3 || !irr_json_read_bool(r, &wc->fault_oled)) return false;
            s3 = true;
        } else if (strcmp(key, "buzzer") == 0) {
            if (s4 || !irr_json_read_bool(r, &wc->fault_buzzer)) return false;
            s4 = true;
        } else {
            return false;
        }
    }
    if (!irr_json_end_object_value(r)) {
        return false;
    }
    return s1 && s2 && s3 && s4;
}

bool read_pc_faults_obj(irr_json_reader_t *r, irr::PcState *pc)
{
    if (!irr_json_begin_object(r)) {
        return false;
    }
    bool s1 = false, s2 = false, s3 = false, s4 = false, s5 = false, s6 = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "leak") == 0) {
            if (s1 || !irr_json_read_bool(r, &pc->fault_leak)) return false;
            s1 = true;
        } else if (strcmp(key, "config_storage") == 0) {
            if (s2 || !irr_json_read_bool(r, &pc->fault_config_storage)) return false;
            s2 = true;
        } else if (strcmp(key, "pump") == 0) {
            if (s3 || !irr_json_read_bool(r, &pc->fault_pump)) return false;
            s3 = true;
        } else if (strcmp(key, "valve") == 0) {
            if (s4 || !irr_json_read_bool(r, &pc->fault_valve)) return false;
            s4 = true;
        } else if (strcmp(key, "water_meter") == 0) {
            if (s5 || !irr_json_read_bool(r, &pc->fault_water_meter)) return false;
            s5 = true;
        } else if (strcmp(key, "rs485") == 0) {
            if (s6 || !irr_json_read_bool(r, &pc->fault_rs485)) return false;
            s6 = true;
        } else {
            return false;
        }
    }
    if (!irr_json_end_object_value(r)) {
        return false;
    }
    return s1 && s2 && s3 && s4 && s5 && s6;
}

bool read_vc_faults_obj(irr_json_reader_t *r, irr::VcState *vc)
{
    if (!irr_json_begin_object(r)) {
        return false;
    }
    bool s1 = false, s2 = false, s3 = false, s4 = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "valve") == 0) {
            if (s1 || !irr_json_read_bool(r, &vc->fault_valve)) return false;
            s1 = true;
        } else if (strcmp(key, "pressure_sensor") == 0) {
            if (s2 || !irr_json_read_bool(r, &vc->fault_pressure_sensor)) return false;
            s2 = true;
        } else if (strcmp(key, "temp") == 0) {
            if (s3 || !irr_json_read_bool(r, &vc->fault_temp_sensor)) return false;
            s3 = true;
        } else if (strcmp(key, "light") == 0) {
            if (s4 || !irr_json_read_bool(r, &vc->fault_light_sensor)) return false;
            s4 = true;
        } else {
            return false;
        }
    }
    if (!irr_json_end_object_value(r)) {
        return false;
    }
    return s1 && s2 && s3 && s4;
}

bool read_datetime_obj(irr_json_reader_t *r, irr::WcState *wc)
{
    if (!irr_json_begin_object(r)) {
        return false;
    }
    bool sy = false, smo = false, sd = false, sh = false, smi = false, ss = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "y") == 0) {
            int64_t v;
            if (sy || !irr_json_read_int(r, &v) || v < 2000 || v > 2100) return false;
            wc->year = (int)v;
            sy = true;
        } else if (strcmp(key, "mo") == 0) {
            int64_t v;
            if (smo || !irr_json_read_int(r, &v) || v < 1 || v > 12) return false;
            wc->month = (int)v;
            smo = true;
        } else if (strcmp(key, "d") == 0) {
            int64_t v;
            if (sd || !irr_json_read_int(r, &v) || v < 1 || v > 31) return false;
            wc->day = (int)v;
            sd = true;
        } else if (strcmp(key, "h") == 0) {
            int64_t v;
            if (sh || !irr_json_read_int(r, &v) || v < 0 || v > 23) return false;
            wc->hour = (int)v;
            sh = true;
        } else if (strcmp(key, "mi") == 0) {
            int64_t v;
            if (smi || !irr_json_read_int(r, &v) || v < 0 || v > 59) return false;
            wc->minute = (int)v;
            smi = true;
        } else if (strcmp(key, "s") == 0) {
            int64_t v;
            if (ss || !irr_json_read_int(r, &v) || v < 0 || v > 59) return false;
            wc->second = (int)v;
            ss = true;
        } else {
            return false;
        }
    }
    if (!irr_json_end_object_value(r)) {
        return false;
    }
    return sy && smo && sd && sh && smi && ss;
}

bool read_schedule_obj(irr_json_reader_t *r, irr::WcState *wc)
{
    if (!irr_json_begin_object(r)) {
        return false;
    }
    bool s1 = false, s2 = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "start_min") == 0) {
            int64_t v;
            if (s1 || !irr_json_read_int(r, &v) || v < 0 || v > 1439) return false;
            wc->schedule_start_min = (int)v;
            s1 = true;
        } else if (strcmp(key, "duration_min") == 0) {
            int64_t v;
            if (s2 || !irr_json_read_int(r, &v) || v < 0 || v > 1440) return false;
            wc->schedule_duration_min = (int)v;
            s2 = true;
        } else {
            return false;
        }
    }
    if (!irr_json_end_object_value(r)) {
        return false;
    }
    return s1 && s2;
}

/* ---- topology route handlers ------------------------------------------ */

void handle_topology_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    irr::SimEnvironment::propagate(g_topo);
    char buf[irr::kTopologyJsonBufSize];
    size_t n = irr::serializeTopology(g_topo, buf, sizeof(buf));
    if (n == 0) {
        server_error(resp);
        return;
    }
    irr_http_respond_json(resp, 200, buf, n);
}

void handle_topology_settings(const irr_http_request_t *req,
                              irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    bool seen = false, val = false;
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "physical_sim") == 0) {
            if (seen || !irr_json_read_bool(&r, &val)) {
                bad_request(resp);
                return;
            }
            seen = true;
        } else {
            bad_request(resp);
            return;
        }
    }
    if (!irr_json_end_object(&r) || !seen) {
        bad_request(resp);
        return;
    }
    g_topo.physical_sim_enabled = val;
    irr::SimEnvironment::propagate(g_topo);

    char buf[64];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "physical_sim");
    irr_json_w_bool(&w, g_topo.physical_sim_enabled);
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_topology_wc(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    irr::WcState wc = g_topo.wc;
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "serial") == 0) {
            if (!irr_json_read_string(&r, wc.serial, sizeof(wc.serial))) {
                bad_request(resp);
                return;
            }
        } else if (strcmp(key, "irrigation_active") == 0) {
            if (!irr_json_read_bool(&r, &wc.irrigation_active)) {
                bad_request(resp);
                return;
            }
        } else if (strcmp(key, "datetime") == 0) {
            if (!read_datetime_obj(&r, &wc)) {
                bad_request(resp);
                return;
            }
        } else if (strcmp(key, "schedule") == 0) {
            if (!read_schedule_obj(&r, &wc)) {
                bad_request(resp);
                return;
            }
        } else if (strcmp(key, "tank_water_ml") == 0) {
            int64_t v;
            if (!irr_json_read_int(&r, &v) || v < 0) {
                bad_request(resp);
                return;
            }
            wc.tank_water_ml = v;
        } else if (strcmp(key, "tank_capacity_ml") == 0) {
            int64_t v;
            if (!irr_json_read_int(&r, &v) || v < 0) {
                bad_request(resp);
                return;
            }
            wc.tank_capacity_ml = v;
        } else if (strcmp(key, "faults") == 0) {
            if (!read_wc_faults_obj(&r, &wc)) {
                bad_request(resp);
                return;
            }
        } else {
            bad_request(resp);
            return;
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }
    g_topo.wc = wc;
    irr::SimEnvironment::propagate(g_topo);

    char obj[irr::kTopologyJsonBufSize];
    size_t n = irr::serializeWc(g_topo.wc, obj, sizeof(obj));
    if (n == 0) {
        server_error(resp);
        return;
    }
    char buf[irr::kTopologyJsonBufSize];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "wc");
    irr_json_w_raw(&w, obj);
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_topology_pc(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    int pc_id = -1;
    irr::PcState patch{};
    bool have_serial = false, have_address = false, have_pump = false,
         have_pressure = false, have_faults = false;
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "pc") == 0) {
            int64_t v;
            if (pc_id != -1 || !irr_json_read_int(&r, &v)) {
                bad_request(resp);
                return;
            }
            pc_id = (int)v;
        } else if (strcmp(key, "serial") == 0) {
            if (have_serial || !irr_json_read_string(&r, patch.serial, sizeof(patch.serial))) {
                bad_request(resp);
                return;
            }
            have_serial = true;
        } else if (strcmp(key, "address") == 0) {
            int64_t v;
            if (have_address || !irr_json_read_int(&r, &v) || v < 1) {
                bad_request(resp);
                return;
            }
            patch.address = (int)v;
            have_address = true;
        } else if (strcmp(key, "pump_on") == 0) {
            if (have_pump || !irr_json_read_bool(&r, &patch.pump_on)) {
                bad_request(resp);
                return;
            }
            have_pump = true;
        } else if (strcmp(key, "pressure_pa") == 0) {
            int64_t v;
            if (have_pressure || !irr_json_read_int(&r, &v) || v < 0) {
                bad_request(resp);
                return;
            }
            patch.pressure_setpoint_pa = v;
            have_pressure = true;
        } else if (strcmp(key, "faults") == 0) {
            if (have_faults || !read_pc_faults_obj(&r, &patch)) {
                bad_request(resp);
                return;
            }
            have_faults = true;
        } else {
            bad_request(resp);
            return;
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    irr::PcState *pc = nullptr;
    for (irr::PcState &p : g_topo.pcs) {
        if (p.id == pc_id) {
            pc = &p;
        }
    }
    if (pc == nullptr) {
        not_found(resp);
        return;
    }
    if (have_serial) {
        std::memcpy(pc->serial, patch.serial, sizeof(pc->serial));
    }
    if (have_address) {
        pc->address = patch.address;
    }
    if (have_pump) {
        pc->pump_on = patch.pump_on;
    }
    if (have_pressure) {
        pc->pressure_setpoint_pa = patch.pressure_setpoint_pa;
    }
    if (have_faults) {
        pc->fault_leak = patch.fault_leak;
        pc->fault_config_storage = patch.fault_config_storage;
        pc->fault_pump = patch.fault_pump;
        pc->fault_valve = patch.fault_valve;
        pc->fault_water_meter = patch.fault_water_meter;
        pc->fault_rs485 = patch.fault_rs485;
    }
    irr::SimEnvironment::propagate(g_topo);

    char obj[irr::kTopologyJsonBufSize];
    size_t n = irr::serializePc(*pc, obj, sizeof(obj));
    if (n == 0) {
        server_error(resp);
        return;
    }
    char buf[irr::kTopologyJsonBufSize];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "pc");
    irr_json_w_raw(&w, obj);
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_topology_line(const irr_http_request_t *req,
                          irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    int pc_id = -1, line_id = -1;
    bool have_vo = false, have_break = false, valve_open = false,
         fault_break = false;
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "pc") == 0) {
            int64_t v;
            if (pc_id != -1 || !irr_json_read_int(&r, &v)) {
                bad_request(resp);
                return;
            }
            pc_id = (int)v;
        } else if (strcmp(key, "line") == 0) {
            int64_t v;
            if (line_id != -1 || !irr_json_read_int(&r, &v)) {
                bad_request(resp);
                return;
            }
            line_id = (int)v;
        } else if (strcmp(key, "valve_open") == 0) {
            if (have_vo || !irr_json_read_bool(&r, &valve_open)) {
                bad_request(resp);
                return;
            }
            have_vo = true;
        } else if (strcmp(key, "fault_break") == 0) {
            if (have_break || !irr_json_read_bool(&r, &fault_break)) {
                bad_request(resp);
                return;
            }
            have_break = true;
        } else {
            bad_request(resp);
            return;
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    irr::LineState *line = irr::findLine(g_topo, pc_id, line_id);
    if (line == nullptr) {
        not_found(resp);
        return;
    }
    if (have_vo) {
        line->valve_open = valve_open;
    }
    if (have_break) {
        line->fault_break = fault_break;
    }
    irr::SimEnvironment::propagate(g_topo);

    char obj[irr::kTopologyJsonBufSize];
    size_t n = irr::serializeLine(*line, obj, sizeof(obj));
    if (n == 0) {
        server_error(resp);
        return;
    }
    char buf[irr::kTopologyJsonBufSize];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "line");
    irr_json_w_raw(&w, obj);
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_topology_vc(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    int pc_id = -1, line_id = -1, vc_id = -1;
    irr::VcState patch{};
    bool have_serial = false, have_light = false, have_temp = false,
         have_moist = false, have_address = false, have_faults = false;
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "pc") == 0) {
            int64_t v;
            if (pc_id != -1 || !irr_json_read_int(&r, &v)) {
                bad_request(resp);
                return;
            }
            pc_id = (int)v;
        } else if (strcmp(key, "line") == 0) {
            int64_t v;
            if (line_id != -1 || !irr_json_read_int(&r, &v)) {
                bad_request(resp);
                return;
            }
            line_id = (int)v;
        } else if (strcmp(key, "vc") == 0) {
            int64_t v;
            if (vc_id != -1 || !irr_json_read_int(&r, &v)) {
                bad_request(resp);
                return;
            }
            vc_id = (int)v;
        } else if (strcmp(key, "serial") == 0) {
            if (have_serial || !irr_json_read_string(&r, patch.serial, sizeof(patch.serial))) {
                bad_request(resp);
                return;
            }
            have_serial = true;
        } else if (strcmp(key, "light_lux") == 0) {
            int64_t v;
            if (have_light || !irr_json_read_int(&r, &v) || v < 0) {
                bad_request(resp);
                return;
            }
            patch.light_lux = v;
            have_light = true;
        } else if (strcmp(key, "temp_mc") == 0) {
            if (have_temp || !irr_json_read_int(&r, &patch.temp_mc)) {
                bad_request(resp);
                return;
            }
            have_temp = true;
        } else if (strcmp(key, "moisture_pct") == 0) {
            int64_t v;
            if (have_moist || !irr_json_read_int(&r, &v) || v < 0 || v > 100) {
                bad_request(resp);
                return;
            }
            patch.moisture_pct = v;
            have_moist = true;
        } else if (strcmp(key, "address") == 0) {
            int64_t v;
            if (have_address || !irr_json_read_int(&r, &v) || v < 1) {
                bad_request(resp);
                return;
            }
            patch.address = (int)v;
            have_address = true;
        } else if (strcmp(key, "faults") == 0) {
            if (have_faults || !read_vc_faults_obj(&r, &patch)) {
                bad_request(resp);
                return;
            }
            have_faults = true;
        } else {
            bad_request(resp);
            return;
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    irr::VcState *vc = irr::findVc(g_topo, pc_id, line_id, vc_id);
    if (vc == nullptr) {
        not_found(resp);
        return;
    }
    if (have_serial) {
        std::memcpy(vc->serial, patch.serial, sizeof(vc->serial));
    }
    if (have_light) {
        vc->light_lux = patch.light_lux;
    }
    if (have_temp) {
        vc->temp_mc = patch.temp_mc;
    }
    if (have_moist) {
        vc->moisture_pct = patch.moisture_pct;
    }
    if (have_address) {
        vc->address = patch.address;
    }
    if (have_faults) {
        vc->fault_valve = patch.fault_valve;
        vc->fault_pressure_sensor = patch.fault_pressure_sensor;
        vc->fault_temp_sensor = patch.fault_temp_sensor;
        vc->fault_light_sensor = patch.fault_light_sensor;
    }
    irr::SimEnvironment::propagate(g_topo);

    char obj[irr::kTopologyJsonBufSize];
    size_t n = irr::serializeVc(*vc, obj, sizeof(obj));
    if (n == 0) {
        server_error(resp);
        return;
    }
    char buf[irr::kTopologyJsonBufSize];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "vc");
    irr_json_w_raw(&w, obj);
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_topology_vc_add(const irr_http_request_t *req,
                            irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    int pc_id = -1, line_id = -1;
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "pc") == 0) {
            int64_t v;
            if (pc_id != -1 || !irr_json_read_int(&r, &v)) {
                bad_request(resp);
                return;
            }
            pc_id = (int)v;
        } else if (strcmp(key, "line") == 0) {
            int64_t v;
            if (line_id != -1 || !irr_json_read_int(&r, &v)) {
                bad_request(resp);
                return;
            }
            line_id = (int)v;
        } else {
            bad_request(resp);
            return;
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    irr::LineState *line = irr::findLine(g_topo, pc_id, line_id);
    if (line == nullptr) {
        not_found(resp);
        return;
    }
    irr::VcState *vc = irr::addVc(g_topo, *line);
    if (vc == nullptr) {
        bad_request(resp);
        return;
    }
    irr::SimEnvironment::propagate(g_topo);
    g_network.resync(g_topo);

    char obj[irr::kTopologyJsonBufSize];
    size_t n = irr::serializeVc(*vc, obj, sizeof(obj));
    if (n == 0) {
        server_error(resp);
        return;
    }
    char buf[irr::kTopologyJsonBufSize];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "vc");
    irr_json_w_raw(&w, obj);
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_topology_vc_remove(const irr_http_request_t *req,
                               irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    int pc_id = -1, line_id = -1, vc_id = -1;
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "pc") == 0) {
            int64_t v;
            if (pc_id != -1 || !irr_json_read_int(&r, &v)) {
                bad_request(resp);
                return;
            }
            pc_id = (int)v;
        } else if (strcmp(key, "line") == 0) {
            int64_t v;
            if (line_id != -1 || !irr_json_read_int(&r, &v)) {
                bad_request(resp);
                return;
            }
            line_id = (int)v;
        } else if (strcmp(key, "vc") == 0) {
            int64_t v;
            if (vc_id != -1 || !irr_json_read_int(&r, &v)) {
                bad_request(resp);
                return;
            }
            vc_id = (int)v;
        } else {
            bad_request(resp);
            return;
        }
    }
    if (!irr_json_end_object(&r)) {
        bad_request(resp);
        return;
    }

    irr::LineState *line = irr::findLine(g_topo, pc_id, line_id);
    if (line == nullptr) {
        not_found(resp);
        return;
    }
    if (!irr::removeVc(*line, vc_id)) {
        not_found(resp);
        return;
    }
    irr::SimEnvironment::propagate(g_topo);
    g_network.resync(g_topo);
    irr_http_respond_json(resp, 200, "{\"ok\":true}", 11);
}

void handle_topology_save(const irr_http_request_t *req,
                          irr_http_response_t *resp)
{
    (void)req;
    std::string err;
    if (!irr::saveTopologyFile(g_topo, g_fixture_path, &err)) {
        server_error(resp);
        return;
    }
    irr_http_respond_json(resp, 200, "{\"ok\":true}", 11);
}

void handle_topology_load(const irr_http_request_t *req,
                          irr_http_response_t *resp)
{
    (void)req;
    SimTopology tmp;
    std::string err;
    if (!irr::loadTopologyFile(tmp, g_fixture_path, &err)) {
        bad_request(resp);
        return;
    }
    g_topo = tmp;
    irr::SimEnvironment::propagate(g_topo);
    g_network.resync(g_topo);
    irr_http_respond_json(resp, 200, "{\"ok\":true}", 11);
}

/* ---- route handlers --------------------------------------------------- */

void handle_world_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[256];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "tank_l");
    irr_json_w_int(&w, (int64_t)(g_sim.hydraulic.tank_volume() * 1000.0));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "outflow_ml");
    irr_json_w_int(&w, (int64_t)(g_sim.hydraulic.total_outflow() * 1000.0));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "pulses");
    irr_json_w_uint(&w, g_sim.hydraulic.pulses());
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "residual_ml");
    irr_json_w_int(&w, (int64_t)(g_sim.hydraulic.mass_balance_residual() * 1000.0));
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_world_edit(const irr_http_request_t *req, irr_http_response_t *resp)
{
    /* Body: {"tank_add_l": 0.5} -- model edit (refill). */
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    double add = 0.0;
    if (!irr_json_begin_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    char key[16];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        int64_t v = 0;
        if (strcmp(key, "tank_add_l") == 0) {
            if (!irr_json_read_int(&r, &v)) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
                return;
            }
            add = (double)v / 1000.0;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    (void)g_sim.hydraulic.add_water(add);
    irr_http_respond_json(resp, 200, "{\"ok\":true}", 11);
}

void handle_faults(const irr_http_request_t *req, irr_http_response_t *resp)
{
    /* Body: {"scope":0,"id":1,"active":true} */
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    int scope = -1, id = -1;
    bool active = false;
    if (!irr_json_begin_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    char key[16];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "active") == 0) {
            if (!irr_json_read_bool(&r, &active)) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
                return;
            }
        } else if (strcmp(key, "scope") == 0 || strcmp(key, "id") == 0) {
            int64_t v = 0;
            if (!irr_json_read_int(&r, &v)) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
                return;
            }
            if (strcmp(key, "scope") == 0) {
                scope = (int)v;
            } else {
                id = (int)v;
            }
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    if (scope < 0 || scope >= (int)FaultScope::Count || id < 0 || id >= IRR_FAULT_IDS_PER_SCOPE) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }

    FaultScope sc = static_cast<FaultScope>(scope);
    if (active) {
        g_sim.faults.inject(sc, id);
    } else {
        g_sim.faults.clear(sc, id);
    }

    char buf[128];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "active");
    irr_json_w_bool(&w, g_sim.faults.active(sc, id));
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_control(const irr_http_request_t *req, irr_http_response_t *resp)
{
    /* Body: {"action":"pause"|"resume"|"step"|"reset"|"speed","speed":0.5} */
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    std::string action;
    double speed = 0.0;
    bool have_speed = false;
    if (!irr_json_begin_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    char key[16];
    char act[16] = {0};
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "action") == 0) {
            if (!irr_json_read_string(&r, act, sizeof(act))) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
                return;
            }
        } else if (strcmp(key, "speed") == 0) {
            int64_t v = 0;
            if (!irr_json_read_int(&r, &v)) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
                return;
            }
            speed = (double)v / 1000.0;
            have_speed = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    action = act;

    if (action == "pause") {
        g_sim.paused = true;
    } else if (action == "resume") {
        g_sim.paused = false;
    } else if (action == "step") {
        /* single-step even while paused */
        bool was = g_sim.paused;
        g_sim.paused = false;
        irr_sim_api_tick();
        g_sim.paused = was;
    } else if (action == "reset") {
        g_sim.hydraulic = HydraulicSystem{};
        g_sim.hydraulic.init(10.0, 0.5, 0.2, 0.1, 0.001);
        g_sim.faults = FaultInjector{};
        g_sim.now_us = 0;
        g_sim.step_count = 0;
        g_sim.paused = false;
        g_sim.speed = 1.0;
        g_sim.generation++; /* a reset starts a new generation */
        g_topo = irr::makeDefaultTopology(); /* topology resets to defaults */
        irr::SimEnvironment::propagate(g_topo);
        g_network.resync(g_topo);
    } else if (action == "speed" && have_speed && speed > 0.0) {
        g_sim.speed = speed;
    } else {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }

    char buf[128];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "paused");
    irr_json_w_bool(&w, g_sim.paused);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "speed");
    irr_json_w_int(&w, (int64_t)(g_sim.speed * 1000.0));
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_engine(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[128];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "now_us");
    irr_json_w_int(&w, g_sim.now_us);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "paused");
    irr_json_w_bool(&w, g_sim.paused);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "generation");
    irr_json_w_uint(&w, g_sim.generation);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "steps");
    irr_json_w_uint(&w, g_sim.step_count);
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_scenario_run(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    /* Built-in trivial scenario: one observation starts at 0 and is set to 5 at
     * t=10ms; assert it reaches 5. */
    irr::Config cfg;
    cfg.observations["level"] = {0, "ml"};
    irr::Scenario sc;
    sc.id = "builtin-reach";
    sc.duration_ms = 20;
    sc.inputs.push_back({10, "level", 5});
    sc.assertions.push_back({irr::AssertionKind::EVENTUALLY_WITHIN, "level",
                             irr::CmpOp::EQ, 5, 20});

    irr::RunResult result = irr::runScenario(sc, cfg);

    char buf[512];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "ok");
    irr_json_w_bool(&w, result.ok);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "id");
    irr_json_w_string(&w, sc.id.c_str());
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

const irr_http_route_t g_routes[] = {
    {"GET", "/api/v1/world", handle_world_get},
    {"POST", "/api/v1/world", handle_world_edit},
    {"POST", "/api/v1/faults", handle_faults},
    {"POST", "/api/v1/control", handle_control},
    {"GET", "/api/v1/engine", handle_engine},
    {"POST", "/api/v1/scenarios/run", handle_scenario_run},
    {"GET", "/api/v1/topology", handle_topology_get},
    {"POST", "/api/v1/topology/settings", handle_topology_settings},
    {"POST", "/api/v1/topology/wc", handle_topology_wc},
    {"POST", "/api/v1/topology/pc", handle_topology_pc},
    {"POST", "/api/v1/topology/line", handle_topology_line},
    {"POST", "/api/v1/topology/vc", handle_topology_vc},
    {"POST", "/api/v1/topology/vc/add", handle_topology_vc_add},
    {"POST", "/api/v1/topology/vc/remove", handle_topology_vc_remove},
    {"POST", "/api/v1/topology/save", handle_topology_save},
    {"POST", "/api/v1/topology/load", handle_topology_load},
};

} /* namespace */

extern "C" {

void irr_sim_api_init(void)
{
    g_sim = SimState{};
    g_sim.hydraulic.init(10.0 /* L */, 0.5 /* L/s */, 0.2 /* s */, 0.1 /* s */,
                         0.001 /* L/pulse */);
    g_sim.generation = 1;

    g_topo = irr::makeDefaultTopology();
    std::string err;
    if (!irr::loadTopologyFile(g_topo, g_fixture_path, &err)) {
        g_topo = irr::makeDefaultTopology(); /* missing/invalid -> defaults */
    }
    irr::SimEnvironment::propagate(g_topo);
    g_network.resync(g_topo);
    g_watering.reset();
    g_watering_fingerprint = 0;
    syncWatering();
    irr_hal_host_set_tick_interval((uint32_t)g_sim.step_dt_us);
    irr_hal_host_set_now((irr_time_us)g_sim.now_us);
}

void irr_sim_api_set_fixture_path(const char *path)
{
    if (path == nullptr || path[0] == '\0') {
        return;
    }
    g_fixture_path = path;
}

void irr_sim_api_set_watering_cfg_source(irr_sim_watering_cfg_fn fn)
{
    g_watering_cfg_fn = fn;
}

void irr_sim_api_tick(void)
{
    if (g_sim.paused) {
        return;
    }
    double dt_s = (double)g_sim.step_dt_us * g_sim.speed / 1e6;
    g_sim.hydraulic.apply(g_sim.faults);
    g_sim.hydraulic.step(dt_s);
    g_sim.now_us += (int64_t)((double)g_sim.step_dt_us * g_sim.speed);
    g_sim.step_count++;
    irr_hal_host_set_now((irr_time_us)g_sim.now_us);
    irr::SimEnvironment::propagate(g_topo);
    g_network.step(g_topo, g_sim.now_us);
    syncWatering();
    stepWatering(g_sim.now_us);
}

void irr_sim_api_set_speed(double speed)
{
    if (speed > 0.0) {
        g_sim.speed = speed;
    }
}

irr_time_us irr_sim_api_now_us(void)
{
    return g_sim.now_us;
}

const irr_http_route_t *irr_sim_api_routes(size_t *count)
{
    *count = sizeof(g_routes) / sizeof(g_routes[0]);
    return g_routes;
}

void irr_sim_api_world_read(irr_wc_world_t *out)
{
    irr::projectWcView(g_topo, out);
}

void irr_sim_api_world_read_topology(irr_wc_topology_t *out)
{
    (void)g_network.snapshot(out);
}

void irr_sim_api_world_read_watering_status(irr_wc_watering_status_t *out)
{
    std::memset(out, 0, sizeof(*out));
    if (g_watering == nullptr || g_watering->loop == nullptr) {
        return;
    }
    out->active = g_watering->wc.active();
    out->entries = (uint32_t)g_watering->loop->entryCount();
    out->schedules_claimed = g_watering->loop->schedulesClaimed();
    out->doses_released = g_watering->loop->dosesReleased();
    for (size_t i = 0; i < g_watering->loop->entryCount(); i++) {
        out->accounted_ul += g_watering->loop->accounted(
            g_watering->loop->entry(i).destination);
    }
}

bool irr_sim_api_world_set_pump(bool run)
{
    if (g_topo.pcs.empty()) {
        return false;
    }
    g_topo.pcs[0].pump_on = run;
    irr::SimEnvironment::propagate(g_topo);
    return true;
}

bool irr_sim_api_world_set_valve(uint8_t valve_id, bool open)
{
    if (g_topo.pcs.empty() || valve_id == 0u) {
        return false;
    }
    irr::PcState &pc = g_topo.pcs[0];
    if ((int)valve_id > (int)pc.lines.size()) {
        return false;
    }
    pc.lines[(size_t)(valve_id - 1u)].valve_open = open;
    irr::SimEnvironment::propagate(g_topo);
    return true;
}

} /* extern "C" */
