#ifndef IRR_CONTROLLERS_VC_VC_NODE_H
#define IRR_CONTROLLERS_VC_VC_NODE_H

/**
 * @file vc_node.h
 * @brief VC dispatch binding for the portable node runtime (S11 + transport
 *        glue).
 * @req VC-T-004
 *
 * Maps wire messages onto the `irr_vc_t` command API and back:
 *   HELLO   -> HELLO_ACK (serial + role)
 *   OPEN    -> irr_vc_command(OPEN, lease)
 *   CLOSE   -> irr_vc_command(CLOSE)
 *   STATUS  -> STATUS_ACK (current valve position)
 *
 * OPEN/CLOSE are fire-and-forget (the master confirms via STATUS); only HELLO
 * and STATUS produce a response. The lease duration is a per-node constant
 * because the OPEN message carries no payload.
 */

#include <stdbool.h>
#include <stdint.h>

#include "controllers/vc/vc_controller.h"
#include "shared/comm/message.h"
#include "shared/comm/node_runtime.h"
#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Dispatch context for the VC node runtime.
 */
typedef struct {
    irr_vc_t *core;       /**< VC controller core */
    uint32_t serial;      /**< reported in HELLO_ACK */
    irr_time_us lease_us; /**< lease granted by an OPEN */

    /* Current soil-moisture reading (percent) reported in TELEMETRY responses;
     * set by the owner each beat. moisture_valid gates the quality flag. */
    int64_t moisture_pct; /**< current soil-moisture reading, percent */
    bool moisture_valid;  /**< moisture_pct validity flag */
} irr_vc_node_ctx_t;

/**
 * @brief Apply one wire message to the VC core and build the response.
 * @param ctx     VC node dispatch context.
 * @param in      Received message.
 * @param out     Response message when a reply is required.
 * @param now_us  Current monotonic time.
 * @return true when @p out carries a response; false when the message is
 *         fire-and-forget or unsupported.
 */
bool irr_vc_node_apply(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                       irr_time_us now_us);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_VC_VC_NODE_H */
