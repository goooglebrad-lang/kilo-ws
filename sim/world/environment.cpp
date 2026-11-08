/**
 * @file environment.cpp
 * @brief Implementation of the host-only pressure propagation pass.
 * @req SIM-T-006
 */

#include "sim/world/environment.h"

namespace irr {

/**
 * @brief Recompute derived per-VC pressure for the whole topology.
 */
void SimEnvironment::propagate(SimTopology &topo)
{
    for (PcState &pc : topo.pcs) {
        const bool press = pc.pump_on && !pc.fault_pump;
        for (LineState &line : pc.lines) {
            const bool line_has_pressure =
                topo.physical_sim_enabled && press && line.valve_open &&
                !line.fault_break;
            for (VcState &vc : line.vcs) {
                vc.pressure_pa =
                    line_has_pressure ? pc.pressure_setpoint_pa : 0;
                vc.pressure_valid = !vc.fault_pressure_sensor;
            }
        }
    }
}

} /* namespace irr */
