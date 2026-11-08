#ifndef IRR_CONTROLLERS_PC_PC_NODE_H
#define IRR_CONTROLLERS_PC_PC_NODE_H

/**
 * @file pc_node.h
 * @brief PC dispatch binding for the portable node runtime (S10 + transport
 *        glue).
 * @req PC-T-005
 * @req PC-T-007
 *
 * Maps wire messages onto the `irr_pc_t` command API and back:
 *   HELLO      -> HELLO_ACK (serial + role)
 *   PC_START   -> irr_pc_start_op(order, operation_id)
 *   PC_STOP    -> irr_pc_stop_op(operation_id)
 *   PC_RENEW   -> irr_pc_renew_op(operation_id, renewal_seq, duration)
 *   PC_STATUS  -> PC_STATUS_ACK (operation_id/state/fault/dose/validity)
 *
 * STOP and RENEW carry the operation they target; a stale or mismatched ID is
 * ignored and cannot affect a newer operation. RENEW durations are local
 * (relative) and clamped to the run deadline. START/STOP/RENEW are
 * fire-and-forget (the master confirms via PC_STATUS); only HELLO and
 * PC_STATUS produce a response.
 */

#include <stdbool.h>
#include <stdint.h>

#include "controllers/pc/pc_controller.h"
#include "shared/comm/message.h"
#include "shared/comm/node_runtime.h"
#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Dispatch context for the PC node runtime.
 */
typedef struct {
    irr_pc_t *core;    /**< PC controller core */
    uint32_t serial;   /**< reported in HELLO_ACK */
    int64_t level_ml;  /**< PC LEVEL sensor (pc.md:15), served by TELEMETRY */
    bool level_valid;  /**< level_ml validity flag */
} irr_pc_node_ctx_t;

/**
 * @brief Apply one wire message to the PC core and build the response.
 * @param ctx     PC node dispatch context.
 * @param in      Received message.
 * @param out     Response message when a reply is required.
 * @param now_us  Current monotonic time.
 * @return true when @p out carries a response; false when the message is
 *         fire-and-forget or unsupported.
 */
bool irr_pc_node_apply(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                       irr_time_us now_us);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_PC_PC_NODE_H */
