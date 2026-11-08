/**
 * @file sim_api.cpp
 * @brief Host-only simulator API implementation (see sim_api.h).
 * @req SIM-T-006
 * @req SIM-T-007
 * @req SIM-T-008
 * @req SIM-T-009
 */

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

/** @brief Simulator run state: physics, faults and execution control. */
struct SimState {
    HydraulicSystem hydraulic;   /**< Hydraulic physics model. */
    FaultInjector faults;        /**< Scoped fault injector. */
    int64_t now_us = 0;          /**< Simulated virtual time (microseconds). */
    int64_t step_dt_us = 10000;  /**< 10 ms base step. */
    double speed = 1.0;          /**< Time multiplier. */
    bool paused = false;         /**< When true, ticks do not advance. */
    uint64_t generation = 0;     /**< Run generation; bumped by reset. */
    uint64_t step_count = 0;     /**< Number of executed steps. */
};

SimState g_sim; /**< Global simulator run state. */

/** @brief Configurable device topology + its persistence fixture path. */
SimTopology g_topo;
std::string g_fixture_path = "configs/simui_topology.json"; /**< Topology fixture path. */

/** @brief RS-485 network: the WC master + one real VC core per topology VC. */
irr::Rs485Network g_network;

/**
 * @brief Host-only watering loop runtime (T11): ties the WC-local
 * watering/schedule configuration to the live WateringLoop over the RS-485
 * network.
 */
struct WateringRuntime {
    irr::wc::CommissioningCoordinator cc;                    /**< Device commissioning. */
    irr::wc::DeviceSupervisor sup{cc};                       /**< Link supervision. */
    irr::wc::WateringCoordinator wc{cc, sup};                /**< Delivery coordination. */
    std::unique_ptr<irr::wc::WateringLoop> loop;             /**< Stepped watering loop. */
    bool plan_overflow = false;                              /**< Some entries were rejected (plan full). */
    bool config_pending = false;                             /**< A config change waits for the owner. */
    bool config_unsupported = false;                         /**< Topology/config is not actuatable. */
};
std::unique_ptr<WateringRuntime> g_watering;                  /**< Current watering runtime, if any. */
uint64_t g_watering_fingerprint = 0;                          /**< Topology/config fingerprint. */
irr_sim_watering_cfg_fn g_watering_cfg_fn = nullptr;          /**< Registered config reader. */

/** @brief True when an active/queued/automatic watering owns the runtime. */
bool wateringOwnerMustBePreserved()
{
    if (g_watering == nullptr || g_watering->loop == nullptr) return false;
    if (g_watering->wc.active() || g_watering->wc.hasQueuedWork()) return true;
    for (size_t i = 0; i < g_watering->loop->entryCount(); i++) {
        if (g_watering->loop->entry(i).moisture_enabled) return true;
    }
    return false;
}

/* D11 moisture-timeout: track the active delivery's duration. */
int64_t g_active_since_us = 0;
uint32_t g_active_serial = 0;
int32_t g_max_duration_s = 600;

/** @brief WC -> PSU power lines + ready-for-power-off state (D15). Host-only. */
struct PowerState {
    bool pwr1 = false;              /**< PWR1 line enabled. */
    bool pwr2 = false;              /**< PWR2 line enabled. */
    bool ready_for_power_off = false; /**< Ready-for-power-off signalled. */
};
PowerState g_power; /**< Global power state. */

/**
 * @brief One telemetry sample stored in the rolling history ring (D7).
 *
 * The sim samples each live sensor once per simulated second into a flat ring;
 * /history/telemetry buckets it on demand. Host-only.
 */
struct SensorSample {
    int64_t ts_epoch;    /**< Sample time (epoch seconds). */
    char device[16];     /**< Device serial. */
    char sensor[16];     /**< Sensor name. */
    int64_t value;       /**< Scaled sample value. */
};
static constexpr size_t kSensorRing = 4096; /**< Rolling ring capacity. */
SensorSample g_sensor_ring[kSensorRing];    /**< Rolling telemetry ring. */
size_t g_sensor_count = 0;                  /**< Total samples recorded. */
int64_t g_sensor_last_sample_s = -1;        /**< Last sampled second, or -1. */

/** @brief Record one sensor sample into the rolling ring. */
static void sensor_record(int64_t ts_epoch, const char *device, const char *sensor,
                          int64_t value)
{
    SensorSample &s = g_sensor_ring[g_sensor_count % kSensorRing];
    s.ts_epoch = ts_epoch;
    std::snprintf(s.device, sizeof(s.device), "%s", device);
    std::snprintf(s.sensor, sizeof(s.sensor), "%s", sensor);
    s.value = value;
    g_sensor_count++;
}

/** @brief Sample all live PC/VC sensors once per simulated second. */
static void sample_sensors()
{
    irr_wc_topology_t topo;
    if (!g_network.snapshot(&topo)) {
        return;
    }
    const int64_t epoch = g_sim.now_us / 1000000;
    char dev[16];
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        const irr_wc_net_vc_t &vc = topo.net_vcs[i];
        std::snprintf(dev, sizeof(dev), "%s", vc.serial);
        if (vc.light_valid) sensor_record(epoch, dev, "light", vc.light_lux);
        if (vc.temp_valid) sensor_record(epoch, dev, "temp", vc.temp_mc);
        if (vc.moisture_valid) sensor_record(epoch, dev, "moisture", vc.moisture_pct);
        if (vc.pressure_valid) sensor_record(epoch, dev, "pressure", vc.pressure_pa);
    }
    for (uint8_t i = 0; i < topo.pc_count; i++) {
        const irr_wc_pc_t &pc = topo.pcs[i];
        std::snprintf(dev, sizeof(dev), "%s", pc.serial);
        sensor_record(epoch, dev, "pressure", pc.pressure_in_pa);
        if (pc.flow_valid) sensor_record(epoch, dev, "flow", pc.flow_ml_min);
    }
}

