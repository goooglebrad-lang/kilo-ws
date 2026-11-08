/**
 * @file wc_projection.cpp
 * @brief Implementation of the sim-to-WC world projection (see wc_projection.h).
 * @req SIM-T-008
 */

#include "sim/world/wc_projection.h"

#include <cstring>

namespace irr {

/**
 * @brief Fill @p out with the projected WC world view.
 */
void projectWcView(const SimTopology &topo, irr_wc_world_t *out)
{
    if (out == nullptr) {
        return;
    }
    std::memset(out, 0, sizeof(*out));

    /* Capacity: percentage, valid only when the tank has a positive capacity.
     * Absolute volumes are carried through so the WC can report tank fullness. */
    const int64_t water = topo.wc.tank_water_ml;
    const int64_t cap = topo.wc.tank_capacity_ml;
    out->capacity_valid = cap > 0;
    out->capacity_ml = cap;
    out->water_ml = water;
    int64_t pct = 0;
    if (out->capacity_valid) {
        pct = (water * 100) / cap;
        if (pct < 0) {
            pct = 0;
        } else if (pct > 100) {
            pct = 100;
        }
    }
    out->capacity_pct = (int32_t)pct;

    /* Pump + valves map from the first PC (the bridge drives a single PC). */
    if (!topo.pcs.empty()) {
        const PcState &pc = topo.pcs[0];
        out->pump_running = pc.pump_on;
        out->pump_available = !pc.fault_pump;
        out->active_pump = pc.active_pump;
        out->pressure_pa = (int32_t)pc.pressure_setpoint_pa;
        out->pressure_valid = !pc.fault_pump;
        for (int i = 0; i < (int)pc.lines.size(); i++) {
            if (i >= (int)IRR_WC_MAX_VALVES) {
                break;
            }
            out->valve_open[i] = pc.lines[(size_t)i].valve_open ? 1u : 0u;
            out->valve_available[i] = pc.lines[(size_t)i].fault_break ? 0u : 1u;
        }
    }

    /* Degraded: any WC peripheral fault, any PC fault, or any line break. */
    bool degraded = topo.wc.fault_rs485 || topo.wc.fault_config_flash ||
                    topo.wc.fault_oled || topo.wc.fault_buzzer;
    for (const PcState &pc : topo.pcs) {
        degraded = degraded || pc.fault_leak || pc.fault_config_storage ||
                   pc.fault_pump || pc.fault_valve || pc.fault_water_meter ||
                   pc.fault_rs485;
        for (const LineState &line : pc.lines) {
            degraded = degraded || line.fault_break;
        }
    }
    out->degraded = degraded;
}

} /* namespace irr */
