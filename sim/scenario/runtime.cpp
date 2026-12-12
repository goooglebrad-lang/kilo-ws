/**
 * @file runtime.cpp
 * @brief Implementation of the scenario runtime (see runtime.h).
 * @req SIM-F-002
 */

#include "sim/scenario/runtime.h"

#include <cstring>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace irr {

namespace {

/**
 * @brief Build a telemetry sample with an explicit quality.
 */
irr_telemetry_t tele(int32_t value, int32_t scale, irr_quality_t q)
{
    irr_telemetry_t t;
    t.value = value;
    t.scale = scale;
    t.quality = q;
    t.timestamp_us = 0;
    return t;
}

/**
 * @brief Validate action fields and build a moisture configuration.
 */
bool moistureConfig(const Action &a, int64_t dose, irr_moisture_config_t &cfg)
{
    if (dose <= 0 || a.daily_cap_ul < 0 || a.campaign_cap_ul <= 0 ||
        a.max_campaign_doses <= 0 || a.max_campaign_doses >= UINT32_MAX ||
        a.soak_minutes < 0 || a.soak_minutes > UINT32_MAX ||
        a.dry_threshold < 0 || a.dry_threshold > 1000 ||
        a.wet_threshold < 0 || a.wet_threshold > 1000) return false;
    cfg = {};
    cfg.dose_ul = static_cast<uint64_t>(dose);
    cfg.daily_cap_ul = static_cast<uint64_t>(a.daily_cap_ul);
    cfg.dry_threshold_permille = static_cast<int32_t>(a.dry_threshold);
    cfg.wet_threshold_permille = static_cast<int32_t>(a.wet_threshold);
    cfg.soak_minutes = static_cast<uint32_t>(a.soak_minutes);
    cfg.max_sample_age_us = a.max_sample_age_us;
    cfg.sensor_warmup_us = a.sensor_warmup_us;
    cfg.campaign_cap_ul = static_cast<uint64_t>(a.campaign_cap_ul);
    cfg.max_campaign_doses = static_cast<uint32_t>(a.max_campaign_doses);
    return irr_moisture_config_valid(&cfg);
}

/*
 * Per-subsystem observation and input-signal name tables. Each function returns
 * the suffixes accepted after its subsystem prefix (for example "pc." or
 * "vc.<id>.").
 */
const std::vector<std::string> &pcObservations()
{
    static const std::vector<std::string> v = {
        "state", "fault", "pump_on", "valve_open", "pump_sel", "dose_ul",
        "dose_pulses", "lifetime_pulses", "lifetime_ul", "dose_complete",
        "stop_verified", "resource_locked", "needs_manual_intervention",
        "fault_latched", "terminal_stopped"};
    return v;
}

const std::vector<std::string> &worldObservations()
{
    static const std::vector<std::string> v = {"tank_ml", "outflow_ul", "pulses"};
    return v;
}

const std::vector<std::string> &vcObservations()
{
    static const std::vector<std::string> v = {
        "state", "fault", "valve_energized", "valve_open", "lease_active",
        "mechanical_open", "mechanical_mismatch", "cycles_this_boot", "lease_expiry_us"};
    return v;
}

const std::vector<std::string> &wcObservations()
{
    static const std::vector<std::string> v = {
        "phase", "active", "done", "aborted", "volume", "commands_dropped",
        "pc_start_commands", "pc_stop_commands", "vc_open_commands", "vc_renew_commands",
        "vc_feedback_available", "pc_feedback_available"};
    return v;
}

const std::vector<std::string> &schedObservations()
{
    static const std::vector<std::string> v = {
        "due", "missed_count", "occ_epoch", "window_close", "last_claimed"};
    return v;
}

const std::vector<std::string> &moistObservations()
{
    static const std::vector<std::string> v = {
        "state", "dose_now", "reserved_ul", "doses_reserved", "campaign_ul", "campaign_doses"};
    return v;
}

const std::vector<std::string> &saObservations()
{
    static const std::vector<std::string> v = {
        "mode", "valid", "enabled", "count", "delivery_active", "mode_rejected"};
    return v;
}

const std::vector<std::string> &maintObservations()
{
    static const std::vector<std::string> v = {
        "op", "available_ul", "commissioned_ul", "lifetime_consumed_ul",
        "op_applied_ul", "empty_tank", "ready_for_power_off", "pump_cycles",
        "valve_cycles", "pump_runtime_s", "lifetime_volume_ul"};
    return v;
}

const std::vector<std::string> &calObservations()
{
    static const std::vector<std::string> v = {
        "dry_permille", "wet_permille", "max_pressure_pa", "dose_ul",
        "revision", "rejected"};
    return v;
}

const std::vector<std::string> &uiObservations()
{
    static const std::vector<std::string> v = {
        "fault", "acknowledged", "inhibited", "led", "running", "ready",
        "provisioning"};
    return v;
}

const std::vector<std::string> &bootObservations()
{
    static const std::vector<std::string> v = {
        "ready", "count", "finalized", "pass_count", "fail_count",
        "degraded_count"};
    return v;
}

const std::vector<std::string> &checkObservations()
{
    static const std::vector<std::string> v = {
        "status", "running", "planned", "results", "pass_count", "skipped_count",
        "unsupported_count", "busy_rejected"};
    return v;
}

const std::vector<std::string> &psuObservations()
{
    static const std::vector<std::string> v = {
        "source", "fault", "indicator", "ccu_boot_enable",
        "rail0", "rail1", "rail2", "rail3"};
    return v;
}

const std::vector<std::string> &psuSignals()
{
    static const std::vector<std::string> v = {
        "mains_present", "ccu_heartbeat", "battery_mv", "temp_mc",
        "shutdown_requested", "update_in_progress", "pc_externally_powered",
        "rail_quality", "temp_quality", "battery_quality"};
    return v;
}

const std::vector<std::string> &storeObservations()
{
    static const std::vector<std::string> v = {
        "last_commit", "active_slot", "recovered", "commit_result"};
    return v;
}

const std::vector<std::string> &discObservations()
{
    static const std::vector<std::string> v = {
        "status", "assigned", "duplicate_count"};
    return v;
}

const std::vector<std::string> &leaseObservations()
{
    static const std::vector<std::string> v = {
        "last_lease_id", "have_lease", "renew_count", "duplicate_renew"};
    return v;
}

const std::vector<std::string> &linkObservations()
{
    static const std::vector<std::string> v = {
        "state", "rx_result", "stats_stale", "stats_duplicate"};
    return v;
}

const std::vector<std::string> &frameObservations()
{
    static const std::vector<std::string> v = {
        "pack_status", "unpack_status", "is_for"};
    return v;
}

const std::vector<std::string> &histObservations()
{
    static const std::vector<std::string> v = {
        "count", "capacity", "evicted", "gaps", "next_seq"};
    return v;
}

const std::vector<std::string> &updateObservations()
{
    static const std::vector<std::string> v = {
        "state", "received", "in_progress", "role", "role_updatable"};
    return v;
}

const std::vector<std::string> &queryObservations()
{
    static const std::vector<std::string> v = {
        "buckets", "count", "min", "max", "gaps", "uncertain",
        "range_count", "next_cursor", "first_value", "last_value"};
    return v;
}

const std::vector<std::string> &commObservations()
{
    static const std::vector<std::string> v = {
        "count", "result", "topology_valid", "serial", "role", "destination",
        "armed", "revision", "lifetime_volume", "lifetime_cycles"};
    return v;
}

const std::vector<std::string> &supObservations()
{
    static const std::vector<std::string> v = {
        "permit_result"};
    return v;
}

const std::vector<std::string> &revObservations()
{
    static const std::vector<std::string> v = {
        "revision", "armed", "commit_result", "reconciled"};
    return v;
}

const std::vector<std::string> &loopObservations()
{
    static const std::vector<std::string> v = {
        "entry_count", "schedules_claimed", "doses_released"};
    return v;
}

const std::vector<std::string> &pcSignals()
{
    static const std::vector<std::string> v = {
        "pressure_in_pa", "pressure_out_pa", "flow_lps", "tank_level",
        "enclosure_wet", "main_pump_failed", "reserve_pump_failed",
        "reserve_pump_installed", "flow_sensor_ok", "isolation_available",
        "isolation_verified", "vc_open", "valve_open_feedback",
        "standalone_mode"};
    return v;
}

const std::vector<std::string> &vcSignals()
{
    static const std::vector<std::string> v = {
        "feedback_supported", "open_feedback", "closed_feedback", "coil_ok",
        "supply_ok", "sensor_valid"};
    return v;
}

/**
 * @brief Test whether a string vector contains @p s.
 */
bool contains(const std::vector<std::string> &v, const std::string &s)
{
    for (const auto &e : v) {
        if (e == s) {
            return true;
        }
    }
    return false;
}

} // namespace

/**
 * @brief Build controllers and world from the fixture.
 *
 *             failure path).
 *
 * @note Establishes the IDLE observation baseline by stepping once at t = 0.
 */
