#ifndef COMM_PORT_H
#define COMM_PORT_H

/*
 * comm_port - thin adapter that binds comm_lib to the OS + HAL UART.
 *
 * Each controller creates one port for its RS-485 address. The port:
 *   - feeds received UART bytes into a comm_parser (byte-stuffed frames),
 *   - queues decoded packets (thread-safe),
 *   - filters frames not addressed to this node,
 *   - encodes + transmits outbound packets via the HAL UART.
 */

#include <stdint.h>
#include <stddef.h>

#include "comm.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct comm_port comm_port_t;

typedef void (*comm_rx_handler_t)(void *ctx, const comm_packet_t *pkt);

comm_port_t *comm_port_init(uint8_t self_addr);

void     comm_port_set_handler(comm_port_t *p, comm_rx_handler_t h, void *ctx);

/* Transmit a packet. Returns 0 on success. */
int      comm_port_send(comm_port_t *p, uint8_t dst, uint8_t type, uint8_t flags,
                        uint16_t seq, const void *payload, uint8_t len);

/*
 * Block up to wait_ms for one packet addressed to this node (or broadcast) and
 * dispatch it to the handler. Returns 1 if dispatched, 0 on timeout, -1 error.
 */
int      comm_port_poll(comm_port_t *p, uint32_t wait_ms);

uint8_t  comm_port_addr(comm_port_t *p);
uint32_t comm_port_rx_dropped(comm_port_t *p);

#ifdef __cplusplus
}
#endif

#endif /* COMM_PORT_H */
