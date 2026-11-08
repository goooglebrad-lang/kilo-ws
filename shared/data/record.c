/**
 * @file record.c
 * @brief Implementation of versioned record encoding (see record.h).
 *
 * @req FLS-T-002
 */

#include "shared/data/record.h"

#include <string.h>

#include "shared/comm/crc24.h"

/** @brief Store a little-endian 16-bit value. */
static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

/** @brief Store a little-endian 32-bit value. */
static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

/** @brief Load a little-endian 16-bit value. */
static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

/** @brief Load a little-endian 32-bit value. */
static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/** @brief Encoded size for a payload length. */
size_t irr_record_encoded_size(uint16_t payload_len)
{
    return IRR_RECORD_HEADER_SIZE + (size_t)payload_len + IRR_RECORD_CRC_SIZE;
}

/** @brief Encode a versioned record with its CRC-24. */
irr_record_status_t irr_record_encode(uint16_t version, const uint8_t *payload,
                                      uint16_t payload_len, uint8_t *out,
                                      size_t out_size, size_t *out_len)
{
    if (payload_len > IRR_RECORD_MAX_PAYLOAD) {
        return IRR_RECORD_ERR_LENGTH;
    }
    size_t total = irr_record_encoded_size(payload_len);
    if (out_size < total) {
        return IRR_RECORD_ERR_OVERFLOW;
    }

    put_u32(out, IRR_RECORD_MAGIC);
    put_u16(&out[4], version);
    put_u16(&out[6], payload_len);
    if (payload_len != 0u) {
        memcpy(&out[IRR_RECORD_HEADER_SIZE], payload, payload_len);
    }

    size_t body = IRR_RECORD_HEADER_SIZE + (size_t)payload_len;
    uint32_t crc = irr_crc24(out, body);
    out[body + 0] = (uint8_t)((crc >> 16) & 0xFF);
    out[body + 1] = (uint8_t)((crc >> 8) & 0xFF);
    out[body + 2] = (uint8_t)(crc & 0xFF);

    if (out_len != NULL) {
        *out_len = total;
    }
    return IRR_RECORD_OK;
}

/** @brief Decode and validate a record (trailing padding allowed). */
irr_record_status_t irr_record_decode(const uint8_t *buf, size_t len,
                                      uint16_t *version, uint8_t *payload,
                                      size_t payload_size, uint16_t *payload_len)
{
    if (len < IRR_RECORD_HEADER_SIZE + IRR_RECORD_CRC_SIZE) {
        return IRR_RECORD_ERR_SHORT;
    }
    if (get_u32(buf) != IRR_RECORD_MAGIC) {
        return IRR_RECORD_ERR_MAGIC;
    }
    uint16_t v = get_u16(&buf[4]);
    uint16_t plen = get_u16(&buf[6]);
    if (plen > IRR_RECORD_MAX_PAYLOAD) {
        return IRR_RECORD_ERR_LENGTH;
    }

    size_t total = irr_record_encoded_size(plen);
    if (len < total) {
        return IRR_RECORD_ERR_SHORT;
    }

    uint32_t expected = ((uint32_t)buf[total - 3] << 16) |
                        ((uint32_t)buf[total - 2] << 8) |
                        ((uint32_t)buf[total - 1]);
    if (irr_crc24(buf, total - IRR_RECORD_CRC_SIZE) != expected) {
        return IRR_RECORD_ERR_CRC;
    }

    if (version != NULL) {
        *version = v;
    }
    if (payload_len != NULL) {
        *payload_len = plen;
    }
    if (payload != NULL && plen != 0u) {
        if ((size_t)plen > payload_size) {
            return IRR_RECORD_ERR_OVERFLOW;
        }
        memcpy(payload, &buf[IRR_RECORD_HEADER_SIZE], plen);
    }
    return IRR_RECORD_OK;
}
