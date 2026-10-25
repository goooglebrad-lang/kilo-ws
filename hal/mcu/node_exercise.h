#ifndef IRR_HAL_MCU_NODE_EXERCISE_H
#define IRR_HAL_MCU_NODE_EXERCISE_H

/*
 * Node-runtime self-check exercised by the target skeletons so the portable
 * on-wire loop (stream parser + node runtime + link/codec) is actually linked
 * and measured in the resource reports, exactly like irr_link_selfcheck().
 *
 * It drives one node against a scripted in-memory byte link: a pre-encoded
 * HELLO frame is fed through the stream parser and dispatched, and the node's
 * encoded HELLO_ACK response is captured and decoded back. No bus, UART or
 * controller core is required, so this stays inside the shared comm layer.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "shared/comm/codec.h"
#include "shared/comm/link.h"
#include "shared/comm/message.h"
#include "shared/comm/node_runtime.h"

typedef struct {
    const uint8_t *rx_script;
    size_t rx_len;
    size_t rx_pos;
    uint8_t tx_buf[IRR_LINK_FRAME_MAX];
    size_t tx_len;
} irr_script_byte_link_ctx_t;

static size_t irr_script_rx_available(void *ctx)
{
    irr_script_byte_link_ctx_t *s = (irr_script_byte_link_ctx_t *)ctx;
    return s->rx_len - s->rx_pos;
}

static size_t irr_script_rx_read(void *ctx, uint8_t *buf, size_t buf_size)
{
    irr_script_byte_link_ctx_t *s = (irr_script_byte_link_ctx_t *)ctx;
    if (buf_size == 0u || s->rx_pos >= s->rx_len) {
        return 0u;
    }
    buf[0] = s->rx_script[s->rx_pos];
    s->rx_pos++;
    return 1u;
}

static size_t irr_script_tx(void *ctx, const uint8_t *data, size_t len)
{
    irr_script_byte_link_ctx_t *s = (irr_script_byte_link_ctx_t *)ctx;
    if (len > sizeof(s->tx_buf) || len == 0u) {
        return 0u;
    }
    memcpy(s->tx_buf, data, len);
    s->tx_len = len;
    return len;
}

static bool irr_script_idle(void *ctx)
{
    (void)ctx;
    return true;
}

static bool irr_node_exercise_apply(void *ctx, const irr_msg_t *in,
                                    irr_msg_t *out, irr_time_us now_us)
{
    (void)ctx;
    (void)in;
    (void)now_us;
    out->type = IRR_MSG_HELLO_ACK;
    out->u.hello_ack.serial = 7u;
    out->u.hello_ack.role = IRR_DEV_ROLE_VC;
    return true;
}

static int irr_node_runtime_selfcheck(void)
{
    irr_msg_t m;
    uint8_t payload[IRR_CODEC_MAX_SIZE];
    size_t plen = 0;
    irr_link_frame_t f;
    uint8_t frame[IRR_LINK_FRAME_MAX];
    size_t flen = 0;

    irr_node_t node;
    irr_byte_link_t link;
    irr_script_byte_link_ctx_t sctx;

    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_HELLO;
    if (irr_msg_pack(&m, payload, sizeof(payload), &plen) != IRR_CODEC_OK) {
        return 1;
    }

    memset(&f, 0, sizeof(f));
    f.dst = IRR_LINK_ADDR_BROADCAST;
    f.src = IRR_LINK_ADDR_MASTER;
    f.session = 1u;
    f.seq = 1u;
    memcpy(f.payload, payload, plen);
    f.payload_len = (uint8_t)plen;
    if (irr_link_frame_pack(&f, frame, sizeof(frame), &flen) != IRR_LINK_OK) {
        return 2;
    }

    memset(&sctx, 0, sizeof(sctx));
    sctx.rx_script = frame;
    sctx.rx_len = flen;
    sctx.rx_pos = 0u;

    link.ctx = &sctx;
    link.tx = irr_script_tx;
    link.rx_available = irr_script_rx_available;
    link.rx_read = irr_script_rx_read;
    link.idle = irr_script_idle;

    irr_node_init(&node, &link, 1u, irr_node_exercise_apply, NULL);

    {
        int i;
        for (i = 0; i < 64; i++) {
            irr_node_tick(&node, 0);
        }
    }

    if (sctx.tx_len == 0u) {
        return 3;
    }

    {
        irr_link_frame_t rf;
        irr_msg_t rm;
        if (irr_link_frame_unpack(sctx.tx_buf, sctx.tx_len, &rf) != IRR_LINK_OK) {
            return 4;
        }
        if (irr_msg_unpack(rf.payload, rf.payload_len, &rm) != IRR_CODEC_OK) {
            return 5;
        }
        if (rm.type != IRR_MSG_HELLO_ACK) {
            return 6;
        }
    }

    return 0;
}

#endif /* IRR_HAL_MCU_NODE_EXERCISE_H */
