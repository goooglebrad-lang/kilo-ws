#ifndef IRR_SHARED_COMM_BUS_BYTE_LINK_H
#define IRR_SHARED_COMM_BUS_BYTE_LINK_H

/*
 * Host/sim `irr_byte_link_t` backed by the virtual `irr_bus_t`.
 *
 * The adapter is passive: it reads bytes already delivered into the node's RX
 * buffer and writes by queuing a frame, while the surrounding engine advances
 * the wire with `irr_bus_step()`. This mirrors a UART driver whose ISR fills a
 * ring buffer and whose TX is queued to the peripheral.
 */

#include "hal/include/byte_link.h"
#include "shared/comm/transport.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    irr_bus_t *bus;
    uint8_t addr;
    uint8_t read_pos; /* bytes already consumed from the node RX buffer */
} irr_bus_byte_link_ctx_t;

/* Bind a byte link to a node that has already been added with
 * irr_bus_add_node(). */
void irr_bus_byte_link_init(irr_byte_link_t *link, irr_bus_byte_link_ctx_t *ctx,
                            irr_bus_t *bus, uint8_t addr);

/* Move the link to a different bus node (used by SET_ADDRESS). The target node
 * must already exist via irr_bus_add_node(). */
void irr_bus_byte_link_rebind(irr_bus_byte_link_ctx_t *ctx, uint8_t new_addr);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_BUS_BYTE_LINK_H */
