#ifndef IRR_SIM_WORLD_ENVIRONMENT_H
#define IRR_SIM_WORLD_ENVIRONMENT_H

/**
 * @file environment.h
 * @brief Host-only hydraulic pressure propagation (presence, not flow
 *        conservation).
 *
 * @req SIM-T-006
 *
 * A single deterministic pass recomputes the derived per-VC pressure from the
 * current fault/actuator state. It is intentionally separate from the
 * mass-balance HydraulicSystem: the latter remains the source of truth for
 * scenario physics.
 */

#include "sim/world/topology.h"

namespace irr {

/**
 * @brief Host-only pressure propagation over the simulator topology.
 *
 * Derives per-VC pressure presence from pump, valve and line-break state; it
 * does not model flow or mass balance.
 */
class SimEnvironment {
public:
    /**
     * @brief Recompute derived per-VC pressure for the whole topology.
     *
     * @param topo  Topology whose VC pressure fields are updated in place.
     *
     * @note Deterministic: one pass over PCs, lines and VCs in container order.
     *       Pressure is present only when the physical sim is enabled, the PC
     *       pump is on without a pump fault, and the line valve is open without
     *       a line break; otherwise it is reported as zero.
     */
    static void propagate(SimTopology &topo);
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_ENVIRONMENT_H */