/** @brief Parse "PC-N"/"VC-N" into a 32-bit serial (PC sets the high bit). */
uint32_t net_serial(const char *s)
{
    if (s == nullptr) return 0;
    bool pc = std::strncmp(s, "PC-", 3) == 0;
    if (!pc && std::strncmp(s, "VC-", 3) != 0) return 0;
    const char *p = s + 3;
    if (*p == '\0') return 0;
    uint32_t value = 0;
    for (; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return 0;
        uint32_t digit = static_cast<uint32_t>(*p - '0');
        if (value > (UINT32_C(0x7fffffff) - digit) / 10u) return 0;
        value = value * 10u + digit;
    }
    return value == 0 ? 0 : value | (pc ? UINT32_C(0x80000000) : 0u);
}

/* The current supervisor/feedback owner supports one PC, not a partial
 * multi-PC plan. A displayable inventory is not actuation permission. */
/** @brief Check the topology is a single-PC inventory the watering runtime can actuate. */
bool supportedWateringTopology(const irr_wc_topology_t &topo)
{
    size_t inventory_vcs = 0;
    for (const irr::PcState &pc : g_topo.pcs) {
        if ((net_serial(pc.serial) & UINT32_C(0x80000000)) == 0) return false;
        for (const irr::LineState &line : pc.lines) {
            inventory_vcs += line.vcs.size();
            for (const irr::VcState &vc : line.vcs) {
                uint32_t serial = net_serial(vc.serial);
                if (serial == 0 || (serial & UINT32_C(0x80000000)) != 0) return false;
            }
        }
    }
    if (g_topo.pcs.size() != 1 || inventory_vcs != topo.net_vc_count ||
        inventory_vcs > IRR_WC_MAX_VCS || topo.pc_count != 1 ||
        topo.pcs[0].id == 0 || topo.pcs[0].address == 0 ||
        topo.pcs[0].address > 254 || (net_serial(topo.pcs[0].serial) & 0x80000000u) == 0)
        return false;
    for (uint8_t i = 0; i < topo.net_vc_count; ++i) {
        const irr_wc_net_vc_t &vc = topo.net_vcs[i];
        uint32_t serial = net_serial(vc.serial);
        if (serial == 0 || (serial & 0x80000000u) != 0 ||
            vc.pc_id != topo.pcs[0].id || vc.line_id < 1 || vc.line_id > IRR_WC_MAX_LINES ||
            vc.address == 0 || vc.address > 254 || vc.address == topo.pcs[0].address)
            return false;
        for (uint8_t j = 0; j < i; ++j) {
            if (serial == net_serial(topo.net_vcs[j].serial) ||
                vc.address == topo.net_vcs[j].address) return false;
        }
    }
    return true;
}

/* Per-zone schedule -> shared recurrence (D12). Weekly + interval_days > 1 is
 * an every-N-days rule anchored at epoch 0; month basis uses interval_days as
 * the day-of-month (clamped by the scheduler to the month length). */
/** @brief Translate a per-zone schedule into a shared recurrence (D12). */
irr_recurrence_t zone_recurrence(const irr_wc_zone_cfg_t &z)
{
    irr_recurrence_t r;
    std::memset(&r, 0, sizeof(r));

    int hh = 0, mm = 0;
    if (std::sscanf(z.start_time, "%d:%d", &hh, &mm) != 2) {
        hh = 0;
        mm = 0;
    }
    r.hour = (uint8_t)(hh < 0 ? 0 : (hh > 23 ? 23 : hh));
    r.minute = (uint8_t)(mm < 0 ? 0 : (mm > 59 ? 59 : mm));

    switch (z.period) {
    case IRR_WC_SCHED_MORNING:
        r.window_minutes = 4u * 60u;
        break;
    case IRR_WC_SCHED_DAY:
        r.window_minutes = 16u * 60u;
        break;
    case IRR_WC_SCHED_EVENING:
        r.window_minutes = 4u * 60u;
        break;
    case IRR_WC_SCHED_NIGHT:
        r.window_minutes = 8u * 60u;
        break;
    case IRR_WC_SCHED_SPECIFIC:
        r.window_minutes = 60u;
        break;
    case IRR_WC_SCHED_ALLDAY:
    default:
        r.window_minutes = 24u * 60u;
        break;
    }

    if (z.interval_basis == IRR_WC_BASIS_MONTH) {
        r.kind = IRR_RECUR_MONTHLY;
        r.day_of_month = z.interval_days == 0u ? 1u : z.interval_days;
        return r;
    }
    if (z.interval_days > 1u) {
        r.kind = IRR_RECUR_N_DAYS;
        r.n_days = z.interval_days;
        r.anchor_epoch = 0;
        return r;
    }
    if (z.weekday_mask != 0u) {
        r.kind = IRR_RECUR_WEEKLY;
        r.weekday_mask = z.weekday_mask;
        return r;
    }
    r.kind = IRR_RECUR_DAILY;
    return r;
}

/** @brief Find the VC-kind zone config matching a VC serial. */
const irr_wc_zone_cfg_t *find_vc_zone(const irr_wc_zone_cfg_t *zones,
                                     size_t count, const char *serial)
{
    for (size_t i = 0; i < count; i++) {
        if (zones[i].kind == IRR_WC_ZONE_KIND_VC &&
            std::strcmp(zones[i].vc_serial, serial) == 0) {
            return &zones[i];
        }
    }
    return nullptr;
}

/** @brief Find the line-kind zone config matching a (PC, line) pair. */
const irr_wc_zone_cfg_t *find_line_zone(const irr_wc_zone_cfg_t *zones,
                                       size_t count, uint8_t pc_id, uint8_t line)
{
    for (size_t i = 0; i < count; i++) {
        if (zones[i].kind == IRR_WC_ZONE_KIND_LINE &&
            zones[i].pc_id == pc_id && zones[i].line_id == line) {
            return &zones[i];
        }
    }
    return nullptr;
}

/** @brief Translate the global watering config into a shared recurrence. */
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

