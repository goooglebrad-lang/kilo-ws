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
        return;
    }
    if (plen > sizeof(node->txbuf)) {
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
        return;
    }

    node->txlen = len;
    node->pending = true;
}

/**
 * @brief Validate, unpack and dispatch one inbound frame to the controller.
 * @param node    Node runtime.
 * @param frame   Inbound link frame.
 * @param now_us  Current monotonic instant.
 */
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

    /* Generic address rebinding is handled by the runtime, not the role. */
    if (in.type == IRR_MSG_SET_ADDRESS) {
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

    if (node->apply == NULL) {
        return;
    }

    memset(&out, 0, sizeof(out));
    if (node->apply(node->ctx, &in, &out, now_us)) {
        send_response(node, frame, &out);
    }
}

/** @brief Service one beat: drain RX, dispatch frames and transmit a response. */
void irr_node_tick(irr_node_t *node, irr_time_us now_us)
{
    bool got_byte = false;
    irr_link_frame_t frame;

    while (node->link->rx_available(node->link->ctx) != 0u) {
        uint8_t b = 0u;
        (void)node->link->rx_read(node->link->ctx, &b, 1u);
        got_byte = true;
        if (irr_stream_parser_feed(&node->parser, b, &frame) == IRR_STREAM_FRAME) {
            dispatch(node, &frame, now_us);
        }
    }

    if (!got_byte) {
        if (irr_stream_parser_tick(&node->parser, &frame) == IRR_STREAM_FRAME) {
            dispatch(node, &frame, now_us);
        }
    }

    if (node->pending && node->link->idle(node->link->ctx)) {
        (void)node->link->tx(node->link->ctx, node->txbuf, node->txlen);
        node->pending = false;
    }
}