bool ScenarioRuntime::init(const Config &cfg)
{
    cfg_ = cfg;
    error_.clear();
    now_us_ = 0;
    obs_.clear();
    vcs_.clear();
    has_pc_ = false;
    has_wc_ = false;
    has_loop_ = false;
    loop_.reset(); watering_.reset(); supervisor_.reset(); commission_.reset();
    serial_by_id_.clear(); id_by_serial_.clear(); outlet_by_dest_.clear(); wc_links_.clear();
    wc_aborted_ = false; wc_done_ = false;

    /* Read a named numeric profile, falling back to a default. */
    auto prof = [&](const char *key, double dflt) -> double {
        auto it = cfg.profiles.find(key);
        return it != cfg.profiles.end() ? it->second : dflt;
    };

    double flow_ml_per_min = prof("flow_ml_per_min", 750.0);
    double ul_per_pulse = prof("ul_per_pulse", 500.0);
    double prime_ms = prof("prime_ms", 1500.0);
    double coast_ms = prof("coast_ms", 1000.0);

    double tank_ml = 50000.0;
    auto tankIt = cfg.observations.find("tank_level_ml");
    if (tankIt != cfg.observations.end()) {
        tank_ml = static_cast<double>(tankIt->second.value);
    }
    double cap_ml = prof("tank_capacity_ml", tank_ml);
    if (cap_ml < tank_ml) {
        cap_ml = tank_ml;
    }
    capacity_l_ = cap_ml / 1000.0;

    world_.init(capacity_l_, flow_ml_per_min / 60000.0, prime_ms / 1000.0,
                coast_ms / 1000.0, ul_per_pulse / 1e6);
    world_.add_water(tank_ml / 1000.0);

    uint32_t vc_addr = 0x10;
    for (const auto &d : cfg.devices) {
        if (d.role == DeviceRole::PC) {
            has_pc_ = true;
        } else if (d.role == DeviceRole::VC) {
            VcInstance vi;
            vi.id = d.id;
            irr_vc_config_t vc_cfg;
            irr_vc_config_default(&vc_cfg);
            irr_vc_init(&vi.vc, &vc_cfg);
            irr_vc_boot(&vi.vc, vc_addr++, 0);
            vcs_.push_back(vi);
        }
    }

    if (has_pc_) {
        irr_pc_config_t pc_cfg;
        irr_pc_config_default(&pc_cfg);
        pc_cfg.ul_per_pulse = static_cast<uint32_t>(ul_per_pulse);
        pc_cfg.prime_us = static_cast<irr_time_us>(prime_ms * 1000.0);
        pc_cfg.coast_us = static_cast<irr_time_us>(coast_ms * 1000.0);
        irr_pc_init(&pc_, &pc_cfg);
        (void)irr_pc_reset(&pc_, 0); /* fresh OFF state: always permitted */
    }

    /* WC CCU coordinator: assign a stable serial per device, arm everything and
     * mark every link up, so delivery scenarios start from a commissioned state. */
    for (const auto &d : cfg.devices) {
        if (d.role == DeviceRole::WC) {
            has_wc_ = true;
        }
    }
    if (has_wc_) {
        commission_ = std::make_unique<irr::wc::CommissioningCoordinator>();
        supervisor_ = std::make_unique<irr::wc::DeviceSupervisor>(*commission_);
        watering_ = std::make_unique<irr::wc::WateringCoordinator>(*commission_,
                                                                    *supervisor_);

        uint32_t serial = 0;
        for (const auto &d : cfg.devices) {
            serial_by_id_[d.id] = serial;
            id_by_serial_[serial] = d.id;
            irr::wc::DeviceRole role = irr::wc::DeviceRole::Vc;
            switch (d.role) {
            case DeviceRole::WC: role = irr::wc::DeviceRole::Ccu; break;
            case DeviceRole::PC: role = irr::wc::DeviceRole::Pc; break;
            case DeviceRole::VC: role = irr::wc::DeviceRole::Vc; break;
            case DeviceRole::PSU: role = irr::wc::DeviceRole::Psu; break;
            }
            commission_->addDevice(serial, role, serial);
            commission_->arm(serial);
            supervisor_->noteLink(serial, true, 0);
            wc_links_[serial] = true;
            ++serial;
        }
    }

    psu_.reset();

    step(0); /* establish the IDLE baseline for observations */
    return true;
}

/**
 * @brief Apply a timed action at the current virtual time.
 *
 *           controller is absent); false with @ref error() set when the action
 *           is rejected (unknown device, missing controller or invalid order).
 */
