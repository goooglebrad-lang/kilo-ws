#ifndef IRR_SIM_WORLD_ENVIRONMENT_H
#define IRR_SIM_WORLD_ENVIRONMENT_H

/*
 * Host-only hydraulic pressure propagation (presence, not flow conservation).
 *
 * A single deterministic pass recomputes the derived per-VC pressure from the
 * current fault/actuator state. It is intentionally separate from the
 * mass-balance HydraulicSystem: the latter remains the source of truth for
 * scenario physics.
 */

#include "sim/world/topology.h"

namespace irr {

class SimEnvironment {
public:
    static void propagate(SimTopology &topo);
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_ENVIRONMENT_H */
