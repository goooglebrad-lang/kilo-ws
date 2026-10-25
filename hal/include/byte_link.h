#ifndef IRR_HAL_INCLUDE_BYTE_LINK_H
#define IRR_HAL_INCLUDE_BYTE_LINK_H

/*
 * Byte-link seam between the portable node runtime and a physical (or modeled)
 * half-duplex serial transport.
 *
 * The runtime only ever sees raw bytes plus a wire-idle signal, so the same
 * loop runs over a real STM32 UART + RS-485 transceiver (S19) or over the
 * virtual `irr_bus_t` in the simulator. Implementations are responsible for
 * their own byte timing, driver-enable turnaround and framing; the runtime
 * owns frame parsing, dispatch and response packing.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct irr_byte_link irr_byte_link_t;

struct irr_byte_link {
    void *ctx;

    /* Queue up to len bytes for transmission; returns the count accepted
     * (0 when the wire is busy or the buffer is rejected). */
    size_t (*tx)(void *ctx, const uint8_t *data, size_t len);

    /* Number of received bytes available right now (0 = none). */
    size_t (*rx_available)(void *ctx);

    /* Read up to buf_size bytes; returns the count actually read. */
    size_t (*rx_read)(void *ctx, uint8_t *buf, size_t buf_size);

    /* True when the wire is idle and it is safe to transmit. */
    bool (*idle)(void *ctx);
};

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_INCLUDE_BYTE_LINK_H */