bool ScenarioRuntime::apply(const Action &a)
{
    switch (a.type) {
    case ActionType::PcStart: {
        if (!has_pc_) {
            error_ = "pc.start but fixture has no PC device";
            return false;
        }
        irr_pc_order_t o;
        o.valve_index = static_cast<uint32_t>(a.valve);
        o.volume_ul = static_cast<uint64_t>(a.volume_ul);
        o.deadline = now_us_ + a.deadline_us;
        o.permit_expiry = now_us_ + a.permit_us;
        irr_pc_start(&pc_, &o, now_us_);
        return true;
    }
    case ActionType::PcStop:
        if (has_pc_) {
            irr_pc_stop(&pc_, now_us_);
        }
        return true;
    case ActionType::PcRenew:
        if (has_pc_) {
            /* Scenario `renew_us` is a duration from the action instant. */
            irr_pc_renew(&pc_, a.renew_us, now_us_);
        }
        return true;
    case ActionType::PcReset:
        if (has_pc_) {
            if (!irr_pc_reset(&pc_, now_us_)) {
                error_ = "pc.reset rejected: active delivery, hazardous "
                         "lockout or unverified stop";
                return false;
            }
        }
        return true;
    case ActionType::VcCommand:
        for (auto &v : vcs_) {
            if (v.id == a.vc) {
                irr_vc_command(&v.vc, v.vc.address,
                               static_cast<irr_vc_command_kind_t>(a.cmd),
                               a.arg_us, now_us_);
                return true;
            }
        }
        error_ = "vc.command references unknown device '" + a.vc + "'";
        return false;
    case ActionType::VcReset:
        for (auto &v : vcs_) {
            if (v.id == a.vc) {
                irr_vc_reset(&v.vc);
                return true;
            }
        }
        error_ = "vc.reset references unknown device '" + a.vc + "'";
        return false;
    case ActionType::FaultInject:
        faults_.inject(static_cast<FaultScope>(a.scope), a.fault_id);
        return true;
    case ActionType::FaultClear:
        faults_.clear(static_cast<FaultScope>(a.scope), a.fault_id);
        return true;
    case ActionType::SetSignal:
        return setSignal(a.signal, a.value);
    case ActionType::AddWater:
        world_.add_water(static_cast<double>(a.ml) / 1000.0);
        return true;
    case ActionType::WcEnqueue: {
        if (!has_wc_) {
            error_ = "wc.enqueue but fixture has no WC device";
            return false;
        }
        irr::wc::DeliveryRequest r;
        r.destination = a.destination;
        bool vcFound = false;
        bool pcFound = false;
        r.vc_serial = serialOf(a.vc, &vcFound);
        r.pc_serial = serialOf(a.pc, &pcFound);
        if (!vcFound || !pcFound) {
            error_ = "wc.enqueue references an unknown device";
            return false;
        }
        r.volume_ul = static_cast<uint64_t>(a.volume_ul);
        r.deadline = now_us_ + a.deadline_us;
        r.pc_permit_us = a.permit_us;
        if (!watering_->enqueue(r, now_us_)) {
            error_ = "wc.enqueue rejected the request";
            return false;
        }
        outlet_by_dest_[a.destination] = a.valve;
        return true;
    }
    case ActionType::WcLink: {
        if (!has_wc_) {
            error_ = "wc.link but fixture has no WC device";
            return false;
        }
        bool found = false;
        uint32_t serial = serialOf(a.device, &found);
        if (!found) {
            error_ = "wc.link references unknown device '" + a.device + "'";
            return false;
        }
        supervisor_->noteLink(serial, a.up != 0, now_us_);
        wc_links_[serial] = a.up != 0;
        return true;
    }
    case ActionType::WcAbort:
        if (has_wc_) {
            watering_->abort(now_us_);
        }
        return true;
    case ActionType::WcInhibit:
        if (has_wc_) {
            watering_->inhibitDestination(a.destination);
        }
        return true;
    case ActionType::LoopInit:
        if (!has_wc_) {
            error_ = "loop.init but fixture has no WC device";
            return false;
        }
        loop_ = std::make_unique<irr::wc::WateringLoop>(*commission_, *supervisor_,
                                                        *watering_);
        has_loop_ = true;
        return true;
    case ActionType::LoopAdd: {
        if (!has_loop_) {
            error_ = "loop.add without loop.init";
            return false;
        }
        irr::wc::WateringEntry e;
        e.destination = a.destination;
        e.valve_index = (uint8_t)a.valve;
        bool vcFound = false, pcFound = false;
        e.vc_serial = serialOf(a.vc, &vcFound);
        e.pc_serial = serialOf(a.pc, &pcFound);
        if (!vcFound || !pcFound) {
            error_ = "loop.add references an unknown device";
            return false;
        }
        e.volume_ul = static_cast<uint64_t>(a.volume_ul);
        e.deadline_us = a.deadline_us;
        e.permit_us = a.permit_us;
        e.schedule_enabled = (a.schedule_enabled != 0);
        if (e.schedule_enabled) {
            e.schedule.kind = static_cast<irr_recur_kind_t>(a.cmd);
            e.schedule.weekday_mask = static_cast<uint8_t>(a.weekday_mask);
            e.schedule.n_days = static_cast<uint16_t>(a.n_days);
            e.schedule.day_of_month = 0;
            e.schedule.anchor_epoch = a.anchor_epoch;
            e.schedule.hour = static_cast<uint8_t>(a.hour);
            e.schedule.minute = static_cast<uint8_t>(a.minute);
            e.schedule.window_minutes = static_cast<uint16_t>(a.window_minutes);
        }
        e.moisture_enabled = (a.moisture_enabled != 0);
        if (e.moisture_enabled) {
            bool found = false;
            e.moisture_sensor_serial = serialOf(a.moisture_sensor, &found);
            if (!found || !moistureConfig(a, a.dose_ul, e.moisture)) {
                error_ = "loop.add invalid moisture profile/binding";
                return false;
            }
        }
        if (!loop_->addEntry(e)) {
            error_ = "loop.add rejected the entry";
            return false;
        }
        outlet_by_dest_[a.destination] = a.valve;
        return true;
    }
    case ActionType::LoopManual: {
        if (!has_loop_) {
            error_ = "loop.manual without loop.init";
            return false;
        }
        bool vcFound = false, pcFound = false;
        uint32_t vc_serial = serialOf(a.vc, &vcFound);
        uint32_t pc_serial = serialOf(a.pc, &pcFound);
        if (!vcFound || !pcFound) {
            error_ = "loop.manual references an unknown device";
            return false;
        }
        if (!loop_->manualDeliver(a.destination, vc_serial, pc_serial,
                                  (uint8_t)a.valve,
                                  static_cast<uint64_t>(a.volume_ul),
                                  now_us_ + a.deadline_us, a.permit_us,
                                  now_us_)) {
            error_ = "loop.manual rejected the request";
            return false;
        }
        outlet_by_dest_[a.destination] = a.valve;
        return true;
    }
    case ActionType::ClockSet:
        epoch_s_ = a.epoch;
        return true;
    case ActionType::ClockAdvance:
        epoch_s_ += a.seconds;
        return true;
    case ActionType::SchedInit: {
        irr_recurrence_t r{};
        r.kind = static_cast<irr_recur_kind_t>(a.cmd);
        r.weekday_mask = static_cast<uint8_t>(a.weekday_mask);
        r.n_days = static_cast<uint16_t>(a.n_days);
        r.day_of_month = 0;
        r.anchor_epoch = a.anchor_epoch;
        r.hour = static_cast<uint8_t>(a.hour);
        r.minute = static_cast<uint8_t>(a.minute);
        r.window_minutes = static_cast<uint16_t>(a.window_minutes);
        irr_scheduler_init(&sched_, &r);
        has_sched_ = true;
        return true;
    }
    case ActionType::SchedClaim: {
        int64_t occ = 0, close = 0;
        if (irr_scheduler_due(&sched_, epoch_s_, &occ, &close)) {
            irr_scheduler_claim(&sched_, occ);
        }
        return true;
    }
    case ActionType::SchedAdvance:
        irr_scheduler_advance(&sched_, epoch_s_);
        return true;
    case ActionType::MoistInit: {
        irr_moisture_config_t c;
        if (!moistureConfig(a, a.volume_ul, c)) {
            error_ = "moist.init invalid moisture profile";
            return false;
        }
        irr_moisture_init(&moist_, &c);
        has_moist_ = true;
        return true;
    }
    case ActionType::MoistReading: {
        if (a.reading < INT32_MIN || a.reading > INT32_MAX || a.quality < 0 || a.quality > 3)
            return false;
        moist_sensor_serial_ = 0;
        if (!a.vc.empty()) {
            bool found = false;
            moist_sensor_serial_ = serialOf(a.vc, &found);
            if (!found) return false;
        }
        moist_reading_.value = static_cast<int32_t>(a.reading);
        moist_reading_.scale = 0;
        moist_reading_.quality = a.quality == 3 ? IRR_QUALITY_UNSUPPORTED :
                                 (a.quality == 2) ? IRR_QUALITY_VALID
                                 : (a.quality == 1) ? IRR_QUALITY_STALE
                                                    : IRR_QUALITY_INVALID;
        moist_reading_.timestamp_us = now_us_;
        return true;
    }
    case ActionType::MoistWindow:
        moist_window_open_ = (a.window != 0);
        return true;
    case ActionType::MoistRecord:
        return irr_moisture_record_dose(&moist_, static_cast<uint64_t>(last_moist_dose_ul_),
                                        now_us_);
    case ActionType::ClockValid:
        clock_valid_ = (a.value != 0);
        return true;
    case ActionType::SaLoad: {
        irr_standalone_program_t p;
        std::memset(&p, 0, sizeof(p));
        p.count = 1;
        p.entry[0].schedule.kind = static_cast<irr_recur_kind_t>(a.cmd);
        p.entry[0].schedule.weekday_mask = static_cast<uint8_t>(a.weekday_mask);
        p.entry[0].schedule.n_days = static_cast<uint16_t>(a.n_days);
        p.entry[0].schedule.anchor_epoch = a.anchor_epoch;
        p.entry[0].schedule.hour = static_cast<uint8_t>(a.hour);
        p.entry[0].schedule.minute = static_cast<uint8_t>(a.minute);
        p.entry[0].schedule.window_minutes = static_cast<uint16_t>(a.window_minutes);
        p.entry[0].dose_ul = static_cast<uint64_t>(a.volume_ul);
        irr_standalone_load(&sa_, &p);
        sa_program_ = p;
        has_sa_ = true;
        return true;
    }
    case ActionType::SaReadback: {
        irr_standalone_program_t p = sa_program_;
        if (a.match == 0) {
            p.entry[0].dose_ul += 1; /* corrupted read-back */
        }
        irr_standalone_readback(&sa_, &p);
        return true;
    }
    case ActionType::SaEnable:
        irr_standalone_enable(&sa_);
        return true;
    case ActionType::SaDisable:
        irr_standalone_disable(&sa_);
        return true;
    case ActionType::SaMode:
        if (!irr_standalone_set_mode(&sa_, static_cast<irr_mode_t>(a.cmd))) {
            ++sa_mode_rejected_;
        }
        return true;
    case ActionType::SaDelivery:
        if (a.active != 0) {
            irr_standalone_delivery_started(&sa_);
        } else {
            irr_standalone_delivery_stopped(&sa_);
        }
        return true;
    case ActionType::MaintInit:
        irr_maint_init(&maint_, static_cast<uint64_t>(a.capacity_ul));
        has_maint_ = true;
        return true;
    case ActionType::MaintBegin:
        irr_maint_begin(&maint_, static_cast<irr_maint_op_t>(a.cmd),
                        static_cast<uint64_t>(a.limit_ul));
        return true;
    case ActionType::MaintApply:
        irr_maint_apply(&maint_, static_cast<uint64_t>(a.volume_ul));
        return true;
    case ActionType::MaintEnd:
        irr_maint_end(&maint_);
        return true;
    case ActionType::MaintRefill:
        irr_tank_refill(&maint_, static_cast<uint64_t>(a.volume_ul));
        return true;
    case ActionType::MaintRecord:
        irr_maint_record_consumption(&maint_, static_cast<uint64_t>(a.volume_ul));
        return true;
    case ActionType::MaintSeed:
        maint_.counters.pump_cycles = static_cast<uint32_t>(a.pump_cycles);
        maint_.counters.valve_cycles = static_cast<uint32_t>(a.valve_cycles);
        maint_.counters.pump_runtime_s = static_cast<uint64_t>(a.pump_runtime_s);
        maint_.counters.lifetime_volume_ul = static_cast<uint64_t>(a.lifetime_volume_ul);
        return true;
    case ActionType::MaintReset:
        irr_maint_reset_counters(&maint_, a.cycles != 0, a.runtime != 0);
        return true;
    case ActionType::MaintPoweroff:
        irr_maint_ready_poweroff(&maint_, a.stop != 0, a.flush != 0);
        return true;
    case ActionType::MaintEmpty:
        maint_.empty_tank_fault = (a.value != 0);
        return true;
    case ActionType::MaintSetAvailable:
        maint_.available_ul = static_cast<uint64_t>(a.volume_ul);
        return true;
    case ActionType::SchedRestore:
        irr_scheduler_restore(&sched_, a.epoch);
        return true;
    case ActionType::MoistRestore: {
        /* Restored aggregate evidence does not prove any elapsed downtime. */
        if (a.reserved_ul < 0 || a.campaign_ul < 0 || a.doses < 0 ||
            a.doses >= UINT32_MAX || a.campaign_doses < 0 || a.campaign_doses >= UINT32_MAX ||
            a.state < 0 || a.state > IRR_MOISTURE_LIMIT_REACHED ||
            (a.limit_pending != 0 && a.limit_pending != 1)) return false;
        irr_moisture_recovery_t e{};
        e.reserved_ul = static_cast<uint64_t>(a.reserved_ul);
        e.doses_reserved = static_cast<uint32_t>(a.doses);
        e.campaign_ul = static_cast<uint64_t>(a.campaign_ul);
        e.campaign_doses = static_cast<uint32_t>(a.campaign_doses);
        e.state = static_cast<irr_moisture_state_t>(a.state);
        e.soak_duration_us = a.saved_soak_us;
        e.warmup_duration_us = a.saved_warmup_us;
        e.limit_pending = a.limit_pending != 0;
        irr_moisture_config_t cfg = moist_.cfg;
        irr_moisture_init(&moist_, &cfg); /* explicit component reboot action */
        return irr_moisture_restore(&moist_, &e, now_us_);
    }
    case ActionType::CalInit:
        irr_calibration_init(&cal_);
        has_cal_ = true;
        return true;
    case ActionType::CalSet:
        if (!irr_calibration_set(&cal_, static_cast<irr_cal_field_t>(a.cmd),
                                 a.value)) {
            ++cal_rejected_;
        }
        return true;
    case ActionType::UiInit:
        irr_local_ui_init(&ui_);
        has_ui_ = true;
        return true;
    case ActionType::UiFault:
        irr_local_ui_report_fault(&ui_, a.value != 0);
        return true;
    case ActionType::UiAck:
        irr_local_ui_acknowledge(&ui_);
        return true;
    case ActionType::UiSet:
        if (a.field == "running") {
            ui_.running = (a.value != 0);
        } else if (a.field == "ready") {
            ui_.ready = (a.value != 0);
        } else if (a.field == "provisioning") {
            ui_.provisioning = (a.value != 0);
        } else if (a.field == "wifi_connected") {
            ui_.wifi_connected = (a.value != 0);
        } else if (a.field == "url_available") {
            ui_.url_available = (a.value != 0);
        }
        return true;
    case ActionType::BootAdd:
        if (!boot_) {
            boot_ = std::make_unique<irr::wc::BootIntegrityCoordinator>();
        }
        boot_->addCheck(static_cast<uint32_t>(a.id),
                        static_cast<int>(a.dependency), a.blocking != 0,
                        static_cast<irr_time_us>(now_us_ + a.deadline_us));
        return true;
    case ActionType::BootStart:
        if (boot_) {
            boot_->start();
        }
        return true;
    case ActionType::BootRecord:
        if (boot_) {
            boot_->recordResult(static_cast<uint32_t>(a.id), a.pass != 0, now_us_);
        }
        return true;
    case ActionType::BootFinalize:
        if (boot_) {
            boot_->finalize(now_us_);
            boot_finalized_ = 1;
        }
        return true;
    case ActionType::CheckStart: {
        if (!check_) {
            check_ = std::make_unique<irr::wc::CheckRunCoordinator>();
        }
        uint32_t ids[irr::wc::CheckRunCoordinator::kMaxChecks];
        size_t n = 0;
        std::string token;
        std::istringstream ss(a.plan);
        while (n < irr::wc::CheckRunCoordinator::kMaxChecks &&
               std::getline(ss, token, ',')) {
            ids[n++] = static_cast<uint32_t>(std::stoul(token));
        }
        if (!check_->start(ids, n)) {
            ++check_busy_rejected_;
        }
        return true;
    }
    case ActionType::CheckRecord:
        if (check_) {
            check_->record(static_cast<uint32_t>(a.id), a.pass != 0,
                           a.skipped != 0, a.supported != 0);
        }
        return true;
    case ActionType::CheckCancel:
        if (check_) {
            check_->cancel();
        }
        return true;
    case ActionType::CheckVerify:
        if (check_) {
            check_->verifyOutputsStopped();
        }
        return true;
    case ActionType::CheckIncomplete:
        if (check_) {
            check_->markIncomplete();
        }
        return true;
    case ActionType::StoreInit:
        std::memset(store_backing_, 0xFF, sizeof(store_backing_));
        irr_media_init(&store_media_, IRR_MEDIA_FRAM, store_backing_,
                       sizeof(store_backing_), 1);
        irr_config_store_init(&store_, &store_media_, 0, IRR_CONFIG_SLOT_SIZE);
        has_store_ = true;
        store_recovered_ = 0;
        store_commit_result_ = 0;
        return true;
    case ActionType::StoreCommit: {
        const uint8_t payload[4] = {0xAA, 0xAA, 0xAA, 0xAA};
        store_commit_result_ = irr_config_store_commit(
            &store_, static_cast<uint16_t>(a.value), payload, 4);
        return true;
    }
    case ActionType::StoreRecover:
        irr_config_store_init(&store_, &store_media_, 0, IRR_CONFIG_SLOT_SIZE);
        store_recovered_ = (irr_config_store_recover(&store_) == 0) ? 1 : 0;
        return true;
    case ActionType::StoreFault:
        if (a.field == "tear_write_after") {
            store_media_.fault.tear_write_after = static_cast<uint32_t>(a.value);
        } else if (a.field == "fail_erase_off") {
            store_media_.fault.fail_erase_off = static_cast<uint32_t>(a.value);
        } else if (a.field == "fail_write_off") {
            store_media_.fault.fail_write_off = static_cast<uint32_t>(a.value);
        }
        return true;
    case ActionType::StoreCorrupt:
        std::memset(store_backing_, 0x00, sizeof(store_backing_));
        return true;
    case ActionType::DiscAdd:
        if (disc_count_ < IRR_DISCOVERY_MAX_DEVICES) {
            disc_devs_[disc_count_].serial = static_cast<uint32_t>(a.value);
            disc_devs_[disc_count_].addr = 0;
            disc_devs_[disc_count_].duplicate = false;
            ++disc_count_;
        }
        return true;
    case ActionType::DiscAssign:
        disc_result_ = irr_discovery_assign(disc_devs_, disc_count_);
        has_disc_ = true;
        return true;
    case ActionType::LeaseInit:
        irr_lease_init(&lease_);
        has_lease_ = true;
        return true;
    case ActionType::LeaseRenew:
        irr_lease_renew(&lease_, static_cast<uint16_t>(a.value));
        return true;
    case ActionType::LinkInit:
        irr_link_init(&link_, 2, 5);
        has_link_ = true;
        return true;
    case ActionType::LinkRequest:
        irr_link_request(&link_, a.value != 0);
        return true;
    case ActionType::LinkAccept:
        link_rx_result_ = static_cast<int64_t>(
            irr_link_accept(&link_, static_cast<uint16_t>(a.session),
                            static_cast<uint16_t>(a.seq)));
        return true;
    case ActionType::LinkNewSession:
        irr_link_new_session(&link_);
        return true;
    case ActionType::FramePack: {
        irr_link_frame_t f;
        std::memset(&f, 0, sizeof(f));
        f.dst = static_cast<uint8_t>(a.dst);
        f.src = static_cast<uint8_t>(a.src);
        f.session = static_cast<uint16_t>(a.session);
        f.seq = static_cast<uint16_t>(a.seq);
        f.payload[0] = 0x11;
        f.payload[1] = 0x22;
        f.payload[2] = 0x33;
        f.payload[3] = 0x44;
        f.payload_len = 4;
        size_t len = 0;
        frame_pack_status_ = static_cast<int64_t>(
            irr_link_frame_pack(&f, frame_buf_, sizeof(frame_buf_), &len));
        frame_len_ = static_cast<int64_t>(len);
        frame_ = f;
        return true;
    }
    case ActionType::FrameUnpack: {
        irr_link_frame_t out;
        frame_unpack_status_ = static_cast<int64_t>(
            irr_link_frame_unpack(frame_buf_, static_cast<size_t>(frame_len_), &out));
        return true;
    }
    case ActionType::FrameCorrupt:
        if (static_cast<size_t>(a.value) < sizeof(frame_buf_)) {
            frame_buf_[static_cast<size_t>(a.value)] ^= 0x01u;
        }
        return true;
    case ActionType::FrameTruncate:
        frame_len_ = a.value < 0 ? 0
                     : (a.value > static_cast<int64_t>(sizeof(frame_buf_))
                            ? static_cast<int64_t>(sizeof(frame_buf_))
                            : a.value);
        return true;
    case ActionType::FrameIsFor:
        frame_is_for_ = irr_link_frame_is_for(&frame_, static_cast<uint8_t>(a.value)) ? 1 : 0;
        return true;
    case ActionType::HistInit:
        std::memset(hist_backing_, 0xFF, sizeof(hist_backing_));
        irr_media_init(&hist_media_, IRR_MEDIA_FRAM, hist_backing_,
                       sizeof(hist_backing_), 1);
        hist_capacity_ = static_cast<uint32_t>(a.capacity_ul);
        irr_history_init(&hist_, &hist_media_, 0, hist_capacity_);
        has_hist_ = true;
        return true;
    case ActionType::HistAppend:
        if (has_hist_) {
            irr_history_append(&hist_, static_cast<uint8_t>(a.channel),
                               static_cast<uint8_t>(a.flags), a.ts_epoch,
                               static_cast<int32_t>(a.value));
        }
        return true;
    case ActionType::HistRecover:
        if (has_hist_) {
            irr_history_init(&hist_, &hist_media_, 0, hist_capacity_);
            irr_history_recover(&hist_);
        }
        return true;
    case ActionType::HistFault:
        if (a.field == "tear_write_after") {
            hist_media_.fault.tear_write_after = static_cast<uint32_t>(a.value);
        } else if (a.field == "fail_write_off") {
            hist_media_.fault.fail_write_off = static_cast<uint32_t>(a.value);
        } else if (a.field == "fail_read_off") {
            hist_media_.fault.fail_read_off = static_cast<uint32_t>(a.value);
        }
        return true;
    case ActionType::UpdateInit: {
        std::memset(update_backing_, 0xFF, sizeof(update_backing_));
        irr_media_init(&update_media_, IRR_MEDIA_FRAM, update_backing_,
                       sizeof(update_backing_), 1);
        irr_config_store_init(&update_store_, &update_media_, 0, IRR_CONFIG_SLOT_SIZE);
        irr_update_init(&update_, &update_store_, &update_media_,
                        2u * IRR_CONFIG_SLOT_SIZE, kUpdateStageSize,
                        static_cast<uint32_t>(a.role), a.updatable != 0);
        has_update_ = true;
        return true;
    }
    case ActionType::UpdateBegin: {
        if (has_update_) {
            irr_manifest_t m;
            m.role = static_cast<uint32_t>(a.role);
            m.version = static_cast<uint32_t>(a.version);
            m.length = static_cast<uint32_t>(a.length);
            m.hash = static_cast<uint32_t>(a.hash);
            irr_update_begin(&update_, &m);
        }
        return true;
    }
    case ActionType::UpdateChunk: {
        if (has_update_) {
            uint8_t data[64];
            uint32_t n = static_cast<uint32_t>(a.len);
            if (n > sizeof(data)) {
                n = sizeof(data);
            }
            for (uint32_t i = 0; i < n; ++i) {
                data[i] = static_cast<uint8_t>(a.value + static_cast<int64_t>(i));
            }
            irr_update_chunk(&update_, data, n);
        }
        return true;
    }
    case ActionType::UpdateFinalize:
        if (has_update_) {
            irr_update_finalize(&update_);
        }
        return true;
    case ActionType::UpdateActivate:
        if (has_update_) {
            irr_update_activate(&update_);
        }
        return true;
    case ActionType::UpdateReject:
        if (has_update_) {
            irr_update_reject(&update_);
        }
        return true;
    case ActionType::UpdateMaintenance:
        if (has_update_) {
            irr_update_set_maintenance(&update_, a.value != 0);
        }
        return true;
    case ActionType::UpdateRecover:
        if (has_update_) {
            irr_update_init(&update_, &update_store_, &update_media_,
                            2u * IRR_CONFIG_SLOT_SIZE, kUpdateStageSize,
                            update_.role, update_.role_updatable);
            irr_update_recover(&update_);
        }
        return true;
    case ActionType::UpdateFault:
        if (a.field == "tear_write_after") {
            update_media_.fault.tear_write_after = static_cast<uint32_t>(a.value);
        } else if (a.field == "fail_write_off") {
            update_media_.fault.fail_write_off = static_cast<uint32_t>(a.value);
        }
        return true;
    case ActionType::QueryAggregate:
        query_bucket_count_ = 0;
        query_uncertain_ = 0;
        if (has_hist_) {
            query_bucket_count_ = irr_query_aggregate(
                &hist_, static_cast<uint8_t>(a.channel), a.start_epoch,
                a.end_epoch, a.bucket_sec, query_buckets_, kMaxQueryBuckets,
                &query_uncertain_);
        }
        return true;
    case ActionType::QueryRange:
        query_range_count_ = 0;
        query_next_cursor_ = 0;
        if (has_hist_) {
            query_range_count_ = irr_query_range(
                &hist_, static_cast<uint8_t>(a.channel), a.start_epoch,
                a.end_epoch, static_cast<uint32_t>(a.cursor), query_samples_,
                static_cast<uint32_t>(a.out_len), &query_next_cursor_);
        }
        return true;
    case ActionType::CommAdd:
        has_comm_ = true;
        comm_result_ = commissioning_.addDevice(
            static_cast<uint32_t>(a.serial),
            static_cast<irr::wc::DeviceRole>(a.role),
            static_cast<uint32_t>(a.address))
                           ? 1
                           : 0;
        return true;
    case ActionType::CommBind:
        has_comm_ = true;
        comm_result_ = commissioning_.bindDestination(
            static_cast<uint32_t>(a.serial), static_cast<int>(a.destination))
                           ? 1
                           : 0;
        return true;
    case ActionType::CommReplace:
        has_comm_ = true;
        comm_result_ = commissioning_.replaceDevice(
            static_cast<uint32_t>(a.old_serial),
            static_cast<uint32_t>(a.new_serial),
            static_cast<uint32_t>(a.address))
                           ? 1
                           : 0;
        return true;
    case ActionType::CommArm:
        has_comm_ = true;
        comm_result_ = commissioning_.arm(static_cast<uint32_t>(a.serial)) ? 1 : 0;
        return true;
    case ActionType::CommDisarm:
        has_comm_ = true;
        comm_result_ = commissioning_.disarm(static_cast<uint32_t>(a.serial)) ? 1 : 0;
        return true;
    case ActionType::CommFind:
        has_comm_ = true;
        comm_selected_ = commissioning_.find(static_cast<uint32_t>(a.serial));
        return true;
    case ActionType::CommValidate:
        has_comm_ = true;
        comm_topology_valid_ = commissioning_.validateTopology() ? 1 : 0;
        return true;
    case ActionType::CommSeed: {
        has_comm_ = true;
        irr::wc::DeviceRecord *d =
            commissioning_.find(static_cast<uint32_t>(a.serial));
        if (d != nullptr) {
            d->lifetime_volume_ul = static_cast<uint64_t>(a.lifetime_volume_ul);
            d->lifetime_cycles = static_cast<uint32_t>(a.lifetime_cycles);
        }
        return true;
    }
    case ActionType::SupLink:
        ensureSupervisor();
        if (commission_supervisor_) {
            commission_supervisor_->noteLink(static_cast<uint32_t>(a.serial),
                                             a.up != 0, now_us_);
        }
        return true;
    case ActionType::SupLease:
        ensureSupervisor();
        if (commission_supervisor_) {
            commission_supervisor_->setLease(static_cast<uint32_t>(a.serial),
                                             static_cast<irr_time_us>(a.expiry_us));
        }
        return true;
    case ActionType::SupPermit:
        ensureSupervisor();
        sup_permit_result_ = 0;
        if (commission_supervisor_) {
            sup_permit_result_ = commission_supervisor_->permitAllowed(
                static_cast<uint32_t>(a.serial),
                static_cast<irr_time_us>(a.pc_permit_us),
                static_cast<irr_time_us>(a.margin_us), now_us_)
                                     ? 1
                                     : 0;
        }
        return true;
    case ActionType::RevInit:
        std::memset(rev_backing_, 0xFF, sizeof(rev_backing_));
        irr_media_init(&rev_media_, IRR_MEDIA_FRAM, rev_backing_,
                       sizeof(rev_backing_), 1);
        irr_config_store_init(&rev_store_, &rev_media_, 0, IRR_CONFIG_SLOT_SIZE);
        irr_revision_init(&revision_, &rev_store_);
        has_rev_ = true;
        rev_commit_result_ = 0;
        return true;
    case ActionType::RevStage: {
        if (has_rev_) {
            const uint8_t data[4] = {0xAA, 0xBB, 0xCC, 0xDD};
            return irr_revision_stage(&revision_, static_cast<uint32_t>(a.version),
                                      static_cast<uint8_t>(a.updatable != 0), data, 4);
        }
        return true;
    }
    case ActionType::RevCommit:
        rev_commit_result_ = 0;
        if (has_rev_) {
            rev_commit_result_ = irr_revision_commit(&revision_);
        }
        return true;
    case ActionType::RevUnarm:
        if (has_rev_) {
            irr_revision_unarm(&revision_);
        }
        return true;
    case ActionType::RevFault:
        if (a.field == "tear_write_after") {
            rev_media_.fault.tear_write_after = static_cast<uint32_t>(a.value);
        } else if (a.field == "fail_write_off") {
            rev_media_.fault.fail_write_off = static_cast<uint32_t>(a.value);
        }
        return true;
    }
    return true;
}

