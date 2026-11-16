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
 *   OPEN    -> irr_vc_open_op (identified, bounded local deadline)
 *   VC_RENEW -> irr_vc_renew_op (sequenced, replay-safe)
 *   CLOSE   -> irr_vc_close_op (operation-scoped)
 *   STATUS  -> STATUS_ACK (current valve position)
 *
 * Command results report acceptance only, never mechanical confirmation.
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
    irr_time_us lease_us; /**< retained local-owner field; never used on wire */

    /* Current soil-moisture reading (percent) reported in TELEMETRY responses;
     * set by the owner each beat. moisture_valid gates the quality flag. */
    int64_t moisture_pct; /**< current soil-moisture reading, percent */
    bool moisture_valid;  /**< moisture_pct validity flag */
} irr_vc_node_ctx_t;

/** Decode an identified OPEN/CLOSE/VC_RENEW into a core acceptance result.
 * Transport framing/target validation precedes this callback. The caller uses
 * this result for a correlated command-result response, not position evidence.
 */
irr_vc_result_t irr_vc_node_command_result(irr_vc_node_ctx_t *ctx,
    const irr_msg_t *in, irr_time_us now_us);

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
