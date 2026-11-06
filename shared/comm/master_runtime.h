#ifndef IRR_SHARED_COMM_MASTER_RUNTIME_H
#define IRR_SHARED_COMM_MASTER_RUNTIME_H

/*
 * Portable master runtime: the bus-owner side of the on-wire loop.
 *
 * Mirrors `node_runtime` but for the master role: `irr_master_send()` encodes
 * and queues a command frame (HELLO/OPEN/CLOSE/STATUS) with the master's
 * session/sequence, and `irr_master_receive()` drains received bytes through a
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

#define IRR_MASTER_IDLE_GAP 1u

typedef struct {
    const irr_byte_link_t *link;
    irr_link_addr_t addr;
    uint16_t session;
    uint16_t tx_seq;

    irr_stream_parser_t parser;
    uint32_t rx_messages;
} irr_master_t;

typedef enum {
    IRR_MASTER_TX_OK = 0,
    IRR_MASTER_TX_BUSY = 1,
    IRR_MASTER_TX_PACK_FAILED = 2,
    IRR_MASTER_TX_REJECTED = 3,
    IRR_MASTER_TX_PARTIAL = 4
} irr_master_tx_result_t;

/* Receive metadata for exact request/response correlation. Nodes echo the
 * request's session/sequence on their response frame (node_runtime.c). */
typedef struct {
    irr_link_addr_t dst;
    irr_link_addr_t src;
    uint16_t session;
    uint16_t seq;
} irr_master_rx_meta_t;

void irr_master_init(irr_master_t *m, const irr_byte_link_t *link,
                     irr_link_addr_t addr);

/* Encode and queue a command frame to `dst`. Returns true on acceptance. */
bool irr_master_send(irr_master_t *m, irr_link_addr_t dst, irr_msg_type_t type);

/* Encode and queue an arbitrary message (with payload) to `dst`. */
bool irr_master_send_msg(irr_master_t *m, irr_link_addr_t dst,
                         const irr_msg_t *msg);

/* Send variants that report the exact frame token assigned on success. On
 * failure no token is reported. */
bool irr_master_send_msg_token(irr_master_t *m, irr_link_addr_t dst,
                               const irr_msg_t *msg, uint16_t *session,
                               uint16_t *seq);

/* Retransmit with an existing session/sequence token. Does not advance the
 * master's tx sequence, so a retry is byte-identical at the link header and
 * the node can deduplicate it as the same transaction. */
bool irr_master_send_msg_token_exact(irr_master_t *m, irr_link_addr_t dst,
                                     const irr_msg_t *msg, uint16_t session,
                                     uint16_t seq);

/* Status-returning variants distinguish "wire busy" and "frame not accepted"
 * from a partial write, where some bytes may already have reached the wire. */
irr_master_tx_result_t irr_master_send_msg_token_status(
    irr_master_t *m, irr_link_addr_t dst, const irr_msg_t *msg,
    uint16_t *session, uint16_t *seq);
irr_master_tx_result_t irr_master_send_msg_token_exact_status(
    irr_master_t *m, irr_link_addr_t dst, const irr_msg_t *msg,
    uint16_t session, uint16_t seq);

bool irr_master_send_token(irr_master_t *m, irr_link_addr_t dst,
                           irr_msg_type_t type, uint16_t *session,
                           uint16_t *seq);

/* Drain RX; when a complete frame arrives, unpack it into *out and return true. */
bool irr_master_receive(irr_master_t *m, irr_msg_t *out);

/* Like irr_master_receive, but also reports the frame source address (used by
 * discovery to learn a responder's bus address). `src` may be NULL. */
bool irr_master_receive_from(irr_master_t *m, irr_msg_t *out,
                             irr_link_addr_t *src);

/* Receive with source/session/sequence metadata. `meta` may be NULL. */
bool irr_master_receive_meta(irr_master_t *m, irr_msg_t *out,
                             irr_master_rx_meta_t *meta);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_MASTER_RUNTIME_H */
