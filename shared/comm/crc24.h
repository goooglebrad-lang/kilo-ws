#ifndef IRR_SHARED_COMM_CRC24_H
#define IRR_SHARED_COMM_CRC24_H

/*
 * CRC-24/OpenPGP error-detection code.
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

uint32_t irr_crc24(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_CRC24_H */