/** @brief Rebuild the watering runtime when the topology/config fingerprint changes. */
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
    for (uint8_t i = 0; i < topo.pc_count; i++) {
        fp = fp * 31u + net_serial(topo.pcs[i].serial);
        fp = fp * 31u + topo.pcs[i].id;
        fp = fp * 31u + topo.pcs[i].address;
    }
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        fp = fp * 31u + (uint64_t)net_serial(topo.net_vcs[i].serial);
        fp = fp * 31u + topo.net_vcs[i].pc_id;
        fp = fp * 31u + topo.net_vcs[i].line_id;
        fp = fp * 31u + topo.net_vcs[i].address;
    }
    fp = fp * 33u + (uint64_t)cfg.period;
    for (size_t i = 0; i < sizeof(cfg.start_time); i++) {
        fp = fp * 33u + (unsigned char)cfg.start_time[i];
    }
    fp = fp * 33u + (uint64_t)cfg.freq_times;
    fp = fp * 33u + (uint64_t)cfg.freq_per_days;
    fp = fp * 33u + (uint64_t)(uint32_t)cfg.portion_ml;
    fp = fp * 33u + (cfg.moisture_enabled ? 1u : 0u);
    fp = fp * 33u + (uint64_t)(uint32_t)cfg.humidity_target_pct;
    fp = fp * 33u + (uint64_t)(uint32_t)cfg.max_duration_s;

    irr_wc_zone_cfg_t zones[IRR_WC_MAX_ZONES];
    const size_t zone_count = irr_wc_api_get_zones(zones, IRR_WC_MAX_ZONES);
    for (size_t i = 0; i < zone_count; i++) {
        const irr_wc_zone_cfg_t &z = zones[i];
        fp = fp * 31u + (uint64_t)z.kind;
        for (const char *c = z.vc_serial; *c != '\0'; c++) {
            fp = fp * 31u + (uint64_t)(unsigned char)*c;
        }
        fp = fp * 31u + (uint64_t)z.pc_id;
        fp = fp * 31u + (uint64_t)z.line_id;
        fp = fp * 31u + (uint64_t)z.irrigation_mode;
        fp = fp * 31u + (uint64_t)(uint32_t)z.volume_ml;
        fp = fp * 31u + (uint64_t)(uint32_t)z.target_moisture_pct;
        fp = fp * 31u + (uint64_t)(uint32_t)z.max_duration_s;
        fp = fp * 31u + (uint64_t)z.period;
        for (const char *c = z.start_time; *c != '\0'; c++) {
            fp = fp * 31u + (uint64_t)(unsigned char)*c;
        }
        fp = fp * 31u + (uint64_t)z.weekday_mask;
        fp = fp * 31u + (uint64_t)z.interval_days;
        fp = fp * 31u + (uint64_t)z.interval_basis;
        fp = fp * 31u + (z.explicit_schedule ? 1u : 0u);
    }

    const bool supported = supportedWateringTopology(topo);
    if (fp == g_watering_fingerprint && g_watering != nullptr) {
        g_watering->config_pending = false;
        g_watering->config_unsupported = g_watering->config_unsupported || !supported;
        return;
    }
    if (wateringOwnerMustBePreserved()) {
        g_watering->config_pending = true;
        g_watering->config_unsupported = g_watering->config_unsupported || !supported;
        return;
    }
    g_watering_fingerprint = fp;
    g_max_duration_s = cfg.max_duration_s > 0 ? cfg.max_duration_s : 600;

    auto rt = std::make_unique<WateringRuntime>();
    rt->loop = std::make_unique<irr::wc::WateringLoop>(rt->cc, rt->sup, rt->wc);
    rt->config_unsupported = !supported;
    if (!supported) {
        rt->loop->setAutomaticAdmissionEnabled(false);
        g_watering = std::move(rt);
        return;
    }

    /* One RS-485 inventory: commission every discovered PC and VC. */
    for (uint8_t i = 0; i < topo.pc_count; i++) {
        if (!rt->cc.addDevice(net_serial(topo.pcs[i].serial),
                              irr::wc::DeviceRole::Pc, topo.pcs[i].address))
            rt->config_unsupported = true;
    }
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        if (!rt->cc.addDevice(net_serial(topo.net_vcs[i].serial),
                              irr::wc::DeviceRole::Vc, topo.net_vcs[i].address))
            rt->config_unsupported = true;
    }

    /* Each VC is a flower-watering valve on its own line, so each gets its own
     * destination (0..N-1, same order as net_vcs). */
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        if (!rt->cc.bindDestination(net_serial(topo.net_vcs[i].serial), (int)i))
            rt->config_unsupported = true;
    }

    irr_recurrence_t sched = translate_schedule(cfg);

    auto fill_entry = [&](irr::wc::WateringEntry &e, bool moisture) {
        e.volume_ul = (uint64_t)(uint32_t)cfg.portion_ml * 1000u;
        e.deadline_us = 60000000;
        e.permit_us = 30000000;
        e.schedule = sched;
        e.schedule_enabled = true;
        e.moisture_enabled = moisture;
        if (moisture) {
            e.moisture.dose_ul = (uint64_t)(uint32_t)cfg.portion_ml * 1000u;
            e.moisture.daily_cap_ul = e.moisture.dose_ul * 4u;
            /* Explicit synchronous simulator profile, not hardware defaults. */
            e.moisture.max_sample_age_us = 1000000;
            e.moisture.sensor_warmup_us = 0;
            e.moisture.campaign_cap_ul = e.moisture.daily_cap_ul;
            e.moisture.max_campaign_doses = 4;
            int32_t target = cfg.humidity_target_pct;
            if (target < 0) target = 0;
            if (target > 100) target = 100;
            int32_t dry = target - 10;
            if (dry < 0) dry = 0;
            e.moisture.dry_threshold_permille = dry * 10;
            e.moisture.wet_threshold_permille = target * 10;
            e.moisture.soak_minutes = 30;
        }
    };

    auto apply_zone = [&](irr::wc::WateringEntry &e, const irr_wc_zone_cfg_t *z) {
        if (z == nullptr) {
            return;
        }
        /* Dose and moisture policy are per-zone and apply regardless of
         * schedule authorship (F33). */
        if (z->volume_ml > 0) {
            e.volume_ul = (uint64_t)(uint32_t)z->volume_ml * 1000u;
        }
        if (z->max_duration_s > 0) {
            e.deadline_us = (irr_time_us)z->max_duration_s * 1000000u;
        }
        const bool moisture = z->irrigation_mode == IRR_WC_ZONE_MOISTURE;
        e.moisture_enabled = moisture;
        if (moisture) {
            e.moisture.dose_ul = e.volume_ul;
            e.moisture.daily_cap_ul = e.moisture.dose_ul * 4u;
            e.moisture.max_sample_age_us = 1000000;
            e.moisture.sensor_warmup_us = 0;
            e.moisture.campaign_cap_ul = e.moisture.daily_cap_ul;
            e.moisture.max_campaign_doses = 4;
            int32_t target = z->target_moisture_pct;
            if (target < 0) target = 0;
            if (target > 100) target = 100;
            int32_t dry = target - 10;
            if (dry < 0) dry = 0;
            e.moisture.dry_threshold_permille = dry * 10;
            e.moisture.wet_threshold_permille = target * 10;
            e.moisture.soak_minutes = 30;
        }
        /* Schedule authorship: only an explicitly-authored zone schedule
         * replaces the global fallback schedule. */
        if (z->explicit_schedule) {
            e.schedule = zone_recurrence(*z);
            e.schedule_enabled = true;
        }
    };

    /* One plan entry per VC: the VC valve + its owning PC's line outlet. */
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        const irr_wc_net_vc_t &vc = topo.net_vcs[i];
        irr::wc::WateringEntry e;
        e.destination = (int)i;
        e.vc_serial = net_serial(vc.serial);
        e.valve_index = (uint8_t)(vc.line_id > 0 ? vc.line_id - 1 : 0);
        /* Owning PC by pc_id (multi-PC correctness). */
        uint32_t pc_serial = 0;
        for (uint8_t p = 0; p < topo.pc_count; p++) {
            if (topo.pcs[p].id == vc.pc_id) {
                pc_serial = net_serial(topo.pcs[p].serial);
                break;
            }
        }
        e.pc_serial = pc_serial;
        fill_entry(e, cfg.moisture_enabled);
        apply_zone(e, find_vc_zone(zones, zone_count, vc.serial));
        e.moisture_sensor_serial = e.vc_serial;
        if (!rt->loop->addEntry(e)) {
            rt->plan_overflow = true; /* reject, do not silently drop (F33) */
        }
    }

    /* One line-only entry per (PC, line) that has no VC (D10): the PC's own
     * line valve meters the flow and the coordinator skips the VC phases. */
    int dest = (int)topo.net_vc_count;
    for (uint8_t p = 0; p < topo.pc_count; p++) {
        for (uint8_t line = 1; line <= IRR_WC_MAX_LINES; line++) {
            bool has_vc = false;
            for (uint8_t i = 0; i < topo.net_vc_count; i++) {
                if (topo.net_vcs[i].pc_id == topo.pcs[p].id &&
                    topo.net_vcs[i].line_id == line) {
                    has_vc = true;
                    break;
                }
            }
            if (has_vc) {
                continue;
            }
            irr::wc::WateringEntry e;
            e.destination = dest++;
            e.vc_serial = 0; /* line-only delivery */
            e.pc_serial = net_serial(topo.pcs[p].serial);
            e.valve_index = (uint8_t)(line - 1);
            fill_entry(e, false);
            apply_zone(e, find_line_zone(zones, zone_count, topo.pcs[p].id, line));
            if (!rt->loop->addEntry(e)) {
                rt->plan_overflow = true; /* reject, do not silently drop (F33) */
            }
        }
    }

    if (!rt->plan_overflow && !rt->config_unsupported) {
        for (size_t i = 0; i < rt->cc.count(); ++i) {
            irr::wc::DeviceRecord *d = rt->cc.at(i);
            if (!rt->cc.arm(d->serial)) rt->config_unsupported = true;
            rt->sup.noteLink(d->serial, true, 0);
        }
    }
    if (rt->plan_overflow || rt->config_unsupported)
        for (size_t i = 0; i < rt->cc.count(); ++i) (void)rt->cc.disarm(rt->cc.at(i)->serial);
    g_max_duration_s = cfg.max_duration_s > 0 ? cfg.max_duration_s : 600;
    g_watering = std::move(rt);
}

