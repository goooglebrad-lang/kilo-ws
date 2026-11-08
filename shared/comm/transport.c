/**
 * @file transport.c
 * @brief Implementation of the virtual byte-timed bus (see transport.h).
 *
 * @req COM-T-007
 */

#include "shared/comm/transport.h"

#include <string.h>

/** @brief Initialise an empty bus. */
void irr_bus_init(irr_bus_t *bus)
{
    memset(bus, 0, sizeof(*bus));
}

/**
 * @brief Find a populated node slot by address.
 * @param bus   Bus.
 * @param addr  Node address.
 * @return      Node pointer, or NULL when absent.
 */
static irr_bus_node_t *find_node(irr_bus_t *bus, irr_bus_addr_t addr)
{
    for (uint8_t i = 0; i < bus->node_count; i++) {
        if (bus->nodes[i].addr == addr) {
            return &bus->nodes[i];
        }
    }
    return NULL;
}

/** @brief Add a node at an address; returns its index or -1. */
int irr_bus_add_node(irr_bus_t *bus, irr_bus_addr_t addr)
{
    if (bus->node_count >= IRR_BUS_MAX_NODES) {
        return -1;
    }
    if (find_node(bus, addr) != NULL) {
        return -1;
    }
    uint8_t idx = bus->node_count;
    memset(&bus->nodes[idx], 0, sizeof(bus->nodes[idx]));
    bus->nodes[idx].addr = addr;
    bus->nodes[idx].present = true;
    bus->node_count++;
    return (int)idx;
}

/** @brief Look up a node by address. */
irr_bus_node_t *irr_bus_node(irr_bus_t *bus, irr_bus_addr_t addr)
{
    return find_node(bus, addr);
}

/** @brief Test whether no node is mid-transmission. */
bool irr_bus_idle(const irr_bus_t *bus)
{
    for (uint8_t i = 0; i < bus->node_count; i++) {
        if (bus->nodes[i].tx_active) {
            return false;
        }
    }
    return true;
}

/** @brief Queue a frame for transmission from one node. */
bool irr_bus_send(irr_bus_t *bus, irr_bus_addr_t addr, const uint8_t *data,
                  uint8_t len)
{
    irr_bus_node_t *n = find_node(bus, addr);
    if (n == NULL || n->tx_active || len > IRR_BUS_FRAME_MAX) {
        return false;
    }
    memcpy(n->tx_buf, data, len);
    n->tx_len = len;
    n->tx_pos = 0;
    n->tx_active = true;
    return true;
}

/** @brief Abort an in-flight transmission (models a truncated frame). */
void irr_bus_abort_tx(irr_bus_t *bus, irr_bus_addr_t addr)
{
    irr_bus_node_t *n = find_node(bus, addr);
    if (n != NULL) {
        n->tx_active = false;
        n->tx_pos = 0;
    }
}

/** @brief Inject a corrupt byte into the next single-transmitter slot. */
void irr_bus_inject_corruption(irr_bus_t *bus)
{
    bus->corrupt_next = true;
}

/**
 * @brief Reset every non-transmitting listener at the start of a frame.
 * @param bus     Bus.
 * @param tx_idx  Transmitter node index to skip, or -1.
 */
static void reset_listeners(irr_bus_t *bus, int tx_idx)
{
    for (uint8_t i = 0; i < bus->node_count; i++) {
        if ((int)i == tx_idx) {
            continue;
        }
        irr_bus_node_t *n = &bus->nodes[i];
        n->rx_pos = 0;
        n->rx_len = 0;
        n->rx_state = IRR_BUS_RX_IDLE;
    }
}

/** @brief Advance the bus by one byte slot, delivering or colliding bytes. */
void irr_bus_step(irr_bus_t *bus)
{
    /* Count active transmitters. */
    int tx_idx = -1;
    int tx_count = 0;
    for (uint8_t i = 0; i < bus->node_count; i++) {
        if (bus->nodes[i].tx_active) {
            tx_count++;
            tx_idx = (int)i;
        }
    }

    bool busy = tx_count > 0;
    if (!bus->wire_busy_prev && busy) {
        /* Frame start: listeners begin a fresh receive buffer. */
        bus->frame_corrupt = false;
        reset_listeners(bus, tx_idx);
    }

    if (tx_count == 0) {
        bus->idle_ticks++;
        bus->wire_busy_prev = false;
        return;
    }

    bus->idle_ticks = 0;

    if (tx_count == 1) {
        irr_bus_node_t *txn = &bus->nodes[tx_idx];
        uint8_t byte = txn->tx_buf[txn->tx_pos];
        txn->tx_pos++;

        bool corrupt = bus->corrupt_next;
        if (corrupt) {
            bus->corrupt_next = false;
            bus->frame_corrupt = true;
            bus->corrupt_count++;
            byte = (uint8_t)(byte ^ 0x01u);
        }

        for (uint8_t i = 0; i < bus->node_count; i++) {
            if ((int)i == tx_idx) {
                continue;
            }
            irr_bus_node_t *n = &bus->nodes[i];
            if (n->rx_pos < IRR_BUS_FRAME_MAX) {
                n->rx_buf[n->rx_pos] = byte;
                n->rx_pos++;
            }
        }

        if (txn->tx_pos >= txn->tx_len) {
            txn->tx_active = false;
            bus->delivered_frames++;
            for (uint8_t i = 0; i < bus->node_count; i++) {
                if ((int)i == tx_idx) {
                    continue;
                }
                irr_bus_node_t *n = &bus->nodes[i];
                n->rx_len = n->rx_pos;
                if (bus->frame_corrupt) {
                    n->rx_state = IRR_BUS_RX_CORRUPT;
                    n->rx_corrupt++;
                } else {
                    n->rx_state = IRR_BUS_RX_FRAME;
                    n->rx_frames++;
                }
            }
        }
        bus->wire_busy_prev = true;
        return;
    }

    /* Collision: two or more transmitters in the same byte slot. */
    bus->collision_count++;
    for (uint8_t i = 0; i < bus->node_count; i++) {
        irr_bus_node_t *n = &bus->nodes[i];
        if (n->tx_active) {
            n->tx_active = false;
            n->tx_pos = 0;
            n->tx_collisions++;
        } else {
            n->rx_state = IRR_BUS_RX_COLLISION;
            n->rx_pos = 0;
            n->rx_len = 0;
            n->rx_collisions++;
        }
    }
    bus->wire_busy_prev = true;
}
