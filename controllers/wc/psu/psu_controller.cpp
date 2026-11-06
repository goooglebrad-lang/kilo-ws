#include "controllers/wc/psu/psu_controller.h"

namespace irr {
namespace psu {

const int32_t PsuController::kRailMinMv[kRailCount] = {11000, 4750, 3150, 4750};
const int32_t PsuController::kRailMaxMv[kRailCount] = {13000, 5250, 3450, 5250};
const int32_t PsuController::kRailMaxMa[kRailCount] = {2000, 3000, 1000, 500};
const int32_t PsuController::kBatteryMinMv = 10500;
const int32_t PsuController::kTempCriticalMc = 80000;
const int64_t PsuController::kCcuLossGraceUs = 5000000;

enum class State : uint8_t { Off, RailsUp, On, CcuLost, CcuLostShutdown, Fault };

struct PsuState {
    State state;
    PowerSource source;
    bool ccu_boot;
    bool fault_latched;
    bool initialized;
    int64_t ccu_lost_since_us;
};

static PsuState g_state;

static bool telemetry_ok(const irr_telemetry_t &t)
{
    return t.quality == IRR_QUALITY_VALID;
}

static bool in_window(int32_t v, int32_t lo, int32_t hi)
{
    return v >= lo && v <= hi;
}

void PsuController::reset()
{
    g_state.state = State::Off;
    g_state.source = PowerSource::Off;
    g_state.ccu_boot = false;
    g_state.fault_latched = false;
    g_state.initialized = true;
    g_state.ccu_lost_since_us = 0;
}

static void latch_fault(PsuOutputs &out)
{
    g_state.state = State::Fault;
    g_state.fault_latched = true;
    g_state.ccu_boot = false;
    for (int i = 0; i < kRailCount; i++) {
        out.rail_enabled[i] = false;
    }
    out.ccu_boot_enable = false;
    out.fault_latched = true;
    out.indicator = Indicator::Fault;
}

void PsuController::step(const PsuInputs &in, PsuOutputs &out)
{
    if (!g_state.initialized) {
        reset();
    }

    const bool external_pc = in.pc_externally_powered;

    for (int i = 0; i < kRailCount; i++) {
        out.rail_enabled[i] = false;
    }
    out.ccu_boot_enable = false;
    out.power_state_for_update = false;
    out.source = PowerSource::Off;
    out.indicator = Indicator::Off;
    out.fault_latched = g_state.fault_latched;

    if (g_state.fault_latched) {
        return;
    }

    /* Power source selection. */
    PowerSource source = PowerSource::Off;
    if (in.mains_present) {
        source = PowerSource::Mains;
    } else if (telemetry_ok(in.battery_mv) && in.battery_mv.value >= kBatteryMinMv) {
        source = PowerSource::Battery;
    }
    out.source = source;

    /* Local protections have highest priority and latch regardless of source. */
    bool critical_temp = telemetry_ok(in.temp_mc) && in.temp_mc.value >= kTempCriticalMc;
    bool overcurrent = false;
    if (g_state.state == State::On || g_state.state == State::CcuLost) {
        for (int i = 0; i < kRailCount; i++) {
            if (telemetry_ok(in.rail_ma[i]) && in.rail_ma[i].value > kRailMaxMa[i]) {
                overcurrent = true;
            }
        }
    }
    if (critical_temp || overcurrent) {
        latch_fault(out);
        return;
    }

    if (source == PowerSource::Off) {
        g_state.state = State::Off;
        g_state.ccu_boot = false;
        return; /* indicator Off */
    }

    /* Update in progress: preserve the current power state for recovery. */
    if (in.update_in_progress) {
        bool on_now = (g_state.state == State::RailsUp || g_state.state == State::On ||
                       g_state.state == State::CcuLost);
        for (int i = 0; i < kRailCount; i++) {
            out.rail_enabled[i] = (i == (int)RailId::Rail12V && external_pc)
                                      ? true
                                      : on_now;
        }
        out.ccu_boot_enable = g_state.ccu_boot;
        out.power_state_for_update = true;
        out.indicator = Indicator::Update;
        return;
    }

    /* Explicit shutdown withdraws every gated rail; the standalone-PC external
     * rail is never gated. */
    if (in.shutdown_requested) {
        g_state.state = State::Off;
        g_state.ccu_boot = false;
        g_state.ccu_lost_since_us = 0;
        for (int i = 0; i < kRailCount; i++) {
            out.rail_enabled[i] = (i == (int)RailId::Rail12V && external_pc);
        }
        return;
    }

    /* Feedback verification for every gated rail that is currently powered. */
    bool powered = (g_state.state == State::RailsUp ||
                    g_state.state == State::On ||
                    g_state.state == State::CcuLost);
    bool rails_good = true;
    if (powered) {
        for (int i = 0; i < kRailCount; i++) {
            if (i == (int)RailId::Rail12V && external_pc) {
                continue; /* external rail is not PSU-verified */
            }
            if (!telemetry_ok(in.rail_mv[i]) ||
                !in_window(in.rail_mv[i].value, kRailMinMv[i], kRailMaxMv[i])) {
                rails_good = false;
            }
        }
    }

    switch (g_state.state) {
    case State::Off:
        g_state.state = State::RailsUp;
        out.indicator = Indicator::SupplyCheck;
        break;

    case State::RailsUp:
        if (!rails_good) {
            latch_fault(out);
            return;
        }
        g_state.state = State::On;
        g_state.ccu_boot = true;
        out.ccu_boot_enable = true;
        out.indicator = Indicator::Running;
        break;

    case State::On:
        if (!rails_good) {
            latch_fault(out);
            return;
        }
        if (!in.ccu_heartbeat_ok) {
            if (g_state.ccu_lost_since_us == 0) {
                g_state.ccu_lost_since_us = in.now_us;
            }
            if (in.now_us - g_state.ccu_lost_since_us >= kCcuLossGraceUs) {
                /* CCU gone past grace: withdraw rails and stay inhibited until
                 * an explicit reset; never auto-cycle RailsUp (F35). */
                g_state.state = State::CcuLostShutdown;
                g_state.ccu_boot = false;
                break;
            }
            g_state.state = State::CcuLost;
            out.ccu_boot_enable = true; /* allow CCU reboot while rails hold */
            out.indicator = Indicator::CcuLost;
            break;
        }
        g_state.ccu_lost_since_us = 0;
        out.ccu_boot_enable = true;
        out.indicator = Indicator::Running;
        break;

    case State::CcuLost:
        if (!rails_good) {
            latch_fault(out);
            return;
        }
        if (in.ccu_heartbeat_ok) {
            g_state.ccu_lost_since_us = 0;
            g_state.state = State::On;
            out.ccu_boot_enable = true;
            out.indicator = Indicator::Running;
            break;
        }
        if (in.now_us - g_state.ccu_lost_since_us >= kCcuLossGraceUs) {
            g_state.state = State::CcuLostShutdown;
            g_state.ccu_boot = false;
            break;
        }
        out.ccu_boot_enable = true;
        out.indicator = Indicator::CcuLost;
        break;

    case State::CcuLostShutdown:
        break; /* rails stay withdrawn until an explicit reset */

    case State::Fault:
        break; /* latched, handled at top */
    }

    g_state.source = source;

    /* Derive gated-rail outputs from the FINAL state (F35). A state that
     * resolved to Off/CcuLostShutdown/Fault withdraws every gated rail, and
     * only the external PC rail is ever preserved. */
    bool rails_on = (g_state.state == State::RailsUp ||
                     g_state.state == State::On ||
                     g_state.state == State::CcuLost);
    for (int i = 0; i < kRailCount; i++) {
        if (i == (int)RailId::Rail12V && external_pc) {
            out.rail_enabled[i] = true; /* externally powered, preserved */
        } else {
            out.rail_enabled[i] = rails_on;
        }
    }
}

} /* namespace psu */
} /* namespace irr */