/**
 * @brief Sample a zone's own VC soil moisture (never a shared reading, F07).
 * @param ctx        Unused context.
 * @param vc_serial  VC serial to sample; 0 reports unsupported.
 * @param now_us     Current virtual time.
 * @param out        Receives the telemetry value.
 */
static void sample_zone_moisture(void *ctx, uint32_t vc_serial,
                                 irr_time_us now_us, irr_telemetry_t *out)
{
    (void)ctx;
    std::memset(out, 0, sizeof(*out));
    out->quality = IRR_QUALITY_UNSUPPORTED;
    if (vc_serial != 0) (void)g_network.vcMoistureTelemetry(vc_serial, now_us, out);
}

/** @brief Step the watering loop and apply its resulting bus commands. */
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
        bool fault = false;
        bool dose_complete = false;
        uint64_t dose_ul = 0;
        irr_validity_t dose_validity = IRR_VALIDITY_UNKNOWN;
        if (g_network.pcFeedback(r.pc_serial, (uint64_t)r.operation_id,
                                 &terminal, &fault, &dose_complete, &dose_ul,
                                 &dose_validity)) {
            fb.pc_terminal = terminal;
            fb.pc_fault = fault;
            fb.pc_dose_complete = dose_complete;
            fb.pc_dose_ul = dose_ul;
            fb.pc_dose_validity = dose_validity;
        }
    }

    /* Per-zone soil moisture is sampled through the callback; each entry
     * evaluates its own VC's soil state (F07). */
    g_watering->loop->setAutomaticAdmissionEnabled(!g_watering->config_pending &&
        !g_watering->config_unsupported && !g_watering->plan_overflow);
    irr::wc::WcCommand cmd = g_watering->loop->step(
        (irr_time_us)now_us, epoch_s, fb, sample_zone_moisture, nullptr);

    /* D11 moisture-timeout: a delivery exceeding max_duration_s marks the
     * destination VC timed out (surfaced as fault_moisture_timeout). */
    if (g_watering->wc.active() && r.vc_serial != 0) {
        if (g_active_serial != r.vc_serial) {
            g_active_serial = r.vc_serial;
            g_active_since_us = now_us;
        }
        int64_t limit_s = g_max_duration_s > 0 ? g_max_duration_s : 600;
        if (now_us - g_active_since_us > limit_s * 1000000LL) {
            g_network.setMoistureTimeout(r.vc_serial);
        }
    } else if (g_active_serial != 0) {
        g_network.clearMoistureTimeout(g_active_serial);
        g_active_serial = 0;
        g_active_since_us = 0;
    }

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
        (void)g_network.applyPcStart(cmd.serial, r.valve_index, r.volume_ul,
                                     r.deadline, now_us + r.pc_permit_us,
                                     now_us, (uint64_t)r.operation_id);
        break;
    }
    case irr::wc::WcCmdKind::PcStop:
        (void)g_network.applyPcStop(cmd.serial, (uint64_t)cmd.operation_id,
                                    now_us);
        break;
    case irr::wc::WcCmdKind::PcRenew:
        (void)g_network.applyPcRenew(cmd.serial, (uint64_t)cmd.operation_id,
                                     cmd.renewal_seq,
                                     (uint32_t)(r.pc_permit_us / 1000),
                                     now_us);
        break;
    default:
        break;
    }
}