/**
 * @brief Build PC inputs from signal overrides and current world state.
 */
void ScenarioRuntime::buildPcInputs(irr_pc_inputs_t &in)
{
    bool pump_on = pc_out_.pump_on;
    int64_t pin = press_in_pa_ >= 0 ? press_in_pa_ : (pump_on ? 300000 : 0);
    int64_t pout = press_out_pa_ >= 0 ? press_out_pa_ : (pump_on ? 300000 : 0);
    int64_t flow = flow_lps_ >= 0
                       ? flow_lps_
                       : static_cast<int64_t>(world_.flow_lps() * 1000.0);
    int64_t tank = tank_level_ >= 0
                       ? tank_level_
                       : static_cast<int64_t>(world_.tank_volume() / capacity_l_ * 1000.0);

    in.pressure_in_pa = tele(static_cast<int32_t>(pin), 0, IRR_QUALITY_VALID);
    in.pressure_out_pa = tele(static_cast<int32_t>(pout), 0, IRR_QUALITY_VALID);
    in.flow_lps = tele(static_cast<int32_t>(flow), -3, IRR_QUALITY_VALID);
    in.tank_level = tele(static_cast<int32_t>(tank), 0, IRR_QUALITY_VALID);
    in.main_pump_current_ma =
        tele((pump_on && pc_.pump_sel == IRR_PC_PUMP_MAIN) ? 2000 : 0, 0, IRR_QUALITY_VALID);
    in.reserve_pump_current_ma =
        tele((pump_on && pc_.pump_sel == IRR_PC_PUMP_RESERVE) ? 2000 : 0, 0, IRR_QUALITY_VALID);
    in.main_pump_failed = main_pump_failed_;
    in.reserve_pump_failed = reserve_pump_failed_;
    in.reserve_pump_installed = reserve_installed_;
    in.valve_open_feedback = valve_open_feedback_;
    in.vc_open = vc_open_;
    in.enclosure_wet = enclosure_wet_;
    in.flow_pulses = world_.pulses();
    in.flow_sensor_ok = flow_sensor_ok_;
    in.isolation_available = isolation_available_;
    in.isolation_verified = isolation_verified_;
    in.standalone_mode = standalone_mode_;
    in.now_us = now_us_;
}

