#ifndef IRR_HAL_INCLUDE_BYTE_LINK_H
#define IRR_HAL_INCLUDE_BYTE_LINK_H

/**
 * @file byte_link.h
 * @brief Byte-link seam between the portable node runtime and a physical (or
 *        modeled) half-duplex serial transport.
 *
 * @req COM-T-004
 *
 * The runtime only ever sees raw bytes plus a wire-idle signal, so the same
 * loop runs over a real STM32 UART + RS-485 transceiver (S19) or over the
 * virtual @ref irr_bus_t in the simulator. Implementations are responsible for
 * their own byte timing, driver-enable turnaround and framing; the runtime
 * owns frame parsing, dispatch and response packing.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Runtime-visible byte-link interface over one half-duplex transport. */
typedef struct irr_byte_link irr_byte_link_t;

/** @brief Byte-link callbacks implemented by the transport adapter. */
struct irr_byte_link {
    void *ctx; /**< Opaque implementation context passed to every callback. */

    size_t (*tx)(void *ctx, const uint8_t *data, size_t len); /**< Queue up to
        @p len bytes for transmission; returns the count accepted (0 when the
        wire is busy or the buffer is rejected). */
    size_t (*rx_available)(void *ctx); /**< Number of received bytes available
        right now (0 when none). */
    size_t (*rx_read)(void *ctx, uint8_t *buf, size_t buf_size); /**< Read up to
        @p buf_size bytes; returns the count actually read. */
    bool (*idle)(void *ctx); /**< true when the wire is idle and it is safe to
        transmit. */
};

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_INCLUDE_BYTE_LINK_H */
