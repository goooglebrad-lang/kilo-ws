/**
 * @file master_runtime.c
 * @brief Implementation of the portable master runtime (see master_runtime.h).
 *
 * @req COM-T-008
 */

#include "shared/comm/master_runtime.h"

#include <string.h>

/** @brief Initialise a master runtime (session 1, sequence 0). */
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

/**
 * @brief Pack and transmit one frame with an explicit session/sequence token.
 * @param m        Master state.
 * @param dst      Destination address.
 * @param msg      Message.
 * @param session  Session token.
 * @param seq      Sequence token.
 * @return         Transmission outcome.
 */
static irr_master_tx_result_t master_send_with_token(
    irr_master_t *m, irr_link_addr_t dst, const irr_msg_t *msg,
    uint16_t session, uint16_t seq)
{
    uint8_t payload[IRR_CODEC_MAX_SIZE];
    size_t plen = 0;
    irr_link_frame_t f;
    uint8_t frame[IRR_LINK_FRAME_MAX];
    size_t flen = 0;
    size_t accepted;

    if (msg == NULL) {
        return IRR_MASTER_TX_PACK_FAILED;
    }
    if (!m->link->idle(m->link->ctx)) {
        return IRR_MASTER_TX_BUSY;
    }
    if (irr_msg_pack(msg, payload, sizeof(payload), &plen) != IRR_CODEC_OK) {
        return IRR_MASTER_TX_PACK_FAILED;
    }

    memset(&f, 0, sizeof(f));
    f.dst = dst;
    f.src = m->addr;
    f.session = session;
    f.seq = seq;
    memcpy(f.payload, payload, plen);
    f.payload_len = (uint8_t)plen;

    if (irr_link_frame_pack(&f, frame, sizeof(frame), &flen) != IRR_LINK_OK) {
        return IRR_MASTER_TX_PACK_FAILED;
    }
    accepted = m->link->tx(m->link->ctx, frame, flen);
    if (accepted == flen) {
        return IRR_MASTER_TX_OK;
    }
    return accepted == 0u ? IRR_MASTER_TX_REJECTED : IRR_MASTER_TX_PARTIAL;
}

/** @brief Send with a freshly allocated token, reporting the outcome. */
bool irr_master_tokens_available(const irr_master_t *m)
{
    return m != NULL && m->session != 0u && m->tx_seq != UINT16_MAX;
}

/** @brief Allocate a fresh nonzero sequence without wrapping. */
irr_master_tx_result_t irr_master_send_msg_token_status(
    irr_master_t *m, irr_link_addr_t dst, const irr_msg_t *msg,
    uint16_t *session, uint16_t *seq)
{
    if (!m || !m->link || !msg) return IRR_MASTER_TX_PACK_FAILED;
    if (m->rx_contract_fault) return IRR_MASTER_TX_LINK_FAULT;
    if (m->session == 0u) return IRR_MASTER_TX_INVALID_SESSION;
    if (m->tx_seq == UINT16_MAX) return IRR_MASTER_TX_EXHAUSTED;
    const uint16_t token_session = m->session;
    const uint16_t token_seq = (uint16_t)(m->tx_seq + 1u);
    irr_master_tx_result_t result =
        master_send_with_token(m, dst, msg, token_session, token_seq);

    if (result == IRR_MASTER_TX_PARTIAL) {
        m->tx_seq = token_seq;
    }
    if (result != IRR_MASTER_TX_OK) {
        return result;
    }
    m->tx_seq = token_seq;
    if (session != NULL) {
        *session = token_session;
    }
    if (seq != NULL) {
        *seq = token_seq;
    }
    return IRR_MASTER_TX_OK;
}

/** @brief Send with a freshly allocated token; returns true only on TX_OK. */
bool irr_master_send_msg_token(irr_master_t *m, irr_link_addr_t dst,
                               const irr_msg_t *msg, uint16_t *session,
                               uint16_t *seq)
{
    return irr_master_send_msg_token_status(m, dst, msg, session, seq) ==
           IRR_MASTER_TX_OK;
}

/** @brief Retransmit an existing token, reporting the outcome. */
irr_master_tx_result_t irr_master_send_msg_token_exact_status(
    irr_master_t *m, irr_link_addr_t dst, const irr_msg_t *msg,
    uint16_t session, uint16_t seq)
{
    if (!m || !m->link || !msg) return IRR_MASTER_TX_PACK_FAILED;
    if (m->rx_contract_fault) return IRR_MASTER_TX_LINK_FAULT;
    if (!session || session != m->session) return IRR_MASTER_TX_INVALID_SESSION;
    if (!seq || seq > m->tx_seq) return IRR_MASTER_TX_INVALID_TOKEN;
    return master_send_with_token(m, dst, msg, session, seq);
}

