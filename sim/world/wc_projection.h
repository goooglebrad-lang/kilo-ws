#ifndef IRR_SIM_WORLD_WC_PROJECTION_H
#define IRR_SIM_WORLD_WC_PROJECTION_H

/**
 * @file wc_projection.h
 * @brief Host-only projection of the simulator topology into the WC host
 *        model's physical/observed view (S27 sim <-> TIS bridge).
 *
 * @req SIM-T-008
 *
 * projectWcView is a pure function over SimTopology: it maps tank water/capacity
 * to the WC capacity percentage, the first PC's pump/valve state to the WC
 * pump/valves, and any WC/PC/line fault to the coarse `degraded` flag. It never
 * touches the WC-local config (mode/schedule/lanes/watering) or the stub
 * battery/flow/uptime fields, which remain WC-local.
 */

#include "controllers/wc/api/wc_api.h"
#include "sim/world/topology.h"

namespace irr {

/**
 * @brief Fill @p out with the projected WC world view.
 * @param topo  Source simulator topology (read-only).
 * @param out   Destination WC world view; no-op when null.
 *
 * @note Pure over @p topo; the output is zero-initialized before projection.
 */
void projectWcView(const SimTopology &topo, irr_wc_world_t *out);

} /* namespace irr */

#endif /* IRR_SIM_WORLD_WC_PROJECTION_H */
