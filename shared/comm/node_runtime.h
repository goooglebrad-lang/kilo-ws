#ifndef IRR_SHARED_COMM_NODE_RUNTIME_H
#define IRR_SHARED_COMM_NODE_RUNTIME_H

/**
 * @file node_runtime.h
 * @brief Portable node runtime: the on-wire command loop shared by firmware
 *        and sim.
 *
 * @req COM-T-008
 *
 * One @ref irr_node_t per role/address. irr_node_tick() drains received bytes
 * into a stream parser, decodes complete link frames addressed to this node,
 * hands the payload to an @c apply callback (the controller binding), and sends
 * the callback's response back on the same session/sequence when the wire is
 * idle. The runtime is transport-agnostic and controller-agnostic: it never
 * references UART, a specific controller core, or an OS.
 *
 * The caller owns time and the core: each beat it calls irr_node_tick() and
 * then advances its core (e.g. irr_vc_step) with freshly sampled inputs.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal/include/byte_link.h"
#include "shared/comm/link.h"
#include "shared/comm/message.h"
#include "shared/comm/stream_parser.h"
#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Default idle gap (in beats) that closes a frame in the stream parser. */
#define IRR_NODE_IDLE_GAP 1u

/**
 * @brief Apply a decoded inbound message to the controller.
 *
 * Fill @p out and return true to send a response on the request's
 * session/sequence; return false for none. (OPEN/CLOSE mutate state and answer
 * nothing; HELLO/STATUS answer an ACK.)
 *
 * @param ctx     Caller context.
 * @param in      Decoded inbound message.
 * @param out     Receives the optional response.
 * @param now_us  Current monotonic instant.
 * @return        true when a response should be sent.
 */
typedef bool (*irr_node_apply_fn)(void *ctx, const irr_msg_t *in,
                                  irr_msg_t *out, irr_time_us now_us);

/** @brief Per-node runtime state. */
typedef struct irr_node {
    const irr_byte_link_t *link; /**< Transport byte link. */
    irr_node_apply_fn apply;     /**< Controller binding. */
    void *ctx;                   /**< Context passed to @ref apply. */
    irr_link_addr_t addr;        /**< Node address on the bus. */

    /**
     * @brief Optional transport rebind hook.
     *
     * Invoked when SET_ADDRESS changes this node's address, so the byte link
     * can move to the new bus slot (bus_byte_link) or is a no-op (broadcast
     * UART).
     */
    void (*rebind)(void *ctx, irr_link_addr_t new_addr);
    void *rebind_ctx;            /**< Context passed to @ref rebind. */

    irr_stream_parser_t parser;  /**< Inbound frame parser. */

    uint8_t txbuf[IRR_LINK_FRAME_MAX]; /**< Queued response frame. */
    size_t txlen;                /**< Queued response length. */
    bool pending;                /**< A response is waiting to be sent. */

    uint32_t rx_frames;          /**< Frames dispatched (decoded). */
    uint32_t rx_errors;          /**< Frames rejected (bad payload). */
} irr_node_t;

/**
 * @brief Initialise a node runtime.
 * @param node   Node state.
 * @param link   Transport byte link.
 * @param addr   Node address.
 * @param apply  Controller binding callback.
 * @param ctx    Context passed to @p apply.
 */
void irr_node_init(irr_node_t *node, const irr_byte_link_t *link,
                   irr_link_addr_t addr, irr_node_apply_fn apply, void *ctx);

/**
 * @brief Install the transport rebind hook (optional; NULL clears it).
 * @param node        Node state.
 * @param rebind      Rebind callback, or NULL.
 * @param rebind_ctx  Context passed to @p rebind.
 */
void irr_node_set_rebind(irr_node_t *node,
                         void (*rebind)(void *ctx, irr_link_addr_t new_addr),
                         void *rebind_ctx);

/**
 * @brief Service one beat.
 *
 * Drains RX, dispatches complete frames and transmits a queued response when
 * the wire is idle.
 *
 * @param node    Node state.
 * @param now_us  Current monotonic instant.
 */
void irr_node_tick(irr_node_t *node, irr_time_us now_us);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_NODE_RUNTIME_H */
