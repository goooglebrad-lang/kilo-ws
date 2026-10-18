#include "shared/comm/host_adapter.h"

#include "shared/comm/transport.h"

static int virtual_open(void *ctx)
{
    (void)ctx;
    return IRR_HOST_ADAPTER_OK;
}

static int virtual_write_frame(void *ctx, const uint8_t *data, size_t len)
{
    irr_virtual_adapter_ctx_t *c = (irr_virtual_adapter_ctx_t *)ctx;
    if (len > IRR_BUS_FRAME_MAX) {
        return IRR_HOST_ADAPTER_ERR_TX;
    }
    /* Observe bus-idle discipline; otherwise the frame will collide. */
    if (!irr_bus_idle(c->bus)) {
        return IRR_HOST_ADAPTER_ERR_BUSY;
    }
    if (!irr_bus_send(c->bus, c->addr, data, (uint8_t)len)) {
        return IRR_HOST_ADAPTER_ERR_TX;
    }
    return IRR_HOST_ADAPTER_OK;
}

static int virtual_read_frame(void *ctx, uint8_t *buf, size_t buf_size, size_t *len)
{
    irr_virtual_adapter_ctx_t *c = (irr_virtual_adapter_ctx_t *)ctx;
    irr_bus_node_t *n = irr_bus_node(c->bus, c->addr);
    if (n == NULL) {
        return IRR_HOST_ADAPTER_ERR_RX;
    }
    /* Drain the bus until this node observes a completed frame. */
    for (uint32_t i = 0; i < 100000u; i++) {
        irr_bus_step(c->bus);
        if (n->rx_state == IRR_BUS_RX_FRAME || n->rx_state == IRR_BUS_RX_CORRUPT) {
            break;
        }
    }
    if (n->rx_state != IRR_BUS_RX_FRAME) {
        return IRR_HOST_ADAPTER_ERR_RX;
    }
    if ((size_t)n->rx_len > buf_size) {
        return IRR_HOST_ADAPTER_ERR_RX;
    }
    for (uint8_t i = 0; i < n->rx_len; i++) {
        buf[i] = n->rx_buf[i];
    }
    *len = n->rx_len;
    n->rx_state = IRR_BUS_RX_IDLE;
    return IRR_HOST_ADAPTER_OK;
}

static int virtual_close(void *ctx)
{
    (void)ctx;
    return IRR_HOST_ADAPTER_OK;
}

void irr_virtual_adapter_init(irr_host_adapter_t *adapter,
                              irr_virtual_adapter_ctx_t *ctx, struct irr_bus *bus,
                              uint8_t addr)
{
    ctx->bus = bus;
    ctx->addr = addr;
    adapter->ctx = ctx;
    adapter->open = virtual_open;
    adapter->write_frame = virtual_write_frame;
    adapter->read_frame = virtual_read_frame;
    adapter->close = virtual_close;
}
