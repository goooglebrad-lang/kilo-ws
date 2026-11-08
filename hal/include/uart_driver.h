#ifndef IRR_HAL_INCLUDE_UART_DRIVER_H
#define IRR_HAL_INCLUDE_UART_DRIVER_H

/**
 * @file uart_driver.h
 * @brief UART/RS-485 driver seam (the hardware-side half of Phase B).
 *
 * @req COM-T-004
 *
 * @ref irr_byte_link_t is what the portable node runtime sees; this is the
 * byte-level peripheral driver behind it. A driver owns the USART, the RS-485
 * driver-enable (DE) line and (when implemented) the RX ring, and reports
 * transmission busy so the link layer can observe wire-idle.
 *
 * There is a polling STM32 LL implementation (hal/mcu/stm32g0/uart_driver_stm32g0.c,
 * strong irr_platform_uart_driver); controllers/{pc,vc}/main.c obtain a driver
 * through the weak irr_platform_uart_driver(), which returns NULL until
 * hardware bring-up (the CCU/RP2350 has no Pico SDK UART driver yet).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Bytes of RX staging ring in the current driver.
 *
 * Worst-case link frame = 6 (header) + 32 (codec) + 3 (CRC) = 41 bytes. Two
 * back-to-back frames need 82 bytes of staging if a ring is added. The current
 * STM32G0 LL driver is polled and has no staging ring (0 bytes): the USART
 * data register holds one byte and the node stream parser holds one frame
 * (41 bytes).
 *
 * @note Keep this number honest when an interrupt-driven ring is implemented
 *       at hardware bring-up.
 */
#define IRR_UART_RX_RING_BYTES 0u
/** @brief Minimum RX staging ring size in bytes for two back-to-back frames. */
#define IRR_UART_RX_RING_MIN_BYTES 82u

/** @brief Byte-level UART/RS-485 peripheral driver. */
typedef struct irr_uart_driver irr_uart_driver_t;

/** @brief Driver callbacks implemented by the hardware (or a stub). */
struct irr_uart_driver {
    void *ctx; /**< Opaque driver context passed to every callback. */

    void (*set_de)(void *ctx, bool assert); /**< Assert/release the RS-485
        driver-enable line. The driver releases DE on its own after the last
        transmitted byte has shifted out. */
    bool (*tx_busy)(void *ctx); /**< true while a byte is still shifting out
        (wire is busy). */
    void (*tx_byte)(void *ctx, uint8_t b); /**< Load one byte into the
        transmitter. */
    size_t (*rx_available)(void *ctx); /**< Bytes ready in the RX ring. */
    uint8_t (*rx_read)(void *ctx); /**< Pop one byte; call only when
        rx_available() reports a byte. */
};

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_INCLUDE_UART_DRIVER_H */
