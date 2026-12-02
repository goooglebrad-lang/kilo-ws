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
 * acknowledged with COMMAND_RESULT, correlated by the runtime's request token.
 * DUPLICATE reports retained historical acceptance, never live completion or
 * permission. PC_STATUS provides current state/evidence. STOP_ALL always
 * reaches the protective core, independently of replay history.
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

/** Fixed, volatile acceptance history; FIFO eviction does not relax core fences. */
#define IRR_PC_NODE_REPLAY_CAPACITY 8u

typedef struct {
    uint64_t operation_id;
    uint64_t volume_ul;
    uint32_t timeout_ms;
    uint32_t permit_ms;
    uint32_t renewal_seq;
    uint16_t session;
    uint8_t source;
    uint8_t command;
    uint8_t valve_index;
} irr_pc_node_replay_t;

/**
 * @brief Dispatch context for the PC node runtime.
 */
typedef struct {
    irr_pc_t *core;    /**< PC controller core */
    uint32_t serial;   /**< reported in HELLO_ACK */
    int64_t level_ml;  /**< PC LEVEL sensor (pc.md:15), served by TELEMETRY */
    bool level_valid;  /**< level_ml validity flag */
    irr_pc_node_replay_t replay[IRR_PC_NODE_REPLAY_CAPACITY];
    uint8_t replay_count;
    uint8_t replay_next;
} irr_pc_node_ctx_t;

/** Initialize once with core boot/init, not with ordinary local/fault re-arm.
 * Clears telemetry validity and RAM-only replay history. This is not
 * authentication or flash/reboot-persistent replay protection. */
void irr_pc_node_init(irr_pc_node_ctx_t *ctx, irr_pc_t *core, uint32_t serial);

/** Apply with validated ingress source/session; frame sequence is correlation,
 * not command identity. Direct local callers use irr_pc_node_apply (scope 0/0). */
bool irr_pc_node_apply_from(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                            irr_time_us now_us, uint8_t source, uint16_t session);

/**
 * @brief Apply one wire message to the PC core and build the response.
 * @param ctx     PC node dispatch context.
 * @param in      Received message.
 * @param out     Response message when a reply is required.
 * @param now_us  Current monotonic time.
 * @return true when @p out carries a response; false for unsupported messages.
 */
bool irr_pc_node_apply(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                       irr_time_us now_us);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_PC_PC_NODE_H */