/** @brief Send a JSON writer buffer as an HTTP response. */
void write_json_body(irr_http_response_t *resp, int status, irr_json_writer_t *w)
{
    irr_http_respond_json(resp, status, w->buf, w->len);
}

/** @brief Send the standard 400 JSON error response. */
void bad_request(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                          sizeof("{\"error\":\"bad_request\"}") - 1u);
}

/** @brief Send the standard 404 JSON error response. */
void not_found(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 404, "{\"error\":\"not_found\"}",
                          sizeof("{\"error\":\"not_found\"}") - 1u);
}

/** @brief Send the standard 500 JSON error response. */
void server_error(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 500, "{\"error\":\"internal\"}",
                          sizeof("{\"error\":\"internal\"}") - 1u);
}

/* ---- topology patch parsing (subset-of-props, strict) ----------------- */

/** @brief Strictly parse a WC faults object (all fields required, no duplicates). */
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

/** @brief Strictly parse a PC faults object (required fields, no duplicates). */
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
        } else if (strcmp(key, "flow") == 0) {
            if (!irr_json_read_bool(r, &pc->fault_flow)) return false;
        } else {
            return false;
        }
    }
    if (!irr_json_end_object_value(r)) {
        return false;
    }
    return s1 && s2 && s3 && s4 && s5 && s6;
}

/** @brief Strictly parse a VC faults object (required fields, no duplicates). */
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
        } else if (strcmp(key, "moisture") == 0) {
            if (!irr_json_read_bool(r, &vc->fault_moisture_sensor)) return false;
        } else {
            return false;
        }
    }
    if (!irr_json_end_object_value(r)) {
        return false;
    }
    return s1 && s2 && s3 && s4;
}

/** @brief Strictly parse a WC datetime object into validated fields. */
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

/** @brief Strictly parse a WC schedule object into validated fields. */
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

/** @brief GET /topology: propagate physics and serialise the topology. */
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

/** @brief POST /topology/settings: update the physical_sim flag. */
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

/** @brief POST /topology/wc: patch WC state and respond with the WC object. */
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

