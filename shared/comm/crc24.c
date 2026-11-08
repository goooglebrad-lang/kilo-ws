/**
 * @file crc24.c
 * @brief Implementation of the CRC-24/OpenPGP checksum (see crc24.h).
 *
 * @req COM-T-005
 */

#include "shared/comm/crc24.h"

/** @brief CRC-24/OpenPGP generator polynomial. */
#define IRR_CRC24_POLY 0x864CFBU
#define IRR_CRC24_INIT 0xB704CEU
#define IRR_CRC24_MASK 0xFFFFFFU

/** @brief Compute the CRC-24/OpenPGP checksum of a byte buffer. */
uint32_t irr_crc24(const uint8_t *data, size_t len)
{
    uint32_t crc = IRR_CRC24_INIT;

    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)data[i] << 16;
        for (int bit = 0; bit < 8; bit++) {
            crc <<= 1;
            if (crc & 0x1000000U) {
                crc ^= IRR_CRC24_POLY;
            }
        }
        crc &= IRR_CRC24_MASK;
    }
    return crc & IRR_CRC24_MASK;
}
