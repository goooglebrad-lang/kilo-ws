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

#include "shared/net/http.h"

#ifdef __cplusplus
extern "C" {
#endif

void irr_sim_api_init(void);

/* Advance the world one step (unless paused). Called from the sim server loop. */
void irr_sim_api_tick(void);

const irr_http_route_t *irr_sim_api_routes(size_t *count);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SIM_API_SIM_API_H */
