#ifndef IRR_SHARED_COMM_MASTER_RUNTIME_H
#define IRR_SHARED_COMM_MASTER_RUNTIME_H

/**
 * @file master_runtime.h
 * @brief Portable master runtime: the bus-owner side of the on-wire loop.
 *
 * @req COM-T-008
 *
 * Mirrors node_runtime but for the master role: irr_master_send() encodes and
 * queues a command frame (HELLO/OPEN/CLOSE/STATUS) with the master's
 * session/sequence, and irr_master_receive() drains received bytes through a
 * stream parser and returns the next decoded message (HELLO_ACK/STATUS_ACK).
 *
 * Discovery slot-timing and the per-peer retry/dedupe supervisor (irr_link_t)
 * are applied by the caller (the CCU coordinator / sim Rs485Network); this
 * module keeps the wire encode/decode glue transport-agnostic.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal/include/byte_link.h"
#include "shared/comm/link.h"
#include "shared/comm/message.h"
#include "shared/comm/stream_parser.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Default idle gap (in beats) that closes a master RX frame. */
#define IRR_MASTER_IDLE_GAP 1u

/** @brief Master runtime state. */
typedef struct {
    const irr_byte_link_t *link; /**< Transport byte link. */
    irr_link_addr_t addr;        /**< Master address. */
    uint16_t session;            /**< Current link session. */
    uint16_t tx_seq;             /**< Next outgoing sequence. */

    irr_stream_parser_t parser;  /**< Inbound frame parser. */
    uint32_t rx_messages;        /**< Messages decoded. */
} irr_master_t;

/** @brief Transmission outcome including partial-write uncertainty. */
typedef enum {
    IRR_MASTER_TX_OK = 0,          /**< Frame accepted by the transport. */
    IRR_MASTER_TX_BUSY = 1,        /**< Wire is busy. */
    IRR_MASTER_TX_PACK_FAILED = 2, /**< Message could not be encoded. */
    IRR_MASTER_TX_REJECTED = 3,    /**< Transport accepted no bytes. */
    IRR_MASTER_TX_PARTIAL = 4      /**< Some bytes may have reached the wire. */
} irr_master_tx_result_t;

/**
 * @brief Receive metadata for exact request/response correlation.
 *
 * Nodes echo the request's session/sequence on their response frame
 * (node_runtime.c).
 */
typedef struct {
    irr_link_addr_t dst; /**< Frame destination. */
    irr_link_addr_t src; /**< Frame source. */
    uint16_t session;    /**< Echoed session. */
    uint16_t seq;        /**< Echoed sequence. */
} irr_master_rx_meta_t;

/**
 * @brief Initialise a master runtime.
 * @param m     Master state.
 * @param link  Transport byte link.
 * @param addr  Master address.
 */
void irr_master_init(irr_master_t *m, const irr_byte_link_t *link,
                     irr_link_addr_t addr);

/**
 * @brief Encode and queue a payloadless command frame to a node.
 * @param m     Master state.
 * @param dst   Destination address.
 * @param type  Message type.
 * @return      true when the frame was accepted.
 */
bool irr_master_send(irr_master_t *m, irr_link_addr_t dst, irr_msg_type_t type);

/**
 * @brief Encode and queue an arbitrary message (with payload) to a node.
 * @param m    Master state.
 * @param dst  Destination address.
 * @param msg  Message.
 * @return     true when the frame was accepted.
 */
bool irr_master_send_msg(irr_master_t *m, irr_link_addr_t dst,
                         const irr_msg_t *msg);

/**
 * @brief Send a message and report the exact frame token assigned.
 *
 * On failure no token is reported.
 *
 * @param m        Master state.
 * @param dst      Destination address.
 * @param msg      Message.
 * @param session  Receives the assigned session.
 * @param seq      Receives the assigned sequence.
 * @return         true when the frame was accepted.
 */
bool irr_master_send_msg_token(irr_master_t *m, irr_link_addr_t dst,
                               const irr_msg_t *msg, uint16_t *session,
                               uint16_t *seq);

/**
 * @brief Retransmit using an existing session/sequence token.
 *
 * Does not advance the master's TX sequence, so a retry is byte-identical at
 * the link header and the node can deduplicate it as the same transaction.
 *
 * @param m        Master state.
 * @param dst      Destination address.
 * @param msg      Message.
 * @param session  Existing session token.
 * @param seq      Existing sequence token.
 * @return         true when the frame was accepted.
 */
bool irr_master_send_msg_token_exact(irr_master_t *m, irr_link_addr_t dst,
                                     const irr_msg_t *msg, uint16_t session,
                                     uint16_t seq);

/**
 * @brief Status-returning token send.
 *
 * Distinguishes "wire busy" and "frame not accepted" from a partial write,
 * where some bytes may already have reached the wire.
 *
 * @param m        Master state.
 * @param dst      Destination address.
 * @param msg      Message.
 * @param session  Receives the assigned session.
 * @param seq      Receives the assigned sequence.
 * @return         Transmission outcome.
 */
irr_master_tx_result_t irr_master_send_msg_token_status(
    irr_master_t *m, irr_link_addr_t dst, const irr_msg_t *msg,
    uint16_t *session, uint16_t *seq);

/**
 * @brief Status-returning exact-token retransmission.
 * @param m        Master state.
 * @param dst      Destination address.
 * @param msg      Message.
 * @param session  Existing session token.
 * @param seq      Existing sequence token.
 * @return         Transmission outcome.
 */
irr_master_tx_result_t irr_master_send_msg_token_exact_status(
    irr_master_t *m, irr_link_addr_t dst, const irr_msg_t *msg,
    uint16_t session, uint16_t seq);

/**
 * @brief Encode and queue a payloadless command frame, reporting its token.
 * @param m        Master state.
 * @param dst      Destination address.
 * @param type     Message type.
 * @param session  Receives the assigned session.
 * @param seq      Receives the assigned sequence.
 * @return         true when the frame was accepted.
 */
bool irr_master_send_token(irr_master_t *m, irr_link_addr_t dst,
                           irr_msg_type_t type, uint16_t *session,
                           uint16_t *seq);

/**
 * @brief Drain RX and decode one complete message.
 * @param m    Master state.
 * @param out  Receives the message.
 * @return     true when a message was decoded.
 */
bool irr_master_receive(irr_master_t *m, irr_msg_t *out);

/**
 * @brief Receive one message and report its source address.
 *
 * Used by discovery to learn a responder's bus address.
 *
 * @param m    Master state.
 * @param out  Receives the message.
 * @param src  Receives the source address (may be NULL).
 * @return     true when a message was decoded.
 */
bool irr_master_receive_from(irr_master_t *m, irr_msg_t *out,
                             irr_link_addr_t *src);

/**
 * @brief Receive one message with source/session/sequence metadata.
 * @param m     Master state.
 * @param out   Receives the message.
 * @param meta  Receives the metadata (may be NULL).
 * @return      true when a message was decoded.
 */
bool irr_master_receive_meta(irr_master_t *m, irr_msg_t *out,
                             irr_master_rx_meta_t *meta);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_MASTER_RUNTIME_H */
