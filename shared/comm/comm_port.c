#include "comm_port.h"

#include "../os/os.h"
#include "../../hal/hal.h"

#include <stdlib.h>
#include <string.h>

/*
 * comm_port.c -- RS-485 communication port layer.
 *
 * A comm_port wraps a HAL UART with a frame parser and a receive queue so that
 * higher layers (controllers) deal only in complete, decoded packets instead of
 * raw bytes. This file owns:
 *   - byte -> packet reassembly (via the parser)
 *   - address filtering (only frames for this node or broadcast are kept)
 *   - a bounded RX queue between the UART callback and the controller task
 *   - frame encoding + transmission of outbound packets
 */

struct comm_port {
    uint8_t         self;
    hal_uart_t      uart;
    comm_parser_t   parser;
    os_queue_t      rxq;
    comm_rx_handler_t handler;
    void           *ctx;
    uint32_t        rx_dropped;
};

/*
 * UART receive callback: invoked by the HAL whenever raw bytes arrive on the
 * bus. Feed each byte into the parser; when the parser emits a complete packet,
 * apply address filtering and, if it is for us (or broadcast), push it into the
 * RX queue for the controller task to consume. The dropped-counter is refreshed
 * from the parser so callers can observe framing/CRC loss.
 */
static void port_rx_cb(void *ctx, const uint8_t *data, uint32_t len)
{
    comm_port_t *p = (comm_port_t *)ctx;
    comm_packet_t pkt;
    for (uint32_t i = 0; i < len; i++) {
        if (comm_parser_feed(&p->parser, data[i], &pkt)) {
            /* address filtering at the port layer: only enqueue frames that
             * are addressed to this node (or broadcast). */
            if (pkt.dst == p->self || pkt.dst == COMM_ADDR_BROADCAST)
                os_queue_send(p->rxq, &pkt, 0);
        }
    }
    p->rx_dropped = p->parser.dropped;
}

/*
 * Allocate and initialise a comm port for a node. Steps:
 *   1. record our own bus address (used for src field and RX filtering),
 *   2. reset the frame parser to a clean state,
 *   3. create a bounded RX queue (32 packets deep) as the callback/task buffer,
 *   4. open the underlying HAL UART for our address,
 *   5. register the receive callback so arriving bytes feed the parser.
 * On any failure the partially built port is freed and NULL is returned.
 */
comm_port_t *comm_port_init(uint8_t self_addr)
{
    comm_port_t *p = (comm_port_t *)calloc(1, sizeof(*p));
    if (!p)
        return NULL;
    p->self = self_addr;
    comm_parser_init(&p->parser);
    p->rxq = os_queue_create(sizeof(comm_packet_t), 32);
    if (!p->rxq) { free(p); return NULL; }
    p->uart = hal_uart_open(self_addr);
    if (!p->uart) { free(p); return NULL; }
    hal_uart_set_rx_cb(p->uart, port_rx_cb, p);
    return p;
}

/*
 * Register the application-level packet handler invoked from comm_port_poll().
 * The handler runs in the controller task's context (not the UART callback),
 * so it may block or do heavier work safely.
 */
void comm_port_set_handler(comm_port_t *p, comm_rx_handler_t h, void *ctx)
{
    if (!p)
        return;
    p->handler = h;
    p->ctx = ctx;
}

/*
 * Build a packet from the given fields, encode it into a wire frame, and write
 * it out over the UART/bus. Returns 0 on success or -1 on bad arguments,
 * oversized payload, or a HAL write failure. The source address is filled in
 * automatically from the port's own address.
 */
int comm_port_send(comm_port_t *p, uint8_t dst, uint8_t type, uint8_t flags,
                   uint16_t seq, const void *payload, uint8_t len)
{
    if (!p || len > COMM_MAX_PAYLOAD)
        return -1;

    comm_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.dst = dst;
    pkt.src = p->self;
    pkt.type = type;
    pkt.flags = flags;
    pkt.seq = seq;
    pkt.len = len;
    if (len)
        memcpy(pkt.payload, payload, len);

    uint8_t frame[COMM_MAX_FRAME];
    size_t flen = comm_encode(&pkt, frame, sizeof(frame));
    if (!flen)
        return -1;
    return hal_uart_write(p->uart, frame, (uint32_t)flen) < 0 ? -1 : 0;
}

/*
 * Service the RX queue and dispatch the first packet addressed to this node (or
 * broadcast). wait_ms is how long to block for the first packet; subsequent
 * non-matching packets are drained without blocking so the caller is not stuck
 * behind frames meant for other nodes. Returns 1 if a packet was dispatched,
 * 0 on timeout/empty, -1 on a null port.
 */
int comm_port_poll(comm_port_t *p, uint32_t wait_ms)
{
    if (!p)
        return -1;
    comm_packet_t pkt;
    int r = os_queue_recv(p->rxq, &pkt, wait_ms);
    while (r == OS_OK) {
        if (pkt.dst == p->self || pkt.dst == COMM_ADDR_BROADCAST) {
            if (p->handler)
                p->handler(p->ctx, &pkt);
            return 1;
        }
        r = os_queue_recv(p->rxq, &pkt, 0);   /* drain non-matching */
    }
    return 0;
}

/* Return this port's own bus address (0 if the port is NULL). */
uint8_t comm_port_addr(comm_port_t *p)
{
    return p ? p->self : 0;
}

/* Return the number of frames dropped by the parser (CRC/framing errors). */
uint32_t comm_port_rx_dropped(comm_port_t *p)
{
    return p ? p->rx_dropped : 0;
}