/** @brief Retransmit an existing token; returns true only on TX_OK. */
bool irr_master_send_msg_token_exact(irr_master_t *m, irr_link_addr_t dst,
                                     const irr_msg_t *msg, uint16_t session,
                                     uint16_t seq)
{
    return irr_master_send_msg_token_exact_status(m, dst, msg, session, seq) ==
           IRR_MASTER_TX_OK;
}

/** @brief Send an arbitrary message. */
bool irr_master_send_msg(irr_master_t *m, irr_link_addr_t dst,
                         const irr_msg_t *msg)
{
    return irr_master_send_msg_token(m, dst, msg, NULL, NULL);
}

/** @brief Send a payloadless message of the given type. */
bool irr_master_send(irr_master_t *m, irr_link_addr_t dst, irr_msg_type_t type)
{
    irr_msg_t msg;

    memset(&msg, 0, sizeof(msg));
    msg.type = type;
    return irr_master_send_msg(m, dst, &msg);
}

/** @brief Send a payloadless message and report its token. */
bool irr_master_send_token(irr_master_t *m, irr_link_addr_t dst,
                           irr_msg_type_t type, uint16_t *session,
                           uint16_t *seq)
{
    irr_msg_t msg;

    memset(&msg, 0, sizeof(msg));
    msg.type = type;
    return irr_master_send_msg_token(m, dst, &msg, session, seq);
}

/** @brief Receive and decode one message. */
bool irr_master_receive(irr_master_t *m, irr_msg_t *out)
{
    return irr_master_receive_meta(m, out, NULL);
}

/** @brief Receive one message and report its source address. */
bool irr_master_receive_from(irr_master_t *m, irr_msg_t *out,
                             irr_link_addr_t *src)
{
    irr_master_rx_meta_t meta;
    if (!irr_master_receive_meta(m, out, &meta)) {
        return false;
    }
    if (src != NULL) {
        *src = meta.src;
    }
    return true;
}

/** @brief Receive one message with source/session/sequence metadata. */
bool irr_master_receive_meta(irr_master_t *m, irr_msg_t *out,
                              irr_master_rx_meta_t *meta)
{
    size_t remaining_reads = IRR_MASTER_RX_BUDGET;
    return irr_master_receive_meta_budget(m, out, meta, &remaining_reads);
}

bool irr_master_receive_meta_budget(irr_master_t *m, irr_msg_t *out,
    irr_master_rx_meta_t *meta, size_t *remaining_reads)
{
    bool got_byte = false;
    irr_link_frame_t f;
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (meta != NULL) memset(meta, 0, sizeof(*meta));
    if (!m || !m->link || !out || !remaining_reads || !*remaining_reads || m->rx_contract_fault)
        return false;

    while (*remaining_reads && m->link->rx_available(m->link->ctx) != 0u) {
        uint8_t b = 0u;
        --*remaining_reads;
        size_t received = m->link->rx_read(m->link->ctx, &b, 1u);
        if (received != 1u) {
            if (received == 0u) {
                if (m->rx_read_stalls != UINT32_MAX) ++m->rx_read_stalls;
            } else {
                if (m->rx_read_errors != UINT32_MAX) ++m->rx_read_errors;
                m->rx_contract_fault = true;
                m->parser.len = 0u;
                m->parser.idle = 0u;
            }
            return false;
        }
        got_byte = true;
        if (irr_stream_parser_feed(&m->parser, b, &f) == IRR_STREAM_FRAME) {
            if (irr_msg_unpack(f.payload, f.payload_len, out) != IRR_CODEC_OK) {
                memset(out, 0, sizeof(*out)); return false;
            }
            if (m->rx_messages != UINT32_MAX) ++m->rx_messages;
            if (meta != NULL) {
                meta->dst = f.dst;
                meta->src = f.src;
                meta->session = f.session;
                meta->seq = f.seq;
            }
            return true;
        }
    }

    if (!got_byte) {
        if (irr_stream_parser_tick(&m->parser, &f) == IRR_STREAM_FRAME) {
            if (irr_msg_unpack(f.payload, f.payload_len, out) != IRR_CODEC_OK) {
                memset(out, 0, sizeof(*out)); return false;
            }
            if (m->rx_messages != UINT32_MAX) ++m->rx_messages;
            if (meta != NULL) {
                meta->dst = f.dst;
                meta->src = f.src;
                meta->session = f.session;
                meta->seq = f.seq;
            }
            return true;
        }
    }

    return false;
}