/** @brief POST /topology/pc: patch one PC and respond with the PC object. */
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
         have_pressure = false, have_faults = false, have_apump = false;
    bool have_level = false, have_level_valid = false;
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
        } else if (strcmp(key, "active_pump") == 0) {
            int64_t v;
            if (have_apump || !irr_json_read_int(&r, &v) || v < 0 || v > 2) {
                bad_request(resp);
                return;
            }
            patch.active_pump = (uint8_t)v;
            have_apump = true;
        } else if (strcmp(key, "level_ml") == 0) {
            int64_t v;
            if (have_level || !irr_json_read_int(&r, &v) || v < 0) {
                bad_request(resp);
                return;
            }
            patch.level_ml = v;
            have_level = true;
        } else if (strcmp(key, "level_valid") == 0) {
            if (have_level_valid || !irr_json_read_bool(&r, &patch.level_valid)) {
                bad_request(resp);
                return;
            }
            have_level_valid = true;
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
    if (have_apump) {
        pc->active_pump = patch.active_pump;
    }
    if (have_level) {
        pc->level_ml = patch.level_ml;
    }
    if (have_level_valid) {
        pc->level_valid = patch.level_valid;
    }
    if (have_faults) {
        pc->fault_leak = patch.fault_leak;
        pc->fault_config_storage = patch.fault_config_storage;
        pc->fault_pump = patch.fault_pump;
        pc->fault_valve = patch.fault_valve;
        pc->fault_water_meter = patch.fault_water_meter;
        pc->fault_rs485 = patch.fault_rs485;
        pc->fault_flow = patch.fault_flow;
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


/** @brief POST /topology/driver-faults: set VC/PC driver fault parameters. */
void handle_topology_driver_faults(const irr_http_request_t *req,
                                   irr_http_response_t *resp)
{
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    if (!irr_json_begin_object(&r)) {
        bad_request(resp);
        return;
    }
    char target[16] = {0};
    irr::DriverFaults f;
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "target") == 0 || strcmp(key, "device") == 0) {
            if (!irr_json_read_string(&r, target, sizeof(target))) {
                bad_request(resp);
                return;
            }
        } else if (strcmp(key, "overrun") == 0) {
            if (!irr_json_read_bool(&r, &f.overrun)) {
                bad_request(resp);
                return;
            }
        } else if (strcmp(key, "de_turnaround_ticks") == 0) {
            int64_t v = 0;
            if (!irr_json_read_int(&r, &v) || v < 0 || v > 65535) {
                bad_request(resp);
                return;
            }
            f.de_turnaround_ticks = (uint16_t)v;
        } else if (strcmp(key, "adc_latency_ticks") == 0) {
            int64_t v = 0;
            if (!irr_json_read_int(&r, &v) || v < 0 || v > 65535) {
                bad_request(resp);
                return;
            }
            f.adc_latency_ticks = (uint16_t)v;
        } else if (strcmp(key, "teardrop") == 0) {
            if (!irr_json_read_bool(&r, &f.teardrop)) {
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
    unsigned v = 0;
    bool ok = false;
    if (std::sscanf(target, "VC-%u", &v) == 1) {
        ok = g_network.setVcDriverFaults((uint32_t)v, f);
    } else if (std::sscanf(target, "PC-%u", &v) == 1) {
        ok = g_network.setPcDriverFaults((uint32_t)v, f);
    }
    if (!ok) {
        irr_http_respond_json(resp, 404, "{\"error\":\"not_found\"}",
                              sizeof("{\"error\":\"not_found\"}") - 1u);
        return;
    }
    irr_json_writer_t w;
    char buf[128];
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "ok");
    irr_json_w_bool(&w, true);
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

/** @brief POST /topology/line: patch a line and respond with the line object. */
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

/** @brief POST /topology/vc: patch one VC and respond with the VC object. */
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
        vc->fault_moisture_sensor = patch.fault_moisture_sensor;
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

/** @brief POST /topology/vc/add: add a VC to a line and resync the bus. */
void handle_topology_vc_add(const irr_http_request_t *req,
                            irr_http_response_t *resp)
{
    if (wateringOwnerMustBePreserved()) {
        irr_http_respond_json(resp, 409, "{\"error\":\"watering_busy\"}", sizeof("{\"error\":\"watering_busy\"}") - 1u);
        return;
    }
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

/** @brief POST /topology/vc/remove: remove a VC from a line and resync the bus. */
void handle_topology_vc_remove(const irr_http_request_t *req,
                               irr_http_response_t *resp)
{
    if (wateringOwnerMustBePreserved()) {
        irr_http_respond_json(resp, 409, "{\"error\":\"watering_busy\"}", sizeof("{\"error\":\"watering_busy\"}") - 1u);
        return;
    }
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

/** @brief POST /topology/save: persist the topology to the fixture path. */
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

/** @brief POST /topology/load: reload the topology from the fixture path. */
void handle_topology_load(const irr_http_request_t *req,
                          irr_http_response_t *resp)
{
    (void)req;
    if (wateringOwnerMustBePreserved()) {
        irr_http_respond_json(resp, 409, "{\"error\":\"watering_busy\"}", sizeof("{\"error\":\"watering_busy\"}") - 1u);
        return;
    }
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

/** @brief GET /world: report hydraulic ground truth. */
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

/** @brief POST /world: apply a tank refill model edit. */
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

/** @brief POST /faults: inject or clear a scoped fault. */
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

/** @brief POST /control: pause, resume, single-step, reset or set speed. */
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
        /* Reset the watering runtime so it re-syncs from the fresh topology. */
        g_watering.reset();
        g_watering_fingerprint = 0;
        g_active_since_us = 0;
        g_active_serial = 0;
        g_sensor_count = 0;
        g_sensor_last_sample_s = -1;
        g_network.resetStats(true, true);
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

/** @brief GET /engine: report virtual time, pause, generation and step count. */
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
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "watering_config_pending");
    irr_json_w_bool(&w, g_watering != nullptr && g_watering->config_pending);
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

/** @brief POST /scenarios/run: run the built-in reach scenario. */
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

/** @brief Simulator HTTP route table. */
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
    {"POST", "/api/v1/topology/driver-faults", handle_topology_driver_faults},
    {"POST", "/api/v1/topology/vc", handle_topology_vc},
    {"POST", "/api/v1/topology/vc/add", handle_topology_vc_add},
    {"POST", "/api/v1/topology/vc/remove", handle_topology_vc_remove},
    {"POST", "/api/v1/topology/save", handle_topology_save},
    {"POST", "/api/v1/topology/load", handle_topology_load},
};

} /* namespace */

extern "C" {

/**
 * @brief Initialise the simulator API and load the configured topology.
 *
 * @note Resets the world, faults, watering runtime and sensor ring; a missing
 *       or invalid fixture falls back to the default topology.
 */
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
    g_sensor_count = 0;
    g_sensor_last_sample_s = -1;
    irr_hal_host_set_tick_interval((uint32_t)g_sim.step_dt_us);
    irr_hal_host_set_now((irr_time_us)g_sim.now_us);
}

/**
 * @brief Set the topology fixture path.
 *
 * @note Must be called before @ref irr_sim_api_init so init can load it.
 */
void irr_sim_api_set_fixture_path(const char *path)
{
    if (path == nullptr || path[0] == '\0') {
        return;
    }
    g_fixture_path = path;
}

/**
 * @brief Register a WC watering-config reader.
 */
void irr_sim_api_set_watering_cfg_source(irr_sim_watering_cfg_fn fn)
{
    g_watering_cfg_fn = fn;
}

/**
 * @brief Advance the world one step (unless paused).
 *
 * @note When paused the call returns without advancing simulated time. A step
 *       applies faults/physics, advances the network, samples sensors once per
 *       simulated second and steps the watering loop.
 */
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
    const int64_t now_s = g_sim.now_us / 1000000;
    if (now_s > g_sensor_last_sample_s) {
        g_sensor_last_sample_s = now_s;
        sample_sensors();
    }
    syncWatering();
    stepWatering(g_sim.now_us);
}

/**
 * @brief Set the time multiplier.
 */
void irr_sim_api_set_speed(double speed)
{
    if (speed > 0.0) {
        g_sim.speed = speed;
    }
}

/**
 * @brief Current simulated time in microseconds.
 */
irr_time_us irr_sim_api_now_us(void)
{
    return g_sim.now_us;
}

/**
 * @brief Borrow the simulator's HTTP route table.
 */
const irr_http_route_t *irr_sim_api_routes(size_t *count)
{
    *count = sizeof(g_routes) / sizeof(g_routes[0]);
    return g_routes;
}

/**
 * @brief Project the topology's physical/observed state into a WC world view.
 *
 * @note Level is reported valid only when a real PC level reading is available;
 *       otherwise the WC tank model is used (no fabricated data).
 */
void irr_sim_api_world_read(irr_wc_world_t *out)
{
    irr::projectWcView(g_topo, out);
    out->level_valid = false;
    if (g_topo.pcs.empty()) {
        return;
    }
    const irr::PcState &pc = g_topo.pcs[0];
    if (!pc.level_valid) {
        return; /* fall back to the WC tank model (no fabricated data) */
    }
    unsigned serial = 0;
    if (std::sscanf(pc.serial, "PC-%u", &serial) != 1) {
        return;
    }
    int64_t level_ml = 0;
    if (!g_network.readPcLevel((uint32_t)serial, g_sim.now_us, &level_ml)) {
        return;
    }
    out->level_valid = true;
    out->water_ml = level_ml;
    if (out->capacity_ml > 0) {
        int64_t pct = (level_ml * 100) / out->capacity_ml;
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        out->capacity_pct = (int32_t)pct;
        out->capacity_valid = true;
    }
}

/**
 * @brief Read-only network/VC topology projection (S28/S29).
 */
void irr_sim_api_world_read_topology(irr_wc_topology_t *out)
{
    (void)g_network.snapshot(out);
}

/**
 * @brief Read the host-only watering-loop run state (T11).
 */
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
    out->plan_overflow = g_watering->plan_overflow;
    out->config_pending = g_watering->config_pending;
    out->config_unsupported = g_watering->config_unsupported;
    for (size_t i = 0; i < g_watering->loop->entryCount(); i++) {
        const irr::wc::WateringEntry &e = g_watering->loop->entry(i);
        out->accounted_ul += g_watering->loop->accounted(e.destination);
        if (out->plan_count < IRR_WC_WATERING_PLAN_MAX) {
            irr_wc_watering_plan_entry_t &p = out->plan[out->plan_count++];
            p.destination = e.destination;
            p.vc_serial = e.vc_serial;
            p.recur_kind = (uint8_t)e.schedule.kind;
            p.day_of_month = e.schedule.day_of_month;
        }
    }
}

