#ifndef IRR_SIM_API_SIM_API_H
#define IRR_SIM_API_SIM_API_H

/*
 * Host-only simulator API (S18).
 *
 * A separate listener (default loopback 8081) exposes model edits, scoped fault
 * injection, execution control (pause/step/speed/reset) and scenario runs. It
 * drives the C++ world model and reports *ground truth* independently of the WC
 * telemetry API (port 8080). This code never links into a target image.
 */

#include <stddef.h>

#include "controllers/wc/api/wc_api.h"
#include "shared/control/time.h"
#include "shared/net/http.h"

#ifdef __cplusplus
extern "C" {
#endif

void irr_sim_api_init(void);

/* Set the topology fixture path (default "configs/simui_topology.json"). Must
 * be called before irr_sim_api_init so init can load it; a missing/invalid file
 * falls back to the default topology. */
void irr_sim_api_set_fixture_path(const char *path);

/* Advance the world one step (unless paused). Called from the sim server loop. */
void irr_sim_api_tick(void);

/* Time multiplier (x1/x2/x10 ...); values <= 0 are ignored. */
void irr_sim_api_set_speed(double speed);

/* Current simulated time in microseconds. */
irr_time_us irr_sim_api_now_us(void);

const irr_http_route_t *irr_sim_api_routes(size_t *count);

/* Host-only sim <-> WC bridge accessors (S27): project the topology's
 * physical/observed state into a WC world view, or mutate the first PC's
 * pump/valve (with a propagate pass). set_valve returns false for an unknown
 * valve id (mapped to 404 by the WC API); the pump always succeeds (single PC). */
void irr_sim_api_world_read(irr_wc_world_t *out);
bool irr_sim_api_world_set_pump(bool run);
bool irr_sim_api_world_set_valve(uint8_t valve_id, bool open);

/* Read-only network/VC topology projection (S28/S29): fill *out with the
 * discovered PC + VC bus nodes (all PCs, with per-PC serial/online/address and
 * a flat all-PC VC list). */
void irr_sim_api_world_read_topology(irr_wc_topology_t *out);

/* Host-only watering-loop run state (T11). */
void irr_sim_api_world_read_watering_status(irr_wc_watering_status_t *out);

/* Register a WC watering-config reader (the merged server wires this to
 * irr_wc_api_get_watering_cfg). Keeps irr_sim_api free of an irr_wc_api link
 * dependency. Call with NULL to clear. */
typedef void (*irr_sim_watering_cfg_fn)(irr_wc_watering_cfg_t *out);
void irr_sim_api_set_watering_cfg_source(irr_sim_watering_cfg_fn fn);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SIM_API_SIM_API_H */
