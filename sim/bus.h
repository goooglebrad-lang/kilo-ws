#ifndef SIM_BUS_H
#define SIM_BUS_H

/*
 * RS-485 bus model (host only).
 *
 * Emulates the shared physical medium: every node sees every transmitted byte
 * (all nodes except the transmitter are delivered a copy). Master/slave
 * discipline and address filtering are done by the firmware above the UART.
 *
 * Deterministic fault injection is supported: per-mille drop and corruption
 * rates driven by a seeded xorshift PRNG.
 */

#include <stdint.h>
#include <pthread.h>

#include "../hal/hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BUS_MAX_NODES 40

typedef struct {
    uint8_t           addr;
    uint8_t           present;
    hal_uart_rx_cb_t  cb;
    void             *ctx;
} bus_node_t;

typedef struct rs485_bus {
    bus_node_t        nodes[BUS_MAX_NODES];
    int               count;
    pthread_mutex_t   lock;

    uint32_t drop_permille;      /* probability a frame is dropped (0..1000) */
    uint32_t corrupt_permille;   /* probability a frame is corrupted */

    uint64_t rng_state;

    uint32_t tx_count;
    uint32_t delivered_count;
    uint32_t drop_count;
    uint32_t corrupt_count;
} rs485_bus_t;

void bus_init(rs485_bus_t *b);
void bus_seed(rs485_bus_t *b, uint64_t seed);
int  bus_attach(rs485_bus_t *b, uint8_t addr, hal_uart_rx_cb_t cb, void *ctx);
void bus_detach(rs485_bus_t *b, uint8_t addr);

/* Transmit bytes from `src` to every other node. */
void bus_send(rs485_bus_t *b, uint8_t src, const uint8_t *data, uint32_t len);

uint32_t bus_rand(rs485_bus_t *b, uint32_t bound);  /* [0, bound) */

#ifdef __cplusplus
}
#endif

#endif /* SIM_BUS_H */