/**
 * @brief Step one VC controller with its configured inputs.
 */
void ScenarioRuntime::stepVc(VcInstance &v)
{
    irr_vc_inputs_t in;
    std::memset(&in, 0, sizeof(in));
    in.feedback_supported = v.feedback_supported;
    in.open_feedback = v.open_feedback;
    in.closed_feedback = v.closed_feedback;
    in.coil_current_ma =
        tele(v.coil_ok ? 200 : 0, 0, v.sensor_valid ? IRR_QUALITY_VALID : IRR_QUALITY_INVALID);
    in.coil_ok = v.coil_ok;
    in.supply_mv =
        tele(v.supply_ok ? 5000 : 0, 0, v.sensor_valid ? IRR_QUALITY_VALID : IRR_QUALITY_INVALID);
    in.supply_ok = v.supply_ok;
    in.now_us = now_us_;
    irr_vc_step(&v.vc, &in, &v.out);
}

/**
 * @brief Find a VC instance by device id.
 */
ScenarioRuntime::VcInstance *ScenarioRuntime::findVc(const std::string &id)
{
    for (auto &v : vcs_) {
        if (v.id == id) {
            return &v;
        }
    }
    return nullptr;
}

/**
 * @brief Map a device id to its stable WC serial.
 */
uint32_t ScenarioRuntime::serialOf(const std::string &id, bool *found) const
{
    auto it = serial_by_id_.find(id);
    if (it != serial_by_id_.end()) {
        if (found != nullptr) {
            *found = true;
        }
        return it->second;
    }
    if (found != nullptr) {
        *found = false;
    }
    return 0;
}

/**
 * @brief Check headless transport connectivity independently of actuator state.
 */
bool ScenarioRuntime::wcLinkUp(uint32_t serial) const
{
    auto it = wc_links_.find(serial);
    return it != wc_links_.end() && it->second;
}

/** @brief Collect only reachable VC/PC core feedback for the WC sequencer. */
irr::wc::WateringCoordinator::Feedback ScenarioRuntime::buildWcFeedback()
{
    irr::wc::WateringCoordinator::Feedback fb;
    obs_["wc.vc_feedback_available"] = 0;
    obs_["wc.pc_feedback_available"] = 0;
    const irr::wc::DeliveryRequest &r = watering_->current();
    auto it = id_by_serial_.find(r.vc_serial);
    if (it != id_by_serial_.end() && wcLinkUp(r.vc_serial)) {
        VcInstance *v = findVc(it->second);
        if (v != nullptr) {
            obs_["wc.vc_feedback_available"] = 1;
            fb.vc_open_ack = (v->vc.state == IRR_VC_STATE_OPEN);
            fb.vc_closed_ack = (v->vc.state == IRR_VC_STATE_IDLE);
        }
    }
    /* Only report PC feedback for the operation it belongs to. The core keeps
     * its operation ID through terminal states, so this still exposes a real
     * completion while rejecting a previous or unidentified order's state. */
    if (has_pc_ && wcLinkUp(r.pc_serial) && irr_operation_id_valid(r.operation_id) &&
        pc_.active_operation_id == r.operation_id) {
        obs_["wc.pc_feedback_available"] = 1;
        fb.pc_terminal = (pc_out_.state == IRR_PC_STATE_STOPPED ||
                          pc_out_.state == IRR_PC_STATE_FAULT);
        fb.pc_fault = (pc_out_.state == IRR_PC_STATE_FAULT ||
                       pc_out_.fault != IRR_PC_FAULT_NONE);
        fb.pc_dose_complete = pc_out_.dose_complete;
        fb.pc_dose_validity = irr_pc_measured_dose(&pc_, &fb.pc_dose_ul);
    }
    return fb;
}

