#ifndef IRR_HAL_MCU_UART_BYTE_LINK_H
#define IRR_HAL_MCU_UART_BYTE_LINK_H

/**
 * @file uart_byte_link.h
 * @brief `irr_byte_link_t` over an `irr_uart_driver_t`.
 *
 * @req COM-T-004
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

/**
 * @brief Adaptation context binding a byte link to one UART driver.
 */
typedef struct {
    const irr_uart_driver_t *drv; /**< Driver behind every callback; NULL disables TX/RX. */
} irr_uart_byte_link_ctx_t;

/**
 * @brief Populate @p link with callbacks that drive @p drv.
 * @param link  Byte-link instance to populate.
 * @param ctx   Caller-owned context storage.
 * @param drv   UART driver to adapt (may be NULL).
 * @note @p ctx is zeroed and must outlive @p link.
 */
void irr_uart_byte_link_init(irr_byte_link_t *link,
                             irr_uart_byte_link_ctx_t *ctx,
                             const irr_uart_driver_t *drv);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_MCU_UART_BYTE_LINK_H */
