/**
 * @file link.c
 * @brief Implementation of link framing and the per-link supervisor (see link.h).
 *
 * @req COM-T-005
 */

#include "shared/comm/link.h"

#include <string.h>

#include "shared/comm/crc24.h"

/* ---- little-endian helpers -------------------------------------------- */

/**
 * @brief Store a little-endian 16-bit value.
 * @param p  Destination.
 * @param v  Value.
 */
static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

/**
 * @brief Load a little-endian 16-bit value.
 * @param p  Source.
 * @return   Value.
 */
static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

/* ---- frame codec ------------------------------------------------------- */

/** @brief Total on-wire frame size for a payload length. */
size_t irr_link_frame_size(size_t payload_len)
{
    return IRR_LINK_HEADER_SIZE + payload_len + IRR_LINK_CRC_SIZE;
}

/** @brief Encode a link frame with its CRC-24 trailer. */
irr_link_status_t irr_link_frame_pack(const irr_link_frame_t *f, uint8_t *buf,
                                      size_t buf_size, size_t *out_len)
{
    size_t total = irr_link_frame_size(f->payload_len);
    if (buf_size < total) {
        return IRR_LINK_ERR_OVERFLOW;
    }

    buf[0] = f->dst;
    buf[1] = f->src;
    put_u16(&buf[2], f->session);
    put_u16(&buf[4], f->seq);
    if (f->payload_len != 0) {
        memcpy(&buf[IRR_LINK_HEADER_SIZE], f->payload, f->payload_len);
    }

    size_t body = IRR_LINK_HEADER_SIZE + f->payload_len;
    uint32_t crc = irr_crc24(buf, body);
    buf[body + 0] = (uint8_t)((crc >> 16) & 0xFF);
    buf[body + 1] = (uint8_t)((crc >> 8) & 0xFF);
    buf[body + 2] = (uint8_t)(crc & 0xFF);

    if (out_len != NULL) {
        *out_len = total;
    }
    return IRR_LINK_OK;
}

/** @brief Decode and CRC-check a byte-exact link frame. */
irr_link_status_t irr_link_frame_unpack(const uint8_t *buf, size_t len,
                                        irr_link_frame_t *out)
{
    if (len < IRR_LINK_HEADER_SIZE + IRR_LINK_CRC_SIZE) {
        return IRR_LINK_ERR_SHORT;
    }
    if (len > IRR_LINK_FRAME_MAX) {
        return IRR_LINK_ERR_OVERFLOW;
    }

    size_t payload_len = len - IRR_LINK_HEADER_SIZE - IRR_LINK_CRC_SIZE;
    if (payload_len > IRR_CODEC_MAX_SIZE) {
        return IRR_LINK_ERR_OVERFLOW;
    }

    uint32_t expected = ((uint32_t)buf[len - 3] << 16) |
                        ((uint32_t)buf[len - 2] << 8) |
                        ((uint32_t)buf[len - 1]);
    if (irr_crc24(buf, len - IRR_LINK_CRC_SIZE) != expected) {
        return IRR_LINK_ERR_CRC;
    }

    out->dst = buf[0];
    out->src = buf[1];
    out->session = get_u16(&buf[2]);
    out->seq = get_u16(&buf[4]);
    out->payload_len = (uint8_t)payload_len;
    if (payload_len != 0) {
        memcpy(out->payload, &buf[IRR_LINK_HEADER_SIZE], payload_len);
    }
    return IRR_LINK_OK;
}

/** @brief Test whether a frame targets an address or is a broadcast. */
bool irr_link_frame_is_for(const irr_link_frame_t *f, irr_link_addr_t addr)
{
    return f->dst == addr || f->dst == IRR_LINK_ADDR_BROADCAST;
}

/* ---- supervisor -------------------------------------------------------- */

/** @brief Initialise a link supervisor. */
void irr_link_init(irr_link_t *l, uint32_t retry_limit, uint32_t timeout_ticks)
{
    memset(l, 0, sizeof(*l));
    l->retry_limit = retry_limit;
    l->timeout_ticks = timeout_ticks;
}

/** @brief Start a new session, resetting sequence and response cache. */
void irr_link_new_session(irr_link_t *l)
{
    l->session = (uint16_t)(l->session + 1u);
    l->tx_seq = 0;
    l->rx_valid = false;
    l->cache_count = 0;
    l->state = IRR_LINK_IDLE;
    l->elapsed = 0;
    l->retries_left = 0;
}

/** @brief Begin one outstanding request (terminal requests fence the link). */
bool irr_link_request(irr_link_t *l, bool terminal)
{
    if (l->state != IRR_LINK_IDLE) {
        return false; /* one outstanding request */
    }
    l->state = terminal ? IRR_LINK_FENCED : IRR_LINK_WAITING;
    l->tx_seq = (uint16_t)(l->tx_seq + 1u);
    l->elapsed = 0;
    l->retries_left = l->retry_limit;
    return true;
}

/** @brief Advance the timeout and report when a retransmit is due. */
bool irr_link_tick(irr_link_t *l)
{
    if (l->state == IRR_LINK_IDLE) {
        return false;
    }
    l->elapsed++;
    if (l->elapsed >= l->timeout_ticks && l->retries_left > 0) {
        l->retries_left--;
        l->elapsed = 0;
        l->stats_retransmit++;
        return true;
    }
    return false;
}

/** @brief Accept, suppress or reject an incoming response token. */
irr_link_rx_result_t irr_link_accept(irr_link_t *l, uint16_t session, uint16_t seq)
{
    if (session != l->session) {
        l->stats_stale++;
        return IRR_LINK_RX_STALE;
    }

    /* Dedup against the bounded response cache. */
    for (uint8_t i = 0; i < l->cache_count; i++) {
        const irr_link_cache_entry_t *e = &l->cache[i];
        if (e->session == session && e->seq == seq) {
            l->stats_duplicate++;
            return IRR_LINK_RX_DUPLICATE;
        }
    }

    /* Insert with bounded eviction. */
    if (l->cache_count == IRR_LINK_CACHE_DEPTH) {
        l->cache[l->cache_head] = (irr_link_cache_entry_t){session, seq};
        l->cache_head = (uint8_t)((l->cache_head + 1u) % IRR_LINK_CACHE_DEPTH);
        l->stats_evict++;
    } else {
        l->cache[l->cache_count] = (irr_link_cache_entry_t){session, seq};
        l->cache_count++;
    }

    l->rx_last_session = session;
    l->rx_last_seq = seq;
    l->rx_valid = true;
    if (l->state != IRR_LINK_IDLE) {
        l->state = IRR_LINK_IDLE; /* outstanding request satisfied */
    }
    return IRR_LINK_RX_ACCEPTED;
}

/* ---- idempotent lease renewal ----------------------------------------- */

/** @brief Initialise lease-renewal state. */
void irr_lease_init(irr_lease_t *lease)
{
    memset(lease, 0, sizeof(*lease));
}

/** @brief Apply a lease renewal; duplicate IDs are an idempotent no-op. */
bool irr_lease_renew(irr_lease_t *lease, uint16_t lease_id)
{
    if (lease->have_lease && lease->last_lease_id == lease_id) {
        lease->duplicate_renew++;
        return false; /* idempotent: duplicate renewal is a no-op */
    }
    lease->last_lease_id = lease_id;
    lease->have_lease = true;
    lease->renew_count++;
    return true;
}