/**
 * @brief Apply a command produced by the WC coordinator to the real cores.
 */
void ScenarioRuntime::applyWcCommand(const irr::wc::WcCommand &cmd)
{
    if (cmd.kind == irr::wc::WcCmdKind::None) return;
    auto it = id_by_serial_.find(cmd.serial);
    if (it == id_by_serial_.end()) {
        return;
    }
    const std::string &id = it->second;
    if (!wcLinkUp(cmd.serial)) {
        ++obs_["wc.commands_dropped"];
        return;
    }

    switch (cmd.kind) {
    case irr::wc::WcCmdKind::VcOpen: {
        VcInstance *v = findVc(id);
        if (v != nullptr) {
            ++obs_["wc.vc_open_commands"];
            irr_vc_command(&v->vc, v->vc.address, IRR_VC_CMD_OPEN, cmd.lease_us, now_us_);
        }
        break;
    }
    case irr::wc::WcCmdKind::VcClose: {
        VcInstance *v = findVc(id);
        if (v != nullptr) {
            irr_vc_command(&v->vc, v->vc.address, IRR_VC_CMD_CLOSE, 0, now_us_);
        }
        break;
    }
    case irr::wc::WcCmdKind::VcRenew: {
        VcInstance *v = findVc(id);
        if (v != nullptr) {
            ++obs_["wc.vc_renew_commands"];
            irr_vc_command(&v->vc, v->vc.address, IRR_VC_CMD_RENEW, cmd.lease_us, now_us_);
        }
        break;
    }
    case irr::wc::WcCmdKind::PcStart: {
        if (!has_pc_) {
            break;
        }
        const irr::wc::DeliveryRequest &r = watering_->current();
        irr_pc_order_t o;
        auto oit = outlet_by_dest_.find(r.destination);
        o.valve_index = (oit != outlet_by_dest_.end())
                            ? static_cast<uint32_t>(oit->second)
                            : 0u;
        o.volume_ul = r.volume_ul;
        o.deadline = r.deadline;
        o.permit_expiry = now_us_ + r.pc_permit_us;
        ++obs_["wc.pc_start_commands"];
        irr_pc_start_op(&pc_, &o, r.operation_id, now_us_);
        break;
    }
    case irr::wc::WcCmdKind::PcStop:
        if (has_pc_) {
            ++obs_["wc.pc_stop_commands"];
            irr_pc_stop_op(&pc_, cmd.operation_id, now_us_);
        }
        break;
    case irr::wc::WcCmdKind::PcRenew:
        if (has_pc_) {
            irr_pc_renew_op(&pc_, cmd.operation_id, cmd.renewal_seq,
                            watering_->current().pc_permit_us, now_us_);
        }
        break;
    case irr::wc::WcCmdKind::None:
        break;
    }
}

/**
 * @brief Step the WC watering coordinator and apply its command.
 */
void ScenarioRuntime::stepWc()
{
    if (!has_wc_) {
        return;
    }
    irr::wc::DeliveryPhase prev = watering_->phase();
    irr::wc::WateringCoordinator::Feedback fb = buildWcFeedback();
    irr::wc::WcCommand cmd = watering_->step(now_us_, fb);

    if (prev != irr::wc::DeliveryPhase::Aborted &&
        watering_->phase() == irr::wc::DeliveryPhase::Aborted) {
        wc_aborted_ = true;
    }
    if (watering_->phase() == irr::wc::DeliveryPhase::Done) {
        wc_done_ = true;
    }

    applyWcCommand(cmd);
}

/**
 * @brief Update scheduler and moisture observations for the current step.
 *
 * @note Scheduler outputs are forced to zero when the calendar clock is
 *       invalid.
 */
void ScenarioRuntime::stepControl()
{
    int64_t occ = 0, close = 0;

    if (has_sched_) {
        if (clock_valid_) {
            bool due = irr_scheduler_due(&sched_, epoch_s_, &occ, &close);
            obs_["sched.due"] = due ? 1 : 0;
            obs_["sched.occ_epoch"] = occ;
            obs_["sched.window_close"] = close;
        } else {
            obs_["sched.due"] = 0;
            obs_["sched.occ_epoch"] = 0;
            obs_["sched.window_close"] = 0;
        }
        obs_["sched.missed_count"] = static_cast<int64_t>(sched_.missed_count);
        obs_["sched.last_claimed"] = sched_.last_claimed_epoch;
    }

    if (has_moist_) {
        irr_moisture_inputs_t in;
        in.moisture = moist_reading_;
        in.now_us = now_us_;
        in.window_open = moist_window_open_;
        irr_moisture_outputs_t out;
        irr_moisture_update(&moist_, &in, &out);
        obs_["moist.state"] = static_cast<int64_t>(out.state);
        obs_["moist.dose_now"] = out.dose_now ? 1 : 0;
        obs_["moist.reserved_ul"] = static_cast<int64_t>(moist_.reserved_ul);
        obs_["moist.doses_reserved"] = static_cast<int64_t>(moist_.doses_reserved);
        obs_["moist.campaign_ul"] = static_cast<int64_t>(moist_.campaign_ul);
        obs_["moist.campaign_doses"] = static_cast<int64_t>(moist_.campaign_doses);
        if (out.dose_now) {
            last_moist_dose_ul_ = static_cast<int64_t>(out.dose_ul);
        }
    }
}

/**
 * @brief Supply the configured moisture telemetry sample.
 */
void ScenarioRuntime::moistureSample(void *ctx, uint32_t vc_serial,
                                     irr_time_us now_us, irr_telemetry_t *out)
{
    (void)now_us;
    ScenarioRuntime *rt = static_cast<ScenarioRuntime *>(ctx);
    *out = rt->moist_reading_;
    if (vc_serial == 0 || vc_serial != rt->moist_sensor_serial_)
        out->quality = IRR_QUALITY_UNSUPPORTED;
}

/**
 * @brief Step the end-to-end watering loop and apply its command.
 */
void ScenarioRuntime::stepLoop()
{
    if (!has_loop_) {
        return;
    }
    irr::wc::DeliveryPhase prev = watering_->phase();
    irr::wc::WateringCoordinator::Feedback fb = buildWcFeedback();
    irr::wc::WcCommand cmd = loop_->step(now_us_, epoch_s_, fb, moistureSample,
                                         this);

    if (prev != irr::wc::DeliveryPhase::Aborted &&
        watering_->phase() == irr::wc::DeliveryPhase::Aborted) {
        wc_aborted_ = true;
    }
    if (watering_->phase() == irr::wc::DeliveryPhase::Done) {
        wc_done_ = true;
    }

    applyWcCommand(cmd);
}

/**
 * @brief Advance virtual time and step every controller and the physics.
 *
 * @note The loop path replaces the separate WC/control steps when enabled.
 */
void ScenarioRuntime::step(int64_t dt_us)
{
    now_us_ += dt_us;

    if (has_loop_) {
        stepLoop();
    } else {
        stepWc();
        stepControl();
    }

    irr_pc_inputs_t in;
    buildPcInputs(in);
    if (has_pc_) {
        irr_pc_step(&pc_, &in, &pc_out_);
    }

    for (auto &v : vcs_) {
        stepVc(v);
    }

    if (has_pc_) {
        world_.set_pump(pc_out_.pump_on);
        world_.set_valve(pc_out_.valve_open);
    }
    world_.apply(faults_);
    world_.step(static_cast<double>(dt_us) / 1e6);

    irr::psu::PsuInputs pin;
    std::memset(&pin, 0, sizeof(pin));
    const int32_t rail_mv[irr::psu::kRailCount] = {12000, 5000, 3300, 5000};
    const int32_t rail_ma[irr::psu::kRailCount] = {1000, 1000, 100, 100};
    const irr_quality_t rail_q = static_cast<irr_quality_t>(psu_rail_quality_);
    const irr_quality_t temp_q = static_cast<irr_quality_t>(psu_temp_quality_);
    const irr_quality_t batt_q = static_cast<irr_quality_t>(psu_battery_quality_);
    for (int i = 0; i < irr::psu::kRailCount; ++i) {
        pin.rail_mv[i] = tele(rail_mv[i], -3, rail_q);
        pin.rail_ma[i] = tele(rail_ma[i], -3, rail_q);
    }
    pin.battery_mv = tele(static_cast<int32_t>(psu_battery_mv_), -3, batt_q);
    pin.temp_mc = tele(static_cast<int32_t>(psu_temp_mc_), -3, temp_q);
    pin.mains_present = psu_mains_;
    pin.ccu_heartbeat_ok = psu_heartbeat_;
    pin.shutdown_requested = psu_shutdown_;
    pin.update_in_progress = psu_update_;
    pin.pc_externally_powered = psu_external_;
    pin.now_us = now_us_;
    psu_.step(pin, psu_out_);

    recordObservations();
}

/**
 * @brief Record controller and world outputs into the observation map.
 */
