#ifndef IRR_SHARED_DATA_RECORD_H
#define IRR_SHARED_DATA_RECORD_H

/*
 * Explicit record encoding with validation (S07).
 *
 * Layout (little-endian):
 *   [0..3]   magic (u32)
 *   [4..5]   version (u16)
 *   [6..7]   payload length (u16)
 *   [8..]    payload
 *   [..]     CRC24 over header + payload, 3 bytes, big-endian
 *
 * Decode is lenient about trailing padding (fixed slot regions) but strict
 * about magic, version, length bounds and CRC.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_RECORD_MAGIC 0x49525244u /* "IRRD" */
#define IRR_RECORD_HEADER_SIZE 8u
#define IRR_RECORD_CRC_SIZE 3u
#define IRR_RECORD_MAX_PAYLOAD 48u
#define IRR_RECORD_MAX_SIZE (IRR_RECORD_HEADER_SIZE + IRR_RECORD_MAX_PAYLOAD + IRR_RECORD_CRC_SIZE)

typedef enum {
    IRR_RECORD_OK = 0,
    IRR_RECORD_ERR_SHORT = 1,
    IRR_RECORD_ERR_MAGIC = 2,
    IRR_RECORD_ERR_VERSION = 3,
    IRR_RECORD_ERR_LENGTH = 4,
    IRR_RECORD_ERR_CRC = 5,
    IRR_RECORD_ERR_OVERFLOW = 6
} irr_record_status_t;

size_t irr_record_encoded_size(uint16_t payload_len);

irr_record_status_t irr_record_encode(uint16_t version, const uint8_t *payload,
                                      uint16_t payload_len, uint8_t *out,
                                      size_t out_size, size_t *out_len);

irr_record_status_t irr_record_decode(const uint8_t *buf, size_t len,
                                      uint16_t *version, uint8_t *payload,
                                      size_t payload_size, uint16_t *payload_len);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_RECORD_H */
