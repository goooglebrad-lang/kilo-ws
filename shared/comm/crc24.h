#ifndef IRR_SHARED_COMM_CRC24_H
#define IRR_SHARED_COMM_CRC24_H

/**
 * @file crc24.h
 * @brief CRC-24/OpenPGP error-detection code.
 *
 * @req COM-T-005
 *
 * Polynomial 0x864CFB, initial value 0xB704CE, no input/output reflection, no
 * final XOR. The result is a 24-bit value (bits 23..0). This is used to sign
 * every packed frame at the transport boundary.
 *
 * Canonical check value: CRC24("123456789") = 0x21CF02.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Compute the CRC-24/OpenPGP checksum of a byte buffer.
 * @param data  Bytes to hash (may be NULL when @p len is 0).
 * @param len   Byte count.
 * @return      24-bit checksum in bits 23..0.
 */
uint32_t irr_crc24(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_CRC24_H */
