#include "shared/comm/master_runtime.h"

#include <string.h>

void irr_master_init(irr_master_t *m, const irr_byte_link_t *link,
                     irr_link_addr_t addr)
{
    memset(m, 0, sizeof(*m));
    m->link = link;
    m->addr = addr;
    m->session = 1u;
    m->tx_seq = 0u;
    irr_stream_parser_init(&m->parser, IRR_MASTER_IDLE_GAP);
}

bool irr_master_send_msg(irr_master_t *m, irr_link_addr_t dst,
                         const irr_msg_t *msg)
{
    uint8_t payload[IRR_CODEC_MAX_SIZE];
    size_t plen = 0;
    irr_link_frame_t f;
    uint8_t frame[IRR_LINK_FRAME_MAX];
    size_t flen = 0;

    if (msg == NULL || !m->link->idle(m->link->ctx)) {
        return false;
    }
    if (irr_msg_pack(msg, payload, sizeof(payload), &plen) != IRR_CODEC_OK) {
        return false;
    }

    memset(&f, 0, sizeof(f));
    f.dst = dst;
    f.src = m->addr;
    f.session = m->session;
    f.seq = ++m->tx_seq;
    memcpy(f.payload, payload, plen);
    f.payload_len = (uint8_t)plen;

    if (irr_link_frame_pack(&f, frame, sizeof(frame), &flen) != IRR_LINK_OK) {
        return false;
    }

    return m->link->tx(m->link->ctx, frame, flen) == flen;
}

bool irr_master_send(irr_master_t *m, irr_link_addr_t dst, irr_msg_type_t type)
{
    irr_msg_t msg;

    memset(&msg, 0, sizeof(msg));
    msg.type = type;
    return irr_master_send_msg(m, dst, &msg);
}

bool irr_master_receive(irr_master_t *m, irr_msg_t *out)
{
    return irr_master_receive_from(m, out, NULL);
}

bool irr_master_receive_from(irr_master_t *m, irr_msg_t *out,
                             irr_link_addr_t *src)
{
    bool got_byte = false;
    irr_link_frame_t f;

    while (m->link->rx_available(m->link->ctx) != 0u) {
        uint8_t b = 0u;
        (void)m->link->rx_read(m->link->ctx, &b, 1u);
        got_byte = true;
        if (irr_stream_parser_feed(&m->parser, b, &f) == IRR_STREAM_FRAME) {
            m->rx_messages++;
            if (src != NULL) {
                *src = f.src;
            }
            return irr_msg_unpack(f.payload, f.payload_len, out) == IRR_CODEC_OK;
        }
    }

    if (!got_byte) {
        if (irr_stream_parser_tick(&m->parser, &f) == IRR_STREAM_FRAME) {
            m->rx_messages++;
            if (src != NULL) {
                *src = f.src;
            }
            return irr_msg_unpack(f.payload, f.payload_len, out) == IRR_CODEC_OK;
        }
    }

    return false;
}
