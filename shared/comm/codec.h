#ifndef IRR_SHARED_COMM_CODEC_H
#define IRR_SHARED_COMM_CODEC_H

/**
 * @file codec.h
 * @brief Versioned packed binary codec.
 *
 * @req COM-T-006
 *
 * Wire layout (little-endian):
 * - [0] version (u8)
 * - [1] type (u8)
 * - [2..N] payload (type-specific, fixed size)
 * - [N+1..] CRC-24 over bytes [0..N], big-endian, 3 bytes
 *
 * Decode rejects unknown version/type, short or trailing bytes, CRC mismatch,
 * and buffers larger than the per-type byte budget. Fixed-size structures only;
 * the MCU decoder never uses format strings.
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/comm/message.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Current codec version.
 *
 * Version 2 identifies actuation and its status: PC_START carries operation
 * identity with relative durations, and PC_STATUS_ACK carries the operation it
 * describes plus measured dose and explicit validity. Version 1 frames have
 * incompatible meanings and must never decode. Older version-2 PC_STATUS_ACK
 * frames without the dose fields fail the exact-length check instead of being
 * reinterpreted. Identified VC OPEN/CLOSE/RENEW and extended STATUS_ACK also
 * use exact lengths: legacy empty OPEN/CLOSE are rejected, never actuated.
 */
#define IRR_CODEC_VERSION 2
/** @brief Maximum encoded frame size in bytes. */
#define IRR_CODEC_MAX_SIZE 32
/** @brief Header size: version + type. */
#define IRR_CODEC_HEADER_SIZE 2
/** @brief CRC-24 trailer size. */
#define IRR_CODEC_CRC_SIZE 3

/** @brief Codec result codes. */
typedef enum {
    IRR_CODEC_OK = 0,                /**< Success. */
    IRR_CODEC_ERR_SHORT = 1,         /**< Buffer shorter than the frame. */
    IRR_CODEC_ERR_TRAILING = 2,      /**< Trailing bytes after the frame. */
    IRR_CODEC_ERR_CRC = 3,           /**< CRC mismatch. */
    IRR_CODEC_ERR_UNKNOWN_VERSION = 4, /**< Unsupported version. */
    IRR_CODEC_ERR_UNKNOWN_TYPE = 5,  /**< Unknown message type. */
    IRR_CODEC_ERR_OVERFLOW = 6,      /**< Output buffer too small. */
    IRR_CODEC_ERR_INVALID = 7        /**< Inconsistent message contents. */
} irr_codec_status_t;

/**
 * @brief Per-type payload byte budget (excluding header and CRC).
 * @param type  Message type.
 * @return      Payload size in bytes, or 0 for an unknown type.
 */
size_t irr_msg_payload_size(irr_msg_type_t type);

/**
 * @brief Total encoded frame size for a type.
 * @param type  Message type.
 * @return      Header + payload + CRC size, or 0 for an unknown type.
 */
size_t irr_msg_packed_size(irr_msg_type_t type);

/**
 * @brief Encode a message into a buffer.
 * @param msg       Message.
 * @param buf       Destination buffer.
 * @param buf_size  Destination capacity.
 * @param out_len   Receives the encoded length.
 * @return          @ref IRR_CODEC_OK or an error.
 */
irr_codec_status_t irr_msg_pack(const irr_msg_t *msg, uint8_t *buf,
                                size_t buf_size, size_t *out_len);

/**
 * @brief Decode a byte-exact frame.
 *
 * Rejects trailing/short bytes, bad CRC and unknown version/type.
 *
 * @param buf   Encoded frame.
 * @param len   Encoded length.
 * @param out   Receives the message.
 * @return      @ref IRR_CODEC_OK or an error.
 */
irr_codec_status_t irr_msg_unpack(const uint8_t *buf, size_t len, irr_msg_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_CODEC_H */
