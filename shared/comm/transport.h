#ifndef IRR_SHARED_COMM_TRANSPORT_H
#define IRR_SHARED_COMM_TRANSPORT_H

/*
 * Virtual byte-timed half-duplex bus for the transport slice.
 *
 * This models only what a UART peripheral can actually observe on the wire:
 * delivered frames, collisions (two transmitters in the same byte slot),
 * corrupt bytes and silence. There is no side channel for firmware-internal
 * state, so supervision logic can be verified purely from wire outcomes.
 *
 * Time advances one byte-slot per irr_bus_step(); the byte time is mapped to
 * baud outside this module (see shared/comm/wire_budget.h).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "shared/comm/link.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_BUS_MAX_NODES 33u /* master (0) + up to 32 VC (1..32) */
#define IRR_BUS_FRAME_MAX IRR_LINK_FRAME_MAX

typedef uint8_t irr_bus_addr_t;

typedef enum {
    IRR_BUS_RX_IDLE = 0,
    IRR_BUS_RX_FRAME,     /* complete frame delivered */
    IRR_BUS_RX_COLLISION, /* collision captured this slot */
    IRR_BUS_RX_CORRUPT    /* frame delivered with a corrupt byte */
} irr_bus_rx_state_t;

typedef struct {
    irr_bus_addr_t addr;
    bool present;

    uint8_t tx_buf[IRR_BUS_FRAME_MAX];
    uint8_t tx_len;
    uint8_t tx_pos;
    bool tx_active;

    uint8_t rx_buf[IRR_BUS_FRAME_MAX];
    uint8_t rx_len;
    uint8_t rx_pos;
    irr_bus_rx_state_t rx_state;

    uint32_t rx_frames;
    uint32_t rx_collisions;
    uint32_t rx_corrupt;
    uint32_t tx_collisions;
} irr_bus_node_t;

typedef struct irr_bus {
    irr_bus_node_t nodes[IRR_BUS_MAX_NODES];
    uint8_t node_count;
    bool corrupt_next;
    bool frame_corrupt;
    bool wire_busy_prev;
    uint32_t idle_ticks;
    uint32_t collision_count;
    uint32_t corrupt_count;
    uint32_t delivered_frames;
} irr_bus_t;

void irr_bus_init(irr_bus_t *bus);

/* Returns node index, or -1 when the address is taken or the bus is full. */
int irr_bus_add_node(irr_bus_t *bus, irr_bus_addr_t addr);

irr_bus_node_t *irr_bus_node(irr_bus_t *bus, irr_bus_addr_t addr);

/* True when no node is mid-transmission. */
bool irr_bus_idle(const irr_bus_t *bus);

/* Queue a frame for transmission. Returns false if the node is already
 * transmitting (one frame per node). Callers must observe irr_bus_idle() to
 * avoid a collision. */
bool irr_bus_send(irr_bus_t *bus, irr_bus_addr_t addr, const uint8_t *data,
                  uint8_t len);

/* Abort an in-flight transmission (models a truncated frame). */
void irr_bus_abort_tx(irr_bus_t *bus, irr_bus_addr_t addr);

/* Inject a single corrupt byte into the next single-transmitter byte slot. */
void irr_bus_inject_corruption(irr_bus_t *bus);

/* Advance the bus by one byte-slot and update every node's rx state. */
void irr_bus_step(irr_bus_t *bus);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_TRANSPORT_H */