void ScenarioRuntime::recordObservations()
{
    if (has_pc_) {
        obs_["pc.state"] = pc_out_.state;
        obs_["pc.fault"] = pc_out_.fault;
        obs_["pc.pump_on"] = pc_out_.pump_on ? 1 : 0;
        obs_["pc.valve_open"] = pc_out_.valve_open ? 1 : 0;
        obs_["pc.pump_sel"] = static_cast<int64_t>(pc_out_.pump_sel);
        obs_["pc.dose_ul"] = static_cast<int64_t>(pc_out_.dose_ul);
        obs_["pc.dose_pulses"] = static_cast<int64_t>(pc_out_.dose_pulses);
        obs_["pc.lifetime_pulses"] = static_cast<int64_t>(pc_out_.lifetime_pulses);
        obs_["pc.lifetime_ul"] = static_cast<int64_t>(pc_out_.lifetime_ul);
        obs_["pc.dose_complete"] = pc_out_.dose_complete ? 1 : 0;
        obs_["pc.stop_verified"] = pc_out_.stop_verified ? 1 : 0;
        obs_["pc.resource_locked"] = pc_out_.resource_locked ? 1 : 0;
        obs_["pc.needs_manual_intervention"] = pc_out_.needs_manual_intervention ? 1 : 0;
        obs_["pc.fault_latched"] = pc_out_.fault_latched ? 1 : 0;
        obs_["pc.terminal_stopped"] = pc_out_.terminal_stopped ? 1 : 0;
    }
    for (const auto &v : vcs_) {
        const std::string p = "vc." + v.id + ".";
        obs_[p + "state"] = v.out.state;
        obs_[p + "fault"] = v.out.fault;
        obs_[p + "valve_energized"] = v.out.valve_energized ? 1 : 0;
        obs_[p + "lease_expiry_us"] = v.vc.lease_expiry_us;
        obs_[p + "valve_open"] = v.out.valve_open ? 1 : 0;
        obs_[p + "lease_active"] = v.out.lease_active ? 1 : 0;
        obs_[p + "mechanical_open"] = v.out.mechanical_open ? 1 : 0;
        obs_[p + "mechanical_mismatch"] = v.out.mechanical_mismatch ? 1 : 0;
        obs_[p + "cycles_this_boot"] = static_cast<int64_t>(v.out.cycles_this_boot);
    }
    obs_["world.tank_ml"] = static_cast<int64_t>(world_.tank_volume() * 1000.0);
    obs_["world.outflow_ul"] = static_cast<int64_t>(world_.total_outflow() * 1e6);
    obs_["world.pulses"] = static_cast<int64_t>(world_.pulses());

    if (has_sa_) {
        obs_["sa.mode"] = static_cast<int64_t>(sa_.mode);
        obs_["sa.valid"] = sa_.program.valid ? 1 : 0;
        obs_["sa.enabled"] = sa_.program.enabled ? 1 : 0;
        obs_["sa.count"] = static_cast<int64_t>(sa_.program.count);
        obs_["sa.delivery_active"] = sa_.delivery_active ? 1 : 0;
        obs_["sa.mode_rejected"] = sa_mode_rejected_;
    }

    if (has_maint_) {
        obs_["maint.op"] = static_cast<int64_t>(maint_.op);
        obs_["maint.available_ul"] = static_cast<int64_t>(maint_.available_ul);
        obs_["maint.commissioned_ul"] = static_cast<int64_t>(maint_.commissioned_ul);
        obs_["maint.lifetime_consumed_ul"] = static_cast<int64_t>(maint_.lifetime_consumed_ul);
        obs_["maint.op_applied_ul"] = static_cast<int64_t>(maint_.op_applied_ul);
        obs_["maint.empty_tank"] = maint_.empty_tank_fault ? 1 : 0;
        obs_["maint.ready_for_power_off"] = maint_.ready_for_power_off ? 1 : 0;
        obs_["maint.pump_cycles"] = static_cast<int64_t>(maint_.counters.pump_cycles);
        obs_["maint.valve_cycles"] = static_cast<int64_t>(maint_.counters.valve_cycles);
        obs_["maint.pump_runtime_s"] = static_cast<int64_t>(maint_.counters.pump_runtime_s);
        obs_["maint.lifetime_volume_ul"] = static_cast<int64_t>(maint_.counters.lifetime_volume_ul);
    }

    if (has_cal_) {
        obs_["cal.dry_permille"] = cal_.dry_permille;
        obs_["cal.wet_permille"] = cal_.wet_permille;
        obs_["cal.max_pressure_pa"] = static_cast<int64_t>(cal_.max_pressure_pa);
        obs_["cal.dose_ul"] = static_cast<int64_t>(cal_.dose_ul);
        obs_["cal.revision"] = static_cast<int64_t>(cal_.revision);
        obs_["cal.rejected"] = cal_rejected_;
    }

    if (has_ui_) {
        obs_["ui.fault"] = ui_.fault_condition ? 1 : 0;
        obs_["ui.acknowledged"] = ui_.fault_acknowledged ? 1 : 0;
        obs_["ui.inhibited"] = irr_local_ui_inhibited(&ui_) ? 1 : 0;
        obs_["ui.led"] = static_cast<int64_t>(irr_local_ui_led(&ui_));
        obs_["ui.running"] = ui_.running ? 1 : 0;
        obs_["ui.ready"] = ui_.ready ? 1 : 0;
        obs_["ui.provisioning"] = ui_.provisioning ? 1 : 0;
    }

    if (boot_) {
        int64_t pass = 0, fail = 0, degraded = 0;
        for (size_t i = 0; i < boot_->checkCount(); ++i) {
            const auto &c = boot_->check(i);
            if (c.status == irr::wc::CheckStatus::Pass) {
                ++pass;
            } else if (c.status == irr::wc::CheckStatus::Fail) {
                ++fail;
            } else if (c.status == irr::wc::CheckStatus::Degraded) {
                ++degraded;
            }
        }
        obs_["boot.ready"] = boot_->ready() ? 1 : 0;
        obs_["boot.count"] = static_cast<int64_t>(boot_->checkCount());
        obs_["boot.finalized"] = boot_finalized_;
        obs_["boot.pass_count"] = pass;
        obs_["boot.fail_count"] = fail;
        obs_["boot.degraded_count"] = degraded;
    }

    if (check_) {
        int64_t pass = 0, skipped = 0, unsupported = 0;
        for (size_t i = 0; i < check_->resultCount(); ++i) {
            const auto &r = check_->result(i);
            if (!r.supported) {
                ++unsupported;
            } else if (r.skipped) {
                ++skipped;
            } else if (r.pass) {
                ++pass;
            }
        }
        obs_["check.status"] = static_cast<int64_t>(check_->status());
        obs_["check.running"] = check_->running() ? 1 : 0;
        obs_["check.planned"] = static_cast<int64_t>(check_->plannedCount());
        obs_["check.results"] = static_cast<int64_t>(check_->resultCount());
        obs_["check.pass_count"] = pass;
        obs_["check.skipped_count"] = skipped;
        obs_["check.unsupported_count"] = unsupported;
        obs_["check.busy_rejected"] = check_busy_rejected_;
    }

    obs_["psu.source"] = static_cast<int64_t>(psu_out_.source);
    obs_["psu.fault"] = psu_out_.fault_latched ? 1 : 0;
    obs_["psu.indicator"] = static_cast<int64_t>(psu_out_.indicator);
    obs_["psu.ccu_boot_enable"] = psu_out_.ccu_boot_enable ? 1 : 0;
    obs_["psu.rail0"] = psu_out_.rail_enabled[0] ? 1 : 0;
    obs_["psu.rail1"] = psu_out_.rail_enabled[1] ? 1 : 0;
    obs_["psu.rail2"] = psu_out_.rail_enabled[2] ? 1 : 0;
    obs_["psu.rail3"] = psu_out_.rail_enabled[3] ? 1 : 0;

    if (has_store_) {
        obs_["store.last_commit"] = static_cast<int64_t>(store_.last_commit);
        obs_["store.active_slot"] = static_cast<int64_t>(store_.active_slot);
        obs_["store.recovered"] = store_recovered_;
        obs_["store.commit_result"] = store_commit_result_;
    }

    if (has_disc_) {
        obs_["disc.status"] = static_cast<int64_t>(disc_result_.status);
        obs_["disc.assigned"] = static_cast<int64_t>(disc_result_.assigned);
        obs_["disc.duplicate_count"] = static_cast<int64_t>(disc_result_.duplicate_count);
    }

    if (has_lease_) {
        obs_["lease.last_lease_id"] = static_cast<int64_t>(lease_.last_lease_id);
        obs_["lease.have_lease"] = lease_.have_lease ? 1 : 0;
        obs_["lease.renew_count"] = static_cast<int64_t>(lease_.renew_count);
        obs_["lease.duplicate_renew"] = static_cast<int64_t>(lease_.duplicate_renew);
    }

    if (has_link_) {
        obs_["link.state"] = static_cast<int64_t>(link_.state);
        obs_["link.rx_result"] = link_rx_result_;
        obs_["link.stats_stale"] = static_cast<int64_t>(link_.stats_stale);
        obs_["link.stats_duplicate"] = static_cast<int64_t>(link_.stats_duplicate);
    }

    obs_["frame.pack_status"] = frame_pack_status_;
    obs_["frame.unpack_status"] = frame_unpack_status_;
    obs_["frame.is_for"] = frame_is_for_;

    if (has_hist_) {
        obs_["hist.count"] = static_cast<int64_t>(irr_history_count(&hist_));
        obs_["hist.capacity"] = static_cast<int64_t>(irr_history_capacity(&hist_));
        obs_["hist.evicted"] = static_cast<int64_t>(irr_history_evicted(&hist_));
        obs_["hist.gaps"] = static_cast<int64_t>(irr_history_gaps(&hist_));
        obs_["hist.next_seq"] = static_cast<int64_t>(hist_.next_seq);
    }

    if (has_update_) {
        obs_["update.state"] = static_cast<int64_t>(irr_update_state(&update_));
        obs_["update.received"] = static_cast<int64_t>(irr_update_received(&update_));
        obs_["update.in_progress"] = irr_update_in_progress(&update_) ? 1 : 0;
        obs_["update.role"] = static_cast<int64_t>(update_.role);
        obs_["update.role_updatable"] = update_.role_updatable ? 1 : 0;
    }

    obs_["query.buckets"] = static_cast<int64_t>(query_bucket_count_);
    obs_["query.uncertain"] = static_cast<int64_t>(query_uncertain_);
    if (query_bucket_count_ > 0) {
        const irr_query_bucket_t &b = query_buckets_[0];
        obs_["query.count"] = static_cast<int64_t>(b.count);
        obs_["query.min"] = b.min;
        obs_["query.max"] = b.max;
        obs_["query.gaps"] = static_cast<int64_t>(b.gaps);
    }
    obs_["query.range_count"] = static_cast<int64_t>(query_range_count_);
    obs_["query.next_cursor"] = static_cast<int64_t>(query_next_cursor_);
    if (query_range_count_ > 0) {
        obs_["query.first_value"] = query_samples_[0].value;
        obs_["query.last_value"] = query_samples_[query_range_count_ - 1].value;
    }

    if (has_comm_) {
        obs_["comm.count"] = static_cast<int64_t>(commissioning_.count());
        obs_["comm.result"] = comm_result_;
        obs_["comm.topology_valid"] = comm_topology_valid_;
        obs_["comm.serial"] = comm_selected_ ? static_cast<int64_t>(comm_selected_->serial) : -1;
        obs_["comm.role"] = comm_selected_ ? static_cast<int64_t>(comm_selected_->role) : -1;
        obs_["comm.destination"] = comm_selected_ ? comm_selected_->destination : -1;
        obs_["comm.armed"] = comm_selected_ ? (comm_selected_->armed ? 1 : 0) : 0;
        obs_["comm.revision"] = comm_selected_ ? static_cast<int64_t>(comm_selected_->revision) : -1;
        obs_["comm.lifetime_volume"] = comm_selected_ ? static_cast<int64_t>(comm_selected_->lifetime_volume_ul) : -1;
        obs_["comm.lifetime_cycles"] = comm_selected_ ? static_cast<int64_t>(comm_selected_->lifetime_cycles) : -1;
    }

    if (commission_supervisor_) {
        obs_["sup.permit_result"] = sup_permit_result_;
    }

    if (has_rev_) {
        obs_["rev.revision"] = static_cast<int64_t>(revision_.revision);
        obs_["rev.armed"] = revision_.armed ? 1 : 0;
        obs_["rev.commit_result"] = rev_commit_result_;
        obs_["rev.reconciled"] = irr_revision_reconcile(&revision_) ? 1 : 0;
    }

    if (has_loop_) {
        obs_["loop.entry_count"] = static_cast<int64_t>(loop_->entryCount());
        obs_["loop.schedules_claimed"] = static_cast<int64_t>(loop_->schedulesClaimed());
        obs_["loop.doses_released"] = static_cast<int64_t>(loop_->dosesReleased());
    }

    if (has_wc_) {
        for (const char *name : {"wc.commands_dropped", "wc.pc_start_commands",
                 "wc.pc_stop_commands", "wc.vc_open_commands", "wc.vc_renew_commands"}) obs_.emplace(name, 0);
        obs_["wc.phase"] = static_cast<int64_t>(watering_->phase());
        obs_["wc.active"] = watering_->active() ? 1 : 0;
        obs_["wc.done"] = wc_done_ ? 1 : 0;
        obs_["wc.aborted"] = wc_aborted_ ? 1 : 0;
        uint64_t total = 0;
        for (int i = 0; i < irr::wc::kMaxDestinations; ++i) {
            total += watering_->volumeAccounted(i);
        }
        obs_["wc.volume"] = static_cast<int64_t>(total);
    }
}

