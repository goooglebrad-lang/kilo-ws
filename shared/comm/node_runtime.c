/**
 * @file node_runtime.c
 * @brief Implementation of the portable node command loop (see node_runtime.h).
 *
 * @req COM-T-008
 */

#include "shared/comm/node_runtime.h"

#include <string.h>

/** @brief Initialise a node runtime. */
void irr_node_init(irr_node_t *node, const irr_byte_link_t *link,
                   irr_link_addr_t addr, irr_node_apply_fn apply, void *ctx)
{
    memset(node, 0, sizeof(*node));
    node->link = link;
    node->addr = addr;
    node->apply = apply;
    node->ctx = ctx;
    irr_stream_parser_init(&node->parser, IRR_NODE_IDLE_GAP);
}

void irr_node_set_apply_from(irr_node_t *node, irr_node_apply_from_fn apply_from)
{
    node->apply_from = apply_from;
}

/** @brief Install the optional transport rebind hook. */
void irr_node_set_rebind(irr_node_t *node,
                         void (*rebind)(void *ctx, irr_link_addr_t new_addr),
                         void *rebind_ctx)
{
    node->rebind = rebind;
    node->rebind_ctx = rebind_ctx;
}

/**
 * @brief Pack a response on the request's session/sequence and queue it.
 * @param node  Node runtime.
 * @param req   Request frame.
 * @param out   Response message.
 */
static void send_response(irr_node_t *node, const irr_link_frame_t *req,
                          const irr_msg_t *out)
{
    uint8_t payload[IRR_CODEC_MAX_SIZE];
    size_t plen = 0;

    if (irr_msg_pack(out, payload, sizeof(payload), &plen) != IRR_CODEC_OK) {
        node->tx_errors++;
        return;
    }
    if (plen > sizeof(node->txbuf)) {
        node->tx_errors++;
        return;
    }

    irr_link_frame_t resp;
    memset(&resp, 0, sizeof(resp));
    resp.dst = req->src;
    resp.src = node->addr;
    resp.session = req->session;
    resp.seq = req->seq;
    memcpy(resp.payload, payload, plen);
    resp.payload_len = (uint8_t)plen;

    size_t len = 0;
    if (irr_link_frame_pack(&resp, node->txbuf, sizeof(node->txbuf), &len) !=
        IRR_LINK_OK) {
        node->tx_errors++;
        return;
    }

    node->txlen = len;
    node->txpos = 0u;
    node->pending = true;
}

/** Invoke the selected binding only after dispatch has validated the envelope. */
static bool apply_request(irr_node_t *node, const irr_link_frame_t *frame,
                          const irr_msg_t *in, irr_msg_t *out, irr_time_us now_us)
{
    if (node->apply_from != NULL) {
        return node->apply_from(node->ctx, in, out, now_us,
                                frame->src, frame->session);
    }
    return node->apply != NULL && node->apply(node->ctx, in, out, now_us);
}

/** Validate, unpack and dispatch one inbound frame to the controller. */
static void dispatch(irr_node_t *node, const irr_link_frame_t *frame,
                     irr_time_us now_us)
{
    irr_msg_t in;
    irr_msg_t out;

    if (!irr_link_frame_is_for(frame, node->addr)) {
        return;
    }
    if (irr_msg_unpack(frame->payload, frame->payload_len, &in) != IRR_CODEC_OK) {
        node->rx_errors++;
        return;
    }

    node->rx_frames++;

    bool request;
    switch (in.type) {
    case IRR_MSG_PING: case IRR_MSG_TELEMETRY: case IRR_MSG_HELLO:
    case IRR_MSG_OPEN: case IRR_MSG_CLOSE: case IRR_MSG_STATUS:
    case IRR_MSG_PC_START: case IRR_MSG_PC_STOP: case IRR_MSG_PC_RENEW:
    case IRR_MSG_PC_STATUS: case IRR_MSG_SET_ADDRESS: case IRR_MSG_VC_RENEW:
    case IRR_MSG_STOP_ALL:
        request = true;
        break;
    default:
        request = false;
    }
    if (!request || frame->src != IRR_LINK_ADDR_MASTER ||
        !frame->session || !frame->seq || frame->dst == IRR_LINK_ADDR_MASTER ||
        (frame->dst == IRR_LINK_ADDR_BROADCAST &&
         in.type != IRR_MSG_HELLO && in.type != IRR_MSG_STOP_ALL)) {
        node->rx_rejected++;
        return;
    }

    /* Backpressure must not prevent protection, but cannot reserve another ACK. */
    if (node->pending ||
        (frame->dst == IRR_LINK_ADDR_BROADCAST && in.type == IRR_MSG_STOP_ALL)) {
        if ((node->apply != NULL || node->apply_from != NULL) &&
            (in.type == IRR_MSG_STOP_ALL || in.type == IRR_MSG_PC_STOP ||
             in.type == IRR_MSG_CLOSE)) {
            memset(&out, 0, sizeof(out));
            (void)apply_request(node, frame, &in, &out, now_us);
            node->protective_unacknowledged++;
        } else {
            node->rx_rejected++;
        }
        return;
    }

    /* Generic address rebinding is handled by the runtime, not the role. */
    if (in.type == IRR_MSG_SET_ADDRESS) {
        if (in.u.set_address.address == IRR_LINK_ADDR_MASTER ||
            in.u.set_address.address == IRR_LINK_ADDR_BROADCAST) {
            node->rx_rejected++;
            return;
        }
        node->addr = in.u.set_address.address;
        if (node->rebind != NULL) {
            node->rebind(node->rebind_ctx, node->addr);
        }
        memset(&out, 0, sizeof(out));
        out.type = IRR_MSG_SET_ADDRESS_ACK;
        out.u.set_address_ack.address = node->addr;
        send_response(node, frame, &out);
        return;
    }

    memset(&out, 0, sizeof(out));
    if (apply_request(node, frame, &in, &out, now_us)) {
        send_response(node, frame, &out);
    }
}

/** @brief Service one bounded RX beat and attempt one response write. */
void irr_node_tick(irr_node_t *node, irr_time_us now_us)
{
    bool got_byte = false;
    bool rx_stalled = false;
    irr_link_frame_t frame;

    for (size_t i = 0u; i < IRR_NODE_RX_BUDGET; i++) {
        if (node->link->rx_available(node->link->ctx) == 0u) {
            break;
        }
        uint8_t b = 0u;
        size_t count = node->link->rx_read(node->link->ctx, &b, 1u);
        if (count != 1u) {
            rx_stalled = true;
            if (count > 1u) {
                node->rx_errors++;
                irr_stream_parser_init(&node->parser, IRR_NODE_IDLE_GAP);
            }
            break;
        }
        got_byte = true;
        if (irr_stream_parser_feed(&node->parser, b, &frame) == IRR_STREAM_FRAME) {
            dispatch(node, &frame, now_us);
        }
    }

    if (!got_byte && !rx_stalled) {
        if (irr_stream_parser_tick(&node->parser, &frame) == IRR_STREAM_FRAME) {
            dispatch(node, &frame, now_us);
        }
    }

    if (node->pending && !node->tx_fault && node->link->idle(node->link->ctx)) {
        size_t remaining = node->txlen - node->txpos;
        size_t count = node->link->tx(node->link->ctx,
                                      node->txbuf + node->txpos, remaining);
        if (count > remaining) {
            node->tx_errors++;
            node->tx_fault = true;
            return;
        }
        node->txpos += count;
        if (node->txpos == node->txlen) {
            node->pending = false;
            node->tx_frames++;
        }
    }
}
