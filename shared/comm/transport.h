#ifndef IRR_SHARED_COMM_TRANSPORT_H
#define IRR_SHARED_COMM_TRANSPORT_H

/**
 * @file transport.h
 * @brief Virtual byte-timed half-duplex bus for the transport slice.
 *
 * @req COM-T-007
 *
 * Models only what a UART peripheral can actually observe on the wire:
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

/** @brief Bus node slots: master (0) plus up to 32 VCs (1..32). */
#define IRR_BUS_MAX_NODES 33u
/** @brief Maximum frame size carried on the bus. */
#define IRR_BUS_FRAME_MAX IRR_LINK_FRAME_MAX

/** @brief Bus address type. */
typedef uint8_t irr_bus_addr_t;

/** @brief Receive state observed by one node in a byte slot. */
typedef enum {
    IRR_BUS_RX_IDLE = 0,      /**< Nothing received. */
    IRR_BUS_RX_FRAME,         /**< Complete frame delivered. */
    IRR_BUS_RX_COLLISION,     /**< Collision captured this slot. */
    IRR_BUS_RX_CORRUPT        /**< Frame delivered with a corrupt byte. */
} irr_bus_rx_state_t;

/** @brief Per-node bus state (TX/RX buffers and counters). */
typedef struct {
    irr_bus_addr_t addr;      /**< Node address. */
    bool present;             /**< Node slot is in use. */

    uint8_t tx_buf[IRR_BUS_FRAME_MAX]; /**< Frame being transmitted. */
    uint8_t tx_len;           /**< TX frame length. */
    uint8_t tx_pos;           /**< Next TX byte. */
    bool tx_active;           /**< A transmission is in flight. */

    uint8_t rx_buf[IRR_BUS_FRAME_MAX]; /**< Last received frame. */
    uint8_t rx_len;           /**< RX frame length. */
    uint8_t rx_pos;           /**< Bytes received. */
    irr_bus_rx_state_t rx_state; /**< Receive state. */

    uint32_t rx_frames;       /**< Frames received. */
    uint32_t rx_collisions;   /**< Collisions observed while receiving. */
    uint32_t rx_corrupt;      /**< Corrupt frames received. */
    uint32_t tx_collisions;   /**< Collisions observed while transmitting. */
} irr_bus_node_t;

/** @brief Virtual bus state. */
typedef struct irr_bus {
    irr_bus_node_t nodes[IRR_BUS_MAX_NODES]; /**< Node slots. */
    uint8_t node_count;       /**< Populated node slots. */
    bool corrupt_next;        /**< Corrupt the next single-transmitter slot. */
    bool frame_corrupt;       /**< Current frame carried a corrupt byte. */
    bool wire_busy_prev;      /**< Wire was busy in the previous slot. */
    uint32_t idle_ticks;      /**< Consecutive idle slots. */
    uint32_t collision_count; /**< Total collisions. */
    uint32_t corrupt_count;   /**< Total corrupt bytes. */
    uint32_t delivered_frames;/**< Total frames delivered. */
} irr_bus_t;

/**
 * @brief Initialise an empty bus.
 * @param bus  Bus.
 */
void irr_bus_init(irr_bus_t *bus);

/**
 * @brief Add a node at an address.
 * @param bus   Bus.
 * @param addr  Node address.
 * @return      Node index, or -1 when the address is taken or the bus is full.
 */
int irr_bus_add_node(irr_bus_t *bus, irr_bus_addr_t addr);

/**
 * @brief Look up a node by address.
 * @param bus   Bus.
 * @param addr  Node address.
 * @return      Node pointer, or NULL when absent.
 */
irr_bus_node_t *irr_bus_node(irr_bus_t *bus, irr_bus_addr_t addr);

/**
 * @brief Test whether no node is mid-transmission.
 * @param bus  Bus.
 * @return     true when the wire is idle.
 */
bool irr_bus_idle(const irr_bus_t *bus);

/**
 * @brief Queue a frame for transmission.
 *
 * Callers must observe irr_bus_idle() to avoid a collision.
 *
 * @param bus   Bus.
 * @param addr  Transmitting node address.
 * @param data  Frame bytes.
 * @param len   Frame length.
 * @return      false when the node is already transmitting.
 */
bool irr_bus_send(irr_bus_t *bus, irr_bus_addr_t addr, const uint8_t *data,
                  uint8_t len);

/**
 * @brief Abort an in-flight transmission (models a truncated frame).
 * @param bus   Bus.
 * @param addr  Node address.
 */
void irr_bus_abort_tx(irr_bus_t *bus, irr_bus_addr_t addr);

/**
 * @brief Inject a single corrupt byte into the next single-transmitter slot.
 * @param bus  Bus.
 */
void irr_bus_inject_corruption(irr_bus_t *bus);

/**
 * @brief Advance the bus by one byte-slot and update every node's RX state.
 * @param bus  Bus.
 */
void irr_bus_step(irr_bus_t *bus);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_TRANSPORT_H */