/**
 * @brief Read the last-recorded value of a named observation.
 */
bool ScenarioRuntime::observation(const std::string &name, int64_t &value) const
{
    auto it = obs_.find(name);
    if (it == obs_.end()) {
        return false;
    }
    value = it->second;
    return true;
}

/**
 * @brief Test whether @p name is an observation this runtime records.
 */
bool ScenarioRuntime::knownObservation(const std::string &name)
{
    if (name.compare(0, 3, "pc.") == 0) {
        return contains(pcObservations(), name.substr(3));
    }
    if (name.compare(0, 6, "world.") == 0) {
        return contains(worldObservations(), name.substr(6));
    }
    if (name.compare(0, 3, "wc.") == 0) {
        return contains(wcObservations(), name.substr(3));
    }
    if (name.compare(0, 6, "sched.") == 0) {
        return contains(schedObservations(), name.substr(6));
    }
    if (name.compare(0, 6, "moist.") == 0) {
        return contains(moistObservations(), name.substr(6));
    }
    if (name.compare(0, 3, "sa.") == 0) {
        return contains(saObservations(), name.substr(3));
    }
    if (name.compare(0, 6, "maint.") == 0) {
        return contains(maintObservations(), name.substr(6));
    }
    if (name.compare(0, 4, "cal.") == 0) {
        return contains(calObservations(), name.substr(4));
    }
    if (name.compare(0, 3, "ui.") == 0) {
        return contains(uiObservations(), name.substr(3));
    }
    if (name.compare(0, 5, "boot.") == 0) {
        return contains(bootObservations(), name.substr(5));
    }
    if (name.compare(0, 6, "check.") == 0) {
        return contains(checkObservations(), name.substr(6));
    }
    if (name.compare(0, 4, "psu.") == 0) {
        return contains(psuObservations(), name.substr(4));
    }
    if (name.compare(0, 6, "store.") == 0) {
        return contains(storeObservations(), name.substr(6));
    }
    if (name.compare(0, 5, "disc.") == 0) {
        return contains(discObservations(), name.substr(5));
    }
    if (name.compare(0, 6, "lease.") == 0) {
        return contains(leaseObservations(), name.substr(6));
    }
    if (name.compare(0, 5, "link.") == 0) {
        return contains(linkObservations(), name.substr(5));
    }
    if (name.compare(0, 6, "frame.") == 0) {
        return contains(frameObservations(), name.substr(6));
    }
    if (name.compare(0, 5, "hist.") == 0) {
        return contains(histObservations(), name.substr(5));
    }
    if (name.compare(0, 7, "update.") == 0) {
        return contains(updateObservations(), name.substr(7));
    }
    if (name.compare(0, 6, "query.") == 0) {
        return contains(queryObservations(), name.substr(6));
    }
    if (name.compare(0, 5, "comm.") == 0) {
        return contains(commObservations(), name.substr(5));
    }
    if (name.compare(0, 4, "sup.") == 0) {
        return contains(supObservations(), name.substr(4));
    }
    if (name.compare(0, 4, "rev.") == 0) {
        return contains(revObservations(), name.substr(4));
    }
    if (name.compare(0, 5, "loop.") == 0) {
        return contains(loopObservations(), name.substr(5));
    }
    if (name.compare(0, 3, "vc.") == 0) {
        auto dot = name.find('.', 3);
        return dot != std::string::npos && contains(vcObservations(), name.substr(dot + 1));
    }
    return false;
}

/**
 * @brief Test whether @p name is a settable input signal.
 */
bool ScenarioRuntime::knownSignal(const std::string &name)
{
    if (contains(pcSignals(), name)) {
        return true;
    }
    if (name.compare(0, 3, "vc.") == 0) {
        auto dot = name.find('.', 3);
        return dot != std::string::npos && contains(vcSignals(), name.substr(dot + 1));
    }
    if (name.compare(0, 4, "psu.") == 0) {
        return contains(psuSignals(), name.substr(4));
    }
    return false;
}

/**
 * @brief Lazily create the commissioning supervisor.
 */
void ScenarioRuntime::ensureSupervisor()
{
    if (!commission_supervisor_) {
        commission_supervisor_ =
            std::make_unique<irr::wc::DeviceSupervisor>(commissioning_);
    }
}

/**
 * @brief Apply an input-signal override.
 */
bool ScenarioRuntime::setSignal(const std::string &name, int64_t value)
{
    bool b = value != 0;
    if (name == "pressure_in_pa") {
        press_in_pa_ = value;
    } else if (name == "pressure_out_pa") {
        press_out_pa_ = value;
    } else if (name == "flow_lps") {
        flow_lps_ = value;
    } else if (name == "tank_level") {
        tank_level_ = value;
    } else if (name == "enclosure_wet") {
        enclosure_wet_ = b;
    } else if (name == "main_pump_failed") {
        main_pump_failed_ = b;
    } else if (name == "reserve_pump_failed") {
        reserve_pump_failed_ = b;
    } else if (name == "reserve_pump_installed") {
        reserve_installed_ = b;
    } else if (name == "flow_sensor_ok") {
        flow_sensor_ok_ = b;
    } else if (name == "isolation_available") {
        isolation_available_ = b;
    } else if (name == "isolation_verified") {
        isolation_verified_ = b;
    } else if (name == "vc_open") {
        vc_open_ = b;
    } else if (name == "valve_open_feedback") {
        valve_open_feedback_ = b;
    } else if (name == "standalone_mode") {
        standalone_mode_ = b;
    } else if (name.compare(0, 4, "psu.") == 0) {
        std::string sig = name.substr(4);
        if (sig == "mains_present") {
            psu_mains_ = b;
        } else if (sig == "ccu_heartbeat") {
            psu_heartbeat_ = b;
        } else if (sig == "battery_mv") {
            psu_battery_mv_ = value;
        } else if (sig == "temp_mc") {
            psu_temp_mc_ = value;
        } else if (sig == "shutdown_requested") {
            psu_shutdown_ = b;
        } else if (sig == "update_in_progress") {
            psu_update_ = b;
        } else if (sig == "pc_externally_powered") {
            psu_external_ = b;
        } else if (sig == "rail_quality") {
            psu_rail_quality_ = value;
        } else if (sig == "temp_quality") {
            psu_temp_quality_ = value;
        } else if (sig == "battery_quality") {
            psu_battery_quality_ = value;
        } else {
            return false;
        }
        return true;
    } else if (name.compare(0, 3, "vc.") == 0) {
        auto dot = name.find('.', 3);
        if (dot == std::string::npos) {
            return false;
        }
        std::string id = name.substr(3, dot - 3);
        std::string sig = name.substr(dot + 1);
        for (auto &v : vcs_) {
            if (v.id != id) {
                continue;
            }
            if (sig == "feedback_supported") {
                v.feedback_supported = b;
            } else if (sig == "open_feedback") {
                v.open_feedback = b;
            } else if (sig == "closed_feedback") {
                v.closed_feedback = b;
            } else if (sig == "coil_ok") {
                v.coil_ok = b;
            } else if (sig == "supply_ok") {
                v.supply_ok = b;
            } else if (sig == "sensor_valid") {
                v.sensor_valid = b;
            } else {
                return false;
            }
            return true;
        }
        return false;
    } else {
        return false;
    }
    return true;
}

} // namespace irr
