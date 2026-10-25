#include "hal/mcu/uart_byte_link.h"

#include <string.h>

static size_t uart_tx(void *ctx, const uint8_t *data, size_t len)
{
    irr_uart_byte_link_ctx_t *c = (irr_uart_byte_link_ctx_t *)ctx;
    const irr_uart_driver_t *d = c->drv;
    size_t i;

    if (d == NULL || len == 0u) {
        return 0u;
    }
    if (d->tx_busy(d->ctx)) {
        return 0u; /* wire busy: caller must wait for idle */
    }

    d->set_de(d->ctx, true);
    for (i = 0u; i < len; i++) {
        d->tx_byte(d->ctx, data[i]);
    }
    /* The driver releases DE once the last byte has shifted out. */
    return len;
}

static size_t uart_rx_available(void *ctx)
{
    irr_uart_byte_link_ctx_t *c = (irr_uart_byte_link_ctx_t *)ctx;
    const irr_uart_driver_t *d = c->drv;
    return (d == NULL) ? 0u : d->rx_available(d->ctx);
}

static size_t uart_rx_read(void *ctx, uint8_t *buf, size_t buf_size)
{
    irr_uart_byte_link_ctx_t *c = (irr_uart_byte_link_ctx_t *)ctx;
    const irr_uart_driver_t *d = c->drv;
    if (d == NULL || buf_size == 0u) {
        return 0u;
    }
    buf[0] = d->rx_read(d->ctx);
    return 1u;
}

static bool uart_idle(void *ctx)
{
    irr_uart_byte_link_ctx_t *c = (irr_uart_byte_link_ctx_t *)ctx;
    const irr_uart_driver_t *d = c->drv;
    return (d == NULL) || !d->tx_busy(d->ctx);
}

void irr_uart_byte_link_init(irr_byte_link_t *link,
                             irr_uart_byte_link_ctx_t *ctx,
                             const irr_uart_driver_t *drv)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->drv = drv;
    link->ctx = ctx;
    link->tx = uart_tx;
    link->rx_available = uart_rx_available;
    link->rx_read = uart_rx_read;
    link->idle = uart_idle;
}
