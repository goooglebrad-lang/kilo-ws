#ifndef COMM_H
#define COMM_H

/*
 * Unified RS-485/UART communication library (comm_lib).
 *
 * A single portable C library used by WC <-> PC, WC <-> VC and WC <-> PSU for
 * all data exchange. It provides:
 *   - CRC-16/CCITT-FALSE integrity
 *   - byte-stuffed frame encoding/decoding (safe over UART)
 *   - an incremental stream parser for byte-by-byte reception
 *   - transport fields (sequence number, flags) carried inside the frame
 *
 * On-wire frame layout (bytes are stuffed between SOF and EOF):
 *   SOF | DST | SRC | TYPE | LEN | SEQ_LO | SEQ_HI | FLAGS | PAYLOAD[0..LEN-3] | CRC_LO | CRC_HI | EOF
 *
 * LEN = 3 + payload_len (transport header SEQ/FLAGS + application payload).
 * CRC is computed over DST..PAYLOAD (all bytes between the delimiters, before stuffing).
 */

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define COMM_SOF            0x7Eu
#define COMM_EOF            0x7Eu
#define COMM_ESC            0x7Du
#define COMM_ESC_XOR        0x20u

#define COMM_ADDR_BROADCAST 0xFFu
#define COMM_ADDR_WC        0x01u
#define COMM_ADDR_PC        0x02u
#define COMM_VC_ADDR_BASE   0x10u      /* VC addr = base + index (0..31) */

#define COMM_MAX_PAYLOAD    128u
#define COMM_MAX_FRAME      320u

/* Transport flags */
#define COMM_FLAG_REQ       0x01u      /* request */
#define COMM_FLAG_RSP       0x02u      /* response */
#define COMM_FLAG_ACK       0x04u      /* ack/nak bit */
#define COMM_FLAG_NAK       0x08u      /* negative ack (error in response) */

typedef struct {
    uint8_t  dst;
    uint8_t  src;
    uint8_t  type;
    uint8_t  flags;
    uint16_t seq;
    uint8_t  len;                      /* application payload length (0..COMM_MAX_PAYLOAD) */
    uint8_t  payload[COMM_MAX_PAYLOAD];
} comm_packet_t;

/* Encode a packet into a stuffed frame. Returns frame length, or 0 on error. */
size_t comm_encode(const comm_packet_t *pkt, uint8_t *out, size_t out_cap);

/*
 * Decode a stuffed frame (full buffer). Returns 1 on success, 0 on error.
 * A NAK/CRC failure is reported as 0 (the caller treats it as a receive error).
 */
int comm_decode(const uint8_t *frame, size_t len, comm_packet_t *out);

uint16_t comm_crc16(const uint8_t *data, size_t len);

/* ------------------------------------------------------------------ parser */

typedef struct {
    uint8_t  buf[COMM_MAX_FRAME];
    size_t   pos;
    uint8_t  escaped;
    uint8_t  in_frame;
    uint32_t dropped;                  /* stat: frames lost to overflow/CRC */
} comm_parser_t;

void comm_parser_init(comm_parser_t *p);

/*
 * Feed one received byte. Returns 1 when a complete, valid packet was decoded
 * into `out` (caller then checks dst address). Returns 0 otherwise.
 */
int comm_parser_feed(comm_parser_t *p, uint8_t byte, comm_packet_t *out);

#ifdef __cplusplus
}
#endif

#endif /* COMM_H */
