#ifndef IRR_HAL_MCU_UART_BYTE_LINK_H
#define IRR_HAL_MCU_UART_BYTE_LINK_H

/*
 * `irr_byte_link_t` over an `irr_uart_driver_t`.
 *
 * Adapts the byte-level UART driver to the link seam the node runtime uses:
 * TX asserts DE, queues each byte, and reports idle as "not transmitting";
 * RX delegates to the driver's ring.
 */

#include "hal/include/byte_link.h"
#include "hal/include/uart_driver.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const irr_uart_driver_t *drv;
} irr_uart_byte_link_ctx_t;

void irr_uart_byte_link_init(irr_byte_link_t *link,
                             irr_uart_byte_link_ctx_t *ctx,
                             const irr_uart_driver_t *drv);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_MCU_UART_BYTE_LINK_H */
