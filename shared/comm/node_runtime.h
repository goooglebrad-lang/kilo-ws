#ifndef IRR_SHARED_COMM_NODE_RUNTIME_H
#define IRR_SHARED_COMM_NODE_RUNTIME_H

/**
 * @file node_runtime.h
 * @brief Portable node runtime: the on-wire command loop shared by firmware
 *        and sim.
 *
 * @req COM-T-008
 *
 * One @ref irr_node_t per role/address. irr_node_tick() consumes bounded RX bytes
 * into a stream parser, decodes complete link frames addressed to this node,
 * hands the payload to an @c apply callback (the controller binding), and sends
 * the callback's response back on the same session/sequence when the wire is
 * idle. The runtime is transport-agnostic and controller-agnostic: it never
 * references UART, a specific controller core, or an OS.
 * Only master-origin request types with nonzero session/sequence reach apply.
 * HELLO and STOP_ALL alone may be broadcast; broadcast STOP_ALL never queues an
 * ACK (avoiding simultaneous protective replies). All other requests must be
 * unicast to this non-master node. This envelope is not authentication or a
 * boot/session establishment protocol; controller operation guards still apply.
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

/** @brief Maximum bytes read per tick, including continuously readable input. */
#define IRR_NODE_RX_BUDGET 32u

/**
 * @brief Apply a decoded inbound message to the controller.
 *
 * Fill @p out and return true to send a response on the request's
 * session/sequence; return false for none. A pending response prevents dispatch
 * of further requests except STOP_ALL, PC_STOP and CLOSE. These protective
 * requests still reach the callback (including its operation-scope guards), but
 * their optional response is discarded: no ACK capacity means no ACK evidence.
 * Other requests have no side effects and must be retried by the master.
 *
 * @param ctx     Caller context.
 * @param in      Decoded inbound message.
 * @param out     Receives the optional response.
 * @param now_us  Current monotonic instant.
 * @return        true when a response should be sent.
 */
typedef bool (*irr_node_apply_fn)(void *ctx, const irr_msg_t *in,
                                  irr_msg_t *out, irr_time_us now_us);

/** Optional metadata-aware replacement for apply, sharing its context and
 * response contract. Source/session are from the validated request envelope;
 * sequence remains a response-correlation token, not command identity. */
typedef bool (*irr_node_apply_from_fn)(void *ctx, const irr_msg_t *in,
    irr_msg_t *out, irr_time_us now_us, uint8_t source, uint16_t session);

/** @brief Per-node runtime state. */
typedef struct irr_node {
    const irr_byte_link_t *link; /**< Transport byte link. */
    irr_node_apply_fn apply;     /**< Controller binding. */
    irr_node_apply_from_fn apply_from; /**< Optional binding; NULL after init. */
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
    size_t txpos;                /**< Response bytes accepted by the transport. */
    bool pending;                /**< A response is waiting to be sent. */
    bool tx_fault;               /**< Invalid TX count; reinitialise to recover. */

    uint32_t rx_frames;          /**< Addressed frames decoded, including refused. */
    uint32_t rx_errors;          /**< Bad payloads or invalid RX read counts. */
    uint32_t rx_rejected;        /**< Decoded frames refused by ingress or TX capacity. */
    uint32_t protective_unacknowledged; /**< Protective callbacks invoked while
        pending or broadcast STOP_ALL, without ACK; not core acceptance/completion. */
    uint32_t tx_frames;          /**< Responses fully accepted, not wire completion. */
    uint32_t tx_errors;          /**< Packing failures or invalid TX counts. */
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

/** Install metadata-aware dispatch for regular and protective requests.
 * NULL restores the original apply callback. Init clears this hook. */
void irr_node_set_apply_from(irr_node_t *node, irr_node_apply_from_fn apply_from);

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
 * Reads at most IRR_NODE_RX_BUDGET bytes with at most that many availability
 * and read calls. Budget exhaustion preserves parser state, without adding an
 * idle gap. A zero read stops this tick without feeding a fabricated byte.
 * At most one TX call is made when idle; zero means backpressure and partial
 * writes retain the exact unaccepted suffix in the single response slot.
 * Accepted bytes must be consumed/copied by the callback before it returns;
 * transport-owned asynchronous wire completion is not runtime completion.
 * An overreported TX count latches tx_fault and retains the slot until init,
 * since the accepted prefix is unknown. No further TX or nonprotective dispatch
 * occurs; protective callbacks remain available even with a latched TX fault.
 * Bounded runtime work assumes the transport/apply callbacks themselves return.
 *
 * @param node    Node state.
 * @param now_us  Current monotonic instant.
 */
void irr_node_tick(irr_node_t *node, irr_time_us now_us);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_NODE_RUNTIME_H */
