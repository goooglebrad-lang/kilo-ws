/**
 * @file bus_byte_link.c
 * @brief Implementation of the virtual-bus byte-link adapter (see
 *        bus_byte_link.h).
 *
 * @req COM-T-007
 */

#include "shared/comm/bus_byte_link.h"

#include <string.h>

/**
 * @brief Look up the bus node behind an adapter context.
 * @param c  Adapter context.
 * @return   Node pointer, or NULL when absent.
 */
static irr_bus_node_t *node_of(const irr_bus_byte_link_ctx_t *c)
{
    return irr_bus_node(c->bus, c->addr);
}

/**
 * @brief Byte-link transmit hook: queue a frame when the wire is idle.
 * @param ctx   Adapter context.
 * @param data  Frame bytes.
 * @param len   Frame length.
 * @return      Bytes accepted (0 on failure).
 */
static size_t bus_tx(void *ctx, const uint8_t *data, size_t len)
{
    irr_bus_byte_link_ctx_t *c = (irr_bus_byte_link_ctx_t *)ctx;
    if (len == 0u || len > IRR_BUS_FRAME_MAX) {
        return 0u;
    }
    if (!irr_bus_idle(c->bus)) {
        return 0u;
    }
    if (!irr_bus_send(c->bus, c->addr, data, (uint8_t)len)) {
        return 0u;
    }
    return len;
}

/**
 * @brief Byte-link RX-available hook: unread bytes in the node RX buffer.
 * @param ctx  Adapter context.
 * @return     Available byte count.
 */
static size_t bus_rx_available(void *ctx)
{
    irr_bus_byte_link_ctx_t *c = (irr_bus_byte_link_ctx_t *)ctx;
    irr_bus_node_t *n = node_of(c);
    if (n == NULL) {
        return 0u;
    }
    /* A fresh frame reset the bus RX cursor; drop our read cursor too. */
    if (n->rx_pos < c->read_pos) {
        c->read_pos = 0u;
    }
    return (size_t)(n->rx_pos - c->read_pos);
}

/**
 * @brief Byte-link RX-read hook: copy unread bytes from the node RX buffer.
 * @param ctx       Adapter context.
 * @param buf       Destination buffer.
 * @param buf_size  Destination capacity.
 * @return          Bytes copied.
 */
static size_t bus_rx_read(void *ctx, uint8_t *buf, size_t buf_size)
{
    irr_bus_byte_link_ctx_t *c = (irr_bus_byte_link_ctx_t *)ctx;
    irr_bus_node_t *n = node_of(c);
    size_t avail;
    size_t count;
    size_t i;

    if (n == NULL || buf_size == 0u) {
        return 0u;
    }
    if (n->rx_pos < c->read_pos) {
        c->read_pos = 0u;
    }
    avail = (size_t)(n->rx_pos - c->read_pos);
    count = (avail < buf_size) ? avail : buf_size;
    for (i = 0u; i < count; i++) {
        buf[i] = n->rx_buf[(size_t)c->read_pos + i];
    }
    c->read_pos = (uint8_t)((size_t)c->read_pos + count);
    return count;
}

/**
 * @brief Byte-link idle hook.
 * @param ctx  Adapter context.
 * @return     true when the virtual bus is idle.
 */
static bool bus_idle(void *ctx)
{
    irr_bus_byte_link_ctx_t *c = (irr_bus_byte_link_ctx_t *)ctx;
    return irr_bus_idle(c->bus);
}

/** @brief Bind a byte link to an existing bus node. */
void irr_bus_byte_link_init(irr_byte_link_t *link, irr_bus_byte_link_ctx_t *ctx,
                            irr_bus_t *bus, uint8_t addr)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->bus = bus;
    ctx->addr = addr;
    link->ctx = ctx;
    link->tx = bus_tx;
    link->rx_available = bus_rx_available;
    link->rx_read = bus_rx_read;
    link->idle = bus_idle;
}

/** @brief Move the link to a different bus node. */
void irr_bus_byte_link_rebind(irr_bus_byte_link_ctx_t *ctx, uint8_t new_addr)
{
    ctx->addr = new_addr;
    ctx->read_pos = 0u;
}
