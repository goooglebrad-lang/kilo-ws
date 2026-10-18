#ifndef IRR_CONTROLLERS_WC_API_WC_API_H
#define IRR_CONTROLLERS_WC_API_WC_API_H

/*
 * WC `/api/v1` HTTP route handlers (S17), shared C11.
 *
 * The product Web UI drives the real S12-S16 primitives through these routes:
 * status/devices (dashboard), check-runs (System Checks via the C++ coordinator
 * C bridge), history/telemetry (bounded aggregation over the durable history),
 * updates (staged transfer state machine) and a run-scoped SSE resnapshot.
 *
 * A single WC instance (host/single-tenant) is modeled as file-scope state.
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/net/http.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_WC_API_HISTORY_SLOTS 64u
#define IRR_WC_API_STAGE_SIZE 256u
#define IRR_WC_API_BACKING_SIZE                                                \
    (2u * IRR_CONFIG_SLOT_SIZE + IRR_WC_API_STAGE_SIZE +                       \
     IRR_WC_API_HISTORY_SLOTS * IRR_HISTORY_ENTRY_SIZE)

/* Initialize the WC API singleton (role WC_CCU). */
void irr_wc_api_init(void);

/* Append a telemetry sample (host test/demo seeding). */
void irr_wc_api_append_telemetry(int64_t ts_epoch, int32_t value, uint8_t flags);

/* The fixed route table for the WC HTTP service. */
const irr_http_route_t *irr_wc_api_routes(size_t *count);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_WC_API_WC_API_H */
