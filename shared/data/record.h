#ifndef IRR_SHARED_DATA_RECORD_H
#define IRR_SHARED_DATA_RECORD_H

/**
 * @file record.h
 * @brief Explicit record encoding with validation (S07).
 *
 * @req FLS-T-002
 *
 * Layout (little-endian):
 * - [0..3] magic (u32)
 * - [4..5] version (u16)
 * - [6..7] payload length (u16)
 * - [8..] payload
 * - [..] CRC-24 over header + payload, 3 bytes, big-endian
 *
 * Decode is lenient about trailing padding (fixed slot regions) but strict
 * about magic, version, length bounds and CRC.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Record magic ("IRRD"). */
#define IRR_RECORD_MAGIC 0x49525244u
/** @brief Record header size in bytes. */
#define IRR_RECORD_HEADER_SIZE 8u
/** @brief CRC-24 trailer size. */
#define IRR_RECORD_CRC_SIZE 3u
/** @brief Maximum payload size in bytes. */
#define IRR_RECORD_MAX_PAYLOAD 48u
/** @brief Maximum encoded record size in bytes. */
#define IRR_RECORD_MAX_SIZE (IRR_RECORD_HEADER_SIZE + IRR_RECORD_MAX_PAYLOAD + IRR_RECORD_CRC_SIZE)

/** @brief Record encode/decode result codes. */
typedef enum {
    IRR_RECORD_OK = 0,           /**< Success. */
    IRR_RECORD_ERR_SHORT = 1,    /**< Buffer shorter than the record. */
    IRR_RECORD_ERR_MAGIC = 2,    /**< Magic mismatch. */
    IRR_RECORD_ERR_VERSION = 3,  /**< Unsupported version. */
    IRR_RECORD_ERR_LENGTH = 4,   /**< Length out of range. */
    IRR_RECORD_ERR_CRC = 5,      /**< CRC mismatch. */
    IRR_RECORD_ERR_OVERFLOW = 6  /**< Destination too small. */
} irr_record_status_t;

/**
 * @brief Encoded size for a payload length.
 * @param payload_len  Payload length.
 * @return             Header + payload + CRC size.
 */
size_t irr_record_encoded_size(uint16_t payload_len);

/**
 * @brief Encode a versioned record with its CRC.
 * @param version      Record version.
 * @param payload      Payload bytes (may be NULL when @p payload_len is 0).
 * @param payload_len  Payload length.
 * @param out          Destination buffer.
 * @param out_size     Destination capacity.
 * @param out_len      Receives the encoded length.
 * @return             @ref IRR_RECORD_OK or an error.
 */
irr_record_status_t irr_record_encode(uint16_t version, const uint8_t *payload,
                                      uint16_t payload_len, uint8_t *out,
                                      size_t out_size, size_t *out_len);

/**
 * @brief Decode and validate a record.
 * @param buf          Encoded bytes (trailing padding allowed).
 * @param len          Available bytes.
 * @param version      Receives the record version.
 * @param payload      Receives the payload.
 * @param payload_size Payload buffer capacity.
 * @param payload_len  Receives the payload length.
 * @return             @ref IRR_RECORD_OK or an error.
 */
irr_record_status_t irr_record_decode(const uint8_t *buf, size_t len,
                                      uint16_t *version, uint8_t *payload,
                                      size_t payload_size, uint16_t *payload_len);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_RECORD_H */
