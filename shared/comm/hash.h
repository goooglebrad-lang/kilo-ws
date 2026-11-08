#ifndef IRR_SHARED_COMM_HASH_H
#define IRR_SHARED_COMM_HASH_H

/**
 * @file hash.h
 * @brief CRC-32 (IEEE 802.3, reflected, polynomial 0xEDB88320) content hash (S16).
 *
 * @req SYS-T-012
 *
 * Used as the image identity/content hash in the update workflow. This is a
 * 32-bit integrity hash, not a cryptographic signature: the host recovery model
 * is not production bootloader validation (see plan S16). The streaming variant
 * supports hashing an image as chunks arrive.
 *
 * Canonical check value: CRC32("123456789") = 0xCBF43926.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Streaming CRC-32 hash context. */
typedef struct {
    uint32_t state; /**< Running CRC state. */
} irr_hash_ctx_t;

/**
 * @brief Initialise a streaming hash context.
 * @param c  Hash context.
 */
void irr_hash_init(irr_hash_ctx_t *c);

/**
 * @brief Feed bytes into a streaming hash.
 * @param c     Hash context.
 * @param data  Bytes to hash (may be NULL when @p len is 0).
 * @param len   Byte count.
 */
void irr_hash_update(irr_hash_ctx_t *c, const uint8_t *data, size_t len);

/**
 * @brief Finalise a streaming hash without modifying the context.
 * @param c  Hash context.
 * @return   CRC-32 value.
 */
uint32_t irr_hash_final(const irr_hash_ctx_t *c);

/**
 * @brief One-shot CRC-32 hash of a buffer.
 * @param data  Bytes to hash (may be NULL when @p len is 0).
 * @param len   Byte count.
 * @return      CRC-32 value.
 */
uint32_t irr_crc32(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_HASH_H */