/**
 * @brief Mutate the first PC's pump and propagate the topology.
 *             pump with multiple PCs or an unsupported watering configuration.
 */
bool irr_sim_api_world_set_pump(bool run)
{
    if (g_topo.pcs.empty() || (run && (g_topo.pcs.size() != 1 ||
        (g_watering != nullptr && g_watering->config_unsupported)))) {
        return false;
    }
    g_topo.pcs[0].pump_on = run;
    irr::SimEnvironment::propagate(g_topo);
    return true;
}

/**
 * @brief Mutate the first PC's valve and propagate the topology.
 *                  no PC, or when opening with multiple PCs or an unsupported
 *                  configuration.
 */
bool irr_sim_api_world_set_valve(uint8_t valve_id, bool open)
{
    if (g_topo.pcs.empty() || valve_id == 0u || (open &&
        (g_topo.pcs.size() != 1 || (g_watering != nullptr && g_watering->config_unsupported)))) {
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

/**
 * @brief Set a PSU power line state (D3/D4/D15).
 */
bool irr_sim_api_world_set_power(uint8_t line, bool on)
{
    if (line == 0u) {
        g_power.pwr1 = on;
    } else if (line == 1u) {
        g_power.pwr2 = on;
    } else {
        return false;
    }
    return true;
}

/**
 * @brief Signal ready-for-power-off (D3/D4/D15).
 */
bool irr_sim_api_world_poweroff(void)
{
    g_power.ready_for_power_off = true;
    return true;
}

/**
 * @brief Select the active pump (D3/D4/D15).
 */
bool irr_sim_api_world_set_pump_select(uint8_t select)
{
    if (select > 2u || g_topo.pcs.empty()) {
        return false;
    }
    g_topo.pcs[0].active_pump = select;
    irr::SimEnvironment::propagate(g_topo);
    return true;
}

/**
 * @brief Reset simulator statistics (D3/D4/D15).
 *
 * @note Valve counters live in the WC config store, not the simulator.
 */
bool irr_sim_api_world_reset_stats(uint32_t scope)
{
    if (scope > 3u) {
        return false;
    }
    /* 0 pumps: reset pump runtime/cycles; 2 diagnostics: reset exchange stats;
     * 3 all: both. Valve counters live in the WC config store, not the sim. */
    g_network.resetStats(scope == 0u || scope == 3u, scope == 2u || scope == 3u);
    return true;
}

/**
 * @brief Issue a manual watering command.
 *
 * @note START requires a supported, fully-synced configuration.
 */
bool irr_sim_api_world_watering_cmd(uint8_t op, uint32_t serial, uint64_t volume_ul)
{
    if (g_watering == nullptr || g_watering->loop == nullptr) {
        return false;
    }
    if (op == IRR_WC_WATER_STOP || op == IRR_WC_WATER_ABORT) {
        g_watering->wc.abort((irr_time_us)g_sim.now_us);
        return true;
    }
    if (op != IRR_WC_WATER_START) {
        return false;
    }
    if (g_watering->config_pending || g_watering->config_unsupported || g_watering->plan_overflow)
        return false;
    irr_wc_topology_t topo;
    if (!g_network.snapshot(&topo)) {
        return false;
    }
    int dest = -1;
    uint8_t valve_index = 0;
    uint32_t pc_serial = 0;
    for (uint8_t i = 0; i < topo.net_vc_count; i++) {
        if (net_serial(topo.net_vcs[i].serial) == serial) {
            dest = (int)i;
            valve_index = (uint8_t)(topo.net_vcs[i].line_id > 0
                                        ? topo.net_vcs[i].line_id - 1 : 0);
            for (uint8_t p = 0; p < topo.pc_count; p++) {
                if (topo.pcs[p].id == topo.net_vcs[i].pc_id) {
                    pc_serial = net_serial(topo.pcs[p].serial);
                    break;
                }
            }
            break;
        }
    }
    if (dest < 0) {
        return false;
    }
    uint64_t vol = volume_ul > 0 ? volume_ul : 50000u;
    return g_watering->loop->manualDeliver(dest, serial, pc_serial, valve_index,
                                           vol, 60000000, 30000000,
                                           (irr_time_us)g_sim.now_us);
}

/**
 * @brief Apply a zone mutation command.
 *             invalid target.
 *
 * @note On success the topology is propagated and the RS-485 network is resynced.
 */
bool irr_sim_api_world_zone_cmd(const irr_wc_zone_cmd_t *cmd)
{
    if (cmd == nullptr || wateringOwnerMustBePreserved()) {
        return false;
    }
    switch (cmd->op) {
    case IRR_WC_ZONE_ADD: {
        irr::LineState *line = irr::findLine(g_topo, cmd->pc_id, cmd->line_id);
        if (line == nullptr) {
            return false;
        }
        irr::VcState *vc = irr::addVc(g_topo, *line);
        if (vc == nullptr) {
            return false;
        }
        break;
    }
    case IRR_WC_ZONE_REMOVE: {
        irr::LineState *line = irr::findLine(g_topo, cmd->pc_id, cmd->line_id);
        if (line == nullptr || !irr::removeVc(*line, cmd->vc_id)) {
            return false;
        }
        break;
    }
    case IRR_WC_ZONE_VC_REPLACE: {
        irr::VcState *vc = irr::findVc(g_topo, cmd->pc_id, cmd->line_id, cmd->vc_id);
        if (vc == nullptr || cmd->serial[0] == '\0') {
            return false;
        }
        std::memcpy(vc->serial, cmd->serial, sizeof(vc->serial));
        break;
    }
    case IRR_WC_ZONE_VC_REASSIGN: {
        /* Move the VC named by `serial` to the target (pc, line). */
        irr::LineState *dst = irr::findLine(g_topo, cmd->pc_id, cmd->line_id);
        if (dst == nullptr || cmd->serial[0] == '\0') {
            return false;
        }
        for (irr::PcState &pc : g_topo.pcs) {
            for (irr::LineState &ln : pc.lines) {
                for (size_t i = 0; i < ln.vcs.size(); i++) {
                    if (std::strcmp(ln.vcs[i].serial, cmd->serial) == 0) {
                        if (dst == &ln) {
                            return true; /* already there */
                        }
                        if (dst->vcs.size() >= (size_t)irr::kMaxVcPerLine) {
                            return false;
                        }
                        irr::VcState moved = ln.vcs[i];
                        ln.vcs.erase(ln.vcs.begin() + (long)i);
                        dst->vcs.push_back(moved);
                        for (size_t j = 0; j < dst->vcs.size(); j++) {
                            dst->vcs[j].id = (int)(j + 1);
                        }
                        irr::SimEnvironment::propagate(g_topo);
                        g_network.resync(g_topo);
                        return true;
                    }
                }
            }
        }
        return false;
    }
    case IRR_WC_ZONE_RETYPE: {
        if (cmd->kind > (uint8_t)irr::NetworkType::kPyramid) {
            return false; /* unknown network type -> 404 */
        }
        irr::LineState *line = irr::findLine(g_topo, cmd->pc_id, cmd->line_id);
        if (line == nullptr) {
            return false;
        }
        line->network_type = (irr::NetworkType)cmd->kind;
        break;
    }
    default:
        return false;
    }
    irr::SimEnvironment::propagate(g_topo);
    g_network.resync(g_topo);
    return true;
}

/**
 * @brief Read bucketed per-device/sensor telemetry history (D7).
 *
 * @note Buckets the simulator's rolling sensor ring over [start, end).
 */
void irr_sim_api_world_read_sensor_history(const char *device, const char *sensor,
                                           int64_t start, int64_t end,
                                           uint32_t bucket_sec,
                                           irr_wc_sensor_history_t *out)
{
    std::memset(out, 0, sizeof(*out));
    out->bucket_sec = bucket_sec;
    if (device == nullptr || sensor == nullptr || bucket_sec == 0u || end <= start) {
        return;
    }
    size_t n = g_sensor_count < kSensorRing ? g_sensor_count : kSensorRing;
    size_t base = g_sensor_count < kSensorRing ? 0u : g_sensor_count;
    for (size_t i = 0; i < n; i++) {
        const SensorSample &s = g_sensor_ring[(base + i) % kSensorRing];
        if (strcmp(s.device, device) != 0 || strcmp(s.sensor, sensor) != 0) {
            continue;
        }
        if (s.ts_epoch < start || s.ts_epoch >= end) {
            continue;
        }
        int64_t idx = (s.ts_epoch - start) / (int64_t)bucket_sec;
        if (idx < 0 || (uint64_t)idx >= (uint64_t)IRR_WC_SENSOR_BUCKETS) {
            continue;
        }
        irr_wc_sensor_bucket_t *b = &out->buckets[idx];
        b->bucket_start_epoch = start + idx * (int64_t)bucket_sec;
        if (!b->has_data) {
            b->min = (int32_t)s.value;
            b->max = (int32_t)s.value;
            b->has_data = true;
            out->count++;
        } else {
            if (s.value < b->min) b->min = (int32_t)s.value;
            if (s.value > b->max) b->max = (int32_t)s.value;
        }
        b->sum += s.value;
        b->count++;
    }
    for (uint32_t i = 0; i < IRR_WC_SENSOR_BUCKETS; i++) {
        irr_wc_sensor_bucket_t *b = &out->buckets[i];
        if (b->has_data && b->count > 0u) {
            b->mean = (int32_t)(b->sum / (int64_t)b->count);
        }
    }
}

} /* extern "C" */