/*
 * C bridge for the target skeleton: exercises the controller so the linker
 * keeps it in the image and the S09 resource report measures a real footprint.
 */
extern "C" int irr_psu_selfcheck(void)
{
    irr::psu::PsuController c;
    c.reset();

    irr::psu::PsuInputs in;
    in.mains_present = true;
    in.ccu_heartbeat_ok = true;
    in.shutdown_requested = false;
    in.update_in_progress = false;
    in.pc_externally_powered = false;
    in.now_us = 0;
    for (int i = 0; i < irr::psu::kRailCount; i++) {
        in.rail_mv[i].value = 12000;
        in.rail_mv[i].scale = -3;
        in.rail_mv[i].quality = IRR_QUALITY_VALID;
        in.rail_mv[i].timestamp_us = 0;
        in.rail_ma[i].value = 100;
        in.rail_ma[i].scale = -3;
        in.rail_ma[i].quality = IRR_QUALITY_VALID;
        in.rail_ma[i].timestamp_us = 0;
    }
    in.battery_mv.value = 12000;
    in.battery_mv.scale = -3;
    in.battery_mv.quality = IRR_QUALITY_VALID;
    in.battery_mv.timestamp_us = 0;
    in.temp_mc.value = 40000;
    in.temp_mc.scale = -3;
    in.temp_mc.quality = IRR_QUALITY_VALID;
    in.temp_mc.timestamp_us = 0;

    irr::psu::PsuOutputs out;
    c.step(in, out);
    c.step(in, out);
    return (out.ccu_boot_enable && !out.fault_latched) ? 0 : 1;
}

