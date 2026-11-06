#ifndef IRR_SHARED_COMM_CODEC_H
#define IRR_SHARED_COMM_CODEC_H

/*
 * Versioned packed binary codec.
 *
 * Wire layout (little-endian):
 *   [0]     version (u8)
 *   [1]     type (u8)
 *   [2..N]  payload (type-specific, fixed size)
 *   [N+1..] CRC24 over bytes [0..N], big-endian, 3 bytes
 *
 * Decode rejects: unknown version/type, short or trailing bytes, CRC mismatch,
 * and buffers larger than the per-type byte budget. Fixed-size structures only;
 * the MCU decoder never uses format strings.
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/comm/message.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Version 2 identifies actuation and its status: PC_START carries operation
 * identity with relative durations, and PC_STATUS_ACK carries the operation it
 * describes plus measured dose and explicit validity. Version 1 frames have
 * incompatible meanings and must never decode. Older version-2 PC_STATUS_ACK
 * frames without the dose fields fail the exact-length check instead of being
 * reinterpreted. */
#define IRR_CODEC_VERSION 2
#define IRR_CODEC_MAX_SIZE 32
#define IRR_CODEC_HEADER_SIZE 2
#define IRR_CODEC_CRC_SIZE 3

typedef enum {
    IRR_CODEC_OK = 0,
    IRR_CODEC_ERR_SHORT = 1,
    IRR_CODEC_ERR_TRAILING = 2,
    IRR_CODEC_ERR_CRC = 3,
    IRR_CODEC_ERR_UNKNOWN_VERSION = 4,
    IRR_CODEC_ERR_UNKNOWN_TYPE = 5,
    IRR_CODEC_ERR_OVERFLOW = 6,
    IRR_CODEC_ERR_INVALID = 7
} irr_codec_status_t;

/* Per-type byte budget (payload bytes, excluding header and CRC). */
size_t irr_msg_payload_size(irr_msg_type_t type);

/* Total encoded frame size for a type (header + payload + CRC). */
size_t irr_msg_packed_size(irr_msg_type_t type);

/* Encode a message into buf; returns the encoded length via out_len. */
irr_codec_status_t irr_msg_pack(const irr_msg_t *msg, uint8_t *buf,
                                size_t buf_size, size_t *out_len);

/* Decode a byte-exact frame; rejects trailing/short bytes and bad CRC. */
irr_codec_status_t irr_msg_unpack(const uint8_t *buf, size_t len, irr_msg_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_CODEC_H */
