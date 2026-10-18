#ifndef IRR_SHARED_COMM_HASH_H
#define IRR_SHARED_COMM_HASH_H

/*
 * CRC-32 (IEEE 802.3, reflected, polynomial 0xEDB88320) content hash (S16).
 *
 * Used as the image identity/content hash in the update workflow. This is a
 * 32-bit integrity hash, not a cryptographic signature: the host recovery model
 * is not production bootloader validation (see plan S16). Streaming variant
 * supports hashing an image as chunks arrive.
 *
 * Canonical check value: CRC32("123456789") = 0xCBF43926.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t state;
} irr_hash_ctx_t;

void irr_hash_init(irr_hash_ctx_t *c);
void irr_hash_update(irr_hash_ctx_t *c, const uint8_t *data, size_t len);
uint32_t irr_hash_final(const irr_hash_ctx_t *c);

/* One-shot hash of a buffer. */
uint32_t irr_crc32(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_HASH_H */