/*
 * C bridge (S34): a single static controller the C main task drives each beat.
 */
extern "C" {

#include "controllers/wc/psu/psu_runtime.h"

static irr::psu::PsuController g_psu_runtime;

void irr_psu_runtime_reset(void)
{
    g_psu_runtime.reset();
}

void irr_psu_runtime_step(const irr_psu_inputs_c_t *in_c,
                          irr_psu_outputs_c_t *out_c)
{
    irr::psu::PsuInputs in;
    irr::psu::PsuOutputs out;
    int i;

    for (i = 0; i < irr::psu::kRailCount; i++) {
        in.rail_mv[i].value = in_c->rail_mv[i];
        in.rail_mv[i].scale = -3;
        in.rail_mv[i].quality = IRR_QUALITY_VALID;
        in.rail_mv[i].timestamp_us = (int64_t)in_c->now_us;
        in.rail_ma[i].value = in_c->rail_ma[i];
        in.rail_ma[i].scale = -3;
        in.rail_ma[i].quality = IRR_QUALITY_VALID;
        in.rail_ma[i].timestamp_us = (int64_t)in_c->now_us;
    }
    in.battery_mv.value = in_c->battery_mv;
    in.battery_mv.scale = -3;
    in.battery_mv.quality = IRR_QUALITY_VALID;
    in.battery_mv.timestamp_us = (int64_t)in_c->now_us;
    in.temp_mc.value = in_c->temp_mc;
    in.temp_mc.scale = -3;
    in.temp_mc.quality = IRR_QUALITY_VALID;
    in.temp_mc.timestamp_us = (int64_t)in_c->now_us;
    in.mains_present = in_c->mains_present;
    in.ccu_heartbeat_ok = in_c->ccu_heartbeat_ok;
    in.shutdown_requested = in_c->shutdown_requested;
    in.update_in_progress = in_c->update_in_progress;
    in.pc_externally_powered = in_c->pc_externally_powered;
    in.now_us = (int64_t)in_c->now_us;

    g_psu_runtime.step(in, out);

    for (i = 0; i < irr::psu::kRailCount; i++) {
        out_c->rail_enabled[i] = out.rail_enabled[i];
    }
    out_c->ccu_boot_enable = out.ccu_boot_enable;
    out_c->source = (int)out.source;
    out_c->fault_latched = out.fault_latched;
    out_c->indicator = (int)out.indicator;
}

} /* extern "C" */
