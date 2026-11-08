#ifndef IRR_SHARED_COMM_BUS_BYTE_LINK_H
#define IRR_SHARED_COMM_BUS_BYTE_LINK_H

/**
 * @file bus_byte_link.h
 * @brief Host/sim @ref irr_byte_link_t backed by the virtual @ref irr_bus_t.
 *
 * @req COM-T-007
 *
 * The adapter is passive: it reads bytes already delivered into the node's RX
 * buffer and writes by queuing a frame, while the surrounding engine advances
 * the wire with irr_bus_step(). This mirrors a UART driver whose ISR fills a
 * ring buffer and whose TX is queued to the peripheral.
 */

#include "hal/include/byte_link.h"
#include "shared/comm/transport.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Bus-backed byte-link context. */
typedef struct {
    irr_bus_t *bus;  /**< Virtual bus. */
    uint8_t addr;    /**< Node address on the bus. */
    uint8_t read_pos; /**< Bytes already consumed from the node RX buffer. */
} irr_bus_byte_link_ctx_t;

/**
 * @brief Bind a byte link to an existing bus node.
 *
 * The node must already have been added with irr_bus_add_node().
 *
 * @param link  Byte link to initialise.
 * @param ctx   Adapter context.
 * @param bus   Virtual bus.
 * @param addr  Node address.
 */
void irr_bus_byte_link_init(irr_byte_link_t *link, irr_bus_byte_link_ctx_t *ctx,
                            irr_bus_t *bus, uint8_t addr);

/**
 * @brief Move the link to a different bus node (used by SET_ADDRESS).
 *
 * The target node must already exist via irr_bus_add_node().
 *
 * @param ctx      Adapter context.
 * @param new_addr New node address.
 */
void irr_bus_byte_link_rebind(irr_bus_byte_link_ctx_t *ctx, uint8_t new_addr);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_BUS_BYTE_LINK_H */
