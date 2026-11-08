/**
 * @file uart_byte_link.c
 * @brief `irr_byte_link_t` callbacks implemented over an `irr_uart_driver_t`.
 * @req COM-T-004
 */

#include "hal/mcu/uart_byte_link.h"

#include <string.h>

/**
 * @brief Assert DE and queue @p len bytes on the UART.
 * @param ctx   @ref irr_uart_byte_link_ctx_t.
 * @param data  Bytes to transmit.
 * @param len   Number of bytes.
 * @return      @p len when queued, 0 when the driver is absent, @p len is zero
 *              or the wire is busy.
 */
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

/**
 * @brief Delegate RX availability to the driver.
 * @param ctx  @ref irr_uart_byte_link_ctx_t.
 * @return     Bytes available, or 0 when the driver is absent.
 */
static size_t uart_rx_available(void *ctx)
{
    irr_uart_byte_link_ctx_t *c = (irr_uart_byte_link_ctx_t *)ctx;
    const irr_uart_driver_t *d = c->drv;
    return (d == NULL) ? 0u : d->rx_available(d->ctx);
}

/**
 * @brief Read one byte from the driver.
 * @param ctx       @ref irr_uart_byte_link_ctx_t.
 * @param buf       Destination buffer.
 * @param buf_size  Destination capacity.
 * @return          1 when a byte was read, 0 when the driver is absent or
 *                  @p buf_size is zero.
 */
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

/**
 * @brief Report whether the driver is idle.
 * @param ctx  @ref irr_uart_byte_link_ctx_t.
 * @return     true when the driver is absent or not transmitting.
 */
static bool uart_idle(void *ctx)
{
    irr_uart_byte_link_ctx_t *c = (irr_uart_byte_link_ctx_t *)ctx;
    const irr_uart_driver_t *d = c->drv;
    return (d == NULL) || !d->tx_busy(d->ctx);
}

/**
 * @brief Bind @p link to @p drv via @p ctx.
 * @note @p ctx is zeroed and must outlive @p link.
 */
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
